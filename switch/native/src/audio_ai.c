/* AI buffer timing and submission model (original project code). */
#include "audio_ai.h"

#include <stddef.h>
#include <string.h>

#define SSSV_AI_NS_PER_SECOND 1000000000ULL
#define SSSV_AI_DEFAULT_RATE 32000u
#define SSSV_AI_MIN_RATE 8000u
#define SSSV_AI_MAX_RATE 96000u

typedef struct {
    uint32_t frames;
} SssvAiBuffer;

typedef struct {
    SssvAudioAiHooks hooks;
    uint32_t rate;
    uint64_t last_ns;
    uint64_t ns_remainder;
    int ever_started;
    uint32_t current_remaining;
    SssvAiBuffer pending[SSSV_AUDIO_AI_MAX_BUFFERS];
    uint32_t pending_head;
    uint32_t pending_count;
    SssvAudioAiMetrics metrics;
} SssvAiState;

static SssvAiState g_ai;

/* Optional fast-forward hook. The host tests compile audio_ai.c without the
   mods snapshot; the weak reference keeps them standalone, while production
   links the strong sssv_native_mods_fast_forward_speed implementation. */
#if defined(__GNUC__) || defined(__clang__)
extern int sssv_native_mods_fast_forward_speed(void) __attribute__((weak));
#endif

static uint64_t fast_forward_speed(void) {
#if defined(__GNUC__) || defined(__clang__)
    if (sssv_native_mods_fast_forward_speed != NULL) {
        const int speed = sssv_native_mods_fast_forward_speed();
        if (speed == 2 || speed == 4) {
            return (uint64_t)speed;
        }
    }
#endif
    return 1u;
}

static uint64_t now_from_hook(void) {
    if (g_ai.hooks.now_ns == NULL) {
        return g_ai.last_ns;
    }
    const uint64_t now = g_ai.hooks.now_ns(g_ai.hooks.user);
    /* Never move the clock backwards if a hook returns a stale value. */
    return now < g_ai.last_ns ? g_ai.last_ns : now;
}

static void promote_pending(void) {
    if (g_ai.current_remaining != 0 || g_ai.pending_count == 0) {
        return;
    }
    const SssvAiBuffer next = g_ai.pending[g_ai.pending_head];
    g_ai.pending_head = (g_ai.pending_head + 1u) % SSSV_AUDIO_AI_MAX_BUFFERS;
    --g_ai.pending_count;
    g_ai.current_remaining = next.frames;
    ++g_ai.metrics.buffers_started;
}

static void ai_advance_to(uint64_t now_ns) {
    if (now_ns <= g_ai.last_ns) {
        g_ai.last_ns = now_ns > g_ai.last_ns ? now_ns : g_ai.last_ns;
        return;
    }
    uint64_t elapsed = now_ns - g_ai.last_ns;
    g_ai.last_ns = now_ns;
    ++g_ai.metrics.clock_events;
    if (!g_ai.ever_started) {
        /* Audio has not begun: just keep the clock current. */
        g_ai.ns_remainder = 0;
        return;
    }
    const uint64_t speed = fast_forward_speed();
    if (speed > 1u) {
        const uint64_t max_elapsed = (~(uint64_t)0) / speed;
        elapsed = elapsed > max_elapsed ? max_elapsed : elapsed * speed;
    }
    uint64_t numerator = elapsed * (uint64_t)g_ai.rate + g_ai.ns_remainder;
    uint64_t samples = numerator / SSSV_AI_NS_PER_SECOND;
    g_ai.ns_remainder = numerator % SSSV_AI_NS_PER_SECOND;
    if (samples > 0x7fffffffULL) {
        samples = 0x7fffffffULL;
    }

    while (samples > 0) {
        if (g_ai.current_remaining == 0) {
            promote_pending();
            if (g_ai.current_remaining == 0) {
                /* No queued work: count the idle gap as underrun samples. */
                g_ai.metrics.underrun_frames += samples;
                break;
            }
        }
        if (samples >= (uint64_t)g_ai.current_remaining) {
            samples -= (uint64_t)g_ai.current_remaining;
            g_ai.current_remaining = 0;
            ++g_ai.metrics.buffers_completed;
            promote_pending();
        } else {
            g_ai.current_remaining -= (uint32_t)samples;
            samples = 0;
        }
    }
}

void sssv_audio_ai_reset(void) {
    memset(&g_ai, 0, sizeof(g_ai));
    g_ai.rate = SSSV_AI_DEFAULT_RATE;
    g_ai.metrics.sample_rate = g_ai.rate;
}

void sssv_audio_ai_bind(const SssvAudioAiHooks* hooks) {
    if (hooks == NULL) {
        memset(&g_ai.hooks, 0, sizeof(g_ai.hooks));
        return;
    }
    g_ai.hooks = *hooks;
}

void sssv_audio_ai_get_metrics(SssvAudioAiMetrics* out) {
    if (out == NULL) {
        return;
    }
    *out = g_ai.metrics;
    out->sample_rate = g_ai.rate;
    out->current_remaining_bytes = g_ai.current_remaining * 4u;
    out->pending_buffers = g_ai.pending_count;
}

int32_t osAiSetFrequency(uint32_t frequency) {
    if (frequency < SSSV_AI_MIN_RATE || frequency > SSSV_AI_MAX_RATE) {
        return 0;
    }
    const uint64_t now = now_from_hook();
    ai_advance_to(now);
    if (frequency != g_ai.rate) {
        g_ai.rate = frequency;
        g_ai.ns_remainder = 0;
    }
    g_ai.metrics.sample_rate = frequency;
    return (int32_t)frequency;
}

int32_t osAiSetNextBuffer(void* buff, uint32_t len) {
    if (buff == NULL || len == 0 || (len & 7u) != 0 || len > 262144u ||
        (((uintptr_t)buff) & 7u) != 0) {
        return -1;
    }
    if ((len & 3u) != 0) {
        return -1;
    }
    const uint32_t frames = len / 4u;
    const uint64_t now = now_from_hook();
    ai_advance_to(now);

    const uint32_t active = (g_ai.current_remaining != 0 ? 1u : 0u) +
                            g_ai.pending_count;
    if (active >= SSSV_AUDIO_AI_MAX_BUFFERS) {
        ++g_ai.metrics.overrun_buffers;
        g_ai.metrics.overrun_frames += frames;
        return -1;
    }
    if (g_ai.hooks.submit == NULL) {
        ++g_ai.metrics.submit_errors;
        g_ai.metrics.rejected_frames += frames;
        g_ai.metrics.dropped_frames += frames;
        return -1;
    }
    uint32_t accepted = 0;
    const int rc = g_ai.hooks.submit(g_ai.hooks.user, (const int16_t*)buff,
                                     frames, &accepted);
    if (rc != 0 || accepted != frames) {
        ++g_ai.metrics.submit_errors;
        if (accepted > frames) {
            accepted = frames;
        }
        g_ai.metrics.accepted_frames += accepted;
        g_ai.metrics.rejected_frames += (uint64_t)frames - accepted;
        g_ai.metrics.dropped_frames += (uint64_t)frames - accepted;
        if (accepted > 0) {
            g_ai.metrics.submitted_frames += accepted;
        }
        return -1;
    }
    g_ai.metrics.submitted_frames += frames;
    g_ai.metrics.accepted_frames += frames;
    g_ai.ever_started = 1;

    if (g_ai.current_remaining == 0) {
        g_ai.current_remaining = frames;
        ++g_ai.metrics.buffers_started;
    } else {
        const uint32_t tail =
            (g_ai.pending_head + g_ai.pending_count) % SSSV_AUDIO_AI_MAX_BUFFERS;
        g_ai.pending[tail].frames = frames;
        ++g_ai.pending_count;
    }
    const uint32_t active_now = (g_ai.current_remaining != 0 ? 1u : 0u) +
                                g_ai.pending_count;
    if (active_now > g_ai.metrics.queue_peak_buffers) {
        g_ai.metrics.queue_peak_buffers = active_now;
    }
    return 0;
}

uint32_t osAiGetLength(void) {
    const uint64_t now = now_from_hook();
    ai_advance_to(now);
    return g_ai.current_remaining * 4u;
}
