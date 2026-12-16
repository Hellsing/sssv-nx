/* Guest graphics worker <-> renderer owner hand-off (M04A N05/N06). */
#pragma once

#include <stdint.h>

#include "sssvnx_scene_observe.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t* words;        /* translated F3DGfx packets, 16 bytes each */
    uint32_t word_count;    /* number of 64-bit words (2 per packet) */
    const void* framebuffer;/* game framebuffer this task renders for */
    uint32_t flags;         /* OSScTask flags */
    int32_t s2dex;          /* reserved: the translator rejects S2DEX */
    int32_t reserved;
    uint32_t sequence;      /* assigned by the bridge */
    uint32_t sprite_draws;  /* Sprite2D draws expanded in this task */
    uint32_t sprite_rectangles; /* textured rectangles they produced */
    uint32_t arena_peak_words;  /* peak translator arena use for this task */
    SssvSceneSnapshot scene;    /* producer snapshot bound to this task */
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    int32_t diag_overlay2_tracked; /* diagnostic-only tracked overlay-2 task */
#endif
} SssvNativeGfxJob;

void sssv_native_gfx_job_init(void);

/* Stop accepting/retiring jobs. Called before the renderer is destroyed so a
   worker blocked on a pending frame can leave instead of waiting forever. */
void sssv_native_gfx_job_abort(void);

/* Distinct from a render failure: the job was aborted because shutdown began.
   The scheduler worker must not turn this into a run failure. */
#define SSSV_NATIVE_GFX_ABORTED (-2)

/* Worker: wait until no job is in flight. The caller may then translate into
   the shared arena without overwriting a list the renderer still owns.
   Returns 0 when idle, -1 on a real conflict, -2 when shutdown has begun. */
int sssv_native_gfx_job_wait_idle(void);

/* Release a reservation taken by wait_idle() when translation fails and no
   job will be published. */
void sssv_native_gfx_job_cancel(void);

/* Worker: publish one already-translated frame. Returns 0 only after
   execution; the arena must not be reused until this returns. */
int sssv_native_gfx_job_run(const SssvNativeGfxJob* job);

/* Owner: wait for a job (0 = timeout). */
int sssv_native_gfx_job_wait(SssvNativeGfxJob* out, uint64_t timeout_ns);

/* Owner: retire the current job; 0 means the consumer contract was met. */
void sssv_native_gfx_job_finish(int status);

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
/* Diagnostic-only weak hook: scheduler worker reports whether the tracked
   overlay-2 task's completion message was posted (1) or failed (0). Weak so
   diagnostic platform-only builds without gfx_submit.cpp still link. */
void sssv_native_gfx_diag_overlay2_scheduler_done(int posted) __attribute__((weak));
#endif

void sssv_native_gfx_mark_failure(const char* reason);
int sssv_native_gfx_failed(void);
const char* sssv_native_gfx_failure_reason(void);
uint32_t sssv_native_gfx_failure_count(void);

#ifdef __cplusplus
}
#endif
