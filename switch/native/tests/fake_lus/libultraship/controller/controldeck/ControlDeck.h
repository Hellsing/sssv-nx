#pragma once

#include <cstdint>
#include <memory>

#include <libultraship/libultraship.h>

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
};

FakeLusState& FakeLus();

class ControlDeck {
  public:
    virtual ~ControlDeck() = default;
    void Init(uint8_t* controllerBits);
    void WriteToPad(void* pad);
    std::shared_ptr<int> GetControllerByPort(uint8_t port);
};

}  // namespace LUS
