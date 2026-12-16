/*
 * Hand-off between the guest graphics worker and the renderer owner (M04A N05).
 *
 * The guest's scheduler worker runs on the game's own thread. Horizon's
 * Fast3D/deko3d surface is created on the main thread during platform init, so
 * the main thread remains the only thread that executes Fast3D commands,
 * presents and reads a framebuffer. The worker translates one task and blocks
 * until that frame has been consumed, which keeps the N06 done-message ordering
 * exact: exactly one completion per accepted task, after execution.
 *
 * Only one frame is in flight; the guest never has more than one outstanding
 * graphics task on this route.
 */

#include <switch.h>

#include <stdio.h>
#include <string.h>

#include "gfx_bridge.h"
#include "run_state.h"
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "native_snapshot.h"
#endif

static Mutex g_mutex;
static CondVar g_jobReady;
static CondVar g_jobDone;
static int g_syncReady;
static int g_hasJob;
static int g_hasResult;
static int g_result;
static SssvNativeGfxJob g_job;
static int g_failed;
static char g_failure[192];
static uint32_t g_sequence;
static int g_stop;
static int g_producerActive;
static int g_translationOwned;

static void ensure_sync(void) {
    if (!g_syncReady) {
        mutexInit(&g_mutex);
        condvarInit(&g_jobReady);
        condvarInit(&g_jobDone);
        g_syncReady = 1;
    }
}

void sssv_native_gfx_job_init(void) {
    ensure_sync();
    mutexLock(&g_mutex);
    g_hasJob = 0;
    g_hasResult = 0;
    g_result = -1;
    g_failed = 0;
    g_failure[0] = '\0';
    g_sequence = 0;
    g_stop = 0;
    g_producerActive = 0;
    g_translationOwned = 0;
    memset(&g_job, 0, sizeof(g_job));
    mutexUnlock(&g_mutex);
}

void sssv_native_gfx_job_abort(void) {
    ensure_sync();
    mutexLock(&g_mutex);
    g_stop = 1;
    condvarWakeAll(&g_jobReady);
    condvarWakeAll(&g_jobDone);
    mutexUnlock(&g_mutex);
}

void sssv_native_gfx_mark_failure(const char* reason) {
    ensure_sync();
    mutexLock(&g_mutex);
    if (!g_failed) {
        g_failed = 1;
        snprintf(g_failure, sizeof(g_failure), "%s", reason != NULL ? reason : "unspecified");
    }
    mutexUnlock(&g_mutex);
    /* One run verdict owns the sticky first failure; the local flag above is
       only the graphics report's own counter. */
    sssv_run_state_fail(reason);
}

int sssv_native_gfx_failed(void) {
    ensure_sync();
    mutexLock(&g_mutex);
    const int failed = g_failed;
    mutexUnlock(&g_mutex);
    return failed;
}

const char* sssv_native_gfx_failure_reason(void) {
    ensure_sync();
    static _Thread_local char reason[192];
    mutexLock(&g_mutex);
    snprintf(reason, sizeof(reason), "%s", g_failure);
    mutexUnlock(&g_mutex);
    return reason;
}

uint32_t sssv_native_gfx_failure_count(void) {
    return g_failed ? 1u : 0u;
}

/*
 * Called on the guest worker thread. Waits until the renderer owner has
 * finished with any previous job, publishes this one, and blocks until the
 * owner reports the consumer result. Returns 0 only when the frame was
 * executed; the caller must not post a done message otherwise.
 */
int sssv_native_gfx_job_wait_idle(void) {
    ensure_sync();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_IDLE,
                      SSSV_SNAP_PHASE_ENTER, NULL);
#endif
    mutexLock(&g_mutex);
    if (g_stop) {
        mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_IDLE,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        return SSSV_NATIVE_GFX_ABORTED;
    }
    if (g_producerActive || g_translationOwned) {
        mutexUnlock(&g_mutex);
        sssv_native_gfx_mark_failure("gfx-second-producer");
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_IDLE,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        return -1;
    }
    while (g_hasJob && !g_stop) {
        condvarWait(&g_jobDone, &g_mutex);
    }
    if (g_stop) {
        mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_IDLE,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        return SSSV_NATIVE_GFX_ABORTED;
    }
    /* Reserve the producer while the caller translates into the shared arena.
       This prevents a second producer from overwriting a list that is about to
       be published. */
    g_translationOwned = 1;
    mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_IDLE,
                      SSSV_SNAP_PHASE_RETURN, NULL);
#endif
    return 0;
}

void sssv_native_gfx_job_cancel(void) {
    ensure_sync();
    mutexLock(&g_mutex);
    g_translationOwned = 0;
    if (!g_hasJob) {
        g_producerActive = 0;
    }
    mutexUnlock(&g_mutex);
}

int sssv_native_gfx_job_run(const SssvNativeGfxJob* job) {
    ensure_sync();
    mutexLock(&g_mutex);
    if (g_stop) {
        g_translationOwned = 0;
        g_producerActive = 0;
        mutexUnlock(&g_mutex);
        return SSSV_NATIVE_GFX_ABORTED;
    }
    if (g_translationOwned) {
        g_translationOwned = 0;
        g_producerActive = 1;
    } else {
        if (g_producerActive) {
            /* The one-producer invariant is enforced, not assumed: a second
               guest thread would otherwise steal the first result. */
            mutexUnlock(&g_mutex);
            sssv_native_gfx_mark_failure("gfx-second-producer");
            return -1;
        }
        g_producerActive = 1;
        while (g_hasJob && !g_stop) {
            condvarWait(&g_jobDone, &g_mutex);
        }
    }
    if (g_stop) {
        g_producerActive = 0;
        g_translationOwned = 0;
        mutexUnlock(&g_mutex);
        return -1;
    }
    g_job = *job;
    g_job.sequence = g_sequence++;
    g_hasJob = 1;
    g_hasResult = 0;
    condvarWakeAll(&g_jobReady);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_RESULT,
                      SSSV_SNAP_PHASE_ENTER, NULL);
#endif
    while (!g_hasResult && !g_stop) {
        condvarWait(&g_jobDone, &g_mutex);
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_JOB_WAIT_RESULT,
                      SSSV_SNAP_PHASE_RETURN, NULL);
#endif
    const int result = g_stop ? SSSV_NATIVE_GFX_ABORTED : g_result;
    const uint32_t sequence = g_job.sequence;
    g_hasResult = 0;
    g_producerActive = 0;
    mutexUnlock(&g_mutex);
    if (result != 0 && result != SSSV_NATIVE_GFX_ABORTED) {
        char reason[128];
        snprintf(reason, sizeof(reason), "render-failed seq=%u status=%d",
                 (unsigned)sequence, result);
        sssv_native_gfx_mark_failure(reason);
    }
    return result;
}

/*
 * Called on the renderer owner (main) thread. Waits up to timeout_ns for a job.
 * Returns 1 with *out filled when a job is available, 0 on timeout.
 */
int sssv_native_gfx_job_wait(SssvNativeGfxJob* out, uint64_t timeout_ns) {
    ensure_sync();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_JOB_WAIT_OWNER,
                      SSSV_SNAP_PHASE_ENTER, NULL);
#endif
    mutexLock(&g_mutex);
    if (g_stop) {
        mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_JOB_WAIT_OWNER,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        return 0;
    }
    if (!g_hasJob && timeout_ns != 0) {
        condvarWaitTimeout(&g_jobReady, &g_mutex, timeout_ns);
    }
    if (!g_hasJob || g_stop) {
        mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_JOB_WAIT_OWNER,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        return 0;
    }
    *out = g_job;
    mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_JOB_WAIT_OWNER,
                      SSSV_SNAP_PHASE_RETURN, NULL);
#endif
    return 1;
}

/* Completes the current job. status 0 means executed; anything else is a
   visible failure and the worker will not post the done message. */
void sssv_native_gfx_job_finish(int status) {
    ensure_sync();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_JOB_FINISH,
                      SSSV_SNAP_PHASE_ENTER, NULL);
#endif
    mutexLock(&g_mutex);
    g_hasJob = 0;
    g_hasResult = 1;
    g_result = status;
    condvarWakeAll(&g_jobDone);
    mutexUnlock(&g_mutex);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_JOB_FINISH,
                      SSSV_SNAP_PHASE_RETURN, NULL);
#endif
}

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
/* Diagnostic-only peek: the next sequence number the bridge will assign. */
uint32_t sssv_native_gfx_diag_next_sequence(void) {
    ensure_sync();
    mutexLock(&g_mutex);
    const uint32_t next = g_sequence;
    mutexUnlock(&g_mutex);
    return next;
}
#endif
