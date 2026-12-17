/*
 * Synchronization between the original game's CPU framebuffer consumers
 * (thread 7) and the renderer owner (main thread).
 *
 * The guest thread requests a coherent N64 framebuffer image and blocks; the
 * renderer owner services the request between frames on the main thread, where
 * the SDK/GPU readback is safe, then wakes the guest. Only one request is
 * outstanding; shutdown aborts blocked requests without reporting a false
 * success.
 */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_FB_SYNC_OK 0
#define SSSV_FB_SYNC_FAILED (-1)
#define SSSV_FB_SYNC_ABORTED (-2)

typedef int (*SssvFramebufferSyncServiceFn)(void* user, void* destination,
                                            char* reason, size_t reason_size);

/* Reset state; only call when no request/service thread is active. */
void sssv_native_framebuffer_sync_reset(void);
void sssv_native_framebuffer_sync_set_service(SssvFramebufferSyncServiceFn service,
                                              void* user);
/* May be called from any thread; wakes blocked consumers and owner waiters.
   An in-flight service completes before its owning consumer is released, and
   the result is reported as SSSV_FB_SYNC_ABORTED rather than a run failure. */
void sssv_native_framebuffer_sync_abort(void);

/* Guest thread: wait until destination holds the coherent previous frame.
   Concurrent guest callers are serialized (one outstanding request). Returns
   SSSV_FB_SYNC_OK, SSSV_FB_SYNC_FAILED (also recorded via
   sssv_native_gfx_mark_failure) or SSSV_FB_SYNC_ABORTED. */
int sssv_native_framebuffer_sync_consumer(void* destination);

/* Renderer owner: service at most one pending request. Returns 1 when a
   request was consumed (success or failure), 0 when none was pending.
   Must not be called concurrently with itself or reset(). */
int sssv_native_framebuffer_sync_service_one(void);
int sssv_native_framebuffer_sync_has_request(void);

#ifdef __cplusplus
}
#endif
