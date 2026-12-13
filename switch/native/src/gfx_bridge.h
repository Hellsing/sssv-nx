/* Guest graphics worker <-> renderer owner hand-off (M04A N05/N06). */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t* words;        /* translated F3DGfx packets, 16 bytes each */
    uint32_t word_count;    /* number of 64-bit words (2 per packet) */
    const void* framebuffer;/* game framebuffer this task renders for */
    uint32_t flags;         /* OSScTask flags */
    int32_t s2dex;          /* 1 when the source stream is S2DEX */
    int32_t reserved;
    uint32_t sequence;      /* assigned by the bridge */
} SssvNativeGfxJob;

void sssv_native_gfx_job_init(void);

/* Stop accepting/retiring jobs. Called before the renderer is destroyed so a
   worker blocked on a pending frame can leave instead of waiting forever. */
void sssv_native_gfx_job_abort(void);

/* Worker: translate + submit one frame. Returns 0 only after execution. */
int sssv_native_gfx_job_run(const SssvNativeGfxJob* job);

/* Owner: wait for a job (0 = timeout). */
int sssv_native_gfx_job_wait(SssvNativeGfxJob* out, uint64_t timeout_ns);

/* Owner: retire the current job; 0 means the consumer contract was met. */
void sssv_native_gfx_job_finish(int status);

void sssv_native_gfx_mark_failure(const char* reason);
int sssv_native_gfx_failed(void);
const char* sssv_native_gfx_failure_reason(void);
uint32_t sssv_native_gfx_failure_count(void);

#ifdef __cplusplus
}
#endif
