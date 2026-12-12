// SSSVRecomp-NX 2026-12-12 (M04-T01) - pure native-pad mapping.
//
// This header is deliberately free of libnx and ultramodern includes so the
// exact button/axis mapping can be checked by a host fixture. native_input.cpp
// static_asserts that the local HID button constants below match the installed
// libnx headers; the values are libnx's HidNpadButton bits (hid.h).
//
// N64 button masks come from the upstream SSSV desktop input definition
// (SSSV-upstream/lib/RecompFrontend/recompinput/include/recompinput/input_types.h,
// DEFINE_N64_BUTTON_INPUTS). The pinned N64ModernRuntime does not expose named
// N64 button constants.

#pragma once

#include <cmath>
#include <cstdint>

namespace sssvnx::input {

    // libnx HidNpadButton bits (hid.h). Verified by static_assert in
    // native_input.cpp against the installed libnx headers.
    inline constexpr uint64_t kHidA      = 1ULL << 0;
    inline constexpr uint64_t kHidB      = 1ULL << 1;
    inline constexpr uint64_t kHidX      = 1ULL << 2;
    inline constexpr uint64_t kHidY      = 1ULL << 3;
    inline constexpr uint64_t kHidStickL = 1ULL << 4;
    inline constexpr uint64_t kHidStickR = 1ULL << 5;
    inline constexpr uint64_t kHidL      = 1ULL << 6;
    inline constexpr uint64_t kHidR      = 1ULL << 7;
    inline constexpr uint64_t kHidZL     = 1ULL << 8;
    inline constexpr uint64_t kHidZR     = 1ULL << 9;
    inline constexpr uint64_t kHidPlus   = 1ULL << 10;
    inline constexpr uint64_t kHidMinus  = 1ULL << 11;
    inline constexpr uint64_t kHidLeft   = 1ULL << 12;
    inline constexpr uint64_t kHidUp     = 1ULL << 13;
    inline constexpr uint64_t kHidRight  = 1ULL << 14;
    inline constexpr uint64_t kHidDown   = 1ULL << 15;

    // N64 controller button masks (input_types.h DEFINE_N64_BUTTON_INPUTS).
    inline constexpr uint16_t kN64A       = 0x8000;
    inline constexpr uint16_t kN64B       = 0x4000;
    inline constexpr uint16_t kN64Z       = 0x2000;
    inline constexpr uint16_t kN64Start   = 0x1000;
    inline constexpr uint16_t kN64DpadUp  = 0x0800;
    inline constexpr uint16_t kN64DpadDown= 0x0400;
    inline constexpr uint16_t kN64DpadLeft= 0x0200;
    inline constexpr uint16_t kN64DpadRight=0x0100;
    inline constexpr uint16_t kN64L       = 0x0020;
    inline constexpr uint16_t kN64R       = 0x0010;
    inline constexpr uint16_t kN64CUp     = 0x0008;
    inline constexpr uint16_t kN64CDown   = 0x0004;
    inline constexpr uint16_t kN64CLeft   = 0x0002;
    inline constexpr uint16_t kN64CRight  = 0x0001;

    // Initial engineering deadzone. Switch sticks report centre noise and the
    // upstream RecompFrontend applies a per-axis deadzone before the Runtime's
    // convert_to_n64_range(). 8% keeps the neutral frame at zero without
    // shrinking the usable range materially. Not a tuning campaign.
    inline constexpr float kStickDeadzone = 0.08f;

    // Right-stick digital C-button threshold. Matches the upstream/BM64Switch
    // controller analog-to-digital threshold (0.5). Both axes may activate at
    // once on a diagonal; that is deliberate.
    inline constexpr float kCButtonThreshold = 0.5f;

    // Application-exit shortcut and the pad-presence rule are pure so the host
    // fixture can cover them without libnx.
    inline constexpr int kExitComboPolls = 20;

    inline bool IsExitCombo(uint64_t hid_buttons) {
        return (hid_buttons & (kHidMinus | kHidZR)) == (kHidMinus | kHidZR);
    }

    inline int StepComboPolls(int polls, bool combo) {
        if (!combo) {
            return 0;
        }
        return polls < kExitComboPolls ? polls + 1 : polls;
    }

    inline bool StyleSetConnected(uint32_t style_set) {
        return style_set != 0;
    }

    struct MappedInput {
        uint16_t buttons;
        float x;
        float y;
    };

    inline float NormalizeStickAxis(int32_t value) {
        float normalized = static_cast<float>(value) / 32767.0f;
        if (normalized > 1.0f) {
            return 1.0f;
        }
        if (normalized < -1.0f) {
            return -1.0f;
        }
        return normalized;
    }

    inline float ApplyStickDeadzone(float value) {
        if (std::fabs(value) < kStickDeadzone) {
            return 0.0f;
        }
        const float scaled = (value > 0.0f) ? (value - kStickDeadzone)
                                            : (value + kStickDeadzone);
        return scaled / (1.0f - kStickDeadzone);
    }

    // libnx stick axes are x+ right and y+ up (JOYSTICK_MAX 0x7FFF), which is
    // already the normalized orientation the Runtime's convert_to_n64_range()
    // expects. No axis inversion is applied here.
    inline MappedInput MapNativePad(uint64_t hid_buttons,
                                    int32_t left_x, int32_t left_y,
                                    int32_t right_x, int32_t right_y) {
        uint16_t buttons = 0;
        if (hid_buttons & kHidA)      buttons |= kN64A;
        if (hid_buttons & kHidB)      buttons |= kN64B;
        if (hid_buttons & kHidZL)     buttons |= kN64Z;
        if (hid_buttons & kHidPlus)   buttons |= kN64Start;
        if (hid_buttons & kHidL)      buttons |= kN64L;
        if (hid_buttons & kHidR)      buttons |= kN64R;
        if (hid_buttons & kHidUp)     buttons |= kN64DpadUp;
        if (hid_buttons & kHidDown)   buttons |= kN64DpadDown;
        if (hid_buttons & kHidLeft)   buttons |= kN64DpadLeft;
        if (hid_buttons & kHidRight)  buttons |= kN64DpadRight;

        // The application-exit modifier is Minus+ZR, both unmapped as game
        // controls, so the shortcut never produces a Start edge in the game.
        // Plus remains N64 Start unconditionally.

        const float left_x_norm = ApplyStickDeadzone(NormalizeStickAxis(left_x));
        const float left_y_norm = ApplyStickDeadzone(NormalizeStickAxis(left_y));
        const float right_x_norm = NormalizeStickAxis(right_x);
        const float right_y_norm = NormalizeStickAxis(right_y);

        if (right_x_norm <= -kCButtonThreshold) buttons |= kN64CLeft;
        if (right_x_norm >= kCButtonThreshold)  buttons |= kN64CRight;
        if (right_y_norm >= kCButtonThreshold)  buttons |= kN64CUp;
        if (right_y_norm <= -kCButtonThreshold) buttons |= kN64CDown;

        return MappedInput{ buttons, left_x_norm, left_y_norm };
    }

} // namespace sssvnx::input
