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

#include "platform.h"

#define SSSVNX_MAX_THREADS 16

typedef struct {
    OSThread* thread;
    Thread handle;
    int used;
} SssvNativeThreadSlot;

static SssvNativeThreadSlot g_threads[SSSVNX_MAX_THREADS];
static Mutex g_threadMutex;
static int g_threadMutexReady = 0;
static OSMesgQueue g_schedulerCmdQ;
static OSMesg g_schedulerCmdMessages[8];
static u8 g_contChannels = 1;
static int g_initialized = 0;

void osInitialize(void) {
    if (!g_initialized) {
        g_initialized = 1;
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
    uintptr_t value = (uintptr_t)addr;
    if (value > 0xFFFFFFFFu) {
        printf("SSSV_NATIVE_FATAL pointer_width addr=%p exceeds the 32-bit N64 address space\n", addr);
        fflush(stdout);
        appletExit();
    }
    return (u32)value;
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
    /* No Controller Pak is present. SSSV probes and takes its fallback path;
       this must never claim a pak exists. */
    (void)mq;
    (void)pfs;
    (void)channel;
    return -1;
}

void osCreateScheduler(OSSched* sc, void* stack, OSPri priority, u8 mode, u8 numFields) {
    (void)sc;
    (void)stack;
    (void)priority;
    (void)mode;
    (void)numFields;

    g_schedulerCmdQ.msgCount = (s32)(sizeof(g_schedulerCmdMessages) / sizeof(g_schedulerCmdMessages[0]));
    g_schedulerCmdQ.validCount = 0;
    g_schedulerCmdQ.first = 0;
    g_schedulerCmdQ.msg = g_schedulerCmdMessages;

    printf("SSSV_NATIVE_LIBULTRA osCreateScheduler cmdq=%d\n", (int)g_schedulerCmdQ.msgCount);
    fflush(stdout);
}

void osScAddClient(OSSched* sc, OSScClient* c, OSMesgQueue* msgQ) {
    (void)sc;
    (void)c;
    (void)msgQ;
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

/* OSPriority is 0..255 with larger = more important; libnx uses 0x2C..0x3F
   with larger = less important. Scale into the window instead of clamping,
   so audio, graphics and idle threads keep their relative order. */
static int map_priority(OSPri p) {
    if (p < 0) {
        p = 0;
    } else if (p > OS_PRIORITY_MAX) {
        p = OS_PRIORITY_MAX;
    }
    return 0x2C + (int)(((OS_PRIORITY_MAX - p) * (0x3F - 0x2C)) / (OS_PRIORITY_MAX + 1));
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
    if (slot == NULL) {
        for (int i = 0; i < SSSVNX_MAX_THREADS; ++i) {
            if (!g_threads[i].used) {
                slot = &g_threads[i];
                slot->used = 1;
                slot->thread = t;
                break;
            }
        }
    }
    if (slot == NULL) {
        thread_table_unlock();
        printf("SSSV_NATIVE_FATAL thread_table_full id=%d\n", (int)id);
        fflush(stdout);
        appletExit();
    }

    /* NOTE: libnx owns this stack and the Thread handle; the game never exits
       its threads today, so the handle is not closed. Revisit when the native
       game loop owns thread shutdown. */
    Result rc = threadCreate(&slot->handle, entry, arg, NULL, 0x10000, map_priority(p), -2);
    thread_table_unlock();
    if (R_FAILED(rc)) {
        printf("SSSV_NATIVE_FATAL threadCreate id=%d rc=0x%x\n", (int)id, (unsigned)rc);
        fflush(stdout);
        appletExit();
    }
}

void osStartThread(OSThread* t) {
    thread_table_lock();
    SssvNativeThreadSlot* slot = find_thread(t);
    if (slot == NULL) {
        thread_table_unlock();
        printf("SSSV_NATIVE_FATAL osStartThread unknown thread\n");
        fflush(stdout);
        appletExit();
    }
    Result rc = threadStart(&slot->handle);
    thread_table_unlock();
    if (R_FAILED(rc)) {
        printf("SSSV_NATIVE_FATAL threadStart rc=0x%x\n", (unsigned)rc);
        fflush(stdout);
        appletExit();
    }
}

void osSetThreadPri(OSThread* t, OSPri p) {
    thread_table_lock();
    SssvNativeThreadSlot* slot = find_thread(t);
    if (slot != NULL) {
        if (t != NULL) {
            t->priority = p;
        }
        svcSetThreadPriority(threadGetHandle(&slot->handle), map_priority(p));
    }
    thread_table_unlock();
}
