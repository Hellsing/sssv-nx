// SSSVRecomp-NX 2026-12-11 (T05b) — Switch Runtime/RendererContext adapter.
//
// Adapted from the pinned frontend implementation at
// lib/RecompFrontend/recompui/src/renderer/rt64_render_context.cpp, with the
// RecompUI/CellenseresSDK layers removed. The contract exercised here is the
// N64ModernRuntime one: `renderer::create_render_context` returns this object,
// and `events.cpp` calls `send_dl`, `update_screen` and `shutdown` on the
// graphics thread.

#include "runtime_adapter.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>

#include "gbi/rt64_gbi_f3dex.h"
#include "gbi/rt64_gbi_rdp.h"
#include "hle/rt64_application.h"
#include "hle/rt64_interpreter.h"
#include "render/rt64_raster_shader_cache.h"
#include "shared/rt64_f3d_defines.h"

// After the RT64 headers: switch.h pulls sys/select.h, which would shadow
// hlslpp's select in shared/rt64_hlsl.h.
#include <switch.h>

#include "ultramodern/config.hpp"
#include "ultramodern/ultramodern.hpp"

extern "C" void sssvnx_log(const char *format, ...);

namespace sssvnx {
    namespace {
        uint8_t g_dmem[0x1000];
        uint8_t g_imem[0x1000];
        std::atomic<uint32_t> g_checkInterruptCalls{0};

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

        // Upstream RT64Context also passes a no-op here. Completion in the real
        // Runtime contract is delivered by events.cpp around send_dl, not by
        // this poll. The call count only proves the pointer is invoked.
        void RuntimeCheckInterrupts() {
            g_checkInterruptCalls.fetch_add(1, std::memory_order_acq_rel);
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

    SwitchRT64Context::SwitchRT64Context(uint8_t *rdram_, ultramodern::renderer::WindowHandle windowHandle,
                                         bool developerMode, const RuntimeAdapterOptions &options)
        : rdram(rdram_), requestedUnsupportedApi(options.forceUnsupportedApi) {
        static uint8_t dummyRomHeader[0x40] = {};
        creationThreadId = uint64_t(std::hash<std::thread::id>{}(std::this_thread::get_id()));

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

        // The Runtime owns these registers; the renderer binds to them. This is
        // the same binding the pinned frontend uses.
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
        appConfig.dataPath = "sdmc:/sssvnx-t05b";
        appConfig.useConfigurationFile = false;

        app = std::make_unique<RT64::Application>(appCore, appConfig);

        const ultramodern::renderer::GraphicsConfig &config = ultramodern::renderer::get_graphics_config();
        setApplicationUserConfig(app.get(), config);
        app->userConfig.graphicsAPI = options.forceUnsupportedApi
            ? RT64::UserConfiguration::GraphicsAPI::D3D12
            : RT64::UserConfiguration::GraphicsAPI::Vulkan;
        app->userConfig.developerMode = developerMode;
        app->userConfig.filtering = RT64::UserConfiguration::Filtering::Nearest;
        // Deterministic baseline matching the direct fixture: Original scale,
        // Standard colour, no MSAA. Inheriting the runtime config's enum zero
        // values would select Automatic colour instead.
        app->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
        app->userConfig.resolutionMultiplier = 1;
        app->userConfig.downsampleMultiplier = 1;
        app->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;
        app->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Standard;
        app->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
        app->enhancementConfig.f3dex.forceBranch = true;
        app->enhancementConfig.textureLOD.scale = true;

        sssvnx_log("[runtime] create RendererContext window=%p developer=%d api=%d", (void *)windowHandle.window,
            developerMode ? 1 : 0, int(app->userConfig.graphicsAPI));

        setup_result = mapSetupResult(app->setup(0));
        chosen_api = mapGraphicsApi(app->chosenGraphicsAPI);
        sssvnx_log("[runtime] Application::setup result=%d api=%d app=%p device=%p swapchain=%p",
            int(setup_result), int(chosen_api), (void *)app.get(), (void *)app->device.get(), (void *)app->swapChain.get());

        if (setup_result != ultramodern::renderer::SetupResult::Success) {
            app->end();
            app.reset();
            return;
        }

        app->setFullScreen(true);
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
        if ((app == nullptr) || (task == nullptr)) {
            sssvnx_log("[runtime] FAIL: send_dl without app or task");
            return;
        }

        const uint32_t ucode = uint32_t(task->t.ucode & 0x3FFFFFF);
        const uint32_t ucodeData = uint32_t(task->t.ucode_data & 0x3FFFFFF);
        const uint32_t dataPointer = uint32_t(task->t.data_ptr & 0x3FFFFFF);
        sssvnx_log("[runtime] send_dl type=%u ucode=%08X ucode_data=%08X data=%08X size=%u cached=%08X/%08X gbi=%p",
            uint32_t(task->t.type), ucode, ucodeData, dataPointer, uint32_t(task->t.data_size),
            app->interpreter->UCode.textAddress, app->interpreter->UCode.dataAddress, (void *)app->interpreter->hleGBI);

        app->state->rsp->reset();
        app->interpreter->loadUCodeGBI(ucode, ucodeData, true);
        if (app->interpreter->hleGBI == nullptr) {
            sssvnx_log("[runtime] FAIL: microcode selection produced no HLE GBI");
            fixtureTaskFailures++;
            return;
        }

        app->processDisplayLists(app->core.RDRAM, dataPointer, 0, true);
    }

    void SwitchRT64Context::send_dummy_workload(uint32_t fb_address) {
        if (app == nullptr) {
            return;
        }
        app->state->listProcessBegin();
        app->state->rdp->setColorImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, fb_address);
        app->state->rdp->setOtherMode(0x382C30, 0);
        app->state->rdp->fillRect(0, 0, 320 << 2, 240 << 2);
        app->state->fullSync();
        app->state->listProcessEnd();
    }

    void SwitchRT64Context::update_screen() {
        if (app == nullptr) {
            return;
        }
        app->updateScreen();
    }

    void SwitchRT64Context::shutdown() {
        if (app != nullptr) {
            sssvnx_log("[runtime] shutdown begin app=%p", (void *)app.get());
            app->end();
            app.reset();
            sssvnx_log("[runtime] shutdown end");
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

    RT64::Application *SwitchRT64Context::FixtureApplication() {
        return app.get();
    }

    uint32_t SwitchRT64Context::FixtureCheckInterruptCalls() const {
        return g_checkInterruptCalls.load(std::memory_order_acquire);
    }

    uint32_t SwitchRT64Context::FixtureTaskFailures() const {
        return fixtureTaskFailures;
    }

    uint64_t SwitchRT64Context::FixtureCreationThreadId() const {
        return creationThreadId;
    }
}
