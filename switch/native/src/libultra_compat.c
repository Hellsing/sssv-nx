/*
 * libultra services that the pinned mkst/sssv code calls but that
 * libultraship-nx does not provide (13 entry points at pin 90af8e5).
 *
 * This file is compiled as C against the game's own N64 SDK headers, so the
 * call ABI matches the game exactly. Where libultraship owns the same concept
 * (message queues, VI, AI, PI, EEPROM, controller) its implementation is
 * linked instead; this file only fills the gaps.
 *
 * Pointer width is a hard boundary: N64 display lists and game structs carry
 * 32-bit addresses. osVirtualToPhysical() refuses to truncate a host pointer
 * silently. The N04 address model must place game-visible memory below 4 GiB
 * (or introduce an explicit 32-bit arena base); until then a high pointer is a
 * fatal, logged condition rather than corruption.
 */

#include <switch.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <ultra64.h>
#include <PR/sched.h>
#include <PR/ultralog.h>

#include "gfx_bridge.h"
#include "native_policy.h"
#include "overlay_dispatch.h"
#include "platform.h"
#include "run_state.h"
#include "sched_audio_route.h"
#include "sched_core.h"
#include "sssvnx_gfx_token.h"
#include "sssvnx_mods.h"
#ifdef SSSVNX_NATIVE_AUDIO
#include "audio_task.h"
#endif
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "native_snapshot.h"
#endif

#define SSSVNX_MAX_THREADS 16
#define SSSVNX_MAX_CLIENTS 8

static int map_priority(OSPri p);

typedef struct {
    OSThread* thread;
    Thread handle;
    int id;
    int used;
    int started;
} SssvNativeThreadSlot;

static SssvNativeThreadSlot g_threads[SSSVNX_MAX_THREADS];
static Mutex g_threadMutex;
static int g_threadMutexReady = 0;
static OSMesgQueue g_schedulerCmdQ;
static OSMesg g_schedulerCmdMessages[8];
static OSMesgQueue* g_clientQueues[SSSVNX_MAX_CLIENTS];
static int g_clientCount = 0;
#ifdef SSSVNX_NATIVE_AUDIO
static OSMesgQueue g_audioCmdQ;
static OSMesg g_audioCmdMessages[8];
static Thread g_audioWorkerThread;
static u8 g_audioWake;
static volatile int g_audioSchedulerStarted = 0;
static volatile int g_audioSchedulerFatal = 0;
static void scheduler_audio_worker_thread(void* arg);
#endif
static OSScMsg g_retraceMsg;
static OSMesgQueue* g_eventQueues[OS_NUM_EVENTS];
static OSMesg g_eventMessages[OS_NUM_EVENTS];
static Mutex g_mqMutex;
static CondVar g_mqCond;
static int g_mqReady = 0;
static Thread g_retraceThread;
static Thread g_workerThread;
static u8 g_schedulerWake;
static int g_schedulerStarted = 0;
static volatile int g_schedulerStop = 0;
static volatile int g_schedulerFatal = 0;
static u8 g_contChannels = 1;
static int g_initialized = 0;
static int g_retraceLoggedEnter = 0;
static int g_retraceLoggedFirst = 0;
static int g_workerLoggedEnter = 0;
static int g_overlayFrameLoggedEnter = 0;
static int g_overlayFrameLoggedReturn = 0;

/* Implemented by the native game glue when the renderer path is wired. Returns
   0 only when the frame was consumed by the renderer. */
extern int sssv_native_gfx_submit_task(void* task) __attribute__((weak));

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
/* The diagnostic hook lives in gfx_submit.cpp, which is linked only in game
   builds; the weak declaration from gfx_bridge.h keeps platform-only
   diagnostic builds linkable. */
static void diag_overlay2_scheduler_done(int posted) {
    if (sssv_native_gfx_diag_overlay2_scheduler_done != NULL) {
        sssv_native_gfx_diag_overlay2_scheduler_done(posted);
    }
}
#endif

/* Overlay entry points are linked from overlay1_6384F0.c / overlay2_6A6500.c.
   Declared here instead of including functions.us.h: that header declares
   libc names with the IDO signatures, which conflict with newlib in this TU.
   Overlay 2 is gated: referencing its entry pulls an incomplete overlay data
   closure (see docs/m04a/native-source-route.md). Until that closure exists,
   the game build fails the run explicitly when gameplay is entered. */
void func_80294E50_6384F0(void);
#if defined(SSSVNX_NATIVE_OVERLAY2_LINKED)
void func_80294E50_6A6500(void);
#endif

static void ensure_mq_lock(void) {
    if (!g_mqReady) {
        mutexInit(&g_mqMutex);
        condvarInit(&g_mqCond);
        g_mqReady = 1;
    }
}

void osInitialize(void) {
    if (!g_initialized) {
        g_initialized = 1;
        ensure_mq_lock();
        printf("SSSV_NATIVE_LIBULTRA osInitialize\n");
        fflush(stdout);
    }
}

void osSyncPrintf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    fflush(stdout);
}

u32 osVirtualToPhysical(void* addr) {
    /* N05: a game-visible 32-bit address is a token, never a truncated host
       pointer. osVirtualToPhysical is known to receive a host pointer, so it
       uses the exact interning path even for a value that looks like a token. */
    return sssvnx_gfx_token_from_ptr_exact(addr);
}

s32 osContSetCh(u8 ch) {
    if (ch == 0 || ch > 4) {
        return -1;
    }
    g_contChannels = ch;
    return 0;
}

void osDpSetStatus(u32 data) {
    (void)data;
}

void osLogEvent(OSLog* log, s16 code, s16 numArgs, ...) {
    (void)log;
    (void)code;
    (void)numArgs;
}

s32 osPfsInit(OSMesgQueue* mq, OSPfs* pfs, int channel) {
    (void)mq;
    (void)pfs;
    (void)channel;
    return -1;
}

/* ------------------------------------------------------------------------- */
/* N64 message queues with the blocking semantics the game requires.          */
/* The pinned libultraship copy returns -1 instead of blocking; these symbols  */
/* are renamed in that target so exactly one implementation exists.          */
/* ------------------------------------------------------------------------- */

void osCreateMesgQueue(OSMesgQueue* mq, OSMesg* msgBuf, s32 count) {
    mq->msgCount = count;
    mq->validCount = 0;
    mq->first = 0;
    mq->msg = msgBuf;
}

s32 osSendMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
#ifdef SSSVNX_NATIVE_AUDIO
    if (mq == &g_schedulerCmdQ && msg != NULL &&
        g_audioSchedulerStarted) {
        const int is_wake = (msg == (OSMesg)&g_schedulerWake ||
                             msg == (OSMesg)&g_audioWake) ? 1 : 0;
        int task_type = -1;
        if (!is_wake) {
            OSScTask* task = (OSScTask*)msg;
            task_type = (int)task->list.t.type;
        }
        if (sssv_native_audio_route(1, is_wake, task_type) ==
            SSSV_NATIVE_AUDIO_ROUTE_AUDIO) {
            mq = &g_audioCmdQ;
        }
    }
#endif
    ensure_mq_lock();
    mutexLock(&g_mqMutex);
    while (mq->validCount >= mq->msgCount) {
        if (flag == OS_MESG_NOBLOCK) {
            mutexUnlock(&g_mqMutex);
            return -1;
        }
        condvarWait(&g_mqCond, &g_mqMutex);
    }
    const s32 index = (mq->first + mq->validCount) % mq->msgCount;
    mq->msg[index] = msg;
    ++mq->validCount;
    condvarWakeAll(&g_mqCond);
    mutexUnlock(&g_mqMutex);
    return 0;
}

s32 osJamMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    ensure_mq_lock();
    mutexLock(&g_mqMutex);
    while (mq->validCount >= mq->msgCount) {
        if (flag == OS_MESG_NOBLOCK) {
            mutexUnlock(&g_mqMutex);
            return -1;
        }
        condvarWait(&g_mqCond, &g_mqMutex);
    }
    mq->first = (mq->first + mq->msgCount - 1) % mq->msgCount;
    mq->msg[mq->first] = msg;
    ++mq->validCount;
    condvarWakeAll(&g_mqCond);
    mutexUnlock(&g_mqMutex);
    return 0;
}

s32 osRecvMesg(OSMesgQueue* mq, OSMesg* msg, s32 flag) {
    ensure_mq_lock();
    mutexLock(&g_mqMutex);
    while (mq->validCount == 0) {
        if (flag == OS_MESG_NOBLOCK) {
            mutexUnlock(&g_mqMutex);
            return -1;
        }
        condvarWait(&g_mqCond, &g_mqMutex);
    }
    if (msg != NULL) {
        *msg = mq->msg[mq->first];
    }
    mq->first = (mq->first + 1) % mq->msgCount;
    --mq->validCount;
    condvarWakeAll(&g_mqCond);
    mutexUnlock(&g_mqMutex);
    return 0;
}

void osSetEventMesg(OSEvent event, OSMesgQueue* mq, OSMesg msg) {
    if ((u32)event < OS_NUM_EVENTS) {
        g_eventQueues[event] = mq;
        g_eventMessages[event] = msg;
    }
}

void sssv_native_post_event(OSEvent event) {
    if ((u32)event < OS_NUM_EVENTS && g_eventQueues[event] != NULL) {
        osSendMesg(g_eventQueues[event], g_eventMessages[event], OS_MESG_NOBLOCK);
    }
}

/* ------------------------------------------------------------------------- */
/* Native N64 scheduler boundary                                              */
/* ------------------------------------------------------------------------- */

static void scheduler_retrace_thread(void* arg) {
    (void)arg;
    if (!g_retraceLoggedEnter) {
        g_retraceLoggedEnter = 1;
        printf("SSSV_NATIVE_SCHED retrace=enter\n");
        fflush(stdout);
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    uint64_t sssv_diag_retrace_loop = 0;
#endif
    while (!g_schedulerStop) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        {
            SssvSnapValues retrace_values;
            memset(&retrace_values, 0, sizeof(retrace_values));
            retrace_values.loop_count = sssv_diag_retrace_loop++;
            sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_RETRACE,
                              SSSV_SNAP_STAGE_SCHED_RETRACE_LOOP,
                              SSSV_SNAP_PHASE_POINT, &retrace_values);
        }
#endif
        ensure_mq_lock();
        OSMesgQueue* clients[SSSVNX_MAX_CLIENTS];
        int client_count = 0;
        mutexLock(&g_mqMutex);
        client_count = g_clientCount;
        for (int i = 0; i < client_count; ++i) {
            clients[i] = g_clientQueues[i];
        }
        mutexUnlock(&g_mqMutex);
        for (int i = 0; i < client_count; ++i) {
            if (clients[i] != NULL) {
                osSendMesg(clients[i], (OSMesg)&g_retraceMsg, OS_MESG_NOBLOCK);
            }
        }
        /* SI is the only event the game's controller path waits on. */
        sssv_native_post_event(OS_EVENT_SI);
        if (!g_retraceLoggedFirst) {
            g_retraceLoggedFirst = 1;
            printf("SSSV_NATIVE_SCHED retrace=first clients=%d\n", client_count);
            fflush(stdout);
        }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_RETRACE,
                          SSSV_SNAP_STAGE_SCHED_RETRACE_SLEEP,
                          SSSV_SNAP_PHASE_ENTER, NULL);
#endif
        {
            u64 retrace_ns = 16666666ULL;
            const int ff_speed = sssv_native_mods_fast_forward_speed();
            if (ff_speed > 1) {
                retrace_ns /= (u64)ff_speed;
            }
            svcSleepThread(retrace_ns);
        }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_RETRACE,
                          SSSV_SNAP_STAGE_SCHED_RETRACE_SLEEP,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
    }
}

/*
 * The real transition drain. `func_8012A400` in the staged game calls this with
 * its own client queue, message slot and u16 counter. The loop and the
 * subtraction are the shared, host-tested rule in sched_core.c.
 */
void sssv_native_transition_drain(OSMesgQueue* queue, OSMesg* message, u16* counter) {
    if (queue == NULL || message == NULL || counter == NULL) {
        sssv_run_state_fail("transition-drain-invalid");
        return;
    }

    uint32_t dones = 0;
    for (int i = 0; i < 4; ++i) {
        if (osRecvMesg(queue, message, OS_MESG_BLOCK) != 0) {
            sssv_run_state_fail("transition-drain-recv");
            return;
        }
        OSScMsg* received = (OSScMsg*)*message;
        if (received != NULL && received->type == 2) {
            ++dones;
            break;
        }
    }
    *counter = sssv_sched_counter_drain(*counter, dones);
    if (dones > 0) {
        printf("SSSV_NATIVE_SCHED drain dones=%u counter=%u\n", (unsigned)dones,
               (unsigned)*counter);
        fflush(stdout);
    }
}

void sssv_native_overlay_load(u8 overlay_id) {
#if defined(SSSVNX_NATIVE_OVERLAY2_LINKED)
    const char* state = "linked";
#else
    const char* state = overlay_id == 0 ? "gameplay-unlinked" : "linked";
#endif
    printf("SSSV_NATIVE_OVERLAY load=%u state=%s entry=%d\n", (unsigned)overlay_id, state,
           sssv_overlay_entry_for_id(overlay_id));
    fflush(stdout);
}

void sssv_native_overlay_frame(s8 overlay_id) {
    if (overlay_id != 0 && overlay_id != 1) {
        sssv_run_state_fail("overlay-id");
        return;
    }
    if (!g_overlayFrameLoggedEnter) {
        g_overlayFrameLoggedEnter = 1;
        printf("SSSV_NATIVE_OVERLAY_FRAME enter id=%d\n", (int)overlay_id);
        fflush(stdout);
    }
    if (sssv_overlay_entry_for_id(overlay_id) == 2) {
#if defined(SSSVNX_NATIVE_OVERLAY2_LINKED)
        func_80294E50_6A6500();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        {
            static int s_overlay2CalleeReturnLogged = 0;
            if (!s_overlay2CalleeReturnLogged) {
                s_overlay2CalleeReturnLogged = 1;
                printf("SSSV_NATIVE_OVERLAY2 callee_return\n");
                fflush(stdout);
            }
        }
#endif
#else
        /* The overlay-2 entry references data symbols the decomp cannot yet
           define without the overlay data closure. Fail the run at the first
           gameplay frame instead of calling a different overlay's code. */
        sssv_run_state_fail("overlay2-not-linked");
#endif
        if (!g_overlayFrameLoggedReturn) {
            g_overlayFrameLoggedReturn = 1;
            printf("SSSV_NATIVE_OVERLAY_FRAME return id=%d\n", (int)overlay_id);
            fflush(stdout);
        }
        return;
    }
    func_80294E50_6384F0();
    if (!g_overlayFrameLoggedReturn) {
        g_overlayFrameLoggedReturn = 1;
        printf("SSSV_NATIVE_OVERLAY_FRAME return id=%d\n", (int)overlay_id);
        fflush(stdout);
    }
}

#ifdef SSSVNX_NATIVE_AUDIO
static void scheduler_audio_worker_thread(void* arg) {
    (void)arg;
    printf("SSSV_NATIVE_SCHED audio_worker=enter\n");
    fflush(stdout);
    while (!g_schedulerStop) {
        OSMesg msg = NULL;
        if (osRecvMesg(&g_audioCmdQ, &msg, OS_MESG_BLOCK) != 0 || msg == NULL) {
            continue;
        }
        if (g_schedulerStop || msg == (OSMesg)&g_audioWake ||
            msg == (OSMesg)&g_schedulerWake) {
            break;
        }
        OSScTask* task = (OSScTask*)msg;
        OSMesgQueue* const completion_queue = task->msgQ;
        OSMesg const completion_message = task->msg;
        const int status = sssv_native_audio_task_execute(task);
        if (status == 0) {
            if (completion_queue == NULL || completion_message == NULL) {
                if (!g_audioSchedulerFatal) {
                    g_audioSchedulerFatal = 1;
                    printf("SSSV_NATIVE_FATAL audio_completion_missing\n");
                    fflush(stdout);
                    sssv_run_state_fail("audio-completion-missing");
                }
            } else if (osSendMesg(completion_queue, completion_message,
                                  OS_MESG_NOBLOCK) != 0 &&
                       !g_audioSchedulerFatal) {
                g_audioSchedulerFatal = 1;
                printf("SSSV_NATIVE_FATAL audio_completion_queue_full\n");
                fflush(stdout);
                sssv_run_state_fail("audio-completion-queue-full");
            }
        } else if (!g_audioSchedulerFatal) {
            g_audioSchedulerFatal = 1;
            printf("SSSV_NATIVE_FATAL audio_task_failed status=%d\n", status);
            fflush(stdout);
            sssv_run_state_fail("audio-task-failed");
        }
    }
}
#endif

static void scheduler_worker_thread(void* arg) {
    (void)arg;
    if (!g_workerLoggedEnter) {
        g_workerLoggedEnter = 1;
        printf("SSSV_NATIVE_SCHED worker=enter\n");
        fflush(stdout);
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    uint64_t sssv_diag_worker_loop = 0;
#endif
    while (!g_schedulerStop) {
        OSMesg msg = NULL;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        {
            SssvSnapValues worker_values;
            memset(&worker_values, 0, sizeof(worker_values));
            worker_values.loop_count = sssv_diag_worker_loop++;
            sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                              SSSV_SNAP_STAGE_SCHED_WORKER_WAIT,
                              SSSV_SNAP_PHASE_ENTER, &worker_values);
        }
#endif
        if (osRecvMesg(&g_schedulerCmdQ, &msg, OS_MESG_BLOCK) != 0 || msg == NULL) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                              SSSV_SNAP_STAGE_SCHED_WORKER_WAIT,
                              SSSV_SNAP_PHASE_RETURN, NULL);
#endif
            continue;
        }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                          SSSV_SNAP_STAGE_SCHED_WORKER_WAIT,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        /* The shutdown wake sentinel is not an OSScTask; never dereference it. */
        if (g_schedulerStop || msg == (OSMesg)&g_schedulerWake) {
            break;
        }

        OSScTask* task = (OSScTask*)msg;
        /* The guest may reuse this FrameContext task slot as soon as it gets a
           done message. Capture the completion route and type before the hook
           blocks on the renderer; the hook copies the list itself. */
        OSMesgQueue* const completion_queue = task->msgQ;
        OSMesg const completion_message = task->msg;
        const int task_type = (int)task->list.t.type;

        int status = -1;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                          SSSV_SNAP_STAGE_SCHED_WORKER_SUBMIT,
                          SSSV_SNAP_PHASE_ENTER, NULL);
#endif
        if (sssv_native_gfx_submit_task != NULL) {
            status = sssv_native_gfx_submit_task(task);
        } else if (!g_schedulerFatal) {
            /* No hook means no frame was produced. Never let this look like a
               successful native run. */
            g_schedulerFatal = 1;
            printf("SSSV_NATIVE_FATAL gfx_hook_missing task_type=%d\n", task_type);
            fflush(stdout);
            sssv_run_state_fail("gfx-hook-missing");
        }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                          SSSV_SNAP_STAGE_SCHED_WORKER_SUBMIT,
                          SSSV_SNAP_PHASE_RETURN, NULL);
#endif
        if (status == SSSV_NATIVE_GFX_ABORTED) {
            /* Shutdown aborted the in-flight job; this is not a render error and
               must not overwrite the final verdict. */
            break;
        }
        /* The task's msg is an OSScMsg with type OS_SC_DONE_MSG (2 in this
           game's OSScMsg numbering). It must follow execution, and only a
           consumed frame may retire the task: posting done after a failed
           submission would advance the guest as if the frame existed. */
        if (status == 0) {
            if (completion_queue == NULL || completion_message == NULL) {
                if (!g_schedulerFatal) {
                    g_schedulerFatal = 1;
                    printf("SSSV_NATIVE_FATAL gfx_completion_missing task_type=%d\n",
                           task_type);
                    fflush(stdout);
                    sssv_run_state_fail("gfx-completion-missing");
                }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                diag_overlay2_scheduler_done(0);
                sssv_snap_note_sched_done(0);
#endif
            } else {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                                  SSSV_SNAP_STAGE_SCHED_WORKER_POST,
                                  SSSV_SNAP_PHASE_ENTER, NULL);
#endif
                const s32 sent = osSendMesg(completion_queue, completion_message,
                                            OS_MESG_NOBLOCK);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_WORKER,
                                  SSSV_SNAP_STAGE_SCHED_WORKER_POST,
                                  SSSV_SNAP_PHASE_RETURN, NULL);
#endif
                if (sent != 0) {
                    /* A full completion queue would strand thread6 forever. Record
                       it and stop the run instead of silently losing the done. */
                    if (!g_schedulerFatal) {
                        g_schedulerFatal = 1;
                        printf("SSSV_NATIVE_FATAL gfx_completion_queue_full type=%d\n",
                               task_type);
                        fflush(stdout);
                        sssv_run_state_fail("gfx-completion-queue-full");
                    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    diag_overlay2_scheduler_done(0);
                    sssv_snap_note_sched_done(0);
#endif
                } else {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    diag_overlay2_scheduler_done(1);
                    sssv_snap_note_sched_done(1);
#endif
                }
            }
        } else if (!g_schedulerFatal) {
            g_schedulerFatal = 1;
            printf("SSSV_NATIVE_FATAL gfx_task_failed status=%d type=%d\n", status, task_type);
            fflush(stdout);
            sssv_run_state_fail("gfx-task-failed");
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_note_sched_done(0);
#endif
        }
    }
}

int sssv_native_scheduler_failed(void) {
#ifdef SSSVNX_NATIVE_AUDIO
    if (g_audioSchedulerFatal) {
        return 1;
    }
#endif
    return g_schedulerFatal;
}

void osCreateScheduler(OSSched* sc, void* stack, OSPri priority, u8 mode, u8 numFields) {
    (void)sc;
    (void)stack;
    (void)mode;
    (void)numFields;

    osCreateMesgQueue(&g_schedulerCmdQ, g_schedulerCmdMessages,
                      (s32)(sizeof(g_schedulerCmdMessages) / sizeof(g_schedulerCmdMessages[0])));
#ifdef SSSVNX_NATIVE_AUDIO
    osCreateMesgQueue(&g_audioCmdQ, g_audioCmdMessages,
                      (s32)(sizeof(g_audioCmdMessages) / sizeof(g_audioCmdMessages[0])));
#endif
    g_retraceMsg.type = OS_SC_RETRACE_MSG;
    g_clientCount = 0;
    g_schedulerStop = 0;

    if (!g_schedulerStarted) {
        const u32 prio = (u32)map_priority(priority);
        Result rc = threadCreate(&g_retraceThread, scheduler_retrace_thread, NULL, NULL,
                                 0x4000, prio, -2);
        if (R_FAILED(rc)) {
            printf("SSSV_NATIVE_FATAL scheduler retrace threadCreate rc=0x%x\n",
                   (unsigned)rc);
            fflush(stdout);
            sssv_run_state_fail("scheduler-create");
            appletExit();
            return;
        }
        rc = threadCreate(&g_workerThread, scheduler_worker_thread, NULL, NULL,
                          0x4000, prio, -2);
        if (R_FAILED(rc)) {
            printf("SSSV_NATIVE_FATAL scheduler worker threadCreate rc=0x%x\n",
                   (unsigned)rc);
            fflush(stdout);
            (void)threadClose(&g_retraceThread);
            sssv_run_state_fail("scheduler-create");
            appletExit();
            return;
        }
#ifdef SSSVNX_NATIVE_AUDIO
        rc = threadCreate(&g_audioWorkerThread, scheduler_audio_worker_thread,
                          NULL, NULL, 0x4000, prio, -2);
        if (R_FAILED(rc)) {
            printf("SSSV_NATIVE_FATAL scheduler audio threadCreate rc=0x%x\n",
                   (unsigned)rc);
            fflush(stdout);
            (void)threadClose(&g_retraceThread);
            (void)threadClose(&g_workerThread);
            sssv_run_state_fail("scheduler-create");
            appletExit();
            return;
        }
#endif
        Result start_rc = threadStart(&g_retraceThread);
        if (R_FAILED(start_rc)) {
            printf("SSSV_NATIVE_FATAL scheduler retrace threadStart rc=0x%x\n",
                   (unsigned)start_rc);
            fflush(stdout);
            (void)threadClose(&g_retraceThread);
            (void)threadClose(&g_workerThread);
#ifdef SSSVNX_NATIVE_AUDIO
            (void)threadClose(&g_audioWorkerThread);
#endif
            sssv_run_state_fail("scheduler-start");
            appletExit();
            return;
        }
        start_rc = threadStart(&g_workerThread);
        if (R_FAILED(start_rc)) {
            printf("SSSV_NATIVE_FATAL scheduler worker threadStart rc=0x%x\n",
                   (unsigned)start_rc);
            fflush(stdout);
            /* Stop and reap the already-started retrace thread before the
               failure path returns; g_schedulerStarted stays 0 so normal
               shutdown would otherwise skip it. */
            g_schedulerStop = 1;
            s32 wait_index = 0;
            Result wait_rc = svcWaitSynchronization(
                &wait_index, &g_retraceThread.handle, 1, 500000000ULL);
            if (R_SUCCEEDED(wait_rc)) {
                (void)threadClose(&g_retraceThread);
            } else {
                printf("SSSV_NATIVE_SCHED retrace still-running rc=0x%x\n",
                       (unsigned)wait_rc);
                fflush(stdout);
            }
            (void)threadClose(&g_workerThread);
#ifdef SSSVNX_NATIVE_AUDIO
            (void)threadClose(&g_audioWorkerThread);
#endif
            sssv_run_state_fail("scheduler-start");
            appletExit();
            return;
        }
#ifdef SSSVNX_NATIVE_AUDIO
        start_rc = threadStart(&g_audioWorkerThread);
        if (R_FAILED(start_rc)) {
            printf("SSSV_NATIVE_FATAL scheduler audio threadStart rc=0x%x\n",
                   (unsigned)start_rc);
            fflush(stdout);
            g_schedulerStop = 1;
            s32 wait_index = 0;
            Result wait_rc = svcWaitSynchronization(
                &wait_index, &g_retraceThread.handle, 1, 500000000ULL);
            if (R_SUCCEEDED(wait_rc)) {
                (void)threadClose(&g_retraceThread);
            }
            wait_rc = svcWaitSynchronization(
                &wait_index, &g_workerThread.handle, 1, 500000000ULL);
            if (R_SUCCEEDED(wait_rc)) {
                (void)threadClose(&g_workerThread);
            }
            (void)threadClose(&g_audioWorkerThread);
            sssv_run_state_fail("scheduler-start");
            appletExit();
            return;
        }
        g_audioSchedulerStarted = 1;
#endif
        g_schedulerStarted = 1;
        printf("SSSV_NATIVE_SCHED threads=started prio=0x%x\n", (unsigned)prio);
        fflush(stdout);
    }

    printf("SSSV_NATIVE_LIBULTRA osCreateScheduler cmdq=%d retrace=16.666ms\n",
           (int)g_schedulerCmdQ.msgCount);
    fflush(stdout);
}

void osScAddClient(OSSched* sc, OSScClient* c, OSMesgQueue* msgQ) {
    (void)sc;
    (void)c;
    ensure_mq_lock();
    mutexLock(&g_mqMutex);
    if (g_clientCount < SSSVNX_MAX_CLIENTS) {
        g_clientQueues[g_clientCount++] = msgQ;
        const int count = g_clientCount;
        mutexUnlock(&g_mqMutex);
        printf("SSSV_NATIVE_SCHED client=%d clients=%d\n", count - 1, count);
        fflush(stdout);
    } else {
        mutexUnlock(&g_mqMutex);
        printf("SSSV_NATIVE_FATAL scheduler client table full\n");
        fflush(stdout);
        sssv_run_state_fail("scheduler-client-full");
        appletExit();
        return;
    }
}

OSMesgQueue* osScGetCmdQ(OSSched* sc) {
    (void)sc;
    return &g_schedulerCmdQ;
}

static void thread_table_lock(void) {
    if (!g_threadMutexReady) {
        mutexInit(&g_threadMutex);
        g_threadMutexReady = 1;
    }
    mutexLock(&g_threadMutex);
}

static void thread_table_unlock(void) {
    mutexUnlock(&g_threadMutex);
}

/* OSPriority is 0..255 with larger = more important. Horizon uses lower
   numeric values for higher scheduling priority, and nx-hbloader's NPDM mask
   permits 0x1C..0x3B. The old 0x2C..0x3F mapping put normal game priorities
   8-10 at 0x3E, which svcCreateThread rejects as InvalidPriority (0xE001). */
static int map_priority(OSPri p) {
    return sssv_map_n64_priority((int)p);
}

static SssvNativeThreadSlot* find_thread(OSThread* t) {
    for (int i = 0; i < SSSVNX_MAX_THREADS; ++i) {
        if (g_threads[i].used && g_threads[i].thread == t) {
            return &g_threads[i];
        }
    }
    return NULL;
}

void osCreateThread(OSThread* t, OSId id, void (*entry)(void*), void* arg, void* sp, OSPri p) {
    (void)sp;

    if (t != NULL) {
        t->priority = p;
        t->id = id;
    }

    thread_table_lock();
    SssvNativeThreadSlot* slot = find_thread(t);
    if (slot != NULL) {
        /* The pinned SSSV code creates each OSThread exactly once (thread1,
           thread6, thread7, thread9 and the audio manager). Re-creating one
           would leak the libnx stack and handle and race the table; fail closed
           rather than silently corrupt thread ownership. */
        thread_table_unlock();
        printf("SSSV_NATIVE_FATAL thread_recreate id=%d\n", (int)id);
        fflush(stdout);
        sssv_run_state_fail("thread-create");
        appletExit();
        return;
    }
    for (int i = 0; i < SSSVNX_MAX_THREADS; ++i) {
        if (!g_threads[i].used) {
            slot = &g_threads[i];
            slot->used = 1;
            slot->started = 0;
            slot->thread = t;
            slot->id = (int)id;
            break;
        }
    }
    if (slot == NULL) {
        thread_table_unlock();
        printf("SSSV_NATIVE_FATAL thread_table_full id=%d\n", (int)id);
        fflush(stdout);
        sssv_run_state_fail("thread-create");
        appletExit();
        return;
    }

    /* libnx owns the stack and the Thread handle. The handle is closed only
       after the thread has actually exited (sssv_native_threads_shutdown). */
    const u32 mapped_prio = (u32)map_priority(p);
    Result rc = threadCreate(&slot->handle, entry, arg, NULL, 0x10000, mapped_prio, -2);
    if (R_FAILED(rc)) {
        slot->used = 0;
        slot->started = 0;
        slot->thread = NULL;
        slot->id = 0;
    }
    thread_table_unlock();
    if (R_FAILED(rc)) {
        printf("SSSV_NATIVE_FATAL threadCreate id=%d rc=0x%x\n", (int)id, (unsigned)rc);
        fflush(stdout);
        sssv_run_state_fail("thread-create");
        appletExit();
        return;
    }
    printf("SSSV_NATIVE_THREAD create id=%d prio=0x%x\n", (int)id, (unsigned)mapped_prio);
    fflush(stdout);
}

void osStartThread(OSThread* t) {
    thread_table_lock();
    SssvNativeThreadSlot* slot = find_thread(t);
    if (slot == NULL) {
        thread_table_unlock();
        printf("SSSV_NATIVE_FATAL osStartThread unknown thread\n");
        fflush(stdout);
        sssv_run_state_fail("thread-start");
        appletExit();
        return;
    }
    const int id = slot->id;
    Result rc = threadStart(&slot->handle);
    if (R_SUCCEEDED(rc)) {
        slot->started = 1;
    }
    thread_table_unlock();
    if (R_FAILED(rc)) {
        printf("SSSV_NATIVE_FATAL threadStart rc=0x%x\n", (unsigned)rc);
        fflush(stdout);
        sssv_run_state_fail("thread-start");
        appletExit();
        return;
    }
    printf("SSSV_NATIVE_THREAD start id=%d\n", id);
    fflush(stdout);
}

/*
 * N64 semantics: a NULL OSThread* means "the calling thread". thread1.c:65
 * calls osSetThreadPri(NULL, OS_PRIORITY_IDLE) to drop the boot thread to idle
 * so the game threads run; the previous implementation did nothing, which kept
 * thread 1 at its original priority.
 *
 * libnx has no threadGetHandle(Thread*): the raw handle lives in Thread.handle,
 * and the calling thread's handle comes from threadGetCurHandle().
 */
void osSetThreadPri(OSThread* t, OSPri p) {
    const u32 prio = (u32)map_priority(p);
    Handle handle;

    if (t == NULL) {
        handle = threadGetCurHandle();
    } else {
        thread_table_lock();
        SssvNativeThreadSlot* slot = find_thread(t);
        if (slot == NULL) {
            thread_table_unlock();
            printf("SSSV_NATIVE_FATAL osSetThreadPri unknown thread\n");
            fflush(stdout);
            sssv_run_state_fail("thread-priority");
            appletExit();
            return;
        }
        t->priority = p;
        handle = slot->handle.handle;
        thread_table_unlock();
    }

    Result rc = svcSetThreadPriority(handle, prio);
    if (R_FAILED(rc)) {
        printf("SSSV_NATIVE_WARN osSetThreadPri prio=%d rc=0x%x\n", (int)prio, (unsigned)rc);
        fflush(stdout);
        sssv_run_state_fail("thread-priority");
    } else {
        printf("SSSV_NATIVE_THREAD setprio=0x%x\n", (unsigned)prio);
        fflush(stdout);
    }
}

/*
 * Bounded thread teardown for a clean native exit.
 *
 * A running thread whose stack is freed by threadClose() would resume on freed
 * memory, so only threads that signal completion within the timeout are closed.
 * The game's worker threads run until the process exits; those handles and
 * stacks stay owned by libnx and are reclaimed by process teardown.
 */
#define SSSVNX_THREAD_JOIN_TIMEOUT_NS 250000000ULL /* 250 ms */

/*
 * Stop the retrace and worker threads before libultraship destroys the window.
 * The worker may be blocked in the graphics hand-off; the caller aborts that
 * job first so this join is bounded.
 */
void sssv_native_scheduler_shutdown(void) {
    if (!g_schedulerStarted) {
        return;
    }

    g_schedulerStop = 1;
    /* Wake the worker's blocking osRecvMesg. The sentinel is ignored once the
       stop flag is observed. */
    (void)osSendMesg(&g_schedulerCmdQ, (OSMesg)&g_schedulerWake, OS_MESG_NOBLOCK);
#ifdef SSSVNX_NATIVE_AUDIO
    if (g_audioSchedulerStarted) {
        (void)osSendMesg(&g_audioCmdQ, (OSMesg)&g_audioWake, OS_MESG_NOBLOCK);
    }
#endif
    ensure_mq_lock();
    mutexLock(&g_mqMutex);
    condvarWakeAll(&g_mqCond);
    mutexUnlock(&g_mqMutex);

#ifdef SSSVNX_NATIVE_AUDIO
    Thread* threads[3] = {&g_retraceThread, &g_workerThread, &g_audioWorkerThread};
    const int thread_count = g_audioSchedulerStarted ? 3 : 2;
#else
    Thread* threads[2] = {&g_retraceThread, &g_workerThread};
    const int thread_count = 2;
#endif
    for (int i = 0; i < thread_count; ++i) {
        s32 index = 0;
        Result rc = svcWaitSynchronization(&index, &threads[i]->handle, 1,
                                           500000000ULL /* 500 ms */);
        if (R_SUCCEEDED(rc)) {
            threadClose(threads[i]);
        } else {
            printf("SSSV_NATIVE_SCHED still-running slot=%d rc=0x%x\n", i, (unsigned)rc);
            fflush(stdout);
            sssv_run_state_fail("scheduler-still-running");
        }
    }
    g_schedulerStarted = 0;
#ifdef SSSVNX_NATIVE_AUDIO
    g_audioSchedulerStarted = 0;
#endif
}

void sssv_native_threads_shutdown(void) {
    for (int i = 0; i < SSSVNX_MAX_THREADS; ++i) {
        if (!g_threads[i].used || !g_threads[i].started) {
            continue;
        }
        s32 index = 0;
        Result rc = svcWaitSynchronization(&index, &g_threads[i].handle.handle, 1,
                                           SSSVNX_THREAD_JOIN_TIMEOUT_NS);
        if (R_SUCCEEDED(rc)) {
            threadClose(&g_threads[i].handle);
            g_threads[i].used = 0;
            g_threads[i].started = 0;
            g_threads[i].thread = NULL;
        } else {
            printf("SSSV_NATIVE_THREAD still-running slot=%d rc=0x%x\n", i, (unsigned)rc);
            fflush(stdout);
        }
    }
}
