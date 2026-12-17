#include "native_exit.h"

#include <stddef.h>

void sssv_exit_combo_reset(SssvExitCombo* state) {
    if (state == NULL) {
        return;
    }
    state->consecutive_polls = 0;
    state->triggered = 0;
}

int sssv_exit_combo_step(SssvExitCombo* state, int combo_held) {
    if (state == NULL) {
        return 0;
    }
    if (!combo_held) {
        state->consecutive_polls = 0;
        state->triggered = 0;
        return 0;
    }
    if (state->triggered) {
        return 1;
    }
    if (state->consecutive_polls < SSSV_EXIT_COMBO_POLLS) {
        ++state->consecutive_polls;
    }
    if (state->consecutive_polls >= SSSV_EXIT_COMBO_POLLS) {
        state->triggered = 1;
        return 1;
    }
    return 0;
}

int sssv_exit_combo_buttons_held(unsigned long long buttons,
                                 unsigned long long minus_button,
                                 unsigned long long zr_button) {
    return (buttons & minus_button) != 0 && (buttons & zr_button) != 0;
}
