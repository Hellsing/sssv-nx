#include "controller_bridge.h"
#include "platform.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>

#include <libultraship/libultraship.h>
#include <ship/Context.h>
#include <libultraship/controller/controldeck/ControlDeck.h>
#include <ship/controller/physicaldevice/GlobalSDLDeviceSettings.h>
#include <SDL2/SDL.h>

#include "sssv_gui.h"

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


int8_t ApplyStickDeadzone(int8_t value, int threshold_percent) {
    int mag = value < 0 ? -(int)value : (int)value;
    int threshold = (threshold_percent * 127 + 50) / 100;
    if (threshold < 0) threshold = 0;
    if (threshold > 127) threshold = 127;
    if (mag <= threshold) {
        return 0;
    }
    const int span = 127 - threshold;
    if (span <= 0) {
        return value;
    }
    int scaled = ((mag - threshold) * 127 + span / 2) / span;
    if (scaled > 127) scaled = 127;
    return static_cast<int8_t>(value < 0 ? -scaled : scaled);
}

uint32_t RawMenuButtons() {
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr || context->GetControlDeck() == nullptr) {
        return 0;
    }
    auto manager = context->GetControlDeck()->GetConnectedPhysicalDeviceManager();
    if (manager == nullptr) {
        return 0;
    }
    uint32_t mask = 0;
    for (uint8_t port = 0; port < 4; ++port) {
        for (const auto& entry : manager->GetConnectedSDLGamepadsForPort(port)) {
            SDL_GameController* pad = entry.second;
            if (pad == nullptr) {
                continue;
            }
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) {
                mask |= 1u;
            }
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSTICK)) {
                mask |= 2u;
            }
        }
    }
    return mask;
}

void Publish(const OSContPad* pads, uint8_t connected) {
    SssvPadInput converted[4];
    std::memset(converted, 0, sizeof(converted));
    /* Minus+ZR is the application-exit chord, not a game control. The LUS
       default Switch mapping assigns ZR to N64 R, so strip that bit while the
       platform poll reports the chord held (other bits, including Start from
       Plus, stay untouched). N64 R is 0x0010 in the shared controller layout. */
    constexpr uint16_t kN64RButton = 0x0010u;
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

    const uint8_t connected = ConnectedMask(deck);
    Publish(g_lusPads, connected);
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_cachedConnected = connected;
        g_preinitialized = true;
    }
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

    /* Drain SDL once before reading the physical R3/L3 menu buttons and let
       the ControlDeck mapping layer populate the pad snapshot. */
    SDL_PumpEvents();
    const uint32_t raw_menu = RawMenuButtons();
    const bool r3 = (raw_menu & 1u) != 0;
    const bool l3 = (raw_menu & 2u) != 0;
    static bool s_prev_r3 = false;
    if (r3 && !s_prev_r3) {
        sssv_gui_request_toggle();
    }
    s_prev_r3 = r3;

    std::memset(g_lusPads, 0, sizeof(g_lusPads));
    /* SDL_PumpEvents is also called inside WriteToOSContPad; it runs on the
       renderer owner thread. The array is static because ControlDeck remembers
       the pointer it is given. */
    deck->WriteToPad(g_lusPads);
    constexpr uint16_t kN64CUp = 0x0008u;
    if (!sssv_gui_game_input_allowed()) {
        for (size_t i = 0; i < 4; ++i) {
            g_lusPads[i].button = 0;
            g_lusPads[i].stick_x = 0;
            g_lusPads[i].stick_y = 0;
        }
    } else {
        /* R3 is reserved for the menu toggle; C-Up (normally mapped to R3 by
           the LUS Switch defaults) is provided on L3 instead. */
        int deadzone = 25;
        auto settings = deck->GetGlobalSDLDeviceSettings();
        if (settings != nullptr) {
            deadzone = settings->GetStickAxisThresholdPercentage();
            if (deadzone < 0) deadzone = 0;
            if (deadzone > 50) deadzone = 50;
        }
        for (size_t i = 0; i < 4; ++i) {
            if (r3) {
                g_lusPads[i].button = static_cast<uint16_t>(g_lusPads[i].button & ~kN64CUp);
            }
            if (l3) {
                g_lusPads[i].button = static_cast<uint16_t>(g_lusPads[i].button | kN64CUp);
            }
            g_lusPads[i].stick_x = ApplyStickDeadzone(g_lusPads[i].stick_x, deadzone);
            g_lusPads[i].stick_y = ApplyStickDeadzone(g_lusPads[i].stick_y, deadzone);
        }
    }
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
