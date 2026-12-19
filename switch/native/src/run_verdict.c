#include "run_verdict.h"

#include <stdio.h>

static SssvRunVerdict fail(char* reason, size_t capacity, const char* text) {
    if (reason != NULL && capacity != 0) {
        snprintf(reason, capacity, "%s", text);
    }
    return SSSV_RUN_FAIL;
}

static SssvRunVerdict pass(char* reason, size_t capacity, const char* text) {
    if (reason != NULL && capacity != 0) {
        snprintf(reason, capacity, "%s", text);
    }
    return SSSV_RUN_PASS;
}

SssvRunVerdict sssv_run_verdict(const SssvRunFacts* facts, char* reason, size_t capacity) {
    /* The caller may pass the same buffer as facts->failure_reason. Copy the
       first failure before clearing the output, so the reason cannot erase
       itself. */
    char first_failure[192];
    char diag_failure[192];
    first_failure[0] = '\0';
    diag_failure[0] = '\0';
    if (facts != NULL && facts->failure_reason != NULL) {
        snprintf(first_failure, sizeof(first_failure), "%s", facts->failure_reason);
    }
    if (facts != NULL && facts->diag_reason != NULL) {
        snprintf(diag_failure, sizeof(diag_failure), "%s", facts->diag_reason);
    }
    if (reason != NULL && capacity != 0) {
        reason[0] = '\0';
    }
    if (facts == NULL) {
        return fail(reason, capacity, "no-facts");
    }
    if (facts->diag_failed && facts->diag_first) {
        return fail(reason, capacity,
                    diag_failure[0] != '\0' ? diag_failure : "diagnostic-failure");
    }
    if (facts->failure_active) {
        return fail(reason, capacity,
                    first_failure[0] != '\0' ? first_failure : "unspecified-failure");
    }
    if (facts->diag_failed) {
        return fail(reason, capacity,
                    diag_failure[0] != '\0' ? diag_failure : "diagnostic-failure");
    }
    if (!facts->boot_ok) {
        return fail(reason, capacity, "game-boot");
    }
    if (!facts->game_linked) {
        if (facts->platform_only && facts->frames_run == 0) {
            if (reason != NULL && capacity != 0) {
                snprintf(reason, capacity, "%s", "platform-cutover-only");
            }
            return SSSV_RUN_PLATFORM_ONLY;
        }
        return fail(reason, capacity, "game-not-linked");
    }
    if (facts->pre_boot_exit) {
        if (!facts->bounded && facts->end_reason == SSSV_RUN_END_USER_REQUEST) {
            return pass(reason, capacity, "user-exit");
        }
        return fail(reason, capacity, "run-ended-early");
    }
    if (facts->frames_run == 0) {
        return fail(reason, capacity, "no-run-frame");
    }
    if (facts->game_frames == 0) {
        return fail(reason, capacity, "no-game-frame");
    }
    if (facts->stalled) {
        return fail(reason, capacity, "run-stalled");
    }
    if (facts->bounded) {
        if (facts->end_reason != SSSV_RUN_END_BOUNDED_DEADLINE) {
            return fail(reason, capacity, "run-ended-early");
        }
        return pass(reason, capacity, "ok");
    }
    switch (facts->end_reason) {
        case SSSV_RUN_END_USER_REQUEST:
            return pass(reason, capacity, "user-exit");
        case SSSV_RUN_END_PLATFORM_REQUEST:
            return pass(reason, capacity, "platform-exit");
        case SSSV_RUN_END_BOUNDED_DEADLINE:
            return fail(reason, capacity, "unexpected-deadline");
        case SSSV_RUN_END_NONE:
        default:
            return fail(reason, capacity, "run-ended-without-exit");
    }
}

const char* sssv_run_verdict_name(SssvRunVerdict verdict) {
    switch (verdict) {
        case SSSV_RUN_PASS:
            return "PASS";
        case SSSV_RUN_PLATFORM_ONLY:
            return "PLATFORM_ONLY";
        default:
            return "FAIL";
    }
}

const char* sssv_run_end_reason_name(SssvRunEndReason reason) {
    switch (reason) {
        case SSSV_RUN_END_BOUNDED_DEADLINE:
            return "bounded-deadline";
        case SSSV_RUN_END_USER_REQUEST:
            return "user-exit";
        case SSSV_RUN_END_PLATFORM_REQUEST:
            return "platform-exit";
        case SSSV_RUN_END_NONE:
        default:
            return "none";
    }
}
