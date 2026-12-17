#pragma once

/*
 * Diagnostic-only guest checkpoint helpers for the staged game sources.
 *
 * Included only by sources produced by stage_game_sources.py --diagnostic
 * (and only when overlay2 is linked). The stage codes are synchronized with
 * the SssvSnapStage enum in switch/native/src/native_snapshot.h and verified
 * by switch/native/tests/test_guest_diag_staging.py. Every call is wrapped in
 * `#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC` at the
 * injection site so production compilation never sees the calls.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sssv_native_diag_guest_checkpoint(unsigned int stage, unsigned int phase,
                                       unsigned long long loop,
                                       long long v0, long long v1, long long v2,
                                       long long v3, long long v4, long long v5,
                                       long long v6, long long v7);

#ifdef __cplusplus
}
#endif

#define SSSV_DIAG_STAGE_GUEST_FRAME         130u
#define SSSV_DIAG_STAGE_GUEST_SCRIPT        131u
#define SSSV_DIAG_STAGE_GUEST_ENTITY        132u
#define SSSV_DIAG_STAGE_GUEST_COLLISION     133u
#define SSSV_DIAG_STAGE_GUEST_PARTICLE      134u
#define SSSV_DIAG_STAGE_GUEST_PROGRESS      135u
#define SSSV_DIAG_STAGE_GUEST_SYNC          136u
#define SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC  137u
#define SSSV_DIAG_STAGE_GUEST_WORLD         138u
#define SSSV_DIAG_STAGE_GUEST_GAMEPLAY      139u

static inline long long sssv_diag_u32le(const void *p) {
    const unsigned char *b = (const unsigned char *)p;
    return (long long)((unsigned)b[0] | ((unsigned)b[1] << 8) |
                       ((unsigned)b[2] << 16) | ((unsigned)b[3] << 24));
}

static inline long long sssv_diag_ptr(const void *p) {
    return (long long)(uintptr_t)p;
}
