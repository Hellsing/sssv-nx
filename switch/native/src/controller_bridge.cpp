#include "controller_bridge.h"
#include "platform.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>

#include <libultraship/libultraship.h>
#include <ship/Context.h>
#include <libultraship/controller/controldeck/ControlDeck.h>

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

    std::memset(g_lusPads, 0, sizeof(g_lusPads));
    /* SDL_PumpEvents is called inside WriteToOSContPad. This is the only SDL
       input drain; it runs on the renderer owner thread. The array is static
       because ControlDeck remembers the pointer it is given. */
    deck->WriteToPad(g_lusPads);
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
