/*
 * Core state, locking, heap/list/event-queue and AL math for the native
 * 2.0I audio runtime (original project code, Session 54).
 */
#ifndef __SWITCH__
#define _GNU_SOURCE
#endif
#ifdef __SWITCH__
#include <switch.h>
#endif

#include <stdio.h>
#include <string.h>
#include <math.h>

#include "audio_al_internal.h"
#include "audio_ai.h"

ALGlobals* alGlobals = NULL;
SssvAlRuntimeState g_al;

#ifdef __SWITCH__
static RMutex g_al_lock;
static int g_al_lock_ready;
void sssv_al_lock(void) {
    if (!g_al_lock_ready) {
        rmutexInit(&g_al_lock);
        g_al_lock_ready = 1;
    }
    rmutexLock(&g_al_lock);
}
void sssv_al_unlock(void) { rmutexUnlock(&g_al_lock); }
static RMutex g_failure_lock;
static int g_failure_lock_ready;
static void failure_lock(void) {
    if (!g_failure_lock_ready) {
        rmutexInit(&g_failure_lock);
        g_failure_lock_ready = 1;
    }
    rmutexLock(&g_failure_lock);
}
static void failure_unlock(void) { rmutexUnlock(&g_failure_lock); }
#else
#include <pthread.h>
static pthread_mutex_t g_al_lock;
static pthread_once_t g_al_lock_once = PTHREAD_ONCE_INIT;
static void init_host_lock(void) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_al_lock, &attr);
    pthread_mutexattr_destroy(&attr);
}
void sssv_al_lock(void) {
    pthread_once(&g_al_lock_once, init_host_lock);
    pthread_mutex_lock(&g_al_lock);
}
void sssv_al_unlock(void) { pthread_mutex_unlock(&g_al_lock); }
static pthread_mutex_t g_failure_lock = PTHREAD_MUTEX_INITIALIZER;
static void failure_lock(void) { pthread_mutex_lock(&g_failure_lock); }
static void failure_unlock(void) { pthread_mutex_unlock(&g_failure_lock); }
#endif

void sssv_audio_fail(const char* reason) {
    const char* text = reason != NULL && reason[0] != '\0' ? reason : "audio-error";
    SssvAudioFailureHook hook = NULL;
    failure_lock();
    if (!g_al.failed) {
        g_al.failed = 1;
        strncpy(g_al.failure_reason, text, sizeof(g_al.failure_reason) - 1);
        g_al.failure_reason[sizeof(g_al.failure_reason) - 1] = '\0';
        printf("SSSV_NATIVE_AUDIO_ERROR reason=%s\n", g_al.failure_reason);
        fflush(stdout);
        hook = g_al.failure_hook;
    }
    ++g_al.metrics.failures;
    failure_unlock();
    if (hook != NULL) {
        hook(g_al.failure_reason);
    }
}

int sssv_audio_failed(void) {
    failure_lock();
    const int failed = g_al.failed;
    failure_unlock();
    return failed;
}

void sssv_audio_note_task(void) {
    sssv_al_lock();
    ++g_al.metrics.audio_tasks;
    sssv_al_unlock();
}

/* ---- Session 55 bounded SFX diagnostics --------------------------------- */

static int32_t pitch_to_milli(float pitch) {
    if (!(pitch > 0.0f) || pitch > 1000.0f) {
        return 0;
    }
    return (int32_t)(pitch * 1000.0f + 0.5f);
}

void sssv_audio_note_sfx_request(int32_t id, int32_t volume, float pitch,
                                 int32_t pan) {
    const int32_t pitch_milli = pitch_to_milli(pitch);
    uint32_t log_n = 0;
    uint64_t aframe = 0;
    sssv_al_lock();
    ++g_al.metrics.sfx_requests;
    if (id >= 0 && (uint32_t)id < SSSV_AUDIO_SFX_ID_COUNT) {
        ++g_al.metrics.sfx_request_counts[(uint32_t)id];
    } else {
        ++g_al.metrics.sfx_requests_invalid;
    }
    g_al.metrics.last_sfx_request_id = id;
    g_al.metrics.last_sfx_request_volume = volume;
    g_al.metrics.last_sfx_request_pitch_milli = pitch_milli;
    g_al.metrics.last_sfx_request_pan = pan;
    if (g_al.sfx_request_logs < SSSV_AUDIO_SFX_REQUEST_LOG_CAP) {
        log_n = ++g_al.sfx_request_logs;
        aframe = g_al.metrics.frames_generated;
    }
    sssv_al_unlock();
    if (log_n != 0) {
        printf("SSSV_NATIVE_SFX_REQUEST n=%u id=%d vol=%d req_pitch_milli=%d "
               "pan=%d aframe=%llu\n",
               log_n, (int)id, (int)volume, (int)pitch_milli, (int)pan,
               (unsigned long long)aframe);
        fflush(stdout);
    }
}

void sssv_audio_note_sfx_allocated(int32_t id, int32_t volume, float pitch) {
    const int32_t pitch_milli = pitch_to_milli(pitch);
    uint32_t log_n = 0;
    uint64_t aframe = 0;
    sssv_al_lock();
    ++g_al.metrics.sfx_scheduled;
    if (g_al.sfx_sched_logs < SSSV_AUDIO_SFX_SCHED_LOG_CAP) {
        log_n = ++g_al.sfx_sched_logs;
        aframe = g_al.metrics.frames_generated;
    }
    sssv_al_unlock();
    if (log_n != 0) {
        printf("SSSV_NATIVE_SFX_SCHED n=%u id=%d vol=%d pitch_milli=%d "
               "aframe=%llu\n",
               log_n, (int)id, (int)volume, (int)pitch_milli,
               (unsigned long long)aframe);
        fflush(stdout);
    }
}

void sssv_audio_note_sfx_rejected(int32_t id, const char* reason) {
    char reason_buf[64];
    size_t reason_len = 0;
    if (reason != NULL) {
        while (reason[reason_len] != '\0' &&
               reason_len + 1 < sizeof(reason_buf)) {
            const unsigned char c = (unsigned char)reason[reason_len];
            reason_buf[reason_len] =
                (c >= 32u && c < 127u) ? (char)c : '?';
            ++reason_len;
        }
    }
    if (reason_len == 0) {
        memcpy(reason_buf, "unknown", 8);
    } else {
        reason_buf[reason_len] = '\0';
    }
    uint32_t log_n = 0;
    uint64_t aframe = 0;
    sssv_al_lock();
    ++g_al.metrics.sfx_rejections;
    if (g_al.sfx_reject_logs < SSSV_AUDIO_SFX_REJECT_LOG_CAP) {
        log_n = ++g_al.sfx_reject_logs;
        aframe = g_al.metrics.frames_generated;
    }
    sssv_al_unlock();
    if (log_n != 0) {
        printf("SSSV_NATIVE_SFX_REJECT n=%u id=%d reason=%s aframe=%llu\n",
               log_n, (int)id, reason_buf, (unsigned long long)aframe);
        fflush(stdout);
    }
}

void sssv_audio_note_sfx_expired(int32_t id) {
    uint32_t log_n = 0;
    uint64_t aframe = 0;
    sssv_al_lock();
    ++g_al.metrics.sfx_expirations;
    if (g_al.sfx_expire_logs < SSSV_AUDIO_SFX_EXPIRE_LOG_CAP) {
        log_n = ++g_al.sfx_expire_logs;
        aframe = g_al.metrics.frames_generated;
    }
    sssv_al_unlock();
    if (log_n != 0) {
        printf("SSSV_NATIVE_SFX_EXPIRE n=%u id=%d aframe=%llu\n",
               log_n, (int)id, (unsigned long long)aframe);
        fflush(stdout);
    }
}

const char* sssv_audio_failure_reason(void) {
    failure_lock();
    const char* text = g_al.failed ? g_al.failure_reason : "none";
    failure_unlock();
    return text;
}

void sssv_audio_runtime_reset(void) {
    sssv_al_lock();
#ifdef __SWITCH__
    /* Initialize the failure lock on this pre-thread main-thread call. */
    failure_lock();
    failure_unlock();
#endif
    sssv_al_synth_shutdown();
    sssv_al_csp_reset();
    memset(&g_al, 0, sizeof(g_al));
    alGlobals = NULL;
    sssv_al_bank_reset();
    sssv_al_synth_reset_output_gains();
    sssv_al_synth_reset();
    sssv_al_unlock();
}

void sssv_audio_runtime_set_rom(const void* base, uint32_t size) {
    sssv_al_lock();
    g_al.rom = (const uint8_t*)base;
    g_al.rom_size = base != NULL ? size : 0;
    sssv_al_unlock();
}

void sssv_audio_runtime_set_output_resolver(SssvAudioOutputResolveFn resolver) {
    sssv_al_lock();
    g_al.resolver = resolver;
    sssv_al_unlock();
}

void sssv_audio_runtime_set_failure_hook(SssvAudioFailureHook hook) {
    sssv_al_lock();
    g_al.failure_hook = hook;
    sssv_al_unlock();
}

void* sssv_al_arena_alloc(uint32_t bytes, uint32_t align) {
    if (align == 0) {
        align = 8;
    }
    if ((align & (align - 1u)) != 0) {
        align = 16;
    }
    const uint32_t aligned_used =
        (g_al.arena_used + (align - 1u)) & ~(align - 1u);
    if (aligned_used > g_al.arena_used &&
        (uint64_t)aligned_used + bytes > SSSV_AL_ARENA_BYTES) {
        sssv_audio_fail("native-arena-exhausted");
        return NULL;
    }
    if ((uint64_t)aligned_used + bytes > SSSV_AL_ARENA_BYTES) {
        sssv_audio_fail("native-arena-exhausted");
        return NULL;
    }
    uint8_t* ptr = &g_al.arena[aligned_used];
    memset(ptr, 0, bytes);
    g_al.arena_used = aligned_used + bytes;
    if (g_al.arena_used > g_al.arena_peak) {
        g_al.arena_peak = g_al.arena_used;
    }
    return ptr;
}

uint32_t sssv_al_lookup_alloc(const void* ptr) {
    if (ptr == NULL) {
        return 0;
    }
    const uintptr_t value = (uintptr_t)ptr;
    for (uint32_t i = 0; i < g_al.alloc_count; ++i) {
        const uintptr_t base = (uintptr_t)g_al.allocs[i].ptr;
        if (value == base) {
            return g_al.allocs[i].bytes;
        }
    }
    return 0;
}

int sssv_al_rom_range_ok(uint32_t offset, uint32_t bytes) {
    if (g_al.rom == NULL || g_al.rom_size == 0) {
        return 0;
    }
    if ((uint64_t)offset + bytes > (uint64_t)g_al.rom_size) {
        return 0;
    }
    return 1;
}

const uint8_t* sssv_al_rom_slice(uint32_t offset, uint32_t bytes) {
    if (!sssv_al_rom_range_ok(offset, bytes)) {
        return NULL;
    }
    return g_al.rom + offset;
}

/* ---- heap --------------------------------------------------------------- */

void alHeapInit(ALHeap* hp, u8* base, s32 len) {
    sssv_al_lock();
    if (hp == NULL || base == NULL || len <= 0) {
        sssv_audio_fail("heap-init-invalid");
        sssv_al_unlock();
        return;
    }
    uintptr_t start = (uintptr_t)base;
    const uintptr_t end = start + (uintptr_t)len;
    const uintptr_t aligned = (start + 15u) & ~(uintptr_t)15u;
    if (aligned > end) {
        sssv_audio_fail("heap-init-invalid");
        sssv_al_unlock();
        return;
    }
    hp->base = (u8*)aligned;
    hp->cur = hp->base;
    hp->len = (s32)(end - aligned);
    hp->count = 0;
    g_al.metrics.heap_used = 0;
    sssv_al_unlock();
}

void* alHeapDBAlloc(u8* file, s32 line, ALHeap* hp, s32 num, s32 size) {
    (void)file;
    (void)line;
    sssv_al_lock();
    if (hp == NULL || hp->base == NULL || num <= 0 || size <= 0) {
        sssv_audio_fail("heap-invalid-request");
        sssv_al_unlock();
        return NULL;
    }
    const uint64_t raw = (uint64_t)(uint32_t)num * (uint64_t)(uint32_t)size;
    if (raw > 0x7ffffff0ULL) {
        sssv_audio_fail("heap-overflow");
        sssv_al_unlock();
        return NULL;
    }
    uint32_t bytes = (uint32_t)((raw + 15ULL) & ~15ULL);
    uintptr_t cur = (uintptr_t)hp->cur;
    uintptr_t aligned = (cur + 15u) & ~(uintptr_t)15u;
    if (bytes == 0) {
        bytes = 16;
    }
    const uintptr_t end = (uintptr_t)hp->base + (uintptr_t)hp->len;
    if (aligned > end || (uint64_t)(aligned - (uintptr_t)hp->base) + bytes >
                             (uint64_t)hp->len) {
        sssv_audio_fail("heap-exhausted");
        sssv_al_unlock();
        return NULL;
    }
    uint8_t* ptr = (uint8_t*)aligned;
    memset(ptr, 0, bytes);
    hp->cur = ptr + bytes;
    ++hp->count;
    const uint32_t used = (uint32_t)(hp->cur - hp->base);
    g_al.metrics.heap_used = used;
    if (used > g_al.metrics.heap_peak) {
        g_al.metrics.heap_peak = used;
    }
    if (g_al.alloc_count < SSSV_AL_MAX_ALLOCS) {
        g_al.allocs[g_al.alloc_count].ptr = ptr;
        g_al.allocs[g_al.alloc_count].bytes = bytes;
        ++g_al.alloc_count;
    } else {
        sssv_audio_fail("heap-registry-full");
    }
    sssv_al_unlock();
    return ptr;
}

s32 alHeapCheck(ALHeap* hp) {
    if (hp == NULL || hp->base == NULL || hp->cur < hp->base) {
        return -1;
    }
    const uintptr_t used = (uintptr_t)hp->cur - (uintptr_t)hp->base;
    if (used > (uintptr_t)hp->len) {
        return -1;
    }
    return (s32)((uintptr_t)hp->len - used);
}

/* ---- list --------------------------------------------------------------- */

void alLink(ALLink* element, ALLink* after) {
    if (element == NULL) {
        return;
    }
    if (after == NULL) {
        element->next = NULL;
        element->prev = NULL;
        return;
    }
    element->next = after->next;
    element->prev = after;
    if (after->next != NULL) {
        after->next->prev = element;
    }
    after->next = element;
}

void alUnlink(ALLink* element) {
    if (element == NULL) {
        return;
    }
    if (element->next != NULL) {
        element->next->prev = element->prev;
    }
    if (element->prev != NULL) {
        element->prev->next = element->next;
    }
}

/* ---- event queue -------------------------------------------------------- */

void alEvtqNew(ALEventQueue* evtq, ALEventListItem* items, s32 itemCount) {
    sssv_al_lock();
    if (evtq == NULL) {
        sssv_al_unlock();
        return;
    }
    evtq->eventCount = 0;
    evtq->allocList.next = NULL;
    evtq->allocList.prev = NULL;
    evtq->freeList.next = NULL;
    evtq->freeList.prev = NULL;
    if (items != NULL) {
        for (s32 i = 0; i < itemCount; ++i) {
            memset(&items[i], 0, sizeof(items[i]));
            alLink((ALLink*)&items[i], &evtq->freeList);
        }
    }
    sssv_al_unlock();
}

void alEvtqPostEvent(ALEventQueue* evtq, ALEvent* evt, ALMicroTime delta) {
    sssv_al_lock();
    if (evtq == NULL || evt == NULL) {
        sssv_al_unlock();
        return;
    }
    if (delta < 0) {
        delta = 0;
    }
    ALEventListItem* item = (ALEventListItem*)evtq->freeList.next;
    if (item == NULL) {
        ++g_al.metrics.event_overflows;
        sssv_audio_fail("event-queue-full");
        sssv_al_unlock();
        return;
    }
    alUnlink((ALLink*)item);
    memcpy(&item->evt, evt, sizeof(item->evt));
    if (delta == AL_EVTQ_END) {
        /* Append directly at the tail (delta 0 relative to the last event);
           do not walk/subtract existing deltas where large values could
           overflow or insert the end marker early. */
        item->delta = 0;
        ALLink* tail = &evtq->allocList;
        while (tail->next != NULL) {
            tail = tail->next;
        }
        alLink((ALLink*)item, tail);
    } else {
        ALLink* node = &evtq->allocList;
        for (; node != NULL; node = node->next) {
            if (node->next == NULL) {
                item->delta = delta;
                alLink((ALLink*)item, node);
                break;
            }
            ALEventListItem* next = (ALEventListItem*)node->next;
            if (delta < next->delta) {
                item->delta = delta;
                next->delta -= delta;
                alLink((ALLink*)item, node);
                break;
            }
            delta -= next->delta;
        }
    }
    ++evtq->eventCount;
    ++g_al.metrics.events_posted;
    sssv_al_unlock();
}

ALMicroTime alEvtqNextEvent(ALEventQueue* evtq, ALEvent* evt) {
    sssv_al_lock();
    if (evtq == NULL || evt == NULL) {
        sssv_al_unlock();
        return 0;
    }
    ALEventListItem* item = (ALEventListItem*)evtq->allocList.next;
    ALMicroTime delta = 0;
    if (item != NULL) {
        alUnlink((ALLink*)item);
        memcpy(evt, &item->evt, sizeof(*evt));
        delta = item->delta;
        alLink((ALLink*)item, &evtq->freeList);
        if (evtq->eventCount > 0) {
            --evtq->eventCount;
        }
    } else {
        evt->type = -1;
        delta = 0;
    }
    sssv_al_unlock();
    return delta;
}

void alEvtqFlush(ALEventQueue* evtq) {
    sssv_al_lock();
    if (evtq == NULL) {
        sssv_al_unlock();
        return;
    }
    ALLink* node = evtq->allocList.next;
    while (node != NULL) {
        ALLink* next = node->next;
        alUnlink(node);
        alLink(node, &evtq->freeList);
        node = next;
    }
    evtq->eventCount = 0;
    sssv_al_unlock();
}

void alEvtqFlushType(ALEventQueue* evtq, s16 type) {
    sssv_al_lock();
    if (evtq == NULL) {
        sssv_al_unlock();
        return;
    }
    ALLink* node = evtq->allocList.next;
    while (node != NULL) {
        ALLink* next = node->next;
        ALEventListItem* item = (ALEventListItem*)node;
        if (item->evt.type == type) {
            if (next != NULL) {
                ((ALEventListItem*)next)->delta =
                    sssv_al_time_add(((ALEventListItem*)next)->delta,
                                     item->delta);
            }
            alUnlink(node);
            alLink(node, &evtq->freeList);
            if (evtq->eventCount > 0) {
                --evtq->eventCount;
            }
        }
        node = next;
    }
    sssv_al_unlock();
}

/* ---- AL math ------------------------------------------------------------ */

f32 alCents2Ratio(s32 cents) {
    f32 ratio = 1.0f;
    f32 x;
    if (cents >= 0) {
        x = 1.00057779f;
    } else {
        x = 0.9994225441f;
        cents = -cents;
    }
    while (cents) {
        if (cents & 1) {
            ratio *= x;
        }
        x *= x;
        cents >>= 1;
    }
    return ratio;
}

/* ---- metrics / reporting ------------------------------------------------ */

void sssv_audio_get_runtime_metrics(SssvAudioRuntimeMetrics* out) {
    if (out == NULL) {
        return;
    }
    sssv_al_lock();
    g_al.metrics.native_arena_used = g_al.arena_used;
    g_al.metrics.native_arena_peak = g_al.arena_peak;
    *out = g_al.metrics;
    sssv_al_unlock();
}

static void print_metrics_line(const char* label) {
    g_al.metrics.native_arena_used = g_al.arena_used;
    g_al.metrics.native_arena_peak = g_al.arena_peak;
    SssvAudioAiMetrics ai;
    sssv_audio_ai_get_metrics(&ai);
    double rms = 1.0;
    if (g_al.metrics.samples_generated > 0) {
        rms = sqrt(g_al.metrics.sum_squares /
                   (double)g_al.metrics.samples_generated);
    }
    printf("SSSV_NATIVE_AUDIO_%s frames=%llu samples=%llu nonzero=%llu "
           "peak=%llu rms_milli=%llu clipped=%llu voices=%llu stolen=%llu "
           "freed=%llu arena=%u/%u heap=%u/%u banks=%u sounds=%u seqs=%u "
           "failures=%u ai_sub=%llu ai_acc=%llu ai_rej=%llu ai_drop=%llu "
           "ai_under=%llu ai_over=%llu ai_err=%llu q=%llu peak_q=%u\n",
           label,
           (unsigned long long)g_al.metrics.frames_generated,
           (unsigned long long)g_al.metrics.samples_generated,
           (unsigned long long)g_al.metrics.nonzero_samples,
           (unsigned long long)g_al.metrics.peak_abs,
           (unsigned long long)(rms * 1000.0),
           (unsigned long long)g_al.metrics.clipped_samples,
           (unsigned long long)g_al.metrics.voices_started,
           (unsigned long long)g_al.metrics.voices_stolen,
           (unsigned long long)g_al.metrics.voices_freed,
           g_al.arena_used, g_al.arena_peak,
           g_al.metrics.heap_used, g_al.metrics.heap_peak,
           g_al.metrics.banks, g_al.metrics.sounds, g_al.metrics.sequences,
           g_al.metrics.failures,
           (unsigned long long)ai.submitted_frames,
           (unsigned long long)ai.accepted_frames,
           (unsigned long long)ai.rejected_frames,
           (unsigned long long)ai.dropped_frames,
           (unsigned long long)ai.underrun_frames,
           (unsigned long long)ai.overrun_frames,
           (unsigned long long)ai.submit_errors,
           (unsigned long long)ai.current_remaining_bytes,
           ai.queue_peak_buffers);
    const double frames = (double)g_al.metrics.frames_generated;
    const double sfx_rms_l = frames > 0.0
        ? sqrt(g_al.metrics.sfx_sum_squares_l / frames) : 0.0;
    const double sfx_rms_r = frames > 0.0
        ? sqrt(g_al.metrics.sfx_sum_squares_r / frames) : 0.0;
    const double mus_rms_l = frames > 0.0
        ? sqrt(g_al.metrics.music_sum_squares_l / frames) : 0.0;
    const double mus_rms_r = frames > 0.0
        ? sqrt(g_al.metrics.music_sum_squares_r / frames) : 0.0;
    printf("SSSV_NATIVE_AUDIO_SOURCES %s sfx_req=%llu sfx_req_invalid=%llu "
           "sfx_sched=%llu sfx_alloc=%llu sfx_alloc_fail=%llu sfx_start=%llu "
           "sfx_stop=%llu sfx_done=%llu sfx_reject=%llu sfx_expire=%llu "
           "sfx_voices=%llu sfx_voices_freed=%llu sfx_frames_nz=%llu "
           "sfx_nz_l=%llu sfx_nz_r=%llu sfx_peak_l=%llu sfx_peak_r=%llu "
           "sfx_rms_l_milli=%llu sfx_rms_r_milli=%llu sfx_preclip=%llu "
           "music_voices=%llu music_voices_freed=%llu music_frames_nz=%llu "
           "music_nz_l=%llu music_nz_r=%llu music_peak_l=%llu "
           "music_peak_r=%llu music_rms_l_milli=%llu music_rms_r_milli=%llu "
           "music_preclip=%llu last_req_id=%d last_req_vol=%d "
           "last_req_pitch_milli=%d\n",
           label,
           (unsigned long long)g_al.metrics.sfx_requests,
           (unsigned long long)g_al.metrics.sfx_requests_invalid,
           (unsigned long long)g_al.metrics.sfx_scheduled,
           (unsigned long long)g_al.metrics.sfx_allocations,
           (unsigned long long)g_al.metrics.sfx_allocation_failures,
           (unsigned long long)g_al.metrics.sfx_plays_started,
           (unsigned long long)g_al.metrics.sfx_plays_stopped,
           (unsigned long long)g_al.metrics.sfx_plays_completed,
           (unsigned long long)g_al.metrics.sfx_rejections,
           (unsigned long long)g_al.metrics.sfx_expirations,
           (unsigned long long)g_al.metrics.sfx_voices_started,
           (unsigned long long)g_al.metrics.sfx_voices_freed,
           (unsigned long long)g_al.metrics.sfx_frames_nonzero,
           (unsigned long long)g_al.metrics.sfx_l_nonzero,
           (unsigned long long)g_al.metrics.sfx_r_nonzero,
           (unsigned long long)g_al.metrics.sfx_peak_l,
           (unsigned long long)g_al.metrics.sfx_peak_r,
           (unsigned long long)(sfx_rms_l * 1000.0),
           (unsigned long long)(sfx_rms_r * 1000.0),
           (unsigned long long)g_al.metrics.sfx_preclip_samples,
           (unsigned long long)g_al.metrics.music_voices_started,
           (unsigned long long)g_al.metrics.music_voices_freed,
           (unsigned long long)g_al.metrics.music_frames_nonzero,
           (unsigned long long)g_al.metrics.music_l_nonzero,
           (unsigned long long)g_al.metrics.music_r_nonzero,
           (unsigned long long)g_al.metrics.music_peak_l,
           (unsigned long long)g_al.metrics.music_peak_r,
           (unsigned long long)(mus_rms_l * 1000.0),
           (unsigned long long)(mus_rms_r * 1000.0),
           (unsigned long long)g_al.metrics.music_preclip_samples,
           (int)g_al.metrics.last_sfx_request_id,
           (int)g_al.metrics.last_sfx_request_volume,
           (int)g_al.metrics.last_sfx_request_pitch_milli);
    fflush(stdout);
}

static void print_source_ids_line(void) {
    printf("SSSV_NATIVE_AUDIO_SFX_IDS");
    int printed = 0;
    for (uint32_t i = 0; i < SSSV_AUDIO_SFX_ID_COUNT; ++i) {
        const uint32_t count = g_al.metrics.sfx_request_counts[i];
        if (count != 0) {
            printf(" %d:%u", i, (unsigned)count);
            ++printed;
        }
    }
    if (printed == 0) {
        printf(" none");
    }
    printf("\n");
    fflush(stdout);
}

void sssv_audio_report(void) {
    sssv_al_lock();
    print_metrics_line("REPORT");
    print_source_ids_line();
    sssv_al_unlock();
}

void sssv_audio_progress_report(void) {
    sssv_al_lock();
    if (g_al_synth.progress_printed < 64) {
        ++g_al_synth.progress_printed;
        print_metrics_line("PROGRESS");
    }
    sssv_al_unlock();
}
