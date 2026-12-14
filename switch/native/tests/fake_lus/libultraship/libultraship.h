#pragma once

#include <cstdint>

struct OSContPad {
    uint16_t button;
    int8_t stick_x;
    int8_t stick_y;
    uint8_t err_no;
    int16_t gyro_x;
    int16_t gyro_y;
    int8_t right_stick_x;
    int8_t right_stick_y;
};
