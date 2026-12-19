/*
 * The native run verdict. This is the only place that decides PASS/FAIL.
 *
 * `native_main.cpp` collects facts; the pure function below applies the rules
 * and produces the first-failure reason. Keeping it pure makes the
 * "one good frame followed by an error", "zero frames", bounded-deadline and
 * normal-user-exit cases testable without a console.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SSSV_RUN_FAIL = 0,
    SSSV_RUN_PASS = 1,
    SSSV_RUN_PLATFORM_ONLY = 2,
} SssvRunVerdict;

typedef enum {
    SSSV_RUN_END_NONE = 0,
    SSSV_RUN_END_BOUNDED_DEADLINE = 1,
    SSSV_RUN_END_USER_REQUEST = 2,
    SSSV_RUN_END_PLATFORM_REQUEST = 3,
} SssvRunEndReason;

typedef struct {
    int game_linked;      /* sssv_native_game_boot is present */
    int platform_only;    /* --platform-checkpoint was passed */
    int boot_ok;          /* game boot returned 0 */
    int bounded;          /* explicit bounded --seconds test mode */
    uint64_t frames_run;  /* run_frame calls that returned 0 */
    uint64_t game_frames; /* frames the renderer executed and presented */
    SssvRunEndReason end_reason; /* explicit cause of loop termination */
    int stalled;          /* no new game frame within the bounded stall window */
    int failure_active;   /* the shared first-failure record is set */
    const char* failure_reason;
    int diag_failed;      /* durable startup diagnostic write/open failed */
    int diag_first;       /* diagnostic failure occurred before any runtime failure */
    const char* diag_reason;
    int pre_boot_exit;    /* user exited a startup screen before game boot */
} SssvRunFacts;

SssvRunVerdict sssv_run_verdict(const SssvRunFacts* facts, char* reason, size_t capacity);

const char* sssv_run_verdict_name(SssvRunVerdict verdict);
const char* sssv_run_end_reason_name(SssvRunEndReason reason);

#ifdef __cplusplus
}
#endif
