#include "controller_bridge.h"
#include "platform.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include <libultraship/libultraship.h>
#include <ship/Context.h>
#include <libultraship/controller/controldeck/ControlDeck.h>
#include <SDL2/SDL.h>

#include "sssv_gui.h"
#include "sssvnx_mods.h"

namespace {

/* libultraship's OSContPad is 20 bytes (button, sticks, errno, gyro, right
   stick). The game's is 6 bytes. These are LUS-owned storage, never the game's
   array. */
OSContPad g_lusPads[4];
SssvPadInput g_snapshot[4];
uint8_t g_connected;
bool g_preinitialized = false;
uint8_t g_cachedConnected = 0;
std::mutex g_lock;

constexpr int32_t kGameInputBlockId = 0x53535601;
constexpr uint16_t kN64CUp = 0x0008u;
constexpr uint16_t kN64RButton = 0x0010u;

bool g_sdkInputBlocked = false;
bool g_wasInputAllowed = false;
uint32_t g_latchedButtons[4];
bool g_latchedStickX[4];
bool g_latchedStickY[4];
bool g_prevR3[4];
uint64_t g_deviceSignature = 0;
bool g_haveDeviceSignature = false;

std::shared_ptr<LUS::ControlDeck> GetDeck() {
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr) {
        return nullptr;
    }
    return std::dynamic_pointer_cast<LUS::ControlDeck>(context->GetControlDeck());
}

uint8_t ConnectedMask(const std::shared_ptr<LUS::ControlDeck>& deck) {
    uint8_t mask = 0;
    if (deck == nullptr) {
        return 0;
    }
    for (uint8_t port = 0; port < 4; ++port) {
        if (deck->GetControllerByPort(port) != nullptr) {
            mask |= static_cast<uint8_t>(1u << port);
        }
    }
    return mask;
}

struct PortRawButtons {
    bool r3 = false;
    bool l3 = false;
    bool minus = false;
};

uint64_t MixSignature(uint64_t hash, uint64_t value) {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6) + (hash >> 2);
    return hash;
}

/* Read physical R3/L3 per port and build a deterministic connected-device
   signature.  No input from one port is aggregated into another port's
   gameplay pad. */
void ReadRawMenuButtons(const std::shared_ptr<LUS::ControlDeck>& deck,
                        PortRawButtons raw[4], uint64_t* outSignature) {
    for (int i = 0; i < 4; ++i) raw[i] = PortRawButtons{};
    uint64_t sig = 1469598103934665603ULL;
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr || context->GetControlDeck() == nullptr ||
        deck == nullptr) {
        if (outSignature != nullptr) *outSignature = sig;
        return;
    }
    auto manager = deck->GetConnectedPhysicalDeviceManager();
    if (manager == nullptr) {
        if (outSignature != nullptr) *outSignature = sig;
        return;
    }
    for (uint8_t port = 0; port < 4; ++port) {
        const auto gamepads = manager->GetConnectedSDLGamepadsForPort(port);
        /* unordered_map iteration order is unspecified; sort by instance id so
           the device signature is deterministic across rehashes. */
        std::vector<std::pair<int32_t, SDL_GameController*>> ordered;
        ordered.reserve(gamepads.size());
        for (const auto& entry : gamepads) {
            if (entry.second != nullptr) {
                ordered.emplace_back(entry.first, entry.second);
            }
        }
        std::sort(ordered.begin(), ordered.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        int count = 0;
        for (const auto& entry : ordered) {
            SDL_GameController* pad = entry.second;
            ++count;
            sig = MixSignature(sig, (uint64_t)port * 1000003ULL +
                                        (uint64_t)(uint32_t)entry.first);
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) {
                raw[port].r3 = true;
            }
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSTICK)) {
                raw[port].l3 = true;
            }
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) {
                raw[port].minus = true;
            }
        }
        sig = MixSignature(sig, ((uint64_t)port << 32) | (uint64_t)count);
    }
    if (outSignature != nullptr) *outSignature = sig;
}

void ResetInputOwnershipState() {
    std::memset(g_latchedButtons, 0, sizeof(g_latchedButtons));
    std::memset(g_latchedStickX, 0, sizeof(g_latchedStickX));
    std::memset(g_latchedStickY, 0, sizeof(g_latchedStickY));
    std::memset(g_prevR3, 0, sizeof(g_prevR3));
    g_wasInputAllowed = false;
    sssv_native_mods_fast_forward_reset();
}

void Publish(const OSContPad* pads, uint8_t connected) {
    SssvPadInput converted[4];
    std::memset(converted, 0, sizeof(converted));
    /* Minus+ZR is the application-exit chord, not a game control. The LUS
       default Switch mapping assigns ZR to N64 R, so strip that bit while the
       platform poll reports the chord held (other bits, including Start from
       Plus, stay untouched). N64 R is 0x0010 in the shared controller layout. */
    const bool suppress_r = sssv_native_platform_exit_combo_held() != 0;
    for (size_t i = 0; i < 4; ++i) {
        if ((connected & (1u << i)) == 0) {
            continue;
        }
        uint16_t button = pads[i].button;
        if (suppress_r) {
            button = static_cast<uint16_t>(button & ~kN64RButton);
        }
        converted[i].button = button;
        converted[i].stick_x = pads[i].stick_x;
        converted[i].stick_y = pads[i].stick_y;
        converted[i].err = pads[i].err_no;
    }
    std::lock_guard<std::mutex> guard(g_lock);
    std::memcpy(g_snapshot, converted, sizeof(g_snapshot));
    g_connected = connected;
}

}  // namespace

extern "C" int sssv_native_input_preinit(void) {
    {
        std::lock_guard<std::mutex> guard(g_lock);
        if (g_preinitialized) {
            return 0;
        }
    }

    auto deck = GetDeck();
    if (deck == nullptr) {
        std::printf("SSSV_NATIVE_INPUT preinit=failed reason=no-control-deck\n");
        std::fflush(stdout);
        return -1;
    }

    /* ControlDeck stores the pointer it is given. Use storage owned by this
       file, not the game's stack local, so the pointer cannot dangle. */
    static uint8_t s_controllerBits;
    s_controllerBits = 0;
    deck->Init(&s_controllerBits);

    /* The application owns the single SDL event pump in input_pump; disable
       the SDK's internal duplicate pump for this deck. */
    deck->SetPumpEventsOnWrite(false);
    deck->UnblockGameInput(kGameInputBlockId);

    const uint8_t connected = ConnectedMask(deck);
    Publish(g_lusPads, connected);
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_cachedConnected = connected;
        g_preinitialized = true;
    }
    g_sdkInputBlocked = false;
    ResetInputOwnershipState();
    sssv_native_mods_reset_consumed();
    g_haveDeviceSignature = false;
    std::printf("SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x%02X\n",
                (unsigned)connected);
    std::fflush(stdout);
    return 0;
}

extern "C" int sssv_native_input_init(uint8_t* connected_mask) {
    if (connected_mask != nullptr) {
        *connected_mask = 0;
    }
    std::lock_guard<std::mutex> guard(g_lock);
    if (!g_preinitialized) {
        return -1;
    }
    if (connected_mask != nullptr) {
        *connected_mask = g_cachedConnected;
    }
    return 0;
}

extern "C" void sssv_native_input_pump(void) {
    uint8_t connected = 0;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        if (!g_preinitialized) {
            return;
        }
        connected = g_cachedConnected;
    }

    auto deck = GetDeck();
    if (deck == nullptr) {
        return;
    }

    /* Single authoritative SDL event pump for this input update path.  The
       same state is then read by the SDK mappings and by the raw R3/L3 menu
       queries below. */
    SDL_PumpEvents();

    PortRawButtons raw[4];
    uint64_t signature = 0;
    ReadRawMenuButtons(deck, raw, &signature);
    const bool device_changed =
        !g_haveDeviceSignature || signature != g_deviceSignature;
    if (device_changed) {
        /* Controller disconnect/reconnect (or first device observation): reset
           ownership/latch and edge state so stale presses cannot fire. */
        ResetInputOwnershipState();
        for (int i = 0; i < 4; ++i) {
            g_prevR3[i] = raw[i].r3;
        }
        g_deviceSignature = signature;
        g_haveDeviceSignature = true;
    }

    bool toggle_edge = false;
    for (int i = 0; i < 4; ++i) {
        if (raw[i].r3 && !g_prevR3[i]) {
            toggle_edge = true;
        }
        g_prevR3[i] = raw[i].r3;
    }
    if (toggle_edge) {
        sssv_gui_request_toggle();
    }

    const bool allowed = sssv_gui_game_input_allowed() != 0;
    const bool focus_lost = SDL_GetKeyboardFocus() == nullptr;
    const bool exit_chord = sssv_native_platform_exit_combo_held() != 0;
    /* Always pass the physical Minus state.  While the Minus+ZR exit chord is
       held the cancel condition suppresses the edge, and keeping the physical
       bit lets the latch remember that Minus is still down so releasing ZR
       cannot turn Toggle fast-forward on until Minus itself is released. */
    sssv_native_mods_fast_forward_input(
        raw[0].minus ? 1 : 0,
        (!allowed || device_changed || focus_lost || exit_chord) ? 1 : 0);
    if (!allowed && !g_sdkInputBlocked) {
        deck->BlockGameInput(kGameInputBlockId);
        g_sdkInputBlocked = true;
    } else if (allowed && g_sdkInputBlocked) {
        deck->UnblockGameInput(kGameInputBlockId);
        g_sdkInputBlocked = false;
    }

    std::memset(g_lusPads, 0, sizeof(g_lusPads));
    deck->WriteToPad(g_lusPads);

    if (!allowed) {
        for (size_t i = 0; i < 4; ++i) {
            g_lusPads[i].button = 0;
            g_lusPads[i].stick_x = 0;
            g_lusPads[i].stick_y = 0;
        }
        std::memset(g_latchedButtons, 0, sizeof(g_latchedButtons));
        std::memset(g_latchedStickX, 0, sizeof(g_latchedStickX));
        std::memset(g_latchedStickY, 0, sizeof(g_latchedStickY));
        g_wasInputAllowed = false;
        Publish(g_lusPads, connected);
        return;
    }

    const bool transition = !g_wasInputAllowed;
    for (size_t i = 0; i < 4; ++i) {
        uint16_t button = g_lusPads[i].button;
        /* Per-port R3/L3 semantics: R3 is the menu button and never supplies
           C-Up; physical L3 supplies N64 C-Up.  One port's buttons never
           rewrite another port's pad. */
        if (raw[i].r3) {
            button = static_cast<uint16_t>(button & ~kN64CUp);
        }
        if (raw[i].l3) {
            button = static_cast<uint16_t>(button | kN64CUp);
        }
        if (transition) {
            g_latchedButtons[i] = button;
            g_latchedStickX[i] = g_lusPads[i].stick_x != 0;
            g_latchedStickY[i] = g_lusPads[i].stick_y != 0;
        }
        /* Suppress controls that were held across the menu/popup/startup
           closure until each one is released; newly pressed independent
           controls pass through. */
        g_latchedButtons[i] &= button;
        button = static_cast<uint16_t>(button & ~g_latchedButtons[i]);
        g_lusPads[i].button = button;
        if (g_latchedStickX[i]) {
            if (g_lusPads[i].stick_x == 0) {
                g_latchedStickX[i] = false;
            } else {
                g_lusPads[i].stick_x = 0;
            }
        }
        if (g_latchedStickY[i]) {
            if (g_lusPads[i].stick_y == 0) {
                g_latchedStickY[i] = false;
            } else {
                g_lusPads[i].stick_y = 0;
            }
        }
    }
    g_wasInputAllowed = true;
    Publish(g_lusPads, connected);
}

extern "C" void sssv_native_input_snapshot(SssvPadInput pads[4], uint8_t* connected_mask) {
    std::lock_guard<std::mutex> guard(g_lock);
    if (pads != nullptr) {
        std::memcpy(pads, g_snapshot, sizeof(g_snapshot));
    }
    if (connected_mask != nullptr) {
        *connected_mask = g_connected;
    }
}
