/*
 * The native run verdict. This is the only place that decides PASS/FAIL.
 *
 * `native_main.cpp` collects facts; the pure function below applies the rules
 * and produces the first-failure reason. Keeping it pure makes the
 * "one good frame followed by an error" and "zero frames" cases testable
 * without a console.
 */

#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SSSV_RUN_FAIL = 0,
    SSSV_RUN_PASS = 1,
    SSSV_RUN_PLATFORM_ONLY = 2,
} SssvRunVerdict;

typedef struct {
    int game_linked;      /* sssv_native_game_boot is present */
    int platform_only;    /* --platform-checkpoint was passed */
    int boot_ok;          /* game boot returned 0 */
    int frames_run;       /* run_frame calls that returned 0 */
    int game_frames;      /* frames the renderer executed and presented */
    int deadline_reached; /* the run loop ended because --seconds expired */
    int stalled;          /* no new game frame within the stall window */
    int failure_active;   /* the shared first-failure record is set */
    const char* failure_reason;
    int diag_failed;      /* durable startup diagnostic write/open failed */
    int diag_first;       /* diagnostic failure occurred before any runtime failure */
    const char* diag_reason;
} SssvRunFacts;

SssvRunVerdict sssv_run_verdict(const SssvRunFacts* facts, char* reason, size_t capacity);

const char* sssv_run_verdict_name(SssvRunVerdict verdict);

#ifdef __cplusplus
}
#endif
