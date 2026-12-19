#include "../src/controller_bridge.h"

#include <cstdio>
#include <cstring>
#include <memory>

#include <libultraship/controller/controldeck/ControlDeck.h>
#include <ship/Context.h>

extern "C" int sssv_native_input_preinit(void);

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

LUS::FakeLusState g_fake;
std::shared_ptr<LUS::ControlDeck> g_deck;
Ship::Context g_context;
int g_exit_combo_held = 0;
int g_toggle_calls = 0;
int g_game_input_allowed = 1;

}  // namespace

extern "C" int sssv_native_platform_exit_combo_held(void) {
    return g_exit_combo_held;
}

extern "C" void SDL_PumpEvents(void) {
    ++g_fake.sdl_pump_calls;
}

extern "C" uint8_t SDL_GameControllerGetButton(SDL_GameController* gamecontroller, int button) {
    if (gamecontroller == nullptr) {
        return 0;
    }
    if (button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
        return static_cast<uint8_t>(g_fake.raw_right_stick != 0);
    }
    if (button == SDL_CONTROLLER_BUTTON_LEFTSTICK) {
        return static_cast<uint8_t>(g_fake.raw_left_stick != 0);
    }
    return 0;
}

extern "C" int sssv_gui_request_toggle(void) {
    ++g_toggle_calls;
    return 0;
}

extern "C" int sssv_gui_game_input_allowed(void) {
    return g_game_input_allowed;
}

extern "C" int sssv_gui_gameplay_active(void) {
    return g_game_input_allowed;
}

extern "C" int sssv_gui_menu_visible(void) {
    return 0;
}

extern "C" void sssv_gui_show_progress(const char*, uint32_t, uint32_t, const char*) {}
extern "C" void sssv_gui_show_no_rom(const char*) {}
extern "C" void sssv_gui_show_error(const char*) {}
extern "C" void sssv_gui_begin_gameplay(void) {}
extern "C" int sssv_gui_startup_action(void) { return 0; }
extern "C" void sssv_gui_clear_startup_action(void) {}
extern "C" void sssv_gui_set_game_data(const char*, const char*, const char*, const char*, uint32_t, uint32_t, uint64_t, int, int, int) {}
extern "C" int sssv_gui_init(void) { return 0; }
extern "C" void sssv_gui_shutdown(void) {}
extern "C" int sssv_gui_tick(void) { return 0; }
extern "C" void sssv_gui_apply_audio_settings(void) {}
extern "C" int sssv_gui_take_rebuild_request(int) { return 0; }

namespace LUS {

std::unordered_map<int32_t, SDL_GameController*>
FakePhysicalDeviceManager::GetConnectedSDLGamepadsForPort(uint8_t port) {
    std::unordered_map<int32_t, SDL_GameController*> result;
    if (port == 0 && (FakeLus().connected_mask & 1u) != 0) {
        result[0] = reinterpret_cast<SDL_GameController*>(1);
    }
    return result;
}

std::shared_ptr<FakePhysicalDeviceManager> ControlDeck::GetConnectedPhysicalDeviceManager() {
    return std::make_shared<FakePhysicalDeviceManager>();
}

std::shared_ptr<Ship::GlobalSDLDeviceSettings> ControlDeck::GetGlobalSDLDeviceSettings() {
    return std::make_shared<Ship::GlobalSDLDeviceSettings>();
}

}  // namespace LUS

namespace Ship {
int32_t GlobalSDLDeviceSettings::GetStickAxisThresholdPercentage() {
    return LUS::FakeLus().stick_threshold;
}
}  // namespace Ship

namespace LUS {

FakeLusState& FakeLus() {
    return g_fake;
}

void ControlDeck::Init(uint8_t* controllerBits) {
    ++FakeLus().init_calls;
    FakeLus().bits = controllerBits;
    if (controllerBits != nullptr) {
        *controllerBits |= 1u << 0;
    }
}

void ControlDeck::WriteToPad(void* pad) {
    ++FakeLus().write_calls;
    auto* pads = static_cast<OSContPad*>(pad);
    for (int i = 0; i < 4; ++i) {
        std::memset(&pads[i], 0, sizeof(pads[i]));
        pads[i].button = FakeLus().pad_button;
        pads[i].stick_x = FakeLus().pad_stick_x;
        pads[i].stick_y = FakeLus().pad_stick_y;
        pads[i].err_no = FakeLus().pad_err;
    }
}

std::shared_ptr<int> ControlDeck::GetControllerByPort(uint8_t port) {
    ++FakeLus().port_calls;
    if ((FakeLus().connected_mask & (1u << port)) == 0) {
        return nullptr;
    }
    return std::make_shared<int>(0);
}

}  // namespace LUS

namespace Ship {

Context* Context::GetRawInstance() {
    return &g_context;
}

std::shared_ptr<LUS::ControlDeck> Context::GetControlDeck() {
    return g_deck;
}

}  // namespace Ship

int main() {
    g_deck = std::make_shared<LUS::ControlDeck>();

    /* Host-side init (main thread) has not run yet. The game-thread
       osContInit path must fail closed and must not mutate libultraship's
       ControlDeck / ConsoleVariables while the main pump is active. */
    uint8_t mask = 0xAA;
    Check(sssv_native_input_init(&mask) == -1,
          "guest input_init fails before main-thread preinit");
    Check(mask == 0, "failed guest input_init clears the connected mask");
    Check(g_fake.init_calls == 0 && g_fake.port_calls == 0 && g_fake.write_calls == 0,
          "guest input_init does not touch the LUS ControlDeck before preinit");

    sssv_native_input_pump();
    Check(g_fake.write_calls == 0, "input_pump is a no-op before preinit");

    /* A missing ControlDeck makes preinit fail closed without marking the
       bridge ready, so the game cannot silently continue with zero input. */
    g_deck.reset();
    Check(sssv_native_input_preinit() == -1,
          "input_preinit fails closed when no ControlDeck exists");
    Check(g_fake.init_calls == 0 && g_fake.port_calls == 0,
          "failed preinit does not mutate LUS state");
    Check(sssv_native_input_init(&mask) == -1,
          "guest input_init still fails after a failed preinit");
    g_deck = std::make_shared<LUS::ControlDeck>();

    /* Main thread preinitializes LUS controller mappings once, before any
       game thread creates the shared worker/main overlap. */
    Check(sssv_native_input_preinit() == 0, "main input_preinit succeeds");
    Check(g_fake.init_calls == 1, "preinit calls ControlDeck::Init exactly once");
    Check(g_fake.bits != nullptr, "preinit keeps persistent controllerBits storage");
    Check(g_fake.port_calls == 4, "preinit queries all four controller ports");

    Check(sssv_native_input_preinit() == 0, "second input_preinit is idempotent");
    Check(g_fake.init_calls == 1, "idempotent preinit does not re-init ControlDeck");

    /* osContInit on the guest thread only consumes the cached mask. */
    const int port_calls_before = g_fake.port_calls;
    mask = 0;
    Check(sssv_native_input_init(&mask) == 0, "guest input_init succeeds after preinit");
    Check(mask == 0x0F, "guest input_init returns the cached connected mask");
    Check(g_fake.init_calls == 1, "guest input_init does not re-init ControlDeck");
    Check(g_fake.port_calls == port_calls_before,
          "guest input_init does not access ControlDeck ports");

    Check(sssv_native_input_init(nullptr) == 0,
          "guest input_init accepts a null connected-mask output after preinit");

    SssvPadInput pads[4];
    std::memset(pads, 0x7F, sizeof(pads));
    uint8_t connected = 0;
    sssv_native_input_snapshot(pads, &connected);
    Check(connected == 0x0F, "initial snapshot publishes the connected mask");
    Check(pads[0].button == 0 && pads[0].stick_x == 0 && pads[0].err == 0,
          "initial snapshot publishes neutral pads");

    g_fake.pad_button = 0x100;
    g_fake.pad_stick_x = 7;
    g_fake.pad_stick_y = -5;
    g_fake.pad_err = 3;
    sssv_native_input_pump();
    Check(g_fake.write_calls == 1, "pump calls ControlDeck::WriteToPad on main");
    Check(g_fake.port_calls == port_calls_before,
          "pump reuses the cached mask without re-reading ports");

    std::memset(pads, 0, sizeof(pads));
    connected = 0;
    sssv_native_input_snapshot(pads, &connected);
    Check(connected == 0x0F, "snapshot keeps the cached connected mask");
    Check(pads[0].button == 0x100 && pads[0].stick_x == 7 && pads[0].stick_y == -5 &&
              pads[0].err == 3,
          "pump publishes converted game-visible pad fields");
    Check(pads[3].button == 0x100 && pads[3].err == 3,
          "conversion covers all four ports");

    /* Minus+ZR is a non-gameplay exit chord: while the platform poll reports
       the combo held, N64 R (0x0010) must not leak into the published pad,
       while every other bit (A=0x8000, Start=0x1000) stays intact. */
    g_fake.pad_button = 0x9010;
    g_exit_combo_held = 1;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0x9000,
          "exit combo suppresses N64 R while keeping A/Start bits");
    Check(pads[3].button == 0x9000,
          "exit combo suppression applies to every converted port");
    g_exit_combo_held = 0;
    g_fake.pad_button = 0x9010;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0x9010,
          "N64 R is published normally when exit combo is not held");
    g_fake.pad_button = 0x1000;
    g_exit_combo_held = 1;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0x1000,
          "exit combo suppression never clears N64 Start (Plus remains Start)");

    /* Session 56: physical R3 edge toggles the menu, is reserved from the
       game C-Up bit while held, and C-Up is supplied on physical L3. Gameplay
       input is zeroed whenever the GUI/menu disallows game input. */
    g_exit_combo_held = 0;
    g_game_input_allowed = 1;
    g_fake.pad_button = 0x1000;
    g_fake.pad_stick_x = 0;
    g_fake.raw_right_stick = 0;
    g_fake.raw_left_stick = 0;
    sssv_native_input_pump();
    const int toggles_before = g_toggle_calls;
    Check(g_fake.sdl_pump_calls >= 1, "input_pump drains SDL events");
    g_fake.raw_right_stick = 1;
    g_fake.pad_button = static_cast<uint16_t>(0x1000u | 0x0008u);
    sssv_native_input_pump();
    Check(g_toggle_calls == toggles_before + 1, "R3 rising edge requests menu toggle");
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0x1000,
          "R3 held strips N64 C-Up while keeping Start");
    Check(pads[3].button == 0x1000, "R3 C-Up strip covers all ports");
    sssv_native_input_pump();
    Check(g_toggle_calls == toggles_before + 1,
          "held R3 does not retrigger the menu toggle");
    g_fake.raw_left_stick = 1;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0x1008,
          "L3 provides N64 C-Up even while R3 is held");
    g_fake.raw_right_stick = 0;
    g_fake.raw_left_stick = 0;
    g_fake.pad_button = 0;
    sssv_native_input_pump();
    g_fake.raw_left_stick = 1;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0x0008, "L3 alone publishes N64 C-Up");
    g_fake.raw_left_stick = 0;
    g_fake.raw_right_stick = 1;
    sssv_native_input_pump();
    Check(g_toggle_calls == toggles_before + 2,
          "second R3 press after release toggles again");
    g_fake.raw_right_stick = 0;
    sssv_native_input_pump();
    g_game_input_allowed = 0;
    g_fake.pad_button = 0xFFFF;
    g_fake.pad_stick_x = 12;
    g_fake.pad_stick_y = -12;
    g_fake.raw_left_stick = 1;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0 && pads[0].stick_y == 0,
          "menu/startup blocking zeroes game buttons and sticks");
    Check(pads[3].button == 0, "menu blocking zeroes all ports");
    g_game_input_allowed = 1;
    g_fake.raw_left_stick = 0;
    g_fake.pad_stick_x = 0;
    g_fake.pad_stick_y = 0;

    /* Analog stick deadzone: the CVar/global setting percentage is applied
       in the bridge (not only to SDL button mappings). threshold=0 keeps raw
       values; 25% zeros values below 32/127 and rescales the rest. */
    g_fake.stick_threshold = 0;
    g_fake.pad_stick_x = 7;
    g_fake.pad_stick_y = -5;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].stick_x == 7 && pads[0].stick_y == -5,
          "deadzone 0 preserves raw stick values");
    g_fake.stick_threshold = 25;
    g_fake.pad_stick_x = 7;
    g_fake.pad_stick_y = -127;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].stick_x == 0, "deadzone 25 zeroes small X axis");
    Check(pads[0].stick_y == -127, "deadzone 25 preserves full Y deflection");
    g_fake.pad_stick_x = 100;
    g_fake.pad_stick_y = 0;
    sssv_native_input_pump();
    std::memset(pads, 0, sizeof(pads));
    sssv_native_input_snapshot(pads, &connected);
    Check(pads[0].stick_x == 91, "deadzone 25 rescales X above threshold");
    Check(pads[3].stick_x == 91, "deadzone 25 applies scaled value on port 4");
    g_fake.stick_threshold = 0;
    g_fake.pad_stick_x = 0;
    g_fake.pad_stick_y = 0;
    sssv_native_input_pump();

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
