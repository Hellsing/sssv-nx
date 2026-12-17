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

/* Returns 1 on the SSSV_EXIT_COMBO_POLLS-th consecutive held poll and on every
 * subsequent held poll while latched; a single released poll clears the latch
 * and resets the count. */
int sssv_exit_combo_step(SssvExitCombo* state, int combo_held);

/* Pure raw-button predicate: both documented buttons must be held; all other
 * button bits are ignored. The Switch platform layer supplies its HID masks. */
int sssv_exit_combo_buttons_held(unsigned long long buttons,
                                 unsigned long long minus_button,
                                 unsigned long long zr_button);

#ifdef __cplusplus
}
#endif
