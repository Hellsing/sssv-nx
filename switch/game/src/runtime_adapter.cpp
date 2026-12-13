// SSSVRecomp-NX 2026-12-11 (T06c) - Horizon RendererContext implementation.
// See runtime_adapter.h for the provenance/publication gate.

#include "runtime_adapter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>

#include "gbi/rt64_gbi_f3dex.h"
#include "gbi/rt64_gbi_rdp.h"
#include "gbi/rt64_gbi_s2d.h"
#include "gbi/rt64_gbi_s2dex.h"
#include "hle/rt64_application.h"
#include "hle/rt64_interpreter.h"
#include "hle/rt64_present_queue.h"
#include "hle/rt64_workload_queue.h"
#include "render/rt64_raster_shader_cache.h"
#include "rhi/rt64_render_hooks.h"
#include "shared/rt64_f3d_defines.h"
#include "rt64_platform.h"
// After the RT64 headers: switch.h pulls sys/select.h, which would shadow
// hlslpp's select in shared/rt64_hlsl.h.
#include <switch.h>

// The production RT64 stage must include patch 0003-rt64-nested-timing.patch.
// A stage without it fails on the enum names below; this assertion documents
// the dependency and catches a truncated enum.
static_assert(static_cast<uint32_t>(SSSVNX_RT64_PERF_SLOT_COUNT) > 0,
              "RT64 patch 0003-rt64-nested-timing.patch is required for this build");

#include "ultramodern/config.hpp"
#include "ultramodern/ultramodern.hpp"

#include "nx_log.h"
#include "nx_stage.h"

#ifdef SSSVNX_T06_TRACE
#include "t06_trace.h"
#endif

// M04 performance-recovery counters implemented by Runtime patch 0005
// (ultramodern/src/events.cpp). They observe the ScreenUpdateAction backlog and
// the stale-update skip; no other Runtime behavior is exposed.
extern "C" void sssvnx_runtime_set_screen_update_skip(bool enabled);
extern "C" bool sssvnx_runtime_screen_update_skip_enabled();
extern "C" int sssvnx_runtime_pending_screen_updates();
extern "C" int sssvnx_runtime_dropped_screen_updates();
extern "C" int sssvnx_runtime_max_pending_screen_updates();

// RT64 patch 0002 wait-spin accumulators (staged out/rt64-frame-perf). Each
// exchange returns the nanoseconds spent in that queue barrier since the
// previous publish.
extern "C" uint64_t sssvnx_rt64_workload_wait_ns_exchange();
extern "C" uint64_t sssvnx_rt64_present_wait_ns_exchange();

// RT64 patch 0004 single-pass accessors. The mode can only be set before the
// workload render threads start; the compiled accessor reports the macro.
extern "C" void sssvnx_rt64_set_single_pass(bool enabled);
extern "C" bool sssvnx_rt64_single_pass_enabled();
extern "C" int sssvnx_rt64_high_resolution_renderer_compiled();

// Read-only placement logging implemented by main.cpp. No scheduler change.
extern "C" void sssvnx_log_thread_placement(const char *role);

namespace sssvnx {
    namespace {
        constexpr const char *kConfigPath = "sdmc:/switch/sssvnx-game";

        uint8_t g_dmem[0x1000];
        uint8_t g_imem[0x1000];

        // RT64's State writes MI_INTR and stores the DPC register addresses.
        // They are renderer-private at this pin; no Runtime symbol provides
        // them. Stable storage is mandatory: State::spInterrupt does a null
        // write otherwise.
        uint32_t g_miIntr = 0;
        uint32_t g_dpcStart = 0;
        uint32_t g_dpcEnd = 0;
        uint32_t g_dpcCurrent = 0;
        uint32_t g_dpcStatus = 0;
        uint32_t g_dpcClock = 0;
        uint32_t g_dpcBufBusy = 0;
        uint32_t g_dpcPipeBusy = 0;
        uint32_t g_dpcTmem = 0;

        // Upstream RT64Context passes a no-op here too. Completion in the real
        // Runtime contract is delivered by events.cpp around send_dl, not by
        // this poll.
        void RuntimeCheckInterrupts() {
        }

        // Game-specific unknown-ucode policy from the pinned SSSV frontend
        // (src/main/main.cpp RT64CompatContext). SSSV's real graphics tasks can
        // carry a ucode image RT64's hash table does not recognize; the
        // frontend defaults that path to F3DEX and selects S2D/S2DEX when the
        // embedded ucode name says so. This is not the T05b synthetic GBI
        // fixture and it is not a user-selectable override.
        enum class UnknownGBIFallback { None, F3DEX, S2D, S2DEX };

        const char *FallbackName(UnknownGBIFallback fallback) {
            switch (fallback) {
                case UnknownGBIFallback::F3DEX: return "F3DEX";
                case UnknownGBIFallback::S2D: return "S2D";
                case UnknownGBIFallback::S2DEX: return "S2DEX";
                default: return "None";
            }
        }

        std::string ReadUcodeName(uint8_t *rdram, uint32_t data_address) {
            if (rdram == nullptr) {
                return {};
            }

            constexpr uint32_t kRdramMask = 0x7FFFFF;
            constexpr size_t kReadSize = 0x800;
            std::array<uint8_t, kReadSize> segment{};
            for (size_t i = 0; i < kReadSize; i++) {
                const uint32_t address = (data_address + static_cast<uint32_t>(i)) & kRdramMask;
                segment[i] = rdram[address ^ 0x3];
            }

            static const uint8_t kPattern[] = "RSP";
            auto *begin = segment.data();
            auto *end = begin + segment.size();
            auto *found = std::search(begin, end, kPattern, kPattern + sizeof(kPattern) - 1);
            if (found == end) {
                return {};
            }

            size_t length = 0;
            while ((found + length) < end) {
                const uint8_t c = found[length];
                if (c <= 0x0A || c > 0x7E) {
                    break;
                }
                length++;
            }
            if (length == 0) {
                return {};
            }
            return std::string(reinterpret_cast<const char *>(found), length);
        }

        UnknownGBIFallback GetUnknownGbiFallback(uint8_t *rdram, const OSTask *task) {
            if ((task == nullptr) || (task->t.type != M_GFXTASK)) {
                return UnknownGBIFallback::None;
            }

            const std::string ucode_name = ReadUcodeName(rdram, task->t.ucode_data & 0x3FFFFFF);
            if (ucode_name.find("F3DTEX/A") != std::string::npos) {
                return UnknownGBIFallback::F3DEX;
            }
            if ((ucode_name.find("F3DEX") != std::string::npos) ||
                (ucode_name.find("F3D") != std::string::npos)) {
                return UnknownGBIFallback::F3DEX;
            }
            if ((ucode_name.find("S2D") != std::string::npos) &&
                (ucode_name.find("S2DEX") == std::string::npos)) {
                return UnknownGBIFallback::S2D;
            }
            if (ucode_name.find("S2DEX") != std::string::npos) {
                return UnknownGBIFallback::S2DEX;
            }
            return UnknownGBIFallback::None;
        }

        void ApplyUnknownGbiFallback(RT64::Application *app, UnknownGBIFallback fallback) {
            if ((app == nullptr) || (app->interpreter == nullptr)) {
                return;
            }

            auto &unknown_gbi = app->interpreter->gbiManager.gbiCache[static_cast<uint32_t>(RT64::GBIUCode::Unknown)];
            unknown_gbi = RT64::GBI{};

            switch (fallback) {
                case UnknownGBIFallback::F3DEX:
                    unknown_gbi.ucode = RT64::GBIUCode::F3DEX;
                    RT64::GBI_RDP::setup(&unknown_gbi, true);
                    RT64::GBI_F3DEX::setup(&unknown_gbi);
                    break;
                case UnknownGBIFallback::S2D:
                    unknown_gbi.ucode = RT64::GBIUCode::S2D;
                    RT64::GBI_RDP::setup(&unknown_gbi, true);
                    RT64::GBI_S2D::setup(&unknown_gbi);
                    break;
                case UnknownGBIFallback::S2DEX:
                    unknown_gbi.ucode = RT64::GBIUCode::S2DEX;
                    RT64::GBI_RDP::setup(&unknown_gbi, true);
                    RT64::GBI_S2DEX::setup(&unknown_gbi);
                    break;
                case UnknownGBIFallback::None:
                default:
                    break;
            }
        }

        // T06e frame-attempt evidence: the same swapchain readback the T05b
        // frame fixture used, but armed only after the first real game task and
        // mapped exactly once. This is local diagnostic instrumentation at the
        // RT64 draw site, not a renderer feature.
        std::atomic<bool> g_captureArmed{false};
        std::atomic<bool> g_captureRecorded{false};
        std::atomic<bool> g_captureCopied{false};
        plume::RenderBuffer *g_captureBuffer = nullptr;
        uint32_t g_captureWidth = 1280;
        uint32_t g_captureHeight = 720;
        bool g_readbackEnabled = false;
        // M04 controlled diagnostic; default is the production RT64 default.
        std::atomic<bool> g_renderToRam{true};
        // M04 performance recovery III: single-pass candidate and idle-work
        // control. Both default to the upstream behaviour (full renderer, idle
        // work active) until the command line selects otherwise.
        std::atomic<bool> g_singlePass{false};
        std::atomic<bool> g_idleWork{true};
        std::atomic<bool> g_singlePassEffective{false};

        void CaptureHook(plume::RenderCommandList *commandList, plume::RenderFramebuffer *framebuffer) {
            if (!g_captureArmed.load(std::memory_order_acquire)) {
                return;
            }
            if (g_captureRecorded.load(std::memory_order_acquire)) {
                return;
            }
            if (plume::CaptureFramebufferColor(commandList, framebuffer, g_captureBuffer,
                                               g_captureWidth, g_captureHeight)) {
                g_captureRecorded.store(true, std::memory_order_release);
            }
            else {
                g_captureArmed.store(false, std::memory_order_release);
                sssvnx_stage_failure("frame-readback-copy");
                sssvnx_log("FRAME: buffer-map=0 copy=failed");
            }
        }

        // --- M04 low-overhead aggregated performance counters -----------------
        //
        // The pattern is the smallest applicable part of RaceWave46-Switch
        // d55ef4b9691529d694fe7357a4e8508e1b4e204e src/rt64_renderer.cpp
        // (Wr64SwitchPerfState / wr64_switch_perf_publish): every event adds a
        // few relaxed atomics; one thread takes the publish mutex per ~1 s and
        // emits a single line. No per-frame logging and no synchronous GPU
        // readback. Durations are the real send_dl/update_screen wall time, so
        // they include RT64 workload/present backpressure.
        struct PerfWindow {
            std::atomic<uint64_t> dlNs{0};
            std::atomic<uint64_t> dlCount{0};
            std::atomic<uint64_t> dlMaxNs{0};
            std::atomic<uint64_t> screenNs{0};
            std::atomic<uint64_t> screenCount{0};
            std::atomic<uint64_t> screenMaxNs{0};
            std::atomic<uint64_t> ucodeHits{0};
            std::atomic<uint64_t> ucodeMisses{0};
            std::atomic<uint64_t> taskFailures{0};
            // M04 nested-timing split (2026-12-13). Measured around the
            // adapter's own calls; the RT64-internal slots come from patch
            // 0003 through sssvnx_rt64_perf_take().
            std::atomic<uint64_t> rspResetNs{0};
            std::atomic<uint64_t> ucodeLoadNs{0};
            std::atomic<uint64_t> appPdlNs{0};
            std::atomic<uint64_t> adapterN{0};
            std::atomic<uint64_t> appPdlN{0};
            std::atomic<uint64_t> windowStartNs{0};
            std::mutex publishMutex;
        };
        PerfWindow g_perf;

        uint64_t PerfNowNs() {
            return armTicksToNs(armGetSystemTick());
        }

        void PerfRecordDuration(std::atomic<uint64_t> &total, std::atomic<uint64_t> &count,
                                std::atomic<uint64_t> &maxValue, uint64_t durationNs) {
            total.fetch_add(durationNs, std::memory_order_relaxed);
            count.fetch_add(1, std::memory_order_relaxed);
            uint64_t observed = maxValue.load(std::memory_order_relaxed);
            while ((durationNs > observed) &&
                   !maxValue.compare_exchange_weak(observed, durationNs,
                       std::memory_order_relaxed, std::memory_order_relaxed)) {
            }
        }

        void PerfPublish(RT64::Application *app, bool force) {
            const uint64_t now_ns = PerfNowNs();
            uint64_t window_start = g_perf.windowStartNs.load(std::memory_order_acquire);
            if (window_start == 0) {
                if (!force) {
                    uint64_t expected = 0;
                    if (g_perf.windowStartNs.compare_exchange_strong(expected, now_ns,
                            std::memory_order_acq_rel, std::memory_order_acquire)) {
                        return;
                    }
                }
                window_start = g_perf.windowStartNs.load(std::memory_order_acquire);
                if (window_start == 0) {
                    window_start = now_ns;
                    g_perf.windowStartNs.store(now_ns, std::memory_order_release);
                }
            }
            if (!force && ((now_ns - window_start) < 1'000'000'000ULL)) {
                return;
            }

            std::lock_guard lock(g_perf.publishMutex);
            window_start = g_perf.windowStartNs.load(std::memory_order_acquire);
            if (!force && ((now_ns - window_start) < 1'000'000'000ULL)) {
                return;
            }

            const double elapsedMs = double(now_ns - window_start) / 1'000'000.0;
            const uint64_t dlNs = g_perf.dlNs.exchange(0, std::memory_order_relaxed);
            const uint64_t dlCount = g_perf.dlCount.exchange(0, std::memory_order_relaxed);
            const uint64_t dlMaxNs = g_perf.dlMaxNs.exchange(0, std::memory_order_relaxed);
            const uint64_t screenNs = g_perf.screenNs.exchange(0, std::memory_order_relaxed);
            const uint64_t screenCount = g_perf.screenCount.exchange(0, std::memory_order_relaxed);
            const uint64_t screenMaxNs = g_perf.screenMaxNs.exchange(0, std::memory_order_relaxed);
            const uint64_t ucodeHits = g_perf.ucodeHits.exchange(0, std::memory_order_relaxed);
            const uint64_t ucodeMisses = g_perf.ucodeMisses.exchange(0, std::memory_order_relaxed);
            const uint64_t failures = g_perf.taskFailures.exchange(0, std::memory_order_relaxed);
            const uint64_t rspResetNs = g_perf.rspResetNs.exchange(0, std::memory_order_relaxed);
            const uint64_t ucodeLoadNs = g_perf.ucodeLoadNs.exchange(0, std::memory_order_relaxed);
            const uint64_t appPdlNs = g_perf.appPdlNs.exchange(0, std::memory_order_relaxed);
            const uint64_t adapterN = g_perf.adapterN.exchange(0, std::memory_order_relaxed);
            const uint64_t appPdlN = g_perf.appPdlN.exchange(0, std::memory_order_relaxed);
            g_perf.windowStartNs.store(now_ns, std::memory_order_release);

            const double dlMs = dlCount > 0 ? double(dlNs) / (1'000'000.0 * double(dlCount)) : 0.0;
            const double screenMs = screenCount > 0 ? double(screenNs) / (1'000'000.0 * double(screenCount)) : 0.0;
            const double dlMaxMs = double(dlMaxNs) / 1'000'000.0;
            const double screenMaxMs = double(screenMaxNs) / 1'000'000.0;
            const uint64_t workloadWaitNs = sssvnx_rt64_workload_wait_ns_exchange();
            const uint64_t presentWaitNs = sssvnx_rt64_present_wait_ns_exchange();
            const double wlWaitMs = dlCount > 0
                ? double(workloadWaitNs) / (1'000'000.0 * double(dlCount)) : 0.0;
            const double prWaitMs = screenCount > 0
                ? double(presentWaitNs) / (1'000'000.0 * double(screenCount)) : 0.0;
            const double elapsedSeconds = elapsedMs / 1000.0;

            static uint64_t lastDroppedTotal = 0;
            static uint64_t lastPresentId = 0;
            static bool haveLastPresent = false;
            const uint64_t droppedTotal = uint64_t(sssvnx_runtime_dropped_screen_updates());
            const uint64_t dropWindow = (droppedTotal >= lastDroppedTotal)
                ? (droppedTotal - lastDroppedTotal) : 0;
            lastDroppedTotal = droppedTotal;

            // Diagnostic-only reads. writeCursor and the State ids are advanced
            // on this same gfx thread; barrierCursor and the swapchain fields
            // are written by the present/workload threads, so take their
            // owning mutex rather than racing a log line.
            const uint64_t workloadId = (app != nullptr && app->state != nullptr) ? app->state->workloadId : 0;
            const uint64_t presentId = (app != nullptr && app->state != nullptr) ? app->state->presentId : 0;
            int presentWrite = -1;
            int presentBarrier = -1;
            if (app != nullptr && app->presentQueue != nullptr) {
                const std::scoped_lock cursorLock(app->presentQueue->cursorMutex);
                presentWrite = app->presentQueue->writeCursor;
                presentBarrier = app->presentQueue->barrierCursor;
            }
            int workloadWrite = -1;
            int workloadBarrier = -1;
            if (app != nullptr && app->workloadQueue != nullptr) {
                const std::scoped_lock cursorLock(app->workloadQueue->cursorMutex);
                workloadWrite = app->workloadQueue->writeCursor;
                workloadBarrier = app->workloadQueue->barrierCursor;
            }
            uint32_t swapRate = 0;
            uint32_t swapWidth = 0;
            uint32_t swapHeight = 0;
            bool idleWorkActive = false;
            if (app != nullptr && app->sharedQueueResources != nullptr) {
                const std::scoped_lock configLock(app->sharedQueueResources->configurationMutex);
                swapRate = app->sharedQueueResources->swapChainRate;
                swapWidth = app->sharedQueueResources->swapChainWidth;
                swapHeight = app->sharedQueueResources->swapChainHeight;
                idleWorkActive = app->sharedQueueResources->userConfig.idleWorkActive;
            }
            const bool viewRdram = (app != nullptr && app->presentQueue != nullptr)
                ? app->presentQueue->viewRDRAM.load(std::memory_order_relaxed) : false;
            const uint32_t shaderCount = (app != nullptr && app->rasterShaderCache != nullptr) ? app->rasterShaderCache->shaderCount() : 0;
            const double resScale = (app != nullptr) ? app->userConfig.resolutionMultiplier : 0.0;
            const bool skip = sssvnx_runtime_screen_update_skip_enabled();
            const double presentRate = haveLastPresent && elapsedSeconds > 0.0
                ? double(presentId - lastPresentId) / elapsedSeconds : 0.0;
            lastPresentId = presentId;
            haveLastPresent = true;

            sssvnx_log("[perf] win_ms=%.0f dl_n=%llu dl_ms=%.2f dl_max_ms=%.2f wl_wait_ms=%.2f "
                       "screen_n=%llu screen_ms=%.2f screen_max_ms=%.2f pr_wait_ms=%.2f "
                       "pend=%d pmax_t=%d drop_n=%llu drop_t=%d skip=%d pr_rate=%.2f "
                       "wl=%llu/%d/%d pr=%llu/%d/%d swap=%ux%u@%u "
                       "res=%.2f shaders=%u ucode=%llu/%llu fail=%llu rtram=%d "
                       "sp=%d vr=%d idl=%d hrr=%d",
                elapsedMs, static_cast<unsigned long long>(dlCount), dlMs, dlMaxMs, wlWaitMs,
                static_cast<unsigned long long>(screenCount), screenMs, screenMaxMs, prWaitMs,
                sssvnx_runtime_pending_screen_updates(),
                sssvnx_runtime_max_pending_screen_updates(),
                static_cast<unsigned long long>(dropWindow),
                sssvnx_runtime_dropped_screen_updates(),
                skip ? 1 : 0, presentRate,
                static_cast<unsigned long long>(workloadId), workloadWrite, workloadBarrier,
                static_cast<unsigned long long>(presentId), presentWrite, presentBarrier,
                swapWidth, swapHeight, swapRate,
                resScale, shaderCount,
                static_cast<unsigned long long>(ucodeHits),
                static_cast<unsigned long long>(ucodeMisses),
                static_cast<unsigned long long>(failures),
                (app != nullptr && app->emulatorConfig.framebuffer.renderToRAM) ? 1 : 0,
                g_singlePassEffective.load(std::memory_order_relaxed) ? 1 : 0,
                viewRdram ? 1 : 0,
                idleWorkActive ? 1 : 0,
                sssvnx_rt64_high_resolution_renderer_compiled());

            // --- M04 nested display-list breakdown (2026-12-13) ------------
            // The RT64 patch 0003 slots are read-and-reset here. Overlapping
            // intervals are never summed for a total: the interpreter
            // exclusive residual subtracts only the two measured children
            // (checkRDRAM and fullSync), which do not overlap each other.
            auto takeSlot = [](uint32_t slot) { return sssvnx_rt64_perf_take(slot); };
            const uint64_t interpNs = takeSlot(SSSVNX_RT64_PERF_INTERP_NS);
            const uint64_t interpN = takeSlot(SSSVNX_RT64_PERF_INTERP_N);
            const uint64_t checkNs = takeSlot(SSSVNX_RT64_PERF_CHECKRDRAM_NS);
            const uint64_t checkN = takeSlot(SSSVNX_RT64_PERF_CHECKRDRAM_N);
            const uint64_t checkUploadNs = takeSlot(SSSVNX_RT64_PERF_CHECKRDRAM_UPLOAD_NS);
            const uint64_t checkUploadN = takeSlot(SSSVNX_RT64_PERF_CHECKRDRAM_UPLOAD_N);
            const uint64_t checkFbN = takeSlot(SSSVNX_RT64_PERF_CHECKRDRAM_FB_N);
            const uint64_t checkBytes = takeSlot(SSSVNX_RT64_PERF_CHECKRDRAM_BYTES);
            const uint64_t fsNs = takeSlot(SSSVNX_RT64_PERF_FULLSYNC_NS);
            const uint64_t fsN = takeSlot(SSSVNX_RT64_PERF_FULLSYNC_N);
            const uint64_t fsPreNs = takeSlot(SSSVNX_RT64_PERF_FS_PRE_NS);
            const uint64_t fsTileValidateNs = takeSlot(SSSVNX_RT64_PERF_FS_TILEVALIDATE_NS);
            const uint64_t fsUploadNs = takeSlot(SSSVNX_RT64_PERF_FS_UPLOAD_NS);
            const uint64_t fsPipelineNs = takeSlot(SSSVNX_RT64_PERF_FS_PIPELINE_NS);
            const uint64_t fsTargetPrepNs = takeSlot(SSSVNX_RT64_PERF_FS_TARGETPREP_NS);
            const uint64_t fsFbLoopNs = takeSlot(SSSVNX_RT64_PERF_FS_FBLOOP_NS);
            const uint64_t fsTilesNs = takeSlot(SSSVNX_RT64_PERF_FS_TILES_NS);
            const uint64_t fsEvictNs = takeSlot(SSSVNX_RT64_PERF_FS_EVICT_NS);
            const uint64_t fsHashNs = takeSlot(SSSVNX_RT64_PERF_FS_HASH_NS);
            const uint64_t fsMaterialsNs = takeSlot(SSSVNX_RT64_PERF_FS_MATERIALS_NS);
            const uint64_t fsSubmitNs = takeSlot(SSSVNX_RT64_PERF_FS_SUBMIT_NS);
            const uint64_t fsTailNs = takeSlot(SSSVNX_RT64_PERF_FS_TAIL_NS);
            const uint64_t fsNonRdramNs = takeSlot(SSSVNX_RT64_PERF_FS_NONRDRAM_NS);
            const uint64_t rsNs = takeSlot(SSSVNX_RT64_PERF_RS_NS);
            const uint64_t rsN = takeSlot(SSSVNX_RT64_PERF_RS_N);
            const uint64_t rsSetupNs = takeSlot(SSSVNX_RT64_PERF_RS_SETUP_NS);
            const uint64_t rsTexWaitNs = takeSlot(SSSVNX_RT64_PERF_RS_TEXWAIT_NS);
            const uint64_t rsRecordNs = takeSlot(SSSVNX_RT64_PERF_RS_RECORD_NS);
            const uint64_t rsCmdEndNs = takeSlot(SSSVNX_RT64_PERF_RS_CMDEND_NS);
            const uint64_t rsUploadWaitNs = takeSlot(SSSVNX_RT64_PERF_RS_UPLOADWAIT_NS);
            const uint64_t rsExecuteNs = takeSlot(SSSVNX_RT64_PERF_RS_EXECUTE_NS);
            const uint64_t rsExecuteN = takeSlot(SSSVNX_RT64_PERF_RS_EXECUTE_N);
            const uint64_t rsWaitNs = takeSlot(SSSVNX_RT64_PERF_RS_WAIT_NS);
            const uint64_t rsQueryNs = takeSlot(SSSVNX_RT64_PERF_RS_QUERY_NS);
            const uint64_t rsTailNs = takeSlot(SSSVNX_RT64_PERF_RS_TAIL_NS);
            const uint64_t rsGpuNs = takeSlot(SSSVNX_RT64_PERF_RS_GPU_NS);
            const uint64_t rsGpuN = takeSlot(SSSVNX_RT64_PERF_RS_GPU_N);
            const uint64_t rsNativeCopyNs = takeSlot(SSSVNX_RT64_PERF_RS_NATIVECOPY_NS);
            const uint64_t rsColorBytes = takeSlot(SSSVNX_RT64_PERF_RS_COLOR_BYTES);
            const uint64_t rsDepthBytes = takeSlot(SSSVNX_RT64_PERF_RS_DEPTH_BYTES);
            const uint64_t fbPairN = takeSlot(SSSVNX_RT64_PERF_FBPAIR_N);
            const uint64_t fbSyncN = takeSlot(SSSVNX_RT64_PERF_FBSYNC_N);
            const uint64_t renderToRdramN = takeSlot(SSSVNX_RT64_PERF_RENDERTORDRAM_N);
            const uint64_t extRenderToRamSetN = takeSlot(SSSVNX_RT64_PERF_EXTRT_SET_N);
            const uint64_t workloadGpuNs = takeSlot(SSSVNX_RT64_PERF_WORKLOAD_GPU_NS);
            const uint64_t workloadGpuN = takeSlot(SSSVNX_RT64_PERF_WORKLOAD_GPU_N);
            const uint64_t workloadCpuNs = takeSlot(SSSVNX_RT64_PERF_WORKLOAD_CPU_NS);
            const uint64_t workloadN = takeSlot(SSSVNX_RT64_PERF_WORKLOAD_N);
            const uint64_t wlRenderN = takeSlot(SSSVNX_RT64_PERF_WL_RENDER_N);
            const uint64_t wlSkipN = takeSlot(SSSVNX_RT64_PERF_WL_SKIP_N);
            const uint64_t idleN = takeSlot(SSSVNX_RT64_PERF_IDLE_N);
            const uint64_t idleNs = takeSlot(SSSVNX_RT64_PERF_IDLE_NS);
            const uint64_t presentThreadN = takeSlot(SSSVNX_RT64_PERF_PRESENT_N);
            const uint64_t presentThreadNs = takeSlot(SSSVNX_RT64_PERF_PRESENT_NS);
            const uint64_t presentRdramN = takeSlot(SSSVNX_RT64_PERF_PRESENT_RDRAM_N);
            const uint64_t screenCopyN = takeSlot(SSSVNX_RT64_PERF_SCREEN_COPY_N);
            const uint64_t screenChangeN = takeSlot(SSSVNX_RT64_PERF_SCREEN_CHANGE_N);
            const uint64_t screenNonZeroN = takeSlot(SSSVNX_RT64_PERF_SCREEN_NONZERO_N);
            const uint64_t screenSampleN = takeSlot(SSSVNX_RT64_PERF_SCREEN_SAMPLE_N);
            const uint64_t shaderSubmitN = takeSlot(SSSVNX_RT64_PERF_SHADER_SUBMIT_N);
            const uint64_t shaderCreatedN = takeSlot(SSSVNX_RT64_PERF_SHADER_CREATED_N);
            const uint64_t rasterSpecDrawN = takeSlot(SSSVNX_RT64_PERF_RASTER_SPEC_DRAW_N);
            const uint64_t rasterUberDrawN = takeSlot(SSSVNX_RT64_PERF_RASTER_UBER_DRAW_N);

            const uint64_t interpChildNs = checkNs + fsNs;
            // Signed on purpose: a negative residual reveals oversubtraction
            // (e.g. a checkRDRAM outside the measured interpreter scope) instead
            // of being silently clamped to zero.
            const int64_t interpExclusiveNs = int64_t(interpNs) - int64_t(interpChildNs);

            // Top-level fullSync terms. FS_FBLOOP already contains FS_TILES and
            // every RS_* interval (including the trailing batch), so those are
            // not summed again. Target-prep and non-RDRAM are branch-disjoint.
            // The residual is reported as other_ms, not folded into any phase.
            const uint64_t fsTopLevelNs = fsPreNs + fsTileValidateNs + fsUploadNs + fsPipelineNs +
                fsTargetPrepNs + fsFbLoopNs + fsEvictNs + fsHashNs + fsMaterialsNs + fsSubmitNs +
                fsTailNs + fsNonRdramNs;
            const int64_t fsOtherNs = int64_t(fsNs) - int64_t(fsTopLevelNs);

            // The trailing batch is one renderAndSynchronize per fullSync. The
            // remainder are mid-frame syncRequired batches; separating them is
            // what distinguishes one GPU round trip per frame from several.
            const uint64_t rsInloopN = (rsN > fsN) ? (rsN - fsN) : 0;
            const uint64_t rsTailSafeNs = (rsNs >= rsTailNs) ? rsTailNs : 0;
            const uint64_t rsInloopNs = (rsN > fsN) ? (rsNs - rsTailSafeNs) : 0;
            const double interpExclusiveMs = interpN > 0
                ? double(interpExclusiveNs) / (1000000.0 * double(interpN)) : 0.0;
            const double fsOtherMs = fsN > 0
                ? double(fsOtherNs) / (1000000.0 * double(fsN)) : 0.0;
            const double rsTailMs = fsN > 0
                ? double(rsTailSafeNs) / (1000000.0 * double(fsN)) : 0.0;
            const double rsInloopMs = rsInloopN > 0
                ? double(rsInloopNs) / (1000000.0 * double(rsInloopN)) : 0.0;
            const double fbPerDl = fsN > 0 ? double(fbPairN) / double(fsN) : 0.0;
            const double syncPerDl = fsN > 0 ? double(fbSyncN) / double(fsN) : 0.0;

            auto avgMs = [](uint64_t ns, uint64_t count) {
                return count > 0 ? double(ns) / (1000000.0 * double(count)) : 0.0;
            };

            sssvnx_log("[r64] ip_n=%llu ip_ms=%.2f ip_x_ms=%.2f cr_n=%llu cr_ms=%.2f cr_up_n=%llu cr_up_ms=%.2f "
                       "fs_n=%llu fs_ms=%.2f pre_ms=%.2f tval_ms=%.2f up_ms=%.2f pipe_ms=%.2f "
                       "tprep_ms=%.2f loop_ms=%.2f tiles_ms=%.2f evict_ms=%.2f hash_ms=%.2f "
                       "mat_ms=%.2f sub_ms=%.2f nonrd_ms=%.2f tail_ms=%.2f other_ms=%.2f "
                       "app_ms=%.2f rsp_ms=%.2f ucode_ms=%.2f",
                static_cast<unsigned long long>(interpN), avgMs(interpNs, interpN),
                interpExclusiveMs,
                static_cast<unsigned long long>(checkN), avgMs(checkNs, checkN),
                static_cast<unsigned long long>(checkUploadN), avgMs(checkUploadNs, checkUploadN),
                static_cast<unsigned long long>(fsN), avgMs(fsNs, fsN),
                avgMs(fsPreNs, fsN), avgMs(fsTileValidateNs, fsN), avgMs(fsUploadNs, fsN),
                avgMs(fsPipelineNs, fsN), avgMs(fsTargetPrepNs, fsN), avgMs(fsFbLoopNs, fsN),
                avgMs(fsTilesNs, fsN), avgMs(fsEvictNs, fsN), avgMs(fsHashNs, fsN),
                avgMs(fsMaterialsNs, fsN), avgMs(fsSubmitNs, fsN), avgMs(fsNonRdramNs, fsN),
                avgMs(fsTailNs, fsN), fsOtherMs,
                avgMs(appPdlNs, appPdlN), avgMs(rspResetNs, adapterN), avgMs(ucodeLoadNs, adapterN));

            sssvnx_log("[r64fb] rs_n=%llu rs_ms=%.2f setup_ms=%.2f texw_ms=%.2f rec_ms=%.2f "
                       "cmde_ms=%.2f upw_ms=%.2f exec_ms=%.2f exec_n=%llu wait_ms=%.2f "
                       "query_ms=%.2f gpu_ms=%.2f gpu_n=%llu ncopy_ms=%.2f tailb_ms=%.2f inloop_ms=%.2f "
                       "fb_n=%llu sync_n=%llu fb_dl=%.1f sync_dl=%.2f r2r_n=%llu ext_n=%llu "
                       "cmb=%.2f dmb=%.2f wl_gpu_ms=%.2f wl_wall_ms=%.2f wl_n=%llu cr_fb=%.1f cr_mb=%.2f "
                       "wlr_n=%llu wls_n=%llu idle_n=%llu idle_ms=%.2f "
                       "prs_n=%llu prs_ms=%.2f prd_n=%llu "
                       "scr_n=%llu scr_chg=%llu scr_nz=%.3f "
                       "sh_sub=%llu sh_new=%llu dspec=%llu dube=%llu",
                static_cast<unsigned long long>(rsN), avgMs(rsNs, rsN),
                avgMs(rsSetupNs, rsN), avgMs(rsTexWaitNs, rsN), avgMs(rsRecordNs, rsN),
                avgMs(rsCmdEndNs, rsN), avgMs(rsUploadWaitNs, rsN), avgMs(rsExecuteNs, rsN),
                static_cast<unsigned long long>(rsExecuteN), avgMs(rsWaitNs, rsN),
                avgMs(rsQueryNs, rsN), avgMs(rsGpuNs, rsGpuN),
                static_cast<unsigned long long>(rsGpuN), avgMs(rsNativeCopyNs, rsN),
                rsTailMs, rsInloopMs,
                static_cast<unsigned long long>(fbPairN), static_cast<unsigned long long>(fbSyncN),
                fbPerDl, syncPerDl,
                static_cast<unsigned long long>(renderToRdramN),
                static_cast<unsigned long long>(extRenderToRamSetN),
                double(rsColorBytes) / 1000000.0, double(rsDepthBytes) / 1000000.0,
                avgMs(workloadGpuNs, workloadGpuN), avgMs(workloadCpuNs, workloadN),
                static_cast<unsigned long long>(workloadN),
                checkN > 0 ? double(checkFbN) / double(checkN) : 0.0,
                avgMs(checkBytes, checkN),
                static_cast<unsigned long long>(wlRenderN),
                static_cast<unsigned long long>(wlSkipN),
                static_cast<unsigned long long>(idleN), avgMs(idleNs, idleN),
                static_cast<unsigned long long>(presentThreadN), avgMs(presentThreadNs, presentThreadN),
                static_cast<unsigned long long>(presentRdramN),
                static_cast<unsigned long long>(screenCopyN),
                static_cast<unsigned long long>(screenChangeN),
                screenSampleN > 0 ? double(screenNonZeroN) / double(screenSampleN) : 0.0,
                static_cast<unsigned long long>(shaderSubmitN),
                static_cast<unsigned long long>(shaderCreatedN),
                static_cast<unsigned long long>(rasterSpecDrawN),
                static_cast<unsigned long long>(rasterUberDrawN));
        }

        RT64::UserConfiguration::AspectRatio toRt64(ultramodern::renderer::AspectRatio option) {
            switch (option) {
                case ultramodern::renderer::AspectRatio::Original: return RT64::UserConfiguration::AspectRatio::Original;
                case ultramodern::renderer::AspectRatio::Expand: return RT64::UserConfiguration::AspectRatio::Expand;
                case ultramodern::renderer::AspectRatio::Manual: return RT64::UserConfiguration::AspectRatio::Manual;
                default: return RT64::UserConfiguration::AspectRatio::Original;
            }
        }

        RT64::UserConfiguration::Antialiasing toRt64(ultramodern::renderer::Antialiasing option) {
            switch (option) {
                case ultramodern::renderer::Antialiasing::None: return RT64::UserConfiguration::Antialiasing::None;
                case ultramodern::renderer::Antialiasing::MSAA2X: return RT64::UserConfiguration::Antialiasing::MSAA2X;
                case ultramodern::renderer::Antialiasing::MSAA4X: return RT64::UserConfiguration::Antialiasing::MSAA4X;
                case ultramodern::renderer::Antialiasing::MSAA8X: return RT64::UserConfiguration::Antialiasing::MSAA8X;
                default: return RT64::UserConfiguration::Antialiasing::None;
            }
        }

        RT64::UserConfiguration::RefreshRate toRt64(ultramodern::renderer::RefreshRate option) {
            switch (option) {
                case ultramodern::renderer::RefreshRate::Original: return RT64::UserConfiguration::RefreshRate::Original;
                case ultramodern::renderer::RefreshRate::Display: return RT64::UserConfiguration::RefreshRate::Display;
                case ultramodern::renderer::RefreshRate::Manual: return RT64::UserConfiguration::RefreshRate::Manual;
                default: return RT64::UserConfiguration::RefreshRate::Original;
            }
        }

        RT64::UserConfiguration::InternalColorFormat toRt64(ultramodern::renderer::HighPrecisionFramebuffer option) {
            switch (option) {
                case ultramodern::renderer::HighPrecisionFramebuffer::Off: return RT64::UserConfiguration::InternalColorFormat::Standard;
                case ultramodern::renderer::HighPrecisionFramebuffer::On: return RT64::UserConfiguration::InternalColorFormat::High;
                case ultramodern::renderer::HighPrecisionFramebuffer::Auto: return RT64::UserConfiguration::InternalColorFormat::Automatic;
                default: return RT64::UserConfiguration::InternalColorFormat::Standard;
            }
        }

        ultramodern::renderer::SetupResult mapSetupResult(RT64::Application::SetupResult result) {
            switch (result) {
                case RT64::Application::SetupResult::Success: return ultramodern::renderer::SetupResult::Success;
                case RT64::Application::SetupResult::DynamicLibrariesNotFound: return ultramodern::renderer::SetupResult::DynamicLibrariesNotFound;
                case RT64::Application::SetupResult::InvalidGraphicsAPI: return ultramodern::renderer::SetupResult::InvalidGraphicsAPI;
                case RT64::Application::SetupResult::GraphicsAPINotFound: return ultramodern::renderer::SetupResult::GraphicsAPINotFound;
                case RT64::Application::SetupResult::GraphicsDeviceNotFound: return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
            }
            return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
        }

        ultramodern::renderer::GraphicsApi mapGraphicsApi(RT64::UserConfiguration::GraphicsAPI api) {
            switch (api) {
                case RT64::UserConfiguration::GraphicsAPI::D3D12: return ultramodern::renderer::GraphicsApi::D3D12;
                case RT64::UserConfiguration::GraphicsAPI::Vulkan: return ultramodern::renderer::GraphicsApi::Vulkan;
                case RT64::UserConfiguration::GraphicsAPI::Metal: return ultramodern::renderer::GraphicsApi::Metal;
                default: return ultramodern::renderer::GraphicsApi::Auto;
            }
        }

        void setApplicationUserConfig(RT64::Application *application, const ultramodern::renderer::GraphicsConfig &config) {
            switch (config.res_option) {
                default:
                case ultramodern::renderer::Resolution::Auto:
                    application->userConfig.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
                    application->userConfig.downsampleMultiplier = 1;
                    break;
                case ultramodern::renderer::Resolution::Original:
                    application->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
                    application->userConfig.resolutionMultiplier = (config.ds_option > 1) ? config.ds_option : 1;
                    application->userConfig.downsampleMultiplier = (config.ds_option > 1) ? config.ds_option : 1;
                    break;
                case ultramodern::renderer::Resolution::Original2x:
                    application->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
                    application->userConfig.resolutionMultiplier = 2.0 * ((config.ds_option > 1) ? config.ds_option : 1);
                    application->userConfig.downsampleMultiplier = (config.ds_option > 1) ? config.ds_option : 1;
                    break;
            }

            switch (config.hr_option) {
                default:
                case ultramodern::renderer::HUDRatioMode::Original:
                    application->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Original;
                    break;
                case ultramodern::renderer::HUDRatioMode::Clamp16x9:
                    application->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Manual;
                    application->userConfig.extAspectTarget = 16.0 / 9.0;
                    break;
                case ultramodern::renderer::HUDRatioMode::Full:
                    application->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Expand;
                    break;
            }

            application->userConfig.aspectRatio = toRt64(config.ar_option);
            application->userConfig.antialiasing = toRt64(config.msaa_option);
            application->userConfig.refreshRate = toRt64(config.rr_option);
            application->userConfig.refreshRateTarget = config.rr_manual_value;
            application->userConfig.internalColorFormat = toRt64(config.hpfb_option);
            application->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
        }
    }

    void SetFrameReadbackEnabled(bool enabled) {
        g_readbackEnabled = enabled;
    }

    void SetScreenUpdateSkipEnabled(bool enabled) {
        sssvnx_runtime_set_screen_update_skip(enabled);
        sssvnx_log("[renderer] stale screen-update skip %s (pending=%d dropped=%d max=%d)",
            enabled ? "enabled" : "disabled",
            sssvnx_runtime_pending_screen_updates(),
            sssvnx_runtime_dropped_screen_updates(),
            sssvnx_runtime_max_pending_screen_updates());
    }

    void SetRenderToRamEnabled(bool enabled) {
        g_renderToRam.store(enabled, std::memory_order_relaxed);
        sssvnx_log("[renderer] diagnostic renderToRAM=%d (production default is 1)", enabled ? 1 : 0);
    }

    void SetSinglePassEnabled(bool enabled) {
        g_singlePass.store(enabled, std::memory_order_relaxed);
        sssvnx_log("[renderer] single-pass candidate requested=%d (applied only for the native-quality configuration)",
            enabled ? 1 : 0);
    }

    void SetIdleWorkEnabled(bool enabled) {
        g_idleWork.store(enabled, std::memory_order_relaxed);
        sssvnx_log("[renderer] RT64 idle GPU work %s", enabled ? "enabled" : "disabled");
    }

    SwitchRT64Context::SwitchRT64Context(uint8_t *rdram_, ultramodern::renderer::WindowHandle windowHandle,
                                         bool developerMode)
        : rdram(rdram_) {        static uint8_t dummyRomHeader[0x40] = {};

        RT64::Application::Core appCore = {};
        appCore.window = (windowHandle.window != nullptr) ? static_cast<NWindow *>(windowHandle.window) : nwindowGetDefault();
        appCore.checkInterrupts = RuntimeCheckInterrupts;
        appCore.HEADER = dummyRomHeader;
        appCore.RDRAM = rdram_;
        appCore.DMEM = g_dmem;
        appCore.IMEM = g_imem;
        appCore.MI_INTR_REG = &g_miIntr;
        appCore.DPC_START_REG = &g_dpcStart;
        appCore.DPC_END_REG = &g_dpcEnd;
        appCore.DPC_CURRENT_REG = &g_dpcCurrent;
        appCore.DPC_STATUS_REG = &g_dpcStatus;
        appCore.DPC_CLOCK_REG = &g_dpcClock;
        appCore.DPC_BUFBUSY_REG = &g_dpcBufBusy;
        appCore.DPC_PIPEBUSY_REG = &g_dpcPipeBusy;
        appCore.DPC_TMEM_REG = &g_dpcTmem;

        // The Runtime owns these registers; the renderer binds to them.
        ultramodern::renderer::ViRegs *vi = ultramodern::renderer::get_vi_regs();
        appCore.VI_STATUS_REG = &vi->VI_STATUS_REG;
        appCore.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG;
        appCore.VI_WIDTH_REG = &vi->VI_WIDTH_REG;
        appCore.VI_INTR_REG = &vi->VI_INTR_REG;
        appCore.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG;
        appCore.VI_TIMING_REG = &vi->VI_TIMING_REG;
        appCore.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG;
        appCore.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
        appCore.VI_LEAP_REG = &vi->VI_LEAP_REG;
        appCore.VI_H_START_REG = &vi->VI_H_START_REG;
        appCore.VI_V_START_REG = &vi->VI_V_START_REG;
        appCore.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
        appCore.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG;
        appCore.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;

        RT64::ApplicationConfiguration appConfig;
        appConfig.detectDataPath = false;
        appConfig.dataPath = kConfigPath;
        appConfig.useConfigurationFile = false;

        sssvnx_log("[renderer] constructing RT64::Application");
        app = std::make_unique<RT64::Application>(appCore, appConfig);
        sssvnx_log("[renderer] RT64::Application constructed; setup begin");

        try {
            const ultramodern::renderer::GraphicsConfig &config = ultramodern::renderer::get_graphics_config();
            setApplicationUserConfig(app.get(), config);
            app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Vulkan;
            app->userConfig.developerMode = developerMode;
            app->userConfig.filtering = RT64::UserConfiguration::Filtering::Nearest;
            // Deterministic baseline: Original scale, Standard colour, no MSAA.
            // Inheriting the runtime config's enum zero values would select
            // Automatic colour instead.
            app->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
            app->userConfig.resolutionMultiplier = 1;
            app->userConfig.downsampleMultiplier = 1;
            app->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;
            app->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Standard;
            app->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
            // Same two RT64 HLE baseline switches the pinned frontend sets for
            // every launch (not user-facing enhancements).
            app->enhancementConfig.f3dex.forceBranch = true;
            app->enhancementConfig.textureLOD.scale = true;

            sssvnx_log("[renderer] create RendererContext window=%p developer=%d api=%d",
                (void *)windowHandle.window, developerMode ? 1 : 0, int(app->userConfig.graphicsAPI));

            // M04 performance recovery III (2026-12-13): fix the renderer mode
            // before Application::setup() starts the workload/present threads.
            // Nothing can change it later. The single-pass candidate is only
            // accepted for the native-quality configuration this project pins;
            // any other configuration keeps the full renderer so a frame can
            // always be produced.
            const bool singlePassRequested = g_singlePass.load(std::memory_order_relaxed);
            const bool singlePassCompatible =
                (app->userConfig.resolution == RT64::UserConfiguration::Resolution::Manual) &&
                (app->userConfig.resolutionMultiplier == 1) &&
                (app->userConfig.downsampleMultiplier == 1) &&
                (app->userConfig.antialiasing == RT64::UserConfiguration::Antialiasing::None) &&
                (app->userConfig.internalColorFormat == RT64::UserConfiguration::InternalColorFormat::Standard) &&
                (app->userConfig.refreshRate == RT64::UserConfiguration::RefreshRate::Original) &&
                !app->userConfig.developerMode;
            const bool singlePass = singlePassRequested && singlePassCompatible;
            if (singlePassRequested && !singlePassCompatible) {
                sssvnx_log("[renderer] single-pass rejected: configuration is not original-scale/no-MSAA/Original-refresh; keeping the full renderer");
            }

            app->userConfig.idleWorkActive = g_idleWork.load(std::memory_order_relaxed);
            g_singlePassEffective.store(singlePass, std::memory_order_relaxed);
            sssvnx_rt64_set_single_pass(singlePass);
            sssvnx_log("[renderer] mode single_pass=%d idle_work=%d high_res_renderer_compiled=%d",
                singlePass ? 1 : 0, app->userConfig.idleWorkActive ? 1 : 0,
                sssvnx_rt64_high_resolution_renderer_compiled());

            sssvnx_log("[renderer] Application::setup begin");
            setup_result = mapSetupResult(app->setup(0));
            chosen_api = mapGraphicsApi(app->chosenGraphicsAPI);
            sssvnx_log("[renderer] Application::setup result=%d api=%d app=%p device=%p swapchain=%p",
                int(setup_result), int(chosen_api), (void *)app.get(), (void *)app->device.get(), (void *)app->swapChain.get());

            if (setup_result != ultramodern::renderer::SetupResult::Success) {
                sssvnx_stage_failure("renderer-setup");
                app->end();
                app.reset();
                return;
            }

            // M04 controlled diagnostic. The default is the production RT64
            // default (true); --perf-render-to-ram=off suppresses the
            // synchronous native framebuffer render/copy for the diagnostic.
            app->emulatorConfig.framebuffer.renderToRAM = g_renderToRam.load(std::memory_order_relaxed);
            app->updateEmulatorConfig();
            sssvnx_log("[renderer] effective renderToRAM=%d",
                app->emulatorConfig.framebuffer.renderToRAM ? 1 : 0);

            if (singlePass) {
                // Present the guest-visible RDRAM framebuffer through RT64's
                // existing viewRDRAM path. Set once, before any display list is
                // submitted; the workload renderer is already disabled.
                app->presentQueue->viewRDRAM.store(true, std::memory_order_relaxed);
                sssvnx_log("[renderer] single-pass active viewRDRAM=%d high_res_renderer_compiled=%d renderToRAM=%d",
                    app->presentQueue->viewRDRAM.load(std::memory_order_relaxed) ? 1 : 0,
                    sssvnx_rt64_high_resolution_renderer_compiled(),
                    app->emulatorConfig.framebuffer.renderToRAM ? 1 : 0);
            }

            app->setFullScreen(true);

            g_captureWidth = 1280;
            g_captureHeight = 720;
            if (g_readbackEnabled) {
                captureBuffer = app->device->createBuffer(
                    plume::RenderBufferDesc::ReadbackBuffer(uint64_t(g_captureWidth) * g_captureHeight * 4));
            }
            if (captureBuffer != nullptr) {
                g_captureBuffer = captureBuffer.get();
                RT64::SetRenderHooks(nullptr, CaptureHook, nullptr);
                sssvnx_log("[renderer] frame-attempt readback buffer ready (%ux%u)",
                    g_captureWidth, g_captureHeight);
            }
            else {
                sssvnx_log("[renderer] frame-attempt readback buffer unavailable/disabled");
            }

            sssvnx_stage("renderer-ready");
        }
        catch (...) {
            // Application::~Application is empty; the documented teardown order
            // is Application::end(). Keep the partially initialized renderer
            // from being destroyed in reverse member order.
            if (app != nullptr) {
                app->end();
                app.reset();
            }
            throw;
        }
    }

    SwitchRT64Context::~SwitchRT64Context() {
        shutdown();
    }

    bool SwitchRT64Context::valid() {
        return app != nullptr;
    }

    ultramodern::renderer::SetupResult SwitchRT64Context::get_setup_result() const {
        return setup_result;
    }

    ultramodern::renderer::GraphicsApi SwitchRT64Context::get_chosen_api() const {
        return chosen_api;
    }

    bool SwitchRT64Context::update_config(const ultramodern::renderer::GraphicsConfig &old_config,
                                          const ultramodern::renderer::GraphicsConfig &new_config) {
        if (old_config == new_config) {
            return false;
        }
        if (app == nullptr) {
            return false;
        }

        setApplicationUserConfig(app.get(), new_config);
        const bool resolutionChanged = new_config.res_option != old_config.res_option;
        const bool aspectChanged = new_config.ar_option != old_config.ar_option;
        const bool downsampleChanged = new_config.ds_option != old_config.ds_option;
        const bool msaaChanged = new_config.msaa_option != old_config.msaa_option;
        app->updateUserConfig(resolutionChanged || aspectChanged || downsampleChanged || msaaChanged);
        if (msaaChanged) {
            app->updateMultisampling();
        }
        return true;
    }

    void SwitchRT64Context::enable_instant_present() {
        if (app == nullptr) {
            return;
        }
        app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly;
        app->updateEnhancementConfig();
    }

    void SwitchRT64Context::send_dl(const OSTask *task) {
        const uint64_t perfStartNs = PerfNowNs();
        static bool placementLogged = false;
        if (!placementLogged) {
            placementLogged = true;
            sssvnx_log_thread_placement("gfx");
        }
        if ((app == nullptr) || (task == nullptr)) {
            taskFailures++;
            g_perf.taskFailures.fetch_add(1, std::memory_order_relaxed);
            sssvnx_stage_failure("send-dl-without-app-or-task");
            sssvnx_log("[renderer] FAIL: send_dl without app or task");
            PerfPublish(app.get(), false);
            return;
        }

        // The first few tasks keep the full identity log; after that the
        // per-second [perf] line carries the counts. Per-task logging on the
        // nxlink stream and an unbuffered SD file was 42k lines in a 29 min run
        // (run m04-title-play-20261212-1) and is not needed at steady state.
        static std::atomic<uint32_t> detailSends{0};
        static std::atomic<uint32_t> detailMisses{0};
        const bool detail = detailSends.fetch_add(1, std::memory_order_relaxed) < 4;
        auto finish = [&](bool ok) {
            if (!ok) {
                taskFailures++;
                g_perf.taskFailures.fetch_add(1, std::memory_order_relaxed);
            }
            PerfRecordDuration(g_perf.dlNs, g_perf.dlCount, g_perf.dlMaxNs,
                               PerfNowNs() - perfStartNs);
            PerfPublish(app.get(), false);
        };

#ifdef SSSVNX_T06_TRACE
        sssvnx_t06_set_phase("display-list");
#endif
        static std::atomic<bool> first_task{true};
        if (first_task.exchange(false)) {
            sssvnx_stage("first-send-dl");
            g_captureRecorded.store(false, std::memory_order_release);
            g_captureCopied.store(false, std::memory_order_release);
            g_captureArmed.store((g_captureBuffer != nullptr), std::memory_order_release);
        }

        const uint32_t ucode = uint32_t(task->t.ucode & 0x3FFFFFF);
        const uint32_t ucodeData = uint32_t(task->t.ucode_data & 0x3FFFFFF);
        const uint32_t dataPointer = uint32_t(task->t.data_ptr & 0x3FFFFFF);
        if (detail) {
            sssvnx_log("[renderer] send_dl type=%u ucode=%08X ucode_data=%08X data=%08X size=%u cached=%08X/%08X gbi=%p",
                uint32_t(task->t.type), ucode, ucodeData, dataPointer, uint32_t(task->t.data_size),
                app->interpreter->UCode.textAddress, app->interpreter->UCode.dataAddress, (void *)app->interpreter->hleGBI);
        }

        if ((dataPointer >= 0x800000U) ||
            (uint32_t(task->t.data_size) > 0x800000U) ||
            (dataPointer + uint32_t(task->t.data_size) > 0x800000U)) {
            sssvnx_stage_failure("display-list-outside-rdram");
            sssvnx_log("[renderer] FAIL: display list outside 8 MiB RDRAM data=%08X size=%u",
                dataPointer, uint32_t(task->t.data_size));
            finish(false);
            return;
        }

        if ((ucode >= 0x800000U) || (ucodeData >= 0x800000U)) {
            sssvnx_stage_failure("ucode-outside-rdram");
            sssvnx_log("[renderer] FAIL: ucode outside 8 MiB RDRAM text=%08X data=%08X",
                ucode, ucodeData);
            finish(false);
            return;
        }

        RT64::GBI *detected = app->interpreter->gbiManager.getGBIForUCode(
            app->core.RDRAM, ucode, ucodeData);
        if (detected != nullptr) {
            g_perf.ucodeHits.fetch_add(1, std::memory_order_relaxed);
        }
        else {
            g_perf.ucodeMisses.fetch_add(1, std::memory_order_relaxed);
        }
        if (detail || ((detected == nullptr) &&
                       (detailMisses.fetch_add(1, std::memory_order_relaxed) < 4))) {
            sssvnx_log("[renderer] ucode detection=%s detected_id=%d",
                detected != nullptr ? "hit" : "miss",
                detected != nullptr ? int(detected->ucode) : -1);
        }

        if (task->t.type == M_GFXTASK) {
            if (detected == nullptr) {
                UnknownGBIFallback fallback = GetUnknownGbiFallback(rdram, task);
                if (fallback == UnknownGBIFallback::None) {
                    // SSSV's desktop frontend defaults the Unknown ucode path
                    // to F3DEX; preserve that game-specific policy.
                    fallback = UnknownGBIFallback::F3DEX;
                }
                if (static_cast<uint32_t>(fallback) != activeFallback) {
                    ApplyUnknownGbiFallback(app.get(), fallback);
                    activeFallback = static_cast<uint32_t>(fallback);
                    sssvnx_log("[ucode] unknown-ucode fallback prepared -> %s (miss path)",
                        FallbackName(fallback));
                }
            }
            else if (detail) {
                sssvnx_log("[ucode] hash hit id=%d; unknown fallback slot not used",
                    int(detected->ucode));
            }
        }

        const uint64_t rspResetStartNs = PerfNowNs();
        app->state->rsp->reset();
        const uint64_t ucodeStartNs = PerfNowNs();
        app->interpreter->loadUCodeGBI(ucode, ucodeData, true);
        const uint64_t pdlStartNs = PerfNowNs();
        g_perf.rspResetNs.fetch_add(ucodeStartNs - rspResetStartNs, std::memory_order_relaxed);
        g_perf.ucodeLoadNs.fetch_add(pdlStartNs - ucodeStartNs, std::memory_order_relaxed);
        g_perf.adapterN.fetch_add(1, std::memory_order_relaxed);
        if (app->interpreter->hleGBI == nullptr) {
            sssvnx_stage_failure("microcode-not-found");
            sssvnx_log("[renderer] FAIL: microcode selection produced no HLE GBI");
            finish(false);
            return;
        }

        app->processDisplayLists(app->core.RDRAM, dataPointer, 0, true);
        g_perf.appPdlNs.fetch_add(PerfNowNs() - pdlStartNs, std::memory_order_relaxed);
        g_perf.appPdlN.fetch_add(1, std::memory_order_relaxed);
        finish(true);
    }

    void SwitchRT64Context::send_dummy_workload(uint32_t fb_address) {
        // The pinned desktop frontend fills a 320x240 RGBA16 dummy framebuffer
        // here. On Horizon/NVK that fill creates overlapping 241-row
        // framebuffers at 0x700000/0x725800 and drives the framebuffer
        // upload/present path before the game owns the VI; the first game VI
        // update then ends in VK_ERROR_DEVICE_LOST. The reference Switch port
        // leaves this empty (RaceWave46-Switch, switch-port d55ef4b,
        // src/rt64_renderer.cpp RT64Context::send_dummy_workload). The
        // Runtime's dummy VI still presents the RDRAM snapshot, and the real
        // game VI/framebuffer path is unaffected. Keep this empty unless a
        // verified Switch framebuffer-fill path replaces it.
        (void)fb_address;
    }

    void SwitchRT64Context::update_screen() {
        if (app == nullptr) {
            return;
        }
        const uint64_t perfStartNs = PerfNowNs();
        static int screenLogs = 0;
        if (screenLogs < 5) {
            ultramodern::renderer::ViRegs *vi = ultramodern::renderer::get_vi_regs();
            sssvnx_log("[renderer] update_screen #%d origin=%08X width=%u status=%08X hstart=%08X vstart=%08X",
                screenLogs++, vi->VI_ORIGIN_REG, vi->VI_WIDTH_REG, vi->VI_STATUS_REG,
                vi->VI_H_START_REG, vi->VI_V_START_REG);
        }
        app->updateScreen();

#ifdef SSSVNX_T06_TRACE
        {
            static int t06Snapshots = 0;
            if ((t06Snapshots < 8) && sssvnx_t06_log_enabled(SSSVNX_T06_LOG_SNAP)) {
                T06TraceStats stats = {};
                sssvnx_t06_snapshot(&stats);
                sssvnx_log("[trace] after-update submit=%u fail=%u lost=%u acquire=%u/%u present=%u/%u lost=%u vi=%u work=%llu",
                    stats.submitCalls, stats.submitFailures, stats.submitDeviceLost,
                    stats.acquireCalls, stats.acquireSuccess, stats.presentCalls,
                    stats.presentSuccess, stats.presentDeviceLost, stats.viUpdates,
                    static_cast<unsigned long long>(app->state->workloadId));
                t06Snapshots++;
            }
        }
#endif

        PerfRecordDuration(g_perf.screenNs, g_perf.screenCount, g_perf.screenMaxNs,
                           PerfNowNs() - perfStartNs);
        PerfPublish(app.get(), false);
    }

    void SwitchRT64Context::shutdown() {
        if (app != nullptr) {
            PerfPublish(app.get(), true);
            sssvnx_log("[renderer] shutdown begin app=%p", (void *)app.get());
#ifdef SSSVNX_T06_TRACE
            T06TraceStats stats = {};
            sssvnx_t06_snapshot(&stats);
            sssvnx_log("[trace] shutdown submit=%u fail=%u lost=%u acquire=%u/%u present=%u/%u/%u/%u/%u/%u last=0x%08X/0x%08X/0x%08X swap=%u/%u/%u vi=%u",
                stats.submitCalls, stats.submitFailures, stats.submitDeviceLost,
                stats.acquireCalls, stats.acquireSuccess,
                stats.presentCalls, stats.presentSuccess, stats.presentSuboptimal,
                stats.presentOutOfDate, stats.presentDeviceLost, stats.presentOther,
                uint32_t(stats.lastSubmitResult), uint32_t(stats.lastAcquireResult),
                uint32_t(stats.lastPresentResult),
                stats.swapchainCreates, stats.swapchainRecreates, stats.swapchainDestroys,
                stats.viUpdates);
#endif
            RT64::SetRenderHooks(nullptr, nullptr, nullptr);
            app->end();
            // The present thread is joined by end(); the readback buffer is
            // diagnostic-only and off by default. Do not destroy it after
            // Application::end(): end() destroys the device/allocator and
            // ~VulkanBuffer would use a dangling device pointer. Leak it until
            // process exit instead (the process is already shutting down).
            if (captureBuffer != nullptr) {
                (void)captureBuffer.release();
            }
            app.reset();
            sssvnx_log("[renderer] shutdown end");
        }
    }

    uint32_t SwitchRT64Context::get_display_framerate() const {
        if ((app == nullptr) || (app->presentQueue == nullptr)) {
            return 60;
        }
        return app->presentQueue->ext.sharedResources->swapChainRate;
    }

    float SwitchRT64Context::get_resolution_scale() const {
        constexpr int ReferenceHeight = 240;
        if ((app == nullptr) || (app->sharedQueueResources == nullptr)) {
            return 1.0f;
        }
        switch (app->userConfig.resolution) {
            case RT64::UserConfiguration::Resolution::WindowIntegerScale:
                if (app->sharedQueueResources->swapChainHeight > 0) {
                    return std::max(float((app->sharedQueueResources->swapChainHeight + ReferenceHeight - 1) / ReferenceHeight), 1.0f);
                }
                return 1.0f;
            case RT64::UserConfiguration::Resolution::Manual:
                return float(app->userConfig.resolutionMultiplier);
            case RT64::UserConfiguration::Resolution::Original:
            default:
                return 1.0f;
        }
    }
}
