/* Consecutive-poll user-exit shortcut policy (legacy D-53 contract).
 *
 * Minus+ZR held for 20 consecutive main-loop polls requests a clean exit.
 * Both buttons remain unmapped as gameplay controls; Plus is unmodified N64
 * Start. The Switch platform layer supplies the raw combo state; this pure
 * state machine is shared with host tests.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_EXIT_COMBO_POLLS 20

typedef struct SssvExitCombo {
    int consecutive_polls;
    int triggered;
} SssvExitCombo;

void sssv_exit_combo_reset(SssvExitCombo* state);

/* Returns 1 once when the combo has been held for SSSV_EXIT_COMBO_POLLS
 * consecutive polls; remains latched until the combo is released. A single
 * released poll resets the count. */
int sssv_exit_combo_step(SssvExitCombo* state, int combo_held);

#ifdef __cplusplus
}
#endif
