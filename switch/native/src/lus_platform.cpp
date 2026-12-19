/*
 * libultraship-nx platform boot for the SSSV native route.
 *
 * Compiled only when SSSVNX_WITH_LIBULTRASHIP is defined. The staged init
 * mirrors the pinned Shipwright-NX reference (soh/soh/OTRGlobals.cpp at
 * ac8b23a: CreateUninitializedInstance, then configuration, CVars, resource
 * manager, ControlDeck, console, window, audio, events). SSSV bindings for the
 * controller layout, archive paths and audio settings are added as the game
 * pieces land; defaults are used where no binding exists yet.
 *
 * Logging ownership (M04A N08): platform_switch.c is the single owner of
 * socketInitializeDefault() and nxlinkStdio(). Do not call
 * Ship::Switch::Init(PreInitPhase) here; its StartNetLog() would create a
 * second logging owner. PostInitPhase is still invoked internally by
 * GfxWindowBackendSDL2::Init during InitWindow().
 *
 * Each Init* call has its own durable enter/return checkpoint so a hardware
 * hang localizes to a specific libultraship step without nxlink.
 */

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

/* libultraship's libultra/types.h typedefs s64/u64 as long long, while libnx's
   switch/types.h typedefs them as int64_t/uint64_t (long on LP64). Including
   both conflicts, and this file needs nothing from libnx, so it does not
   include <switch.h>. */
#include <libultraship/libultraship.h>
#include <ship/Context.h>
#include <spdlog/spdlog.h>
#include <fast/Fast3dWindow.h>
#include <libultraship/controller/controldeck/ControlDeck.h>

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "lus_diag_bridge.h"
#endif
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
#include "audio_bridge.h"
#endif
#include "sssv_gui.h"

extern "C" {
#include "platform.h"
#include "startup_diag.h"
}

namespace {
std::shared_ptr<Ship::Context> g_context;
int g_init_ok = 0;

template <typename Fn>
bool Step(SssvDiagCheckpoint enter, SssvDiagCheckpoint leave, Fn&& fn) {
    sssv_diag_record(enter, 0, 0);
    const bool ok = fn();
    sssv_diag_record(leave, ok ? 1 : 0, 0);
    return ok;
}

int FailInit(void) {
    sssv_diag_record(SSSV_DIAG_LUS_INIT_RETURN, 1, 0);
    return 1;
}
}  // namespace

extern "C" int sssv_native_lus_init(void) {
    sssv_diag_record(SSSV_DIAG_LUS_INIT_ENTER, 0, 0);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_native_lus_diag_register();
#endif
    if (g_context != nullptr) {
        sssv_diag_record(SSSV_DIAG_LUS_INIT_RETURN, g_init_ok ? 0 : 1, 0);
        return g_init_ok ? 0 : 1;
    }
    g_init_ok = 0;

    Ship::Context* raw = Ship::Context::CreateUninitializedInstance(
        "SSSV native", "sssv", "sssv-native.json");
    sssv_diag_record(SSSV_DIAG_LUS_CONTEXT_RETURN, raw != nullptr ? 1 : 0, 0);
    if (raw == nullptr) {
        return FailInit();
    }
    /* Own the context from the first allocation so a partial Init* failure
       destroys the staged subsystems during the normal shutdown path. */
    g_context = std::shared_ptr<Ship::Context>(raw, [](Ship::Context*) { Ship::Context::DestroyInstance(); });

    if (!Step(SSSV_DIAG_LUS_LOG_ENTER, SSSV_DIAG_LUS_LOG_RETURN, [raw] {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            /* Diagnostic artifact: the release logger defaults to warn.
               Expose libultraship INFO milestones (deko3d renderer/uam
               readiness and shader compile timings) on nxlink; production
               builds keep the pinned default. */
            return raw->InitLogging(spdlog::level::info, spdlog::level::info);
#else
            return raw->InitLogging();
#endif
        })) {
        return FailInit();
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    std::printf("SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1\n");
    std::fflush(stdout);
#endif

    if (!Step(SSSV_DIAG_LUS_CONFIG_ENTER, SSSV_DIAG_LUS_CONFIG_RETURN,
              [raw] { return raw->InitConfiguration(); })) {
        return FailInit();
    }

    if (!Step(SSSV_DIAG_LUS_CVARS_ENTER, SSSV_DIAG_LUS_CVARS_RETURN,
              [raw] { return raw->InitConsoleVariables(); })) {
        return FailInit();
    }

    /* No Controller Pak; ports 1-3 stay unassigned. The button vector is empty
       until the SSSV ControlDeck binding (Plus = N64 Start, Minus+ZR exit) is
       ported from the Legacy input contract in D-53. */
    if (!Step(SSSV_DIAG_LUS_CONTROLDECK_ENTER, SSSV_DIAG_LUS_CONTROLDECK_RETURN, [raw] {
            auto controlDeck = std::make_shared<LUS::ControlDeck>(
                std::vector<CONTROLLERBUTTONS_T>{});
            return raw->InitControlDeck(controlDeck);
        })) {
        return FailInit();
    }

    /* Archives are produced from the user's own US 1.0 ROM by the N04 asset
       pipeline; none are loaded at this checkpoint. Note the pinned Context
       expands an empty list to "."/"./mods" FolderArchives, which is why this
       step has its own durable checkpoint. */
    if (!Step(SSSV_DIAG_LUS_RESOURCE_ENTER, SSSV_DIAG_LUS_RESOURCE_RETURN,
              [raw] { return raw->InitResourceManager({}, {}, 2, true); })) {
        return FailInit();
    }

    if (!Step(SSSV_DIAG_LUS_CONSOLE_ENTER, SSSV_DIAG_LUS_CONSOLE_RETURN,
              [raw] { return raw->InitConsole(); })) {
        return FailInit();
    }

    if (!Step(SSSV_DIAG_LUS_WINDOW_ENTER, SSSV_DIAG_LUS_WINDOW_RETURN, [raw] {
            auto window = std::make_shared<Fast::Fast3dWindow>();
            return raw->InitWindow(window);
        })) {
        return FailInit();
    }

    if (!Step(SSSV_DIAG_LUS_AUDIO_ENTER, SSSV_DIAG_LUS_AUDIO_RETURN, [raw] {
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
            /* Match the original 32000 Hz stereo S16 AI output contract so no
               resampling is needed; the SDK still uses its SDL backend. */
            Ship::AudioSettings settings;
            settings.SampleRate = 32000;
            settings.SampleLength = 1024;
            settings.DesiredBuffered = 3200;
            settings.ChannelSetting = audioStereo;
            const bool ok = raw->InitAudio(settings);
            if (ok) {
                sssv_native_audio_bridge_init();
                std::printf("SSSV_NATIVE_AUDIO_CONFIG requested_rate=32000 "
                            "sample_length=1024 desired_buffered=3200 channels=2\n");
                std::fflush(stdout);
            }
            return ok;
#else
            return raw->InitAudio({});
#endif
        })) {
        return FailInit();
    }

    if (!Step(SSSV_DIAG_LUS_EVENTS_ENTER, SSSV_DIAG_LUS_EVENTS_RETURN,
              [raw] { return raw->InitEventSystem(); })) {
        return FailInit();
    }

    printf("SSSV_NATIVE_ENGINE context=ready backend=deko3d\n");
    fflush(stdout);
    g_init_ok = 1;
    sssv_diag_record(SSSV_DIAG_LUS_INIT_RETURN, 0, 0);
    return 0;
}

extern "C" int sssv_native_lus_running(void) {
    if (g_context == nullptr) {
        return 1;
    }
    auto window = g_context->GetWindow();
    if (window == nullptr) {
        return 1;
    }
    /* SDL's Switch video backend calls appletMainLoop() (SWITCH_PumpEvents)
       and pushes SDL_QUIT on exit requests; the SDK applet hook and SDL
       backend update Window::IsRunning(). Do not poll the applet service a
       second time here. */
    return window->IsRunning() ? 1 : 0;
}

extern "C" void sssv_native_lus_shutdown(void) {
    sssv_diag_record(SSSV_DIAG_LUS_SHUTDOWN_ENTER, 0, 0);
    sssv_gui_shutdown();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_native_lus_diag_unregister();
#endif
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
    sssv_native_audio_bridge_shutdown();
#endif
    if (g_context != nullptr) {
        g_context.reset();
    }
    g_init_ok = 0;
    sssv_diag_record(SSSV_DIAG_LUS_SHUTDOWN_RETURN, 0, 0);
}
