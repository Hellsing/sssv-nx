#pragma once
#include <stdint.h>

namespace Ship {
class ControllerStick {
  public:
    int GetDeadzonePercentage() const { return deadzone; }
    void SetDeadzone(uint8_t percent, bool saveToConfig = true) {
        (void)saveToConfig;
        deadzone = percent;
        ++set_calls;
    }
    int deadzone = 20;
    int set_calls = 0;
};
}
