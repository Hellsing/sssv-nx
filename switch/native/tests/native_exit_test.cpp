#include "../src/native_exit.h"

#include <cstdio>
#include <cstring>

namespace {
int g_checks = 0;
int g_failures = 0;
void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}
}  // namespace

int main() {
    SssvExitCombo state;
    std::memset(&state, 0xA5, sizeof(state));
    sssv_exit_combo_reset(&state);
    Check(state.consecutive_polls == 0, "reset clears poll count");
    Check(state.triggered == 0, "reset clears trigger");
    Check(sssv_exit_combo_step(nullptr, 1) == 0, "null state safe");

    for (int i = 1; i < SSSV_EXIT_COMBO_POLLS; ++i) {
        Check(sssv_exit_combo_step(&state, 1) == 0,
              "combo below threshold does not trigger");
        Check(state.consecutive_polls == i, "combo poll count increments");
    }
    Check(sssv_exit_combo_step(&state, 1) == 1,
          "combo triggers on the 20th consecutive poll");
    Check(state.triggered == 1, "combo trigger latched");
    Check(sssv_exit_combo_step(&state, 1) == 1, "trigger remains latched while held");
    Check(sssv_exit_combo_step(&state, 0) == 0, "release clears trigger edge");
    Check(state.consecutive_polls == 0, "release resets poll count");
    Check(sssv_exit_combo_step(&state, 1) == 0,
          "rehold restarts the consecutive poll count");
    for (int i = 2; i < SSSV_EXIT_COMBO_POLLS; ++i) {
        Check(sssv_exit_combo_step(&state, 1) == 0,
              "rehold below threshold does not trigger");
    }
    Check(sssv_exit_combo_step(&state, 1) == 1,
          "rehold triggers on the 20th poll");

    // A single dropped poll breaks the hold requirement.
    sssv_exit_combo_reset(&state);
    for (int i = 1; i <= SSSV_EXIT_COMBO_POLLS - 1; ++i) {
        (void)sssv_exit_combo_step(&state, 1);
    }
    Check(sssv_exit_combo_step(&state, 0) == 0, "dropped poll resets hold");
    Check(sssv_exit_combo_step(&state, 1) == 0, "must hold again after drop");

    // Threshold is explicit, not accidental.
    Check(SSSV_EXIT_COMBO_POLLS == 20, "exit combo threshold matches D-53");

    // Raw button mask predicate: both documented buttons must be held, with
    // any other button bits ignored.
    const unsigned long long kMinus = 1ULL << 4;
    const unsigned long long kZr = 1ULL << 7;
    const unsigned long long kOther = 1ULL << 12;
    Check(sssv_exit_combo_buttons_held(kMinus | kZr, kMinus, kZr) == 1,
          "mask predicate accepts both documented buttons");
    Check(sssv_exit_combo_buttons_held(kMinus | kZr | kOther, kMinus, kZr) == 1,
          "mask predicate ignores unrelated held buttons");
    Check(sssv_exit_combo_buttons_held(kMinus, kMinus, kZr) == 0,
          "mask predicate rejects Minus alone");
    Check(sssv_exit_combo_buttons_held(kZr, kMinus, kZr) == 0,
          "mask predicate rejects ZR alone");
    Check(sssv_exit_combo_buttons_held(kOther, kMinus, kZr) == 0,
          "mask predicate rejects neither button");
    Check(sssv_exit_combo_buttons_held(0, kMinus, kZr) == 0,
          "mask predicate rejects empty input");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
