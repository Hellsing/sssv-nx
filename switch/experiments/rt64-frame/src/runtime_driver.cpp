// SSSVRecomp-NX 2026-12-11 (T05b) â€” Runtime renderer fixture.
//
// Adapter mode enters RT64 through `ultramodern::renderer::create_render_context`
// and `RendererContext::send_dl` on the caller thread. Dispatch mode additionally
// starts the real Runtime threads, submits a genuine OSTask through
// `ultramodern::submit_rsp_task`, waits on the Runtime SP/DP message-queue
// contract, and joins the Runtime event threads.
//
// The synthetic ucode image is deliberately not F3DEX. The fixture proves the
// GBI hash boundary rejects it, then installs a clearly-marked symbolic F3DEX
// GBI so the display list can proceed. That fallback is fixture-only.

#include "runtime_driver.h"

#include "runtime_adapter.h"
#include "synthetic_content.h"
#include "t05b_probe.h"
#include "rt64_platform.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "hle/rt64_application.h"
#include "hle/rt64_present_queue.h"
#include "gbi/rt64_gbi_f3dex.h"
#include "gbi/rt64_gbi_rdp.h"
#include "rhi/rt64_render_hooks.h"
#include "shared/rt64_f3d_defines.h"

// After the RT64 headers: switch.h pulls sys/select.h, which would shadow
// hlslpp's select in shared/rt64_hlsl.h.
#include <switch.h>

#include "ultramodern/ultramodern.hpp"

extern "C" void sssvnx_log(const char *format, ...);
extern "C" void sssvnx_runtime_set_game_started(int value);

namespace sssvnx {
    namespace {
        using namespace synthetic;

        constexpr uint32_t kKseg0 = 0x80000000U;
        constexpr uint32_t kViModeAddress = 0x00170000;
        constexpr uint32_t kSpQueueAddress = 0x00171000;
        constexpr uint32_t kSpMesgAddress = 0x00171100;
        constexpr uint32_t kDpQueueAddress = 0x00171200;
        constexpr uint32_t kDpMesgAddress = 0x00171300;

        struct CaptureState {
            std::atomic<bool> armed{false};
            std::atomic<bool> recorded{false};
            std::atomic<bool> copied{false};
            plume::RenderBuffer *buffer = nullptr;
            uint32_t width = 0;
            uint32_t height = 0;
        };

        CaptureState g_capture;
        uint8_t *g_rdram = nullptr;
        std::atomic<SwitchRT64Context *> g_dispatchContext{nullptr};
        std::atomic<bool> g_dispatchCaptureReady{false};
        std::atomic<bool> g_dispatchUcodeRejected{false};
        std::atomic<bool> g_dispatchPipelinesReady{false};
        RuntimeAdapterOptions g_options;

        // Fixture-only microcode priming. The adapter itself never selects a
        // GBI; this helper lives in the synthetic driver and uses public RT64
        // fields. The synthetic image must be rejected by the real hash table
        // before the symbolic GBI is installed for the display-list traversal.
        bool FixtureInstallSymbolicF3DEX(RT64::Application *app, uint32_t ucodeAddress, uint32_t ucodeDataAddress, bool &rejected) {
            if (app == nullptr) {
                return false;
            }
            const uint32_t text = (ucodeAddress & 0x3FFFFFF) & 0xFFFFF8;
            const uint32_t data = (ucodeDataAddress & 0x3FFFFFF) & 0xFFFFF8;
            RT64::GBI *detected = app->interpreter->gbiManager.getGBIForUCode(app->core.RDRAM, text, data);
            rejected = (detected == nullptr);
            sssvnx_log("[runtime] microcode boundary: synthetic text=%08X data=%08X detected=%p", text, data, (void *)detected);

            RT64::GBI &gbi = app->interpreter->gbiManager.gbiCache[uint32_t(RT64::GBIUCode::F3DEX)];
            if (gbi.ucode == RT64::GBIUCode::Unknown) {
                gbi.ucode = RT64::GBIUCode::F3DEX;
                RT64::GBI_RDP::setup(&gbi, true);
                RT64::GBI_F3DEX::setup(&gbi);
            }
            app->interpreter->UCode.textAddress = text;
            app->interpreter->UCode.dataAddress = data;
            app->interpreter->hleGBI = &gbi;
            app->state->rsp->setGBI(&gbi);
            if (gbi.resetFromTask != nullptr) {
                gbi.resetFromTask(app->state.get());
            }
            sssvnx_log("[runtime] symbolic F3DEX fixture installed text=%08X data=%08X", text, data);
            return true;
        }

        struct PixelStats {
            uint32_t red = 0;
            uint32_t green = 0;
            uint32_t blue = 0;
            uint32_t white = 0;
            uint32_t black = 0;
            uint32_t total = 0;
        };

        void LogCheck(RuntimeRunResult &result, bool condition, const char *format, ...) {
            char message[512];
            va_list args;
            va_start(args, format);
            std::vsnprintf(message, sizeof(message), format, args);
            va_end(args);
            sssvnx_log("%s: %s", condition ? "PASS" : "FAIL", message);
            result.checks++;
            if (!condition) {
                result.failures++;
            }
        }

        void CaptureHook(plume::RenderCommandList *commandList, plume::RenderFramebuffer *framebuffer) {
            if (!g_capture.armed.load(std::memory_order_acquire)) {
                return;
            }
            if (g_capture.recorded.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            if (plume::CaptureFramebufferColor(commandList, framebuffer, g_capture.buffer, g_capture.width, g_capture.height)) {
                g_capture.copied.store(true, std::memory_order_release);
            }
        }

        bool WaitForPresentBounded(RT64::PresentQueue *queue, uint64_t waitId, uint32_t timeoutMs) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
            std::unique_lock<std::mutex> lock(queue->presentIdMutex);
            while (queue->presentId < waitId) {
                if (queue->presentIdCondition.wait_until(lock, deadline) == std::cv_status::timeout) {
                    return queue->presentId >= waitId;
                }
            }
            return true;
        }

        bool WaitForUberPipelines(uint32_t timeoutMs) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
            for (;;) {
                T05bPipelineStats stats = {};
                sssvnx_t05b_pipeline_snapshot(&stats);
                if (stats.createdMask == 0xFF) {
                    return true;
                }
                if (std::chrono::steady_clock::now() >= deadline) {
                    return false;
                }
                svcSleepThread(10'000'000ULL);
            }
        }

        bool IsRed(uint8_t r, uint8_t g, uint8_t b) {
            return (r >= 160) && (int(r) >= int(g) * 2) && (int(r) >= int(b) * 2);
        }

        bool IsGreen(uint8_t r, uint8_t g, uint8_t b) {
            return (g >= 160) && (int(g) >= int(r) * 2) && (int(g) >= int(b) * 2);
        }

        bool IsBlue(uint8_t r, uint8_t g, uint8_t b) {
            return (b >= 160) && (int(b) >= int(r) * 2) && (int(b) >= int(g) * 2);
        }

        bool IsWhite(uint8_t r, uint8_t g, uint8_t b) {
            const int maximum = std::max({ int(r), int(g), int(b) });
            const int minimum = std::min({ int(r), int(g), int(b) });
            return (minimum >= 160) && ((maximum - minimum) <= 60);
        }

        bool IsBlack(uint8_t r, uint8_t g, uint8_t b) {
            return (r <= 40) && (g <= 40) && (b <= 40);
        }

        PixelStats Classify(const std::vector<uint8_t> &pixels, uint32_t width, uint32_t height) {
            PixelStats stats;
            stats.total = width * height;
            for (uint32_t y = 0; y < height; y += 2) {
                for (uint32_t x = 0; x < width; x += 2) {
                    const size_t offset = (size_t(y) * width + x) * 4;
                    const uint8_t r = pixels[offset + 0];
                    const uint8_t g = pixels[offset + 1];
                    const uint8_t b = pixels[offset + 2];
                    if (IsRed(r, g, b)) stats.red++;
                    else if (IsGreen(r, g, b)) stats.green++;
                    else if (IsBlue(r, g, b)) stats.blue++;
                    else if (IsWhite(r, g, b)) stats.white++;
                    else if (IsBlack(r, g, b)) stats.black++;
                }
            }
            stats.total /= 4;
            return stats;
        }

        void ConfigureAdapterVi(uint8_t *rdram, uint32_t frameIndex) {
            (void)rdram;
            ultramodern::renderer::ViRegs *vi = ultramodern::renderer::get_vi_regs();
            const uint32_t rowBytes = kFramebufferWidth * 4;
            vi->VI_STATUS_REG = VI_STATUS_TYPE_32_BIT;
            vi->VI_ORIGIN_REG = kFramebufferAddress + rowBytes;
            vi->VI_WIDTH_REG = kFramebufferWidth;
            vi->VI_INTR_REG = 0;
            vi->VI_V_CURRENT_LINE_REG = frameIndex;
            vi->VI_TIMING_REG = 0;
            vi->VI_V_SYNC_REG = 0x20D;
            vi->VI_H_SYNC_REG = 0x0C15;
            vi->VI_LEAP_REG = 0;
            vi->VI_H_START_REG = (108U << 16) | 748U;
            vi->VI_V_START_REG = (0U << 16) | 480U;
            vi->VI_V_BURST_REG = 0;
            vi->VI_X_SCALE_REG = 0x800;
            vi->VI_Y_SCALE_REG = 0x400;
        }

        void WriteViMode(uint8_t *rdram) {
            OSViMode *mode = reinterpret_cast<OSViMode *>(rdram + kViModeAddress);
            std::memset(mode, 0, sizeof(*mode));
            mode->type = 2;
            mode->comRegs.ctrl = VI_STATUS_TYPE_32_BIT;
            mode->comRegs.width = kFramebufferWidth;
            mode->comRegs.burst = 0;
            mode->comRegs.vSync = 0x20D;
            mode->comRegs.hSync = 0x0C15;
            mode->comRegs.leap = 0;
            mode->comRegs.hStart = (108U << 16) | 748U;
            mode->comRegs.xScale = 0x800;
            mode->comRegs.vCurrent = 0;
            const uint32_t rowBytes = kFramebufferWidth * 4;
            for (uint32_t field = 0; field < 2; field++) {
                mode->fldRegs[field].origin = rowBytes;
                mode->fldRegs[field].yScale = 0x400;
                mode->fldRegs[field].vStart = (0U << 16) | 480U;
                mode->fldRegs[field].vBurst = 0;
                mode->fldRegs[field].vIntr = 0;
            }
        }

        bool SetupCapture(RT64::Application *app, uint32_t width, uint32_t height) {
            g_capture.width = width;
            g_capture.height = height;
            if ((g_capture.width == 0) || (g_capture.height == 0)) {
                return false;
            }
            std::unique_ptr<plume::RenderBuffer> buffer = app->device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(g_capture.width) * g_capture.height * 4));
            if (buffer == nullptr) {
                return false;
            }
            // The fixture keeps the buffer alive for the run; ownership is
            // released explicitly after the hooks are removed.
            g_capture.buffer = buffer.release();
            RT64::SetRenderHooks(nullptr, CaptureHook, nullptr);
            return true;
        }

        bool QueryWindowExtent(uint32_t &width, uint32_t &height) {
            uint32_t w = 0;
            uint32_t h = 0;
            const Result rc = nwindowGetDimensions(nwindowGetDefault(), &w, &h);
            if (R_FAILED(rc) || (w == 0) || (h == 0)) {
                return false;
            }
            width = w;
            height = h;
            return true;
        }

        void TeardownCapture(RT64::Application *app) {
            g_capture.armed.store(false, std::memory_order_release);
            RT64::SetRenderHooks(nullptr, nullptr, nullptr);
            // The present thread may already be inside threadPresent with the
            // old hook pointer. threadMutex is held for that whole call, so the
            // idle wait guarantees the hook can no longer touch the buffer.
            if (app != nullptr) {
                app->presentQueue->waitForIdle();
            }
            delete g_capture.buffer;
            g_capture.buffer = nullptr;
        }

        bool CapturePixels(std::vector<uint8_t> &pixels, RuntimeRunResult &result) {
            if (!g_capture.copied.load(std::memory_order_acquire) || (g_capture.buffer == nullptr)) {
                return false;
            }
            pixels.assign(size_t(result.width) * result.height * 4, 0);
            void *mapped = g_capture.buffer->map();
            if (mapped == nullptr) {
                return false;
            }
            std::memcpy(pixels.data(), mapped, pixels.size());
            g_capture.buffer->unmap();
            sssvnx_t05b_present_note_readback_map();
            return true;
        }

        void LogSnapshot(const char *label) {
            T05bPresentationStats present = {};
            sssvnx_t05b_present_snapshot(&present);
            sssvnx_log("[i] %s present: acquire=%u ok=%u sub=%u fail=%u present=%u ok=%u sub=%u fail=%u skip=%u create=%u recreate=%u destroy=%u readcopy=%u readmap=%u indices=%u,%u,%u,%u,%u,%u,%u,%u",
                label, present.acquireCalls, present.acquireSuccess, present.acquireSuboptimal, present.acquireFailed,
                present.presentCalls, present.presentSuccess, present.presentSuboptimal, present.presentFailed,
                present.presentSkipped, present.swapchainCreations, present.swapchainRecreations, present.swapchainDestructions,
                present.readbackCopies, present.readbackMaps,
                present.presentIndexCounts[0], present.presentIndexCounts[1], present.presentIndexCounts[2], present.presentIndexCounts[3],
                present.presentIndexCounts[4], present.presentIndexCounts[5], present.presentIndexCounts[6], present.presentIndexCounts[7]);

            T05bPipelineStats pipeline = {};
            sssvnx_t05b_pipeline_snapshot(&pipeline);
            sssvnx_log("[runtime] %s pipelines: created=0x%02X selected=0x%02X executed=0x%02X draws=%u entries=%u teardown=%u epoch=%u",
                label, pipeline.createdMask, pipeline.selectedMask, pipeline.executedMask,
                pipeline.drawCalls, pipeline.entryCount, pipeline.destroyed, pipeline.epoch);
            for (uint32_t i = 0; i < 8; i++) {
                const T05bPipelineState &entry = pipeline.entries[i];
                sssvnx_log("[i] %s pipeline[%u] state=%u zCmp=%u zUpd=%u cvgAdd=%u thread=%u success=%u dur_us=%llu selected=%u executed=%u",
                    label, i, entry.index, entry.zCmp, entry.zUpd, entry.cvgAdd, entry.threadIndex,
                    entry.success, static_cast<unsigned long long>(entry.durationUs),
                    entry.selectedCount, entry.executedCount);
            }
        }

        ultramodern::renderer::callbacks_t MakeRendererCallbacks() {
            ultramodern::renderer::callbacks_t callbacks = {};
            callbacks.create_render_context = [](uint8_t *rdram, ultramodern::renderer::WindowHandle windowHandle, bool developerMode) -> std::unique_ptr<ultramodern::renderer::RendererContext> {
                auto context = std::make_unique<SwitchRT64Context>(rdram, windowHandle, developerMode, g_options);
                g_dispatchContext.store(context.get(), std::memory_order_release);
                return context;
            };
            return callbacks;
        }
    }

    RuntimeRunResult RunRuntimeAdapter(uint32_t runId, uint32_t frameCount, bool textured, bool failInit) {
        RuntimeRunResult result;
        g_options = RuntimeAdapterOptions{};
        g_options.forceUnsupportedApi = failInit;
        g_rdram = static_cast<uint8_t *>(std::aligned_alloc(16, kRdramSize));
        if (g_rdram == nullptr) {
            sssvnx_log("FAIL: RDRAM allocation");
            result.failures++;
            return result;
        }
        std::memset(g_rdram, 0, kRdramSize);
        synthetic::WriteSyntheticUcode(g_rdram);

        sssvnx_log("run=%08X mode=adapter frames=%u textured=%d fail-init=%d", runId, frameCount, textured ? 1 : 0, failInit ? 1 : 0);
        ultramodern::renderer::set_callbacks(MakeRendererCallbacks());
        std::unique_ptr<ultramodern::renderer::RendererContext> context =
            ultramodern::renderer::create_render_context(g_rdram, ultramodern::renderer::WindowHandle{nullptr}, false);

        if (failInit) {
            // Intentional partial-initialization test: the adapter must report
            // the unsupported API and destroy without a device.
            sssvnx_log("[i] fail-init: context=%p valid=%d setup=%d",
                (void *)context.get(), (context != nullptr && context->valid()) ? 1 : 0,
                context ? int(context->get_setup_result()) : -1);
            LogCheck(result, context != nullptr, "fail-init returned non-null context");
            LogCheck(result, context != nullptr && !context->valid(), "unsupported API fails closed (valid=0)");
            LogCheck(result, context != nullptr && context->get_setup_result() == ultramodern::renderer::SetupResult::InvalidGraphicsAPI,
                "partial-init failure classified InvalidGraphicsAPI");
            context.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            sssvnx_log("RESULT: %s checks=%u failures=%u", result.failures == 0 ? "PASS" : "FAIL", result.checks, result.failures);
            return result;
        }

        result.context_ok = (context != nullptr) && context->valid();
        result.setup_ok = (context != nullptr) && (context->get_setup_result() == ultramodern::renderer::SetupResult::Success);
        LogCheck(result, result.context_ok, "Runtime create_render_context returned a valid context");
        LogCheck(result, context != nullptr, "Runtime create_render_context returned non-null");
        LogCheck(result, result.setup_ok, "Runtime renderer setup result=%d", context ? int(context->get_setup_result()) : -1);

        if (!result.context_ok || !result.setup_ok) {
            context.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            return result;
        }

        auto *adapter = static_cast<SwitchRT64Context *>(context.get());
        RT64::Application *app = adapter->FixtureApplication();
        result.task_ok = (app != nullptr);
        LogCheck(result, result.task_ok, "adapter exposes the genuine RT64 Application");
        if (app == nullptr) {
            context.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            return result;
        }

        bool ucodeRejected = false;
        LogCheck(result, FixtureInstallSymbolicF3DEX(app, kUcodeAddress, kUcodeDataAddress, ucodeRejected) && ucodeRejected,
            "microcode boundary rejected synthetic ucode and fixture installed the symbolic GBI");
        LogCheck(result, adapter->FixtureCreationThreadId() != 0,
            "renderer creation thread recorded tid=%016llX", static_cast<unsigned long long>(adapter->FixtureCreationThreadId()));

        uint32_t windowWidth = 0;
        uint32_t windowHeight = 0;
        LogCheck(result, QueryWindowExtent(windowWidth, windowHeight),
            "default NWindow extent %ux%u", windowWidth, windowHeight);
        app->sharedQueueResources->setSwapChainSize(windowWidth, windowHeight);
        const bool pipelinesReady = WaitForUberPipelines(45000);
        LogCheck(result, pipelinesReady, "eight RasterShaderUber pipelines created through Application::setup");
        LogSnapshot("after-setup");
        if (!pipelinesReady) {
            // Do not enter send_dl: processDisplayLists would block in
            // State::fullSync waiting for pipelines that never appeared.
            LogCheck(result, false, "adapter stopped before draw: pipeline creation incomplete");
            TeardownCapture(app);
            context.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            return result;
        }

        if (!SetupCapture(app, windowWidth, windowHeight)) {
            LogCheck(result, false, "readback capture setup");
            TeardownCapture(app);
            context.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            return result;
        }
        result.width = g_capture.width;
        result.height = g_capture.height;
        std::vector<uint8_t> pixels;
        PixelStats lastStats;
        uint32_t expectedPresents = textured ? 1U : frameCount;
        for (uint32_t frame = 0; frame < expectedPresents; frame++) {
            if (textured) {
                synthetic::BuildTexturedDisplayList(g_rdram);
            }
            else {
                const uint32_t left = (frame == 0) ? 0 : (20 + ((frame * 37) % 120));
                synthetic::BuildDisplayList(g_rdram, left, frame > 0);
            }

            OSTask task = {};
            task.t.type = M_GFXTASK;
            task.t.ucode = kKseg0 | kUcodeAddress;
            task.t.ucode_size = kUcodeSize;
            task.t.ucode_data = kKseg0 | kUcodeDataAddress;
            task.t.ucode_data_size = kUcodeDataSize;
            task.t.data_ptr = kKseg0 | kDisplayListAddress;
            task.t.data_size = 0; // RT64 parses to the END opcode; no size field is used.

            g_capture.recorded.store(false, std::memory_order_release);
            g_capture.copied.store(false, std::memory_order_release);
            g_capture.armed.store(true, std::memory_order_release);

            const uint64_t waitId = app->state->presentId + 1;
            ConfigureAdapterVi(g_rdram, frame);
            sssvnx_log("[i] adapter frame %u: send_dl begin", frame);
            adapter->send_dl(&task);
            sssvnx_log("[i] adapter frame %u: update_screen begin", frame);
            adapter->update_screen();
            const bool presented = WaitForPresentBounded(app->presentQueue.get(), waitId, 15000);
            app->presentQueue->waitForIdle();
            g_capture.armed.store(false, std::memory_order_release);
            LogCheck(result, presented, "adapter frame %u present id %llu observed", frame, static_cast<unsigned long long>(waitId));

            if (!CapturePixels(pixels, result)) {
                LogCheck(result, false, "adapter frame %u GPU readback", frame);
                continue;
            }
            lastStats = Classify(pixels, result.width, result.height);
            if (textured) {
                LogCheck(result, lastStats.red > (lastStats.total / 100), "textured red=%u/%u", lastStats.red, lastStats.total);
                LogCheck(result, lastStats.green > (lastStats.total / 100), "textured green=%u/%u", lastStats.green, lastStats.total);
                LogCheck(result, lastStats.blue > (lastStats.total / 100), "textured blue=%u/%u", lastStats.blue, lastStats.total);
                LogCheck(result, lastStats.white > (lastStats.total / 100), "textured white=%u/%u", lastStats.white, lastStats.total);
            }
            else if (frame == 0) {
                LogCheck(result, lastStats.red > (lastStats.total / 10), "frame 0 red fill=%u/%u", lastStats.red, lastStats.total);
            }
            else {
                LogCheck(result, lastStats.white > (lastStats.total / 100), "frame %u white triangle=%u/%u", frame, lastStats.white, lastStats.total);
            }
        }

        T05bPresentationStats present = {};
        sssvnx_t05b_present_snapshot(&present);
        LogCheck(result, present.presentCalls == expectedPresents,
            "adapter present calls=%u expected=%u", present.presentCalls, expectedPresents);
        LogCheck(result, present.presentFailed == 0, "adapter present failures=%u", present.presentFailed);
        LogCheck(result, present.presentSkipped == 0, "adapter present skips=%u", present.presentSkipped);
        LogCheck(result, present.acquireFailed == 0, "adapter acquire failures=%u", present.acquireFailed);
        LogCheck(result, (present.presentSuccess + present.presentSuboptimal) == present.presentCalls,
            "adapter present classification ok=%u sub=%u calls=%u",
            present.presentSuccess, present.presentSuboptimal, present.presentCalls);
        LogCheck(result, present.readbackCopies == expectedPresents,
            "adapter readback copies=%u expected=%u", present.readbackCopies, expectedPresents);
        T05bPipelineStats pipeline = {};
        sssvnx_t05b_pipeline_snapshot(&pipeline);
        LogCheck(result, pipeline.createdMask == 0xFF, "adapter uber created mask=0x%02X", pipeline.createdMask);
        LogCheck(result, pipeline.selectedMask != 0, "adapter uber selected mask=0x%02X", pipeline.selectedMask);
        LogCheck(result, pipeline.executedMask != 0, "adapter uber executed mask=0x%02X", pipeline.executedMask);
        const uint32_t taskFailures = adapter->FixtureTaskFailures();
        LogSnapshot("pre-teardown");

        result.red = lastStats.red;
        result.green = lastStats.green;
        result.blue = lastStats.blue;
        result.white = lastStats.white;
        result.black = lastStats.black;
        result.total = lastStats.total;

        TeardownCapture(app);
        adapter->shutdown();
        context.reset();
        T05bPresentationStats afterTeardown = {};
        sssvnx_t05b_present_snapshot(&afterTeardown);
        LogCheck(result, afterTeardown.presentCalls == present.presentCalls,
            "no present after adapter workload (calls=%u before=%u)", afterTeardown.presentCalls, present.presentCalls);
        LogCheck(result, afterTeardown.swapchainDestructions >= 1,
            "adapter swapchain destroyed at teardown (count=%u)", afterTeardown.swapchainDestructions);
        T05bPipelineStats pipelinesAfter = {};
        sssvnx_t05b_pipeline_snapshot(&pipelinesAfter);
        LogCheck(result, pipelinesAfter.destroyed >= 1,
            "adapter uber teardown reached (count=%u)", pipelinesAfter.destroyed);
        LogCheck(result, !g_capture.armed.load(std::memory_order_acquire),
            "adapter capture disarmed at teardown");
        LogCheck(result, taskFailures == 0,
            "adapter send_dl task failures=%u", taskFailures);
        LogSnapshot("post-teardown");

        std::free(g_rdram);
        g_rdram = nullptr;
        result.frame_ok = (result.failures == 0);
        sssvnx_log("RESULT: %s checks=%u failures=%u", result.frame_ok ? "PASS" : "FAIL", result.checks, result.failures);
        return result;
    }

    RuntimeRunResult RunRuntimeDispatch(uint32_t runId, bool textured) {
        RuntimeRunResult result;
        g_options = RuntimeAdapterOptions{};

        g_rdram = static_cast<uint8_t *>(std::aligned_alloc(16, kRdramSize));
        if (g_rdram == nullptr) {
            result.failures++;
            return result;
        }
        std::memset(g_rdram, 0, kRdramSize);
        synthetic::WriteSyntheticUcode(g_rdram);

        sssvnx_log("run=%08X mode=dispatch textured=%d", runId, textured ? 1 : 0);

        // Configure the real Runtime VI contract before init_events starts the
        // VI thread. is_game_started=true suppresses the dummy-VI workload.
        osCreateMesgQueue(g_rdram, kKseg0 | kSpQueueAddress, kKseg0 | kSpMesgAddress, 8);
        osCreateMesgQueue(g_rdram, kKseg0 | kDpQueueAddress, kKseg0 | kDpMesgAddress, 8);
        osSetEventMesg(g_rdram, OS_EVENT_SP, kKseg0 | kSpQueueAddress, (OSMesg)0x5350);
        osSetEventMesg(g_rdram, OS_EVENT_DP, kKseg0 | kDpQueueAddress, (OSMesg)0x4450);
        WriteViMode(g_rdram);
        osViSetMode(g_rdram, kKseg0 | kViModeAddress);
        osViSwapBuffer(g_rdram, kKseg0 | kFramebufferAddress);
        sssvnx_runtime_set_game_started(1);

        ultramodern::renderer::set_callbacks(MakeRendererCallbacks());
        ultramodern::events::callbacks_t events = {};
        events.vi_callback = nullptr;
        events.gfx_init_callback = []() {
            SwitchRT64Context *context = g_dispatchContext.load(std::memory_order_acquire);
            sssvnx_log("[runtime] gfx init callback context=%p", (void *)context);
            if ((context == nullptr) || (context->FixtureApplication() == nullptr)) {
                g_dispatchCaptureReady.store(false, std::memory_order_release);
                return;
            }
            RT64::Application *app = context->FixtureApplication();
            bool rejected = false;
            const bool installed = FixtureInstallSymbolicF3DEX(app, kUcodeAddress, kUcodeDataAddress, rejected);
            g_dispatchUcodeRejected.store(rejected, std::memory_order_release);
            sssvnx_log("[runtime] gfx init microcode rejected=%d installed=%d", rejected ? 1 : 0, installed ? 1 : 0);
            uint32_t windowWidth = 0;
            uint32_t windowHeight = 0;
            if (QueryWindowExtent(windowWidth, windowHeight)) {
                app->sharedQueueResources->setSwapChainSize(windowWidth, windowHeight);
            }
            // The first send_dl blocks in State::fullSync until the eight uber
            // pipelines finish; wait here so SP/DP completion is not mistaken
            // for a stalled task.
            sssvnx_log("[runtime] gfx init pipeline wait begin");
            const bool dispatchPipelinesReady = WaitForUberPipelines(45000);
            g_dispatchPipelinesReady.store(dispatchPipelinesReady, std::memory_order_release);
            sssvnx_log("[runtime] gfx init pipeline wait end ready=%d", dispatchPipelinesReady ? 1 : 0);
            g_dispatchCaptureReady.store(SetupCapture(app, windowWidth, windowHeight), std::memory_order_release);
        };
        ultramodern::events::set_callbacks(events);

        bool initOk = true;
        try {
            ultramodern::init_events(g_rdram, ultramodern::renderer::WindowHandle{nullptr});
        }
        catch (const std::exception &error) {
            sssvnx_log("FAIL: init_events threw: %s", error.what());
            initOk = false;
        }
        LogCheck(result, initOk, "Runtime init_events (renderer constructed on gfx thread)");
        if (!initOk) {
            // The gfx thread is joinable and the task thread is blocked; there
            // is no safe join path after init_events throws. Exit without
            // running static destructors, matching the Switch quick-exit arm.
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            std::fflush(stdout);
            std::fflush(stderr);
            std::_Exit(1);
        }

        ultramodern::set_main_thread();
        SwitchRT64Context *adapter = g_dispatchContext.load(std::memory_order_acquire);
        result.context_ok = (adapter != nullptr) && adapter->valid();
        result.setup_ok = result.context_ok;
        LogCheck(result, result.context_ok, "gfx-thread-created renderer context is valid");
        LogCheck(result, adapter != nullptr && adapter->FixtureCreationThreadId() != 0,
            "gfx-thread creation tid=%016llX", adapter ? static_cast<unsigned long long>(adapter->FixtureCreationThreadId()) : 0ULL);
        LogCheck(result, g_dispatchUcodeRejected.load(std::memory_order_acquire),
            "runtime microcode hash boundary rejected the synthetic image");
        LogCheck(result, g_dispatchCaptureReady.load(std::memory_order_acquire),
            "dispatch readback capture setup on the gfx thread");
        const bool dispatchPipelinesReady = g_dispatchPipelinesReady.load(std::memory_order_acquire);
        LogCheck(result, dispatchPipelinesReady, "dispatch pipeline creation complete before task submission");
        result.width = g_capture.width;
        result.height = g_capture.height;

        if (!dispatchPipelinesReady) {
            // Do not submit a task that would block in State::fullSync waiting
            // for pipelines that never appeared.
            LogCheck(result, false, "dispatch stopped before task submission");
            g_capture.armed.store(false, std::memory_order_release);
            if ((adapter != nullptr) && (adapter->FixtureApplication() != nullptr)) {
                TeardownCapture(adapter->FixtureApplication());
            }
            ultramodern::quit();
            ultramodern::join_event_threads();
            sssvnx_runtime_set_game_started(0);
            g_dispatchContext.store(nullptr, std::memory_order_release);
            std::free(g_rdram);
            g_rdram = nullptr;
            result.frame_ok = false;
            result.dispatch_ok = false;
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            return result;
        }

        OSTask *task = reinterpret_cast<OSTask *>(g_rdram + kTaskAddress);
        auto submitAndWait = [&](const char *label) {
            std::memset(task, 0, sizeof(*task));
            task->t.type = M_GFXTASK;
            task->t.ucode = kKseg0 | kUcodeAddress;
            task->t.ucode_size = kUcodeSize;
            task->t.ucode_data = kKseg0 | kUcodeDataAddress;
            task->t.ucode_data_size = kUcodeDataSize;
            task->t.data_ptr = kKseg0 | kDisplayListAddress;

            bool spDone = false;
            bool dpDone = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
            sssvnx_log("[runtime] %s submit_rsp_task begin", label);
            ultramodern::submit_rsp_task(g_rdram, kKseg0 | kTaskAddress);
            while ((!spDone || !dpDone) && (std::chrono::steady_clock::now() < deadline)) {
                if (!spDone && (osRecvMesg(g_rdram, kKseg0 | kSpQueueAddress, kKseg0 | kSpMesgAddress, OS_MESG_NOBLOCK) == 0)) {
                    spDone = true;
                }
                if (!dpDone && (osRecvMesg(g_rdram, kKseg0 | kDpQueueAddress, kKseg0 | kDpMesgAddress, OS_MESG_NOBLOCK) == 0)) {
                    dpDone = true;
                }
                if (!spDone || !dpDone) {
                    svcSleepThread(1'000'000ULL);
                }
            }
            sssvnx_log("[runtime] %s completion sp=%d dp=%d", label, spDone ? 1 : 0, dpDone ? 1 : 0);
            return spDone && dpDone;
        };

        // Frame 1 is a red fill only; frame 2 changes the content and is the
        // frame the oracle checks. A captured frame 1 (red fill) would fail the
        // textured-region / white-triangle predicates, so a PASS proves the
        // captured present belongs to frame 2.
        synthetic::BuildDisplayList(g_rdram, 0, false);
        LogCheck(result, submitAndWait("frame1"), "frame 1 SP/DP completion messages received");

        if (textured) {
            synthetic::BuildTexturedDisplayList(g_rdram);
        }
        else {
            synthetic::BuildDisplayList(g_rdram, 40, true);
        }

        T05bPresentationStats before = {};
        sssvnx_t05b_present_snapshot(&before);
        g_capture.recorded.store(false, std::memory_order_release);
        g_capture.copied.store(false, std::memory_order_release);
        g_capture.armed.store(true, std::memory_order_release);
        LogCheck(result, submitAndWait("frame2"), "frame 2 SP/DP completion messages received");
        result.task_ok = (result.failures == 0);

        bool presented = false;
        const auto presentDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!presented && (std::chrono::steady_clock::now() < presentDeadline)) {
            T05bPresentationStats now = {};
            sssvnx_t05b_present_snapshot(&now);
            presented = (now.presentCalls > before.presentCalls) && g_capture.copied.load(std::memory_order_acquire);
            if (!presented) {
                svcSleepThread(5'000'000ULL);
            }
        }
        LogCheck(result, presented, "Runtime VI update produced a backend present with readback");
        if (adapter != nullptr && adapter->FixtureApplication() != nullptr) {
            adapter->FixtureApplication()->presentQueue->waitForIdle();
        }

        std::vector<uint8_t> pixels;
        if (CapturePixels(pixels, result)) {
            const PixelStats stats = Classify(pixels, result.width, result.height);
            result.red = stats.red;
            result.green = stats.green;
            result.blue = stats.blue;
            result.white = stats.white;
            result.black = stats.black;
            result.total = stats.total;
            if (textured) {
                LogCheck(result, stats.red > (stats.total / 100) && stats.green > (stats.total / 100) &&
                    stats.blue > (stats.total / 100) && stats.white > (stats.total / 100),
                    "dispatch textured regions r/g/b/w=%u/%u/%u/%u of %u", stats.red, stats.green, stats.blue, stats.white, stats.total);
            }
            else {
                LogCheck(result, stats.white > (stats.total / 100), "dispatch triangle white=%u/%u", stats.white, stats.total);
            }
        }
        else {
            LogCheck(result, false, "dispatch GPU readback");
        }

        if (adapter != nullptr) {
            LogCheck(result, adapter->FixtureCheckInterruptCalls() > 0,
                "checkInterrupts callback invoked %u time(s)", adapter->FixtureCheckInterruptCalls());
            LogCheck(result, adapter->FixtureTaskFailures() == 0,
                "send_dl task failures=%u", adapter->FixtureTaskFailures());
        }
        LogSnapshot("dispatch-pre-teardown");

        g_capture.armed.store(false, std::memory_order_release);
        if (adapter != nullptr && adapter->FixtureApplication() != nullptr) {
            TeardownCapture(adapter->FixtureApplication());
        }

        sssvnx_log("[runtime] quit + join_event_threads begin");
        ultramodern::quit();
        ultramodern::join_event_threads();
        sssvnx_log("[runtime] join_event_threads end");
        sssvnx_runtime_set_game_started(0);

        T05bPresentationStats afterTeardown = {};
        sssvnx_t05b_present_snapshot(&afterTeardown);
        T05bPipelineStats pipelinesAfter = {};
        sssvnx_t05b_pipeline_snapshot(&pipelinesAfter);
        LogCheck(result, afterTeardown.presentCalls > 0,
            "dispatch present calls=%u", afterTeardown.presentCalls);
        LogCheck(result, afterTeardown.presentFailed == 0,
            "dispatch present failures=%u", afterTeardown.presentFailed);
        LogCheck(result, afterTeardown.presentSkipped == 0,
            "dispatch present skips=%u", afterTeardown.presentSkipped);
        LogCheck(result, afterTeardown.acquireFailed == 0,
            "dispatch acquire failures=%u", afterTeardown.acquireFailed);
        LogCheck(result, (afterTeardown.presentSuccess + afterTeardown.presentSuboptimal) == afterTeardown.presentCalls,
            "dispatch present classification ok=%u sub=%u calls=%u",
            afterTeardown.presentSuccess, afterTeardown.presentSuboptimal, afterTeardown.presentCalls);
        LogCheck(result, afterTeardown.swapchainDestructions >= 1,
            "dispatch swapchain destroyed at teardown (count=%u)", afterTeardown.swapchainDestructions);
        LogCheck(result, pipelinesAfter.destroyed >= 1,
            "dispatch uber teardown reached (count=%u)", pipelinesAfter.destroyed);
        LogCheck(result, !g_capture.armed.load(std::memory_order_acquire),
            "dispatch capture disarmed at teardown");
        result.dispatch_ok = (result.failures == 0);

        g_dispatchContext.store(nullptr, std::memory_order_release);
        std::free(g_rdram);
        g_rdram = nullptr;
        result.frame_ok = (result.failures == 0);
        sssvnx_log("RESULT: %s checks=%u failures=%u", result.frame_ok ? "PASS" : "FAIL", result.checks, result.failures);
        return result;
    }
}
