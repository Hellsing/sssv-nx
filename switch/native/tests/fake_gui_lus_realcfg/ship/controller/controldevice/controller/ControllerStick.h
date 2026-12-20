#pragma once
#include <stdint.h>

namespace Ship {
class ControllerStick {
  public:
    int GetDeadzonePercentage() const { return deadzone; }
    void SetDeadzone(uint8_t percent, bool saveToConfig = true) {
        if (saveToConfig) ++save_calls;
        deadzone = percent;
        ++set_calls;
    }
    int deadzone = 20;
    int set_calls = 0;
    int save_calls = 0;
};
}
