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
    uint8_t gamepad_mask = 0x0F;
    uint8_t* bits = nullptr;
    uint16_t pad_button = 0;
    int8_t pad_stick_x = 0;
    int8_t pad_stick_y = 0;
    uint8_t pad_err = 0;
    bool per_port_pads = false;
    uint16_t port_button[4] = { 0, 0, 0, 0 };
    int8_t port_stick_x[4] = { 0, 0, 0, 0 };
    int8_t port_stick_y[4] = { 0, 0, 0, 0 };
    uint8_t port_err[4] = { 0, 0, 0, 0 };
    int sdl_pump_calls = 0;
    int pad_write_pump_calls = 0;
    int pump_events_on_write = 1;
    bool all_game_input_blocked = false;
    int block_calls = 0;
    int unblock_calls = 0;
    int set_pump_calls = 0;
    int raw_right_stick = 0;
    int raw_left_stick = 0;
    int port_right_stick[4] = { 0, 0, 0, 0 };
    int port_left_stick[4] = { 0, 0, 0, 0 };
    int port_back[4] = { 0, 0, 0, 0 };
    int keyboard_focus = 1;
    int stick_threshold = 0;
    int deadzone[4][2] = { { 20, 20 }, { 20, 20 }, { 20, 20 }, { 20, 20 } };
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
    void BlockGameInput(int32_t blockId);
    void UnblockGameInput(int32_t blockId);
    bool GamepadGameInputBlocked();
    void SetPumpEventsOnWrite(bool enabled);
    bool PumpEventsOnWrite() const;
};

}  // namespace LUS
