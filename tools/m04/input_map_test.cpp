// SSSVRecomp-NX 2026-12-12 (M04-T01) - host fixture for the native pad mapping.
//
// This proves the deterministic button/axis mapping and normalization only.
// Physical Switch controller operation and guest delivery require the hardware
// runs documented in docs/m04/.

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "../../switch/game/src/native_input_map.h"

namespace {
    int g_checks = 0;
    int g_failures = 0;

    void Check(const char* name, bool condition, const char* detail = "") {
        g_checks++;
        if (condition) {
            std::printf("[PASS] %s\n", name);
        }
        else {
            g_failures++;
            std::printf("[FAIL] %s %s\n", name, detail);
        }
    }

    bool Near(float a, float b) {
        return std::fabs(a - b) < 1e-5f;
    }

    void CheckMask(const char* name, uint64_t hid, uint16_t expected) {
        const auto mapped = sssvnx::input::MapNativePad(hid, 0, 0, 0, 0);
        char detail[128];
        std::snprintf(detail, sizeof(detail), "expected=0x%04X actual=0x%04X",
                      expected, mapped.buttons);
        Check(name, mapped.buttons == expected, detail);
    }
}

int main() {
    using namespace sssvnx::input;

    const auto neutral = MapNativePad(0, 0, 0, 0, 0);
    Check("neutral-no-buttons", neutral.buttons == 0);
    Check("neutral-axis-zero", Near(neutral.x, 0.0f) && Near(neutral.y, 0.0f));

    CheckMask("switch-a-to-n64-a", kHidA, kN64A);
    CheckMask("switch-b-to-n64-b", kHidB, kN64B);
    CheckMask("switch-zl-to-n64-z", kHidZL, kN64Z);
    CheckMask("switch-plus-to-n64-start", kHidPlus, kN64Start);
    CheckMask("switch-l-to-n64-l", kHidL, kN64L);
    CheckMask("switch-r-to-n64-r", kHidR, kN64R);
    CheckMask("dpad-up", kHidUp, kN64DpadUp);
    CheckMask("dpad-down", kHidDown, kN64DpadDown);
    CheckMask("dpad-left", kHidLeft, kN64DpadLeft);
    CheckMask("dpad-right", kHidRight, kN64DpadRight);
    CheckMask("unmapped-x", kHidX, 0);
    CheckMask("unmapped-y", kHidY, 0);
    CheckMask("unmapped-zr", kHidZR, 0);
    CheckMask("unmapped-stick-clicks", kHidStickL | kHidStickR, 0);
    CheckMask("minus-alone-is-not-gameplay", kHidMinus, 0);
    CheckMask("minus-plus-keeps-start", kHidMinus | kHidPlus, kN64Start);
    CheckMask("exit-combo-bits-are-unmapped", kHidMinus | kHidZR, 0);
    CheckMask("plus-alone-is-start", kHidPlus, kN64Start);

    auto right = MapNativePad(0, 32767, 0, 0, 0);
    Check("left-stick-full-right", Near(right.x, 1.0f) && Near(right.y, 0.0f));
    auto left = MapNativePad(0, -32767, 0, 0, 0);
    Check("left-stick-full-left", Near(left.x, -1.0f) && Near(left.y, 0.0f));
    auto up = MapNativePad(0, 0, 32767, 0, 0);
    Check("left-stick-full-up-positive-y", Near(up.x, 0.0f) && Near(up.y, 1.0f));
    auto down = MapNativePad(0, 0, -32767, 0, 0);
    Check("left-stick-full-down-negative-y", Near(down.y, -1.0f));
    auto clamp = MapNativePad(0, -32768, -32768, 0, 0);
    Check("left-stick-clamped-to-minus-one", Near(clamp.x, -1.0f) && Near(clamp.y, -1.0f));

    auto center_noise = MapNativePad(0, 100, -80, 0, 0);
    Check("center-noise-deadzoned", Near(center_noise.x, 0.0f) && Near(center_noise.y, 0.0f));
    auto inside = MapNativePad(0, 0.05f * 32767.0f, 0, 0, 0);
    Check("inside-deadzone-zero", Near(inside.x, 0.0f));
    auto edge = MapNativePad(0, 5243, 0, 0, 0);
    Check("outside-deadzone-rescaled", Near(edge.x, 0.0869731f));

    auto diagonal_left = MapNativePad(0, 23170, 23170, 0, 0);
    Check("left-stick-diagonal-preserved",
          diagonal_left.x > 0.6f && diagonal_left.y > 0.6f &&
          Near(diagonal_left.x, diagonal_left.y));
    auto released = MapNativePad(0, 0, 0, 0, 0);
    Check("return-to-neutral", released.buttons == 0 &&
          Near(released.x, 0.0f) && Near(released.y, 0.0f));

    auto c_left = MapNativePad(0, 0, 0, -32767, 0);
    Check("right-stick-left-c-left", c_left.buttons == kN64CLeft);
    auto c_right = MapNativePad(0, 0, 0, 32767, 0);
    Check("right-stick-right-c-right", c_right.buttons == kN64CRight);
    auto c_up = MapNativePad(0, 0, 0, 0, 32767);
    Check("right-stick-up-c-up", c_up.buttons == kN64CUp);
    auto c_down = MapNativePad(0, 0, 0, 0, -32767);
    Check("right-stick-down-c-down", c_down.buttons == kN64CDown);
    auto c_below = MapNativePad(0, 0, 0, 0.49f * 32767.0f, 0);
    Check("right-stick-below-threshold-inactive", c_below.buttons == 0);
    auto c_at = MapNativePad(0, 0, 0, 16384, 0);
    Check("right-stick-at-threshold-active", c_at.buttons == kN64CRight);
    auto c_diag = MapNativePad(0, 0, 0, 0.6f * 32767.0f, 0.6f * 32767.0f);
    Check("right-stick-diagonal-two-c-buttons",
          c_diag.buttons == (kN64CRight | kN64CUp));

    auto held_neutral_a = MapNativePad(0, 0, 0, 0, 0);
    auto held_neutral_b = MapNativePad(0, 0, 0, 0, 0);
    Check("repeated-neutral-calls-stable",
          held_neutral_a.buttons == held_neutral_b.buttons &&
          Near(held_neutral_a.x, held_neutral_b.x) &&
          Near(held_neutral_a.y, held_neutral_b.y));
    auto held_a_first = MapNativePad(kHidA, 0, 0, 0, 0);
    auto held_a_second = MapNativePad(kHidA, 0, 0, 0, 0);
    Check("held-button-level-semantics",
          held_a_first.buttons == kN64A && held_a_second.buttons == kN64A);

    Check("exit-combo-requires-both-bits",
          !IsExitCombo(kHidMinus) && !IsExitCombo(kHidZR) &&
          IsExitCombo(kHidMinus | kHidZR));
    int combo_polls = 0;
    for (int i = 0; i < kExitComboPolls - 1; i++) {
        combo_polls = StepComboPolls(combo_polls, true);
    }
    Check("exit-combo-not-before-threshold", combo_polls == kExitComboPolls - 1);
    combo_polls = StepComboPolls(combo_polls, true);
    Check("exit-combo-reaches-threshold", combo_polls == kExitComboPolls);
    for (int i = 0; i < 100000; i++) {
        combo_polls = StepComboPolls(combo_polls, true);
    }
    Check("exit-combo-counter-capped", combo_polls == kExitComboPolls);
    Check("exit-combo-release-resets", StepComboPolls(10, false) == 0);

    Check("presence-rule-empty-style-disconnected", !StyleSetConnected(0));
    Check("presence-rule-any-style-connected",
          StyleSetConnected(1) && StyleSetConnected(0x80000000u));

    std::printf("M04-INPUT-MAP: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
