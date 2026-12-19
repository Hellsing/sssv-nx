#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>

#include <SDL2/SDL.h>
#include <libultraship/libultraship.h>
#include <ship/controller/physicaldevice/GlobalSDLDeviceSettings.h>

namespace LUS {

struct FakeLusState {
    int init_calls = 0;
    int write_calls = 0;
    int port_calls = 0;
    uint8_t connected_mask = 0x0F;
    uint8_t* bits = nullptr;
    uint16_t pad_button = 0;
    int8_t pad_stick_x = 0;
    int8_t pad_stick_y = 0;
    uint8_t pad_err = 0;
    int sdl_pump_calls = 0;
    int raw_right_stick = 0;
    int raw_left_stick = 0;
    int stick_threshold = 0;
};

FakeLusState& FakeLus();

class FakePhysicalDeviceManager {
  public:
    std::unordered_map<int32_t, SDL_GameController*> GetConnectedSDLGamepadsForPort(uint8_t port);
};

class ControlDeck {
  public:
    virtual ~ControlDeck() = default;
    void Init(uint8_t* controllerBits);
    void WriteToPad(void* pad);
    std::shared_ptr<int> GetControllerByPort(uint8_t port);
    std::shared_ptr<FakePhysicalDeviceManager> GetConnectedPhysicalDeviceManager();
    std::shared_ptr<Ship::GlobalSDLDeviceSettings> GetGlobalSDLDeviceSettings();
};

}  // namespace LUS
