// SSSVRecomp-NX 2026-12-11 (T05b) â€” deterministic synthetic RT64 workload.
//
// The frame goes through the genuine pinned RT64 application: Application,
// Interpreter, the F3DEX GBI handler, RSP vertex processing, RDP fill/triangle
// workloads, RasterShaderUber, the plume Vulkan backend and the VI renderer.
// The GPU readback copies the presented swapchain image in RT64's own
// RenderHookDraw, after the VI draw and before the PRESENT barrier.

#include "frame_driver.h"

#include "rt64_platform.h"
#include "synthetic_content.h"
#include "t05b_probe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "common/rt64_common.h"
#include "gbi/rt64_gbi.h"
#include "gbi/rt64_gbi_f3dex.h"
#include "gbi/rt64_gbi_rdp.h"
#include "hle/rt64_application.h"
#include "hle/rt64_interpreter.h"
#include "hle/rt64_present_queue.h"
#include "hle/rt64_rsp.h"
#include "rhi/rt64_render_hooks.h"
#include "shared/rt64_f3d_defines.h"

// After the RT64 headers: the switch.h umbrella pulls sys/select.h, whose
// select() would otherwise shadow hlslpp's select in shared/rt64_hlsl.h.
#include <switch.h>

extern "C" void sssvnx_log(const char *format, ...);

namespace {
    using namespace sssvnx::synthetic;

    uint8_t *g_rdram = nullptr;
    uint8_t g_header[0x40] = {};
    uint8_t g_dmem[0x1000] = {};
    uint8_t g_imem[0x1000] = {};
    uint32_t g_mi_intr = 0;
    uint32_t g_dpc_start = 0;
    uint32_t g_dpc_end = 0;
    uint32_t g_dpc_current = 0;
    uint32_t g_dpc_status = 0;
    uint32_t g_dpc_clock = 0;
    uint32_t g_dpc_bufbusy = 0;
    uint32_t g_dpc_pipebusy = 0;
    uint32_t g_dpc_tmem = 0;
    uint32_t g_vi_status = 0;
    uint32_t g_vi_origin = 0;
    uint32_t g_vi_width = 0;
    uint32_t g_vi_intr = 0;
    uint32_t g_vi_v_current = 0;
    uint32_t g_vi_timing = 0;
    uint32_t g_vi_v_sync = 0;
    uint32_t g_vi_h_sync = 0;
    uint32_t g_vi_leap = 0;
    uint32_t g_vi_h_start = 0;
    uint32_t g_vi_v_start = 0;
    uint32_t g_vi_v_burst = 0;
    uint32_t g_vi_x_scale = 0;
    uint32_t g_vi_y_scale = 0;

    struct CaptureState {
        std::atomic<bool> armed{false};
        std::atomic<bool> recorded{false};
        std::atomic<bool> copied{false};
        plume::RenderBuffer *buffer = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    CaptureState g_capture;

    // Bounded diagnostic watchdog: reports the current pipeline stage every
    // five seconds so a hardware stall is attributable without GDB.
    std::atomic<const char *> g_stage{"startup"};
    std::atomic<bool> g_watchdogStop{false};
    std::atomic<bool> g_abortRun{false};

    void SetStage(const char *stage) {
        g_stage.store(stage, std::memory_order_release);
    }

    void Watchdog() {
        while (!g_watchdogStop.load(std::memory_order_acquire)) {
            svcSleepThread(5'000'000'000ULL);
            if (!g_watchdogStop.load(std::memory_order_acquire)) {
                sssvnx_log("[i] alive stage=%s", g_stage.load(std::memory_order_acquire));
            }
        }
    }

    struct WatchdogGuard {
        std::thread thread;

        WatchdogGuard() {
            g_watchdogStop.store(false, std::memory_order_release);
            thread = std::thread(Watchdog);
        }

        void Stop() {
            g_watchdogStop.store(true, std::memory_order_release);
            if (thread.joinable()) {
                thread.join();
            }
        }

        ~WatchdogGuard() {
            Stop();
        }
    };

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

    void CheckInterruptsNoop() {
        // RT64 calls this from State::spInterrupt after each display list.
    }

    // Binds an unattributable RT64 present stall to a bounded failure instead
    // of an infinite wait. Uses the present queue's own public mutex and
    // condition variable, so the read is synchronised with notifyPresentId().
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

    void configureVi() {
        const uint32_t rowBytes = kFramebufferWidth * 4;
        g_vi_status = VI_STATUS_TYPE_32_BIT;
        g_vi_origin = kFramebufferAddress + rowBytes;
        g_vi_width = kFramebufferWidth;
        g_vi_intr = 0;
        g_vi_v_current = 0;
        g_vi_timing = 0;
        g_vi_v_sync = 0x20D;
        g_vi_h_sync = 0x0C15;
        g_vi_leap = 0;
        g_vi_h_start = (108U << 16) | 748U;
        g_vi_v_start = (0U << 16) | 480U;
        g_vi_v_burst = 0;
        g_vi_x_scale = 0x800;
        g_vi_y_scale = 0x400;
    }

    bool installF3dexRdp(RT64::Application *app) {
        RT64::GBI &gbi = app->interpreter->gbiManager.gbiCache[uint32_t(RT64::GBIUCode::F3DEX)];
        if (gbi.ucode == RT64::GBIUCode::Unknown) {
            gbi.ucode = RT64::GBIUCode::F3DEX;
            RT64::GBI_RDP::setup(&gbi, true);
            RT64::GBI_F3DEX::setup(&gbi);
        }

        app->interpreter->hleGBI = &gbi;
        app->state->rsp->setGBI(&gbi);
        if (gbi.resetFromTask != nullptr) {
            gbi.resetFromTask(app->state.get());
        }

        return app->interpreter->hleGBI != nullptr;
    }

    struct PixelStats {
        uint32_t red = 0;
        uint32_t green = 0;
        uint32_t blue = 0;
        uint32_t white = 0;
        uint32_t black = 0;
        uint32_t total = 0;
        uint64_t redSumX = 0;
        uint64_t redSumY = 0;
        uint64_t greenSumX = 0;
        uint64_t greenSumY = 0;
        uint64_t blueSumX = 0;
        uint64_t blueSumY = 0;
        uint32_t redMinX = UINT32_MAX;
        uint32_t redMaxX = 0;
        uint32_t redMinY = UINT32_MAX;
        uint32_t redMaxY = 0;
        uint32_t whiteMinX = UINT32_MAX;
        uint32_t whiteMaxX = 0;
        uint32_t whiteMinY = UINT32_MAX;
        uint32_t whiteMaxY = 0;
    };

    bool isRed(uint8_t r, uint8_t g, uint8_t b) {
        return (r >= 160) && (int(r) >= int(g) * 2) && (int(r) >= int(b) * 2);
    }

    bool isGreen(uint8_t r, uint8_t g, uint8_t b) {
        return (g >= 160) && (int(g) >= int(r) * 2) && (int(g) >= int(b) * 2);
    }

    bool isBlue(uint8_t r, uint8_t g, uint8_t b) {
        return (b >= 160) && (int(b) >= int(r) * 2) && (int(b) >= int(g) * 2);
    }

    bool isWhite(uint8_t r, uint8_t g, uint8_t b) {
        const int maximum = std::max({ int(r), int(g), int(b) });
        const int minimum = std::min({ int(r), int(g), int(b) });
        return (minimum >= 160) && ((maximum - minimum) <= 60);
    }

    bool isBlack(uint8_t r, uint8_t g, uint8_t b) {
        return (r <= 40) && (g <= 40) && (b <= 40);
    }

    PixelStats classify(const std::vector<uint8_t> &pixels, uint32_t width, uint32_t height) {
        PixelStats stats;
        stats.total = width * height;
        for (uint32_t y = 0; y < height; y += 2) {
            for (uint32_t x = 0; x < width; x += 2) {
                const size_t offset = (size_t(y) * width + x) * 4;
                const uint8_t r = pixels[offset + 0];
                const uint8_t g = pixels[offset + 1];
                const uint8_t b = pixels[offset + 2];
                if (isRed(r, g, b)) {
                    stats.red++;
                    stats.redSumX += x;
                    stats.redSumY += y;
                    stats.redMinX = std::min(stats.redMinX, x);
                    stats.redMaxX = std::max(stats.redMaxX, x);
                    stats.redMinY = std::min(stats.redMinY, y);
                    stats.redMaxY = std::max(stats.redMaxY, y);
                }
                else if (isGreen(r, g, b)) {
                    stats.green++;
                    stats.greenSumX += x;
                    stats.greenSumY += y;
                }
                else if (isBlue(r, g, b)) {
                    stats.blue++;
                    stats.blueSumX += x;
                    stats.blueSumY += y;
                }
                else if (isWhite(r, g, b)) {
                    stats.white++;
                    stats.whiteMinX = std::min(stats.whiteMinX, x);
                    stats.whiteMaxX = std::max(stats.whiteMaxX, x);
                    stats.whiteMinY = std::min(stats.whiteMinY, y);
                    stats.whiteMaxY = std::max(stats.whiteMaxY, y);
                }
                else if (isBlack(r, g, b)) {
                    stats.black++;
                }
            }
        }
        // The scan steps by two in both axes.
        stats.total /= 4;
        return stats;
    }

    void logCheck(sssvnx::FrameRunResult &result, bool condition, const char *format, ...) {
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

    void LogPipelineProbe(const char *label) {
        T05bPipelineStats stats = {};
        sssvnx_t05b_pipeline_snapshot(&stats);
        sssvnx_log("[i] %s pipelines: created=0x%02X selected=0x%02X executed=0x%02X draws=%u entries=%u teardown=%u",
            label, stats.createdMask, stats.selectedMask, stats.executedMask,
            stats.drawCalls, stats.entryCount, stats.destroyed);
        for (uint32_t i = 0; i < 8; i++) {
            const T05bPipelineState &entry = stats.entries[i];
            sssvnx_log("[i] %s pipeline[%u] state=%u zCmp=%u zUpd=%u cvgAdd=%u thread=%u tid=%016llX success=%u dur_us=%llu selected=%u executed=%u",
                label, i, entry.index, entry.zCmp, entry.zUpd, entry.cvgAdd,
                entry.threadIndex, static_cast<unsigned long long>(entry.threadId),
                entry.success, static_cast<unsigned long long>(entry.durationUs),
                entry.selectedCount, entry.executedCount);
        }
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

    void LogPresentProbe(const char *label) {
        T05bPresentationStats stats = {};
        sssvnx_t05b_present_snapshot(&stats);
        sssvnx_log("[i] %s present: acquire=%u ok=%u sub=%u fail=%u present=%u ok=%u sub=%u fail=%u skip=%u",
            label, stats.acquireCalls, stats.acquireSuccess, stats.acquireSuboptimal, stats.acquireFailed,
            stats.presentCalls, stats.presentSuccess, stats.presentSuboptimal, stats.presentFailed,
            stats.presentSkipped);
        sssvnx_log("[i] %s present: swap-create=%u recreate=%u destroy=%u readback-copy=%u readback-map=%u last-index=%u last-acquire=0x%X last-present=0x%X",
            label, stats.swapchainCreations, stats.swapchainRecreations, stats.swapchainDestructions,
            stats.readbackCopies, stats.readbackMaps, stats.lastAcquireIndex,
            uint32_t(stats.lastAcquireResult), uint32_t(stats.lastPresentResult));
        sssvnx_log("[i] %s acquired-index-counts=%u,%u,%u,%u,%u,%u,%u,%u present-index-counts=%u,%u,%u,%u,%u,%u,%u,%u",
            label,
            stats.acquiredIndexCounts[0], stats.acquiredIndexCounts[1], stats.acquiredIndexCounts[2], stats.acquiredIndexCounts[3],
            stats.acquiredIndexCounts[4], stats.acquiredIndexCounts[5], stats.acquiredIndexCounts[6], stats.acquiredIndexCounts[7],
            stats.presentIndexCounts[0], stats.presentIndexCounts[1], stats.presentIndexCounts[2], stats.presentIndexCounts[3],
            stats.presentIndexCounts[4], stats.presentIndexCounts[5], stats.presentIndexCounts[6], stats.presentIndexCounts[7]);
    }
}

namespace sssvnx {
    FrameRunResult RunSyntheticRt64Frame(uint32_t run_id, uint32_t frame_count, bool textured) {
        FrameRunResult result;
        g_abortRun.store(false, std::memory_order_release);

        g_rdram = static_cast<uint8_t *>(std::aligned_alloc(16, kRdramSize));
        if (g_rdram == nullptr) {
            sssvnx_log("FAIL: RDRAM allocation");
            result.failures++;
            return result;
        }
        std::memset(g_rdram, 0, kRdramSize);

        configureVi();

        g_watchdogStop.store(false, std::memory_order_release);
        WatchdogGuard watchdog;
        RT64::Application::Core core = {};
        core.window = nwindowGetDefault();
        core.HEADER = g_header;
        core.RDRAM = g_rdram;
        core.DMEM = g_dmem;
        core.IMEM = g_imem;
        core.MI_INTR_REG = &g_mi_intr;
        core.DPC_START_REG = &g_dpc_start;
        core.DPC_END_REG = &g_dpc_end;
        core.DPC_CURRENT_REG = &g_dpc_current;
        core.DPC_STATUS_REG = &g_dpc_status;
        core.DPC_CLOCK_REG = &g_dpc_clock;
        core.DPC_BUFBUSY_REG = &g_dpc_bufbusy;
        core.DPC_PIPEBUSY_REG = &g_dpc_pipebusy;
        core.DPC_TMEM_REG = &g_dpc_tmem;
        core.VI_STATUS_REG = &g_vi_status;
        core.VI_ORIGIN_REG = &g_vi_origin;
        core.VI_WIDTH_REG = &g_vi_width;
        core.VI_INTR_REG = &g_vi_intr;
        core.VI_V_CURRENT_LINE_REG = &g_vi_v_current;
        core.VI_TIMING_REG = &g_vi_timing;
        core.VI_V_SYNC_REG = &g_vi_v_sync;
        core.VI_H_SYNC_REG = &g_vi_h_sync;
        core.VI_LEAP_REG = &g_vi_leap;
        core.VI_H_START_REG = &g_vi_h_start;
        core.VI_V_START_REG = &g_vi_v_start;
        core.VI_V_BURST_REG = &g_vi_v_burst;
        core.VI_X_SCALE_REG = &g_vi_x_scale;
        core.VI_Y_SCALE_REG = &g_vi_y_scale;
        core.checkInterrupts = CheckInterruptsNoop;

        RT64::ApplicationConfiguration appConfig;
        appConfig.detectDataPath = false;
        appConfig.dataPath = "sdmc:/sssvnx-t05b";
        appConfig.useConfigurationFile = false;

        sssvnx_log("run=%08X creating RT64::Application", run_id);
        auto app = std::make_unique<RT64::Application>(core, appConfig);
        app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Vulkan;
        app->userConfig.developerMode = false;
        app->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;
        app->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Standard;
        app->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
        app->userConfig.filtering = RT64::UserConfiguration::Filtering::Nearest;
        app->userConfig.resolution = RT64::UserConfiguration::Resolution::Original;

        SetStage("application.setup");
        const RT64::Application::SetupResult setupResult = app->setup(0);
        result.setup_ok = (setupResult == RT64::Application::SetupResult::Success) && (app->device != nullptr) && (app->swapChain != nullptr);
        logCheck(result, result.setup_ok, "RT64 Application::setup (result=%d)", int(setupResult));
        if (!result.setup_ok) {
            app->end();
            app.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            return result;
        }

        // The present thread owns the swapchain. The old app-thread
        // needsResize()/resize()/getWidth() calls raced the present thread and
        // created two swapchains. The VI surface extent is the NWindow extent;
        // the present thread creates the swapchain on its first pass.
        SetStage("window.extent");
        uint32_t windowWidth = 0;
        uint32_t windowHeight = 0;
        const Result extentResult = nwindowGetDimensions(nwindowGetDefault(), &windowWidth, &windowHeight);
        result.width = windowWidth;
        result.height = windowHeight;
        logCheck(result, R_SUCCEEDED(extentResult) && (windowWidth > 0) && (windowHeight > 0),
            "default NWindow extent %ux%u (res=0x%X)", windowWidth, windowHeight, uint32_t(extentResult));
        if ((result.width == 0) || (result.height == 0)) {
            app->end();
            app.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            return result;
        }

        app->sharedQueueResources->setSwapChainSize(result.width, result.height);

        // The eight RasterShaderUber pipelines are created by the application's
        // real RasterShaderCache setup on worker threads. Wait for the actual
        // creation results before the first draw needs one, then record them.
        SetStage("pipeline.wait");
        const bool pipelinesReady = WaitForUberPipelines(45000);
        logCheck(result, pipelinesReady, "eight RT64 RasterShaderUber pipelines created");
        LogPipelineProbe("after-setup");

        SetStage("installGBI");
        result.gbi_ok = installF3dexRdp(app.get());
        logCheck(result, result.gbi_ok, "F3DEX GBI installed (cache slot, no ucode hash)");

        configureVi();

        const uint64_t bytes = BuildDisplayList(g_rdram, 80, true);
        logCheck(result, bytes > 0, "display list built (%llu bytes)", static_cast<unsigned long long>(bytes));

        SetStage("readback.create");
        g_capture.width = result.width;
        g_capture.height = result.height;
        std::unique_ptr<plume::RenderBuffer> readbackBuffer = app->device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(result.width) * result.height * 4));
        g_capture.buffer = readbackBuffer.get();
        logCheck(result, g_capture.buffer != nullptr, "readback buffer created (%u bytes)", result.width * result.height * 4);
        RT64::SetRenderHooks(nullptr, CaptureHook, nullptr);

        std::vector<uint8_t> pixels;

        auto renderFrame = [&](uint32_t frameIndex, uint32_t triangleLeft, bool withTriangle, const char *label, bool textured = false) {
            if (textured) {
                BuildTexturedDisplayList(g_rdram);
            }
            else {
                BuildDisplayList(g_rdram, triangleLeft, withTriangle);
            }
            SetStage("rsp.reset");
            app->state->rsp->reset();
            if (app->interpreter->hleGBI != nullptr) {
                app->state->rsp->setGBI(app->interpreter->hleGBI);
            }

            g_capture.recorded.store(false);
            g_capture.copied.store(false);
            g_capture.armed.store(true, std::memory_order_release);

            sssvnx_log("[i] %s: processDisplayLists begin", label);
            SetStage("processDisplayLists");
            app->processDisplayLists(g_rdram, kDisplayListAddress, 0, true);
            sssvnx_log("[i] %s: processDisplayLists end", label);
            if (textured) {
                const RT64::RSP::TextureState &ts = app->state->rsp->textureState;
                sssvnx_log("[i] texstate on=%u tile=%u sc=%u tc=%u", ts.on, ts.tile, ts.sc, ts.tc);
                for (uint32_t i = 0; i < 4; i++) {
                    const RT64::RSP::Vertex &v = app->state->rsp->vertices[i];
                    sssvnx_log("[i] texvtx%u s=%d t=%d", i, v.s, v.t);
                }
            }

            sssvnx_log("[i] %s: updateScreen begin", label);
            SetStage("updateScreen");
            // A VI register change makes RT64's present heuristic observe a new
            // screen; the renderer ignores vCurrentLine when not interlaced.
            g_vi_v_current = frameIndex;
            app->updateScreen();
            sssvnx_log("[i] %s: updateScreen end", label);

            sssvnx_log("[i] %s: waitForPresentId begin", label);
            SetStage("waitForPresentId");
            const uint64_t waitId = app->state->presentId;
            if (!WaitForPresentBounded(app->presentQueue.get(), waitId, 15000)) {
                logCheck(result, false, "%s present id %llu not notified within 15 s", label, static_cast<unsigned long long>(waitId));
                g_abortRun.store(true, std::memory_order_release);
                return PixelStats{};
            }
            app->presentQueue->waitForIdle();
            sssvnx_log("[i] %s: waitForPresentId end", label);

            g_capture.armed.store(false, std::memory_order_release);

            if (!g_capture.copied.load(std::memory_order_acquire)) {
                sssvnx_log("FAIL: %s readback was not recorded", label);
                result.failures++;
                result.checks++;
                return PixelStats{};
            }

            pixels.assign(size_t(result.width) * result.height * 4, 0);
            void *mapped = g_capture.buffer->map();
            if (mapped == nullptr) {
                sssvnx_log("FAIL: %s readback map", label);
                result.failures++;
                result.checks++;
                return PixelStats{};
            }
            std::memcpy(pixels.data(), mapped, pixels.size());
            g_capture.buffer->unmap();
            sssvnx_t05b_present_note_readback_map();

            return classify(pixels, result.width, result.height);
        };

        // A present that never notifies is a bounded, attributable failure. The
        // RT64 teardown joins the stuck present thread, so exiting the process
        // directly keeps the harness bounded; the log is already flushed.
        auto abortIfNeeded = [&]() {
            if (!g_abortRun.load(std::memory_order_acquire)) {
                return;
            }
            result.frames_ok = false;
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            sssvnx_log("ABORT: bounded present wait expired; skipping teardown so the harness stays bounded");
            std::fflush(stdout);
            std::fflush(stderr);
            svcExitProcess();
        };

        if (textured) {
            // One genuine textured draw through the F3DEX display list, the
            // pinned RSP/RDP, TextureCache/TextureDecodeCS, the raster pipeline
            // and VI presentation. The four 8x8 regions are synthetic.
            PixelStats tex = renderFrame(0, 0, false, "frame0-textured", true);
            abortIfNeeded();
            result.red_pixels = tex.red;
            result.white_pixels = tex.white;
            result.black_pixels = tex.black;
            logCheck(result, tex.red > (tex.total / 100), "textured red region=%u/%u", tex.red, tex.total);
            logCheck(result, tex.green > (tex.total / 100), "textured green region=%u/%u", tex.green, tex.total);
            logCheck(result, tex.blue > (tex.total / 100), "textured blue region=%u/%u", tex.blue, tex.total);
            logCheck(result, tex.white > (tex.total / 100), "textured white region=%u/%u", tex.white, tex.total);
            if (tex.red > 0) {
                sssvnx_log("[i] textured red bbox x=%u..%u y=%u..%u", tex.redMinX, tex.redMaxX, tex.redMinY, tex.redMaxY);
            }
            if (pixels.size() >= size_t(result.width) * result.height * 4) {
                for (uint32_t gy = 1; gy <= 3; gy++) {
                    for (uint32_t gx = 1; gx <= 5; gx++) {
                        const uint32_t sx = (result.width * gx) / 6;
                        const uint32_t sy = (result.height * gy) / 4;
                        const size_t o = (size_t(sy) * result.width + sx) * 4;
                        sssvnx_log("[i] tex sample %u,%u = %u,%u,%u,%u", sx, sy, pixels[o], pixels[o + 1], pixels[o + 2], pixels[o + 3]);
                    }
                }
            }
            if ((tex.red > 0) && (tex.green > 0) && (tex.blue > 0)) {
                const uint32_t redCx = uint32_t(tex.redSumX / tex.red);
                const uint32_t redCy = uint32_t(tex.redSumY / tex.red);
                const uint32_t greenCx = uint32_t(tex.greenSumX / tex.green);
                const uint32_t blueCy = uint32_t(tex.blueSumY / tex.blue);
                logCheck(result, redCx < greenCx, "texture orientation: red left of green (%u < %u)", redCx, greenCx);
                logCheck(result, blueCy > redCy, "texture orientation: blue below red (%u > %u)", blueCy, redCy);
            }
        }
        else {

        // Frame 0: fill only. Proves present + readback + VI geometry.
        PixelStats fill = renderFrame(0, 0, false, "frame0-fill");
        abortIfNeeded();
        result.red_pixels = fill.red;
        result.white_pixels = fill.white;
        result.black_pixels = fill.black;
        logCheck(result, fill.red > (fill.total / 10), "frame0 fill red pixels=%u/%u", fill.red, fill.total);
        logCheck(result, fill.white < (fill.total / 100), "frame0 has no white geometry (white=%u)", fill.white);
        logCheck(result, fill.black < (fill.total / 2), "frame0 not mostly black (black=%u/%u)", fill.black, fill.total);
        if (pixels.size() >= 4) {
            const size_t centerOffset = (size_t(result.height / 2) * result.width + result.width / 2) * 4;
            sssvnx_log("[i] frame0 pixels: [0]=%u,%u,%u,%u center=%u,%u,%u,%u",
                pixels[0], pixels[1], pixels[2], pixels[3],
                pixels[centerOffset + 0], pixels[centerOffset + 1], pixels[centerOffset + 2], pixels[centerOffset + 3]);
        }

        // Frame 1: fill + centred triangle.
        if (frame_count >= 2) {
            PixelStats centered = renderFrame(1, 80, true, "frame1-triangle");
            abortIfNeeded();
            result.red_pixels = centered.red;
            result.white_pixels = centered.white;
            result.black_pixels = centered.black;
            logCheck(result, centered.red > (centered.total / 10), "frame1 red background=%u/%u", centered.red, centered.total);
            logCheck(result, centered.white > (centered.total / 100), "frame1 white triangle=%u/%u", centered.white, centered.total);
            if (centered.white > 0) {
                const uint32_t centerX = (centered.whiteMinX + centered.whiteMaxX) / 2;
                const uint32_t centerY = (centered.whiteMinY + centered.whiteMaxY) / 2;
                const uint32_t dx = (centerX > result.width / 2) ? (centerX - result.width / 2) : (result.width / 2 - centerX);
                const uint32_t dy = (centerY > result.height / 2) ? (centerY - result.height / 2) : (result.height / 2 - centerY);
                logCheck(result, (dx < result.width / 6) && (dy < result.height / 4), "frame1 triangle centred (%u,%u)", centerX, centerY);
            }
        }

        // Frames 2..N-1: deterministic horizontal movement. Each frame is a
        // complete present/readback cycle with different content, so swapchain
        // ring reuse and content tracking are both observable. The triangle
        // stays fully inside the viewport (world x 20..159, right edge <= 319).
        // The affine screen mapping is derived from the known frame-1 pair:
        // world x 80 -> screen centre 639, and the measured slope is 3, giving
        // screen = 3 * world + 399. A 40 px tolerance covers classification.
        for (uint32_t frame = 2; frame < frame_count; frame++) {
            char label[32];
            std::snprintf(label, sizeof(label), "frame%u-shifted", frame);
            const uint32_t left = 20 + ((frame * 37) % 120);
            PixelStats shifted = renderFrame(frame, left, true, label);
            abortIfNeeded();
            result.red_pixels = shifted.red;
            result.white_pixels = shifted.white;
            result.black_pixels = shifted.black;
            logCheck(result, shifted.white > (shifted.total / 100), "%s white triangle=%u/%u", label, shifted.white, shifted.total);
            logCheck(result, (shifted.white > (shifted.total / 20)) && (shifted.white < (shifted.total / 6)),
                "%s full triangle visible=%u/%u", label, shifted.white, shifted.total);
            if (shifted.white > 0) {
                const uint32_t centerX = (shifted.whiteMinX + shifted.whiteMaxX) / 2;
                const uint32_t expectedX = (left * 3) + 399;
                const uint32_t dx = (centerX > expectedX) ? (centerX - expectedX) : (expectedX - centerX);
                logCheck(result, dx < 40, "%s follows deterministic content (centre=%u expected~%u)", label, centerX, expectedX);
            }
        }

        } // !textured

        // Direct presentation evidence. A present is only counted at the
        // Vulkan backend call site; workload IDs, present IDs and readback
        // counts are not used to infer it.
        const uint32_t expectedPresents = textured ? 1U : frame_count;
        T05bPresentationStats presents = {};
        sssvnx_t05b_present_snapshot(&presents);
        uint32_t acquiredIndexTotal = 0;
        for (uint32_t i = 0; i < 8; i++) {
            acquiredIndexTotal += presents.acquiredIndexCounts[i];
        }

        logCheck(result, presents.acquireCalls == expectedPresents,
            "acquire calls=%u expected=%u", presents.acquireCalls, expectedPresents);
        logCheck(result, presents.acquireFailed == 0,
            "acquire failures=%u", presents.acquireFailed);
        logCheck(result, presents.presentCalls == expectedPresents,
            "vkQueuePresentKHR calls=%u expected=%u", presents.presentCalls, expectedPresents);
        logCheck(result, presents.presentFailed == 0,
            "present failures=%u", presents.presentFailed);
        logCheck(result, (presents.presentSuccess + presents.presentSuboptimal) == presents.presentCalls,
            "present results classified success=%u suboptimal=%u calls=%u",
            presents.presentSuccess, presents.presentSuboptimal, presents.presentCalls);
        logCheck(result, presents.presentSkipped == 0,
            "present skips=%u", presents.presentSkipped);
        logCheck(result, (presents.lastPresentResult == 0) || (presents.lastPresentResult == 1000001003),
            "last present result=0x%X", uint32_t(presents.lastPresentResult));
        logCheck(result, presents.readbackCopies == expectedPresents,
            "GPU readback copies=%u expected=%u", presents.readbackCopies, expectedPresents);
        logCheck(result, presents.readbackMaps == expectedPresents,
            "readback host maps=%u expected=%u", presents.readbackMaps, expectedPresents);
        logCheck(result, acquiredIndexTotal == expectedPresents,
            "acquired image index histogram total=%u expected=%u", acquiredIndexTotal, expectedPresents);
        logCheck(result, presents.swapchainCreations >= 1,
            "swapchain creations=%u", presents.swapchainCreations);
        logCheck(result, presents.swapchainRecreations == 0,
            "swapchain recreations during workload=%u", presents.swapchainRecreations);
        logCheck(result, presents.swapchainDestructions == 0,
            "swapchain alive before teardown (destructions=%u)", presents.swapchainDestructions);
        if (expectedPresents > 3) {
            uint32_t maxIndexUses = 0;
            for (uint32_t i = 0; i < 8; i++) {
                maxIndexUses = std::max(maxIndexUses, presents.presentIndexCounts[i]);
            }
            logCheck(result, maxIndexUses > 1,
                "present ring reuse (max per-index presents=%u)", maxIndexUses);
        }

        T05bPipelineStats pipelines = {};
        sssvnx_t05b_pipeline_snapshot(&pipelines);
        logCheck(result, pipelines.createdMask == 0xFF,
            "uber pipeline created mask=0x%02X expected=0xFF", pipelines.createdMask);
        logCheck(result, pipelines.entryCount == 8,
            "uber pipeline creation records=%u expected=8", pipelines.entryCount);
        if (textured || (frame_count >= 2)) {
            logCheck(result, pipelines.selectedMask != 0,
                "uber pipeline selected mask=0x%02X", pipelines.selectedMask);
            logCheck(result, pipelines.executedMask != 0,
                "uber pipeline executed mask=0x%02X draws=%u", pipelines.executedMask, pipelines.drawCalls);
        }
        LogPresentProbe("pre-teardown");
        LogPipelineProbe("pre-teardown");

        watchdog.Stop();
        SetStage("teardown");
        RT64::SetRenderHooks(nullptr, nullptr, nullptr);
        readbackBuffer.reset();
        g_capture.buffer = nullptr;
        app->end();
        app.reset();

        T05bPresentationStats afterTeardown = {};
        sssvnx_t05b_present_snapshot(&afterTeardown);
        T05bPipelineStats pipelinesAfter = {};
        sssvnx_t05b_pipeline_snapshot(&pipelinesAfter);
        logCheck(result, afterTeardown.swapchainDestructions >= 1,
            "swapchain destroyed at teardown (count=%u)", afterTeardown.swapchainDestructions);
        logCheck(result, afterTeardown.presentCalls == expectedPresents,
            "no present after workload (calls=%u expected=%u)", afterTeardown.presentCalls, expectedPresents);
        logCheck(result, pipelinesAfter.destroyed >= 1,
            "uber pipeline teardown reached (count=%u)", pipelinesAfter.destroyed);
        logCheck(result, !g_capture.armed.load(std::memory_order_acquire),
            "capture disarmed at teardown");
        LogPresentProbe("post-teardown");
        LogPipelineProbe("post-teardown");

        result.frames_ok = (result.failures == 0);
        sssvnx_log("RESULT: %s checks=%u failures=%u", result.frames_ok ? "PASS" : "FAIL", result.checks, result.failures);

        g_capture.armed.store(false);
        std::free(g_rdram);
        g_rdram = nullptr;
        return result;
    }
}
