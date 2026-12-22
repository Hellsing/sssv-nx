#include "../src/controller_bridge.h"
#include "sssvnx_mods.h"

#include <cstdint>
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
int g_menu_visible = 0;
int g_confirm_open = 0;
int g_gameplay_active = 1;
int g_sdl_pump_total = 0;

void ResetButtonState() {
    g_menu_visible = 0;
    g_confirm_open = 0;
    g_gameplay_active = 1;
    g_toggle_calls = 0;
    for (int i = 0; i < 4; ++i) {
        g_fake.port_button[i] = 0;
        g_fake.port_stick_x[i] = 0;
        g_fake.port_stick_y[i] = 0;
        g_fake.port_err[i] = 0;
        g_fake.port_right_stick[i] = 0;
        g_fake.port_left_stick[i] = 0;
        g_fake.port_back[i] = 0;
    }
    g_fake.keyboard_focus = 1;
    g_fake.pad_button = 0;
    g_fake.pad_stick_x = 0;
    g_fake.pad_stick_y = 0;
    g_fake.pad_err = 0;
    g_fake.per_port_pads = false;
    g_exit_combo_held = 0;
}

void SetRaw(int port, int r3, int l3) {
    g_fake.port_right_stick[port] = r3;
    g_fake.port_left_stick[port] = l3;
    if (port == 0) {
        g_fake.raw_right_stick = r3;
        g_fake.raw_left_stick = l3;
    }
}

void SetRawBack(int port, int back) {
    g_fake.port_back[port] = back;
}

void SetGlobalPad(uint16_t button, int8_t x, int8_t y, uint8_t err = 0) {
    g_fake.per_port_pads = false;
    g_fake.pad_button = button;
    g_fake.pad_stick_x = x;
    g_fake.pad_stick_y = y;
    g_fake.pad_err = err;
}

void SetPortPad(int port, uint16_t button, int8_t x, int8_t y, uint8_t err = 0) {
    g_fake.per_port_pads = true;
    g_fake.port_button[port] = button;
    g_fake.port_stick_x[port] = x;
    g_fake.port_stick_y[port] = y;
    g_fake.port_err[port] = err;
}

void ClearPortPads() {
    g_fake.per_port_pads = true;
    for (int i = 0; i < 4; ++i) {
        g_fake.port_button[i] = 0;
        g_fake.port_stick_x[i] = 0;
        g_fake.port_stick_y[i] = 0;
        g_fake.port_err[i] = 0;
    }
}

void Pump() {
    const int before = g_fake.sdl_pump_calls;
    sssv_native_input_pump();
    Check(g_fake.sdl_pump_calls == before + 1,
          "input_pump performs exactly one SDL event pump");
    Check(g_fake.pad_write_pump_calls == 0,
          "SDK WriteToPad does not pump events a second time");
}

void Snapshot(SssvPadInput pads[4], uint8_t* connected) {
    std::memset(pads, 0, sizeof(SssvPadInput) * 4);
    *connected = 0;
    sssv_native_input_snapshot(pads, connected);
}

}  // namespace

extern "C" int sssv_native_platform_exit_combo_held(void) {
    return g_exit_combo_held;
}

extern "C" void SDL_PumpEvents(void) {
    ++g_fake.sdl_pump_calls;
    ++g_sdl_pump_total;
}

extern "C" uint8_t SDL_GameControllerGetButton(SDL_GameController* gamecontroller, int button) {
    if (gamecontroller == nullptr) {
        return 0;
    }
    const uintptr_t raw = reinterpret_cast<uintptr_t>(gamecontroller);
    const int port = static_cast<int>(raw) - 1;
    if (port < 0 || port >= 4) {
        return 0;
    }
    if (button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
        return static_cast<uint8_t>(g_fake.port_right_stick[port] != 0);
    }
    if (button == SDL_CONTROLLER_BUTTON_LEFTSTICK) {
        return static_cast<uint8_t>(g_fake.port_left_stick[port] != 0);
    }
    if (button == SDL_CONTROLLER_BUTTON_BACK) {
        return static_cast<uint8_t>(g_fake.port_back[port] != 0);
    }
    return 0;
}

extern "C" SDL_Window* SDL_GetKeyboardFocus(void) {
    return g_fake.keyboard_focus != 0
        ? reinterpret_cast<SDL_Window*>(static_cast<uintptr_t>(1))
        : nullptr;
}

/* Model the real GUI ownership transition: R3 toggles visibility only when
   gameplay is active; closing while a confirmation is pending cancels the
   pending action without accepting it. */
extern "C" int sssv_gui_request_toggle(void) {
    ++g_toggle_calls;
    if (!g_gameplay_active) {
        return 0;
    }
    if (g_menu_visible) {
        g_confirm_open = 0;
        g_menu_visible = 0;
        return 0;
    }
    g_confirm_open = 0;
    g_menu_visible = 1;
    return 1;
}

extern "C" int sssv_gui_game_input_allowed(void) {
    return (g_gameplay_active && !g_menu_visible && !g_confirm_open) ? 1 : 0;
}

extern "C" int sssv_gui_gameplay_active(void) {
    return g_gameplay_active;
}

extern "C" int sssv_gui_menu_visible(void) {
    return g_menu_visible;
}

extern "C" void sssv_gui_show_progress(const char*, uint32_t, uint32_t, const char*) {}
extern "C" void sssv_gui_show_no_rom(const char*) {}
extern "C" void sssv_gui_show_error(const char*) {}
extern "C" void sssv_gui_begin_gameplay(void) {}
extern "C" int sssv_gui_startup_action(void) { return 0; }
extern "C" void sssv_gui_clear_startup_action(void) {}
extern "C" void sssv_gui_set_game_data(const char*, const char*, const char*, const char*, uint32_t, uint32_t, uint32_t, uint64_t, uint64_t, int, int, int) {}
extern "C" int sssv_gui_init(void) { return 0; }
extern "C" void sssv_gui_shutdown(void) {}
extern "C" int sssv_gui_tick(void) { return 0; }
extern "C" void sssv_gui_apply_audio_settings(void) {}
extern "C" int sssv_gui_take_rebuild_request(int) { return 0; }

namespace LUS {

std::unordered_map<int32_t, SDL_GameController*>
FakePhysicalDeviceManager::GetConnectedSDLGamepadsForPort(uint8_t port) {
    std::unordered_map<int32_t, SDL_GameController*> result;
    if (port < 4 && (FakeLus().connected_mask & (1u << port)) != 0 &&
        (FakeLus().gamepad_mask & (1u << port)) != 0) {
        result[10 + port] =
            reinterpret_cast<SDL_GameController*>(static_cast<uintptr_t>(port + 1));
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
    if (PumpEventsOnWrite()) {
        SDL_PumpEvents();
        ++FakeLus().pad_write_pump_calls;
    }
    if (FakeLus().all_game_input_blocked) {
        return;
    }
    auto* pads = static_cast<OSContPad*>(pad);
    for (int i = 0; i < 4; ++i) {
        std::memset(&pads[i], 0, sizeof(pads[i]));
        if ((FakeLus().connected_mask & (1u << i)) == 0 ||
            (FakeLus().gamepad_mask & (1u << i)) == 0) {
            continue;
        }
        if (FakeLus().per_port_pads) {
            pads[i].button = FakeLus().port_button[i];
            pads[i].stick_x = FakeLus().port_stick_x[i];
            pads[i].stick_y = FakeLus().port_stick_y[i];
            pads[i].err_no = FakeLus().port_err[i];
        } else {
            pads[i].button = FakeLus().pad_button;
            pads[i].stick_x = FakeLus().pad_stick_x;
            pads[i].stick_y = FakeLus().pad_stick_y;
            pads[i].err_no = FakeLus().pad_err;
        }
    }
}

std::shared_ptr<int> ControlDeck::GetControllerByPort(uint8_t port) {
    ++FakeLus().port_calls;
    if (port >= 4 || (FakeLus().connected_mask & (1u << port)) == 0) {
        return nullptr;
    }
    return std::make_shared<int>(0);
}

void ControlDeck::BlockGameInput(int32_t blockId) {
    (void)blockId;
    ++FakeLus().block_calls;
    FakeLus().all_game_input_blocked = true;
}

void ControlDeck::UnblockGameInput(int32_t blockId) {
    (void)blockId;
    ++FakeLus().unblock_calls;
    FakeLus().all_game_input_blocked = false;
}

bool ControlDeck::GamepadGameInputBlocked() {
    return FakeLus().all_game_input_blocked;
}

void ControlDeck::SetPumpEventsOnWrite(bool enabled) {
    ++FakeLus().set_pump_calls;
    FakeLus().pump_events_on_write = enabled ? 1 : 0;
}

bool ControlDeck::PumpEventsOnWrite() const {
    return FakeLus().pump_events_on_write != 0;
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

    /* Guest-thread input_init must fail closed before main-thread preinit. */
    uint8_t mask = 0xAA;
    Check(sssv_native_input_init(&mask) == -1,
          "guest input_init fails before main-thread preinit");
    Check(mask == 0, "failed guest input_init clears the connected mask");
    Check(g_fake.init_calls == 0 && g_fake.port_calls == 0 && g_fake.write_calls == 0,
          "guest input_init does not touch the LUS ControlDeck before preinit");

    sssv_native_input_pump();
    Check(g_fake.write_calls == 0, "input_pump is a no-op before preinit");

    g_deck.reset();
    Check(sssv_native_input_preinit() == -1,
          "input_preinit fails closed when no ControlDeck exists");
    Check(g_fake.init_calls == 0 && g_fake.port_calls == 0,
          "failed preinit does not mutate LUS state");
    Check(sssv_native_input_init(&mask) == -1,
          "guest input_init still fails after a failed preinit");
    g_deck = std::make_shared<LUS::ControlDeck>();

    Check(sssv_native_input_preinit() == 0, "main input_preinit succeeds");
    Check(g_fake.init_calls == 1, "preinit calls ControlDeck::Init exactly once");
    Check(g_fake.bits != nullptr, "preinit keeps persistent controllerBits storage");
    Check(g_fake.port_calls == 4, "preinit queries all four controller ports");
    Check(g_fake.set_pump_calls == 1 && g_fake.pump_events_on_write == 0,
          "preinit disables SDK internal event pump (single app pump)");
    Check(g_fake.unblock_calls >= 1 && !g_fake.all_game_input_blocked,
          "preinit clears its game-input blocker");

    Check(sssv_native_input_preinit() == 0, "second input_preinit is idempotent");
    Check(g_fake.init_calls == 1, "idempotent preinit does not re-init ControlDeck");

    const int port_calls_before = g_fake.port_calls;
    mask = 0;
    Check(sssv_native_input_init(&mask) == 0, "guest input_init succeeds after preinit");
    Check(mask == 0x0F, "guest input_init returns the cached connected mask");
    Check(g_fake.init_calls == 1, "guest input_init does not re-init ControlDeck");
    Check(g_fake.port_calls == port_calls_before,
          "guest input_init does not access ControlDeck ports");

    SssvPadInput pads[4];
    uint8_t connected = 0;
    std::memset(pads, 0x7F, sizeof(pads));
    Snapshot(pads, &connected);
    Check(connected == 0x0F, "initial snapshot publishes the connected mask");
    Check(pads[0].button == 0 && pads[0].stick_x == 0 && pads[0].err == 0,
          "initial snapshot publishes neutral pads");

    /* Establish the allowed baseline with a neutral frame. */
    ResetButtonState();
    SetGlobalPad(0, 0, 0, 0);
    Pump();

    /* Normal conversion and pump ownership. */
    SetGlobalPad(0x0100, 7, -5, 3);
    Pump();
    Snapshot(pads, &connected);
    Check(connected == 0x0F, "snapshot keeps the cached connected mask");
    Check(pads[0].button == 0x0100 && pads[0].stick_x == 7 &&
              pads[0].stick_y == -5 && pads[0].err == 3,
          "pump publishes converted game-visible pad fields");
    Check(pads[3].button == 0x0100 && pads[3].err == 3,
          "conversion covers all four ports");

    /* Bridge must not apply any secondary analog deadzone/rescale. */
    SetGlobalPad(0, 69, 69, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].stick_x == 69 && pads[0].stick_y == 69,
          "SDK diagonal output (69,69) passes through bridge unchanged");
    SetGlobalPad(0, 85, -85, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].stick_x == 85 && pads[0].stick_y == -85,
          "SDK full/cardinal range passes through bridge unchanged");
    SetGlobalPad(0, 0, 0, 0);
    Pump();

    /* Minus+ZR exit chord suppresses N64 R only. */
    SetGlobalPad(0x9010, 0, 0, 0);
    g_exit_combo_held = 1;
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x9000,
          "exit combo suppresses N64 R while keeping A/Start bits");
    Check(pads[3].button == 0x9000,
          "exit combo suppression applies to every converted port");
    g_exit_combo_held = 0;
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x9010,
          "N64 R is published normally when exit combo is not held");
    SetGlobalPad(0x1000, 0, 0, 0);
    g_exit_combo_held = 1;
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x1000,
          "exit combo suppression never clears N64 Start (Plus remains Start)");
    g_exit_combo_held = 0;

    /* ---- Menu ownership integration: held controls cannot leak ---- */
    ResetButtonState();
    SetGlobalPad(0, 0, 0, 0);
    Pump();
    /* Open menu with R3 while gamepad values (A + C-Up + stick) are held;
       menu visible must publish zero everywhere. */
    SetGlobalPad(static_cast<uint16_t>(0x8000u | 0x0008u), 71, 0, 0);
    SetRaw(0, 1, 0);
    Pump();
    Check(g_menu_visible == 1 && g_toggle_calls == 1,
          "R3 rising edge opens menu once");
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0 && pads[0].stick_y == 0,
          "menu open blocks held buttons/sticks on port 0");
    Check(pads[3].button == 0 && pads[3].stick_x == 0,
          "menu open blocks all ports");
    Pump();
    Check(g_toggle_calls == 1, "held R3 does not retrigger menu toggle");

    /* Release and press R3 to close while A/stick remain held. */
    SetRaw(0, 0, 0);
    Pump();
    Check(g_toggle_calls == 1 && g_menu_visible == 1,
          "R3 release does not toggle");
    SetRaw(0, 1, 0);
    Pump();
    Check(g_menu_visible == 0 && g_toggle_calls == 2,
          "second R3 press closes menu once");
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "controls held across menu closure stay suppressed (immediate)");
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "controls still held remain suppressed on later frames");

    /* Newly pressed independent button works while A/stick are suppressed. */
    SetGlobalPad(static_cast<uint16_t>(0x8000u | 0x4000u), 71, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x4000,
          "newly pressed independent B works while held A is suppressed");
    Check(pads[0].stick_x == 0, "held analog X remains neutral");

    /* Release A and stick; latch clears and new input is forwarded. */
    SetRaw(0, 0, 0); /* release R3 too */
    SetGlobalPad(0x0000, 0, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "neutral frame clears latches");
    SetGlobalPad(0x8000, 40, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x8000 && pads[0].stick_x == 40,
          "fresh input after neutral is forwarded");

    /* Startup dialog held input cannot leak into the first gameplay frame. */
    ResetButtonState();
    SetGlobalPad(0, 0, 0, 0);
    Pump();
    g_gameplay_active = 0;
    SetGlobalPad(0x8000, 71, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "startup dialog state blocks game input");
    g_gameplay_active = 1;
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "held startup action is suppressed after gameplay begins");
    SetGlobalPad(0, 0, 0, 0);
    Pump();
    SetGlobalPad(0x8000, 0, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x8000,
          "newly pressed button usable after startup transition");

    /* Confirmation popup cancellation via R3 never accepts the action. */
    ResetButtonState();
    SetGlobalPad(0, 0, 0, 0);
    Pump();
    SetRaw(0, 1, 0);
    Pump(); /* open */
    Check(g_menu_visible == 1, "menu opened for modal test");
    SetRaw(0, 0, 0);
    Pump();
    g_confirm_open = 1; /* pending confirmation */
    SetGlobalPad(0x8000, 71, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "confirmation popup blocks game input");
    SetRaw(0, 1, 0);
    Pump(); /* R3 cancels modal + closes menu */
    Check(g_menu_visible == 0 && g_confirm_open == 0,
          "R3 cancels pending confirmation and closes menu");
    Snapshot(pads, &connected);
    Check(pads[0].button == 0 && pads[0].stick_x == 0,
          "held confirm-activation input suppressed after modal cancellation");

    /* Per-port R3/L3 semantics: one controller never rewrites another port. */
    ResetButtonState();
    g_fake.gamepad_mask = 0x0F;
    SetGlobalPad(0, 0, 0, 0);
    Pump();
    /* Open then close menu keeping R3 held after closure. */
    SetRaw(0, 1, 0);
    Pump(); /* open */
    SetRaw(0, 0, 0);
    Pump();
    SetRaw(0, 1, 0);
    Pump(); /* close, R3 still held, neutral pads */
    Check(g_menu_visible == 0, "menu closed for per-port test");
    ClearPortPads();
    SetPortPad(0, static_cast<uint16_t>(0x8000u | 0x0008u), 0, 0);
    SetPortPad(1, 0x0008, 0, 0);
    SetRaw(1, 0, 0);
    Pump();
    Snapshot(pads, &connected);
    Check(pads[0].button == 0x8000,
          "port 0 R3 strips C-Up only from port 0");
    Check(pads[1].button == 0x0008,
          "port 0 R3 does not strip C-Up from port 1");
    ClearPortPads();
    SetPortPad(0, 0x0000, 0, 0);
    SetPortPad(1, 0x0000, 0, 0);
    SetRaw(1, 0, 1); /* L3 on port 1 only */
    Pump();
    Snapshot(pads, &connected);
    Check(pads[1].button == 0x0008,
          "port 1 L3 supplies C-Up to port 1");
    Check(pads[0].button == 0x0000,
          "port 1 L3 does not modify port 0");
    SetRaw(0, 0, 0);
    SetRaw(1, 0, 0);
    ClearPortPads();
    Pump();

    /* Rapid toggle edges each fire exactly once; reconnect resets edges. */
    ResetButtonState();
    SetGlobalPad(0, 0, 0, 0);
    Pump();
    const int base_toggles = g_toggle_calls;
    for (int i = 0; i < 4; ++i) {
        SetRaw(0, 1, 0);
        Pump();
        SetRaw(0, 0, 0);
        Pump();
    }
    Check(g_toggle_calls == base_toggles + 4,
          "four rapid R3 presses produce four transitions");
    /* Ensure menu hidden (4 toggles from hidden). */
    Check(g_menu_visible == 0, "even rapid presses return to hidden");
    /* Disconnect/reconnect while R3 physically held must not ghost-toggle. */
    SetRaw(0, 1, 0);
    Pump(); /* this is a real edge: opens menu */
    Check(g_menu_visible == 1, "R3 press before reconnect opens menu");
    SetRaw(0, 0, 0);
    Pump();
    g_fake.gamepad_mask = 0x00;
    Pump(); /* disconnect */
    SetRaw(0, 1, 0);
    g_fake.gamepad_mask = 0x0F;
    Pump(); /* reconnect with R3 still held: reset edge state */
    Check(g_menu_visible == 1,
          "reconnect with R3 held does not generate phantom toggle");
    const int toggles_after_reconnect = g_toggle_calls;
    Pump();
    Check(g_toggle_calls == toggles_after_reconnect,
          "held R3 after reconnect still does not retrigger");
    SetRaw(0, 0, 0);
    Pump();
    SetRaw(0, 1, 0);
    Pump(); /* real edge closes menu */
    Check(g_menu_visible == 0, "R3 after reconnect toggles once");
    SetRaw(0, 0, 0);
    Pump();

    /* Optional fast-forward shortcut: Minus is initially unbound; when bound,
       held activation cancels immediately on menu, focus loss and disconnect,
       and requires release before reactivating. */
    {
        SssvModsSnapshot mods{};
        mods.title_buttons = SSSV_MODS_TITLE_PLUS_ONLY;
        mods.startup_skip = SSSV_MODS_SKIP_ORIGINAL;
        mods.animal_detail = SSSV_MODS_DETAIL_ORIGINAL;
        mods.fast_forward_rate = SSSV_MODS_FF_2X;
        mods.fast_forward_mode = SSSV_MODS_FF_MODE_HELD;
        mods.fast_forward_binding = SSSV_MODS_FF_BIND_NONE;
        sssv_native_mods_set_snapshot(&mods);
        sssv_native_mods_reset_consumed();
        sssv_native_mods_fast_forward_reset();
        ResetButtonState();
        SetGlobalPad(0, 0, 0, 0);
        SetRaw(0, 0, 0);
        Pump();
        SetRawBack(0, 1);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 1,
              "unbound Minus shortcut remains 1x");
        mods.fast_forward_binding = SSSV_MODS_FF_BIND_MINUS;
        sssv_native_mods_set_snapshot(&mods);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 1,
              "binding change requires shortcut release");
        SetRawBack(0, 0);
        Pump();
        SetRawBack(0, 1);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 2,
              "bound Minus shortcut activates 2x in gameplay");
        g_fake.keyboard_focus = 0;
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 1,
              "focus loss cancels fast forward immediately");
        g_fake.keyboard_focus = 1;
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 1,
              "held shortcut stays cancelled after focus returns");
        SetRawBack(0, 0);
        Pump();
        SetRawBack(0, 1);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 2,
              "released shortcut can activate again");
        SetRaw(0, 1, 0); /* R3 opens menu while shortcut held */
        Pump();
        Check(g_menu_visible == 1 &&
                  sssv_native_mods_fast_forward_speed() == 1,
              "R3 menu entry cancels fast forward immediately");
        SetRaw(0, 0, 0);
        Pump();
        SetRaw(0, 1, 0);
        Pump(); /* close menu, shortcut still held */
        Check(g_menu_visible == 0 &&
                  sssv_native_mods_fast_forward_speed() == 1,
              "held shortcut does not reactivate across menu close");
        SetRaw(0, 0, 0);
        SetRawBack(0, 0);
        Pump();
        SetRawBack(0, 1);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 2,
              "fast forward resumes after release");
        g_fake.gamepad_mask = 0x00; /* disconnect */
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 1,
              "controller disconnect cancels fast forward");
        g_fake.gamepad_mask = 0x0F;
        SetRawBack(0, 0);
        Pump();
        sssv_native_mods_fast_forward_reset();
        sssv_native_mods_set_snapshot(nullptr);
    }

    /* Default 2x Toggle on Minus starts inactive and the Minus+ZR exit chord
       must never arm it, even when ZR is released while Minus remains held. */
    {
        ResetButtonState();
        SetGlobalPad(0, 0, 0, 0);
        SetRaw(0, 0, 0);
        SetRawBack(0, 0);
        sssv_native_mods_fast_forward_reset();
        sssv_native_mods_set_snapshot(nullptr);
        Pump();
        Check(sssv_native_mods_fast_forward_active() == 0 &&
                  sssv_native_mods_fast_forward_speed() == 1,
              "default Toggle fast forward starts inactive at 1x");
        SetRawBack(0, 1);
        g_exit_combo_held = 1;
        Pump();
        Check(sssv_native_mods_fast_forward_active() == 0 &&
                  sssv_native_mods_fast_forward_speed() == 1,
              "Minus+ZR exit chord does not enable default Toggle fast forward");
        g_exit_combo_held = 0;
        Pump(); /* ZR released while physical Minus is still held */
        Check(sssv_native_mods_fast_forward_active() == 0 &&
                  sssv_native_mods_fast_forward_speed() == 1,
              "Minus held across exit-chord release stays suppressed");
        SetRawBack(0, 0);
        Pump();
        SetRawBack(0, 1);
        Pump();
        Check(sssv_native_mods_fast_forward_active() == 1 &&
                  sssv_native_mods_fast_forward_speed() == 2,
              "fresh Minus edge after exit chord toggles 2x on");
        SetRawBack(0, 0);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 2,
              "Toggle 2x stays active after Minus release");
        SetRawBack(0, 1);
        Pump();
        Check(sssv_native_mods_fast_forward_speed() == 1,
              "second fresh Minus edge toggles back to 1x");
        SetRawBack(0, 0);
        Pump();
        sssv_native_mods_fast_forward_reset();
        sssv_native_mods_set_snapshot(nullptr);
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
