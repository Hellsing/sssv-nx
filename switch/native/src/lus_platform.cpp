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
 * STATUS: NOT COMPILED on this host. libultraship-nx's Switch build requires
 * switch-sdl2, which is not installed (see docs/m04a/native-source-route.md).
 * This file exists so the production target has a single, reviewable engine
 * boot site; it is verified by the first build after the dependency gate.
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
#include <fast/Fast3dWindow.h>
#include <libultraship/controller/controldeck/ControlDeck.h>

extern "C" {
#include "platform.h"
}

namespace {
std::shared_ptr<Ship::Context> g_context;
}

extern "C" int sssv_native_lus_init(void) {
    if (g_context != nullptr) {
        return 0;
    }

    Ship::Context* raw = Ship::Context::CreateUninitializedInstance(
        "SSSV native", "sssv", "sssv-native.json");
    if (raw == nullptr) {
        return 1;
    }

    if (!raw->InitLogging() || !raw->InitConfiguration() || !raw->InitConsoleVariables()) {
        return 1;
    }

    /* No Controller Pak; ports 1-3 stay unassigned. The button vector is empty
       until the SSSV ControlDeck binding (Plus = N64 Start, Minus+ZR exit) is
       ported from the Legacy input contract in D-53. */
    auto controlDeck = std::make_shared<LUS::ControlDeck>(std::vector<CONTROLLERBUTTONS_T>{});
    if (!raw->InitControlDeck(controlDeck)) {
        return 1;
    }

    /* Archives are produced from the user's own US 1.0 ROM by the N04 asset
       pipeline; none are loaded at this checkpoint. */
    if (!raw->InitResourceManager({}, {}, 2, true)) {
        return 1;
    }

    if (!raw->InitConsole()) {
        return 1;
    }

    auto window = std::make_shared<Fast::Fast3dWindow>();
    if (!raw->InitWindow(window)) {
        return 1;
    }

    if (!raw->InitAudio({})) {
        return 1;
    }

    if (!raw->InitEventSystem()) {
        return 1;
    }

    g_context = std::shared_ptr<Ship::Context>(raw, [](Ship::Context*) { Ship::Context::DestroyInstance(); });

    printf("SSSV_NATIVE_ENGINE context=ready backend=deko3d\n");
    fflush(stdout);
    return 0;
}

extern "C" void sssv_native_lus_shutdown(void) {
    if (g_context != nullptr) {
        g_context.reset();
        Ship::Context::DestroyInstance();
    }
}
