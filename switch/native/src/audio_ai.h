/*
 * AI buffer timing and PCM submission for the SSSV native route.
 *
 * The game's audio manager calls osAiSetFrequency/osAiSetNextBuffer/
 * osAiGetLength using N64 AI semantics: osAiGetLength returns the bytes left
 * in the currently playing DMA buffer, while osAiSetNextBuffer queues the next
 * buffer. PCM is handed to the submit hook (the libultraship SDL bridge in
 * production) synchronously; the AI model tracks a monotonic sample clock and
 * the current/pending buffer FIFO so the game's frameSamples feedback loop
 * sees the original "current buffer remaining" semantics.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_AUDIO_AI_MAX_BUFFERS 8u

typedef struct {
    uint64_t (*now_ns)(void* user);
    int (*submit)(void* user, const int16_t* pcm, uint32_t frames,
                  uint32_t* accepted_frames);
    void* user;
} SssvAudioAiHooks;

typedef struct {
    uint32_t sample_rate;
    uint32_t current_remaining_bytes;
    uint32_t pending_buffers;
    uint64_t submitted_frames;
    uint64_t accepted_frames;
    uint64_t rejected_frames;
    uint64_t dropped_frames;
    uint64_t buffers_started;
    uint64_t buffers_completed;
    uint64_t underrun_frames;
    uint64_t overrun_buffers;
    uint64_t overrun_frames;
    uint64_t submit_errors;
    uint64_t clock_events;
    uint32_t queue_peak_buffers;
} SssvAudioAiMetrics;

void sssv_audio_ai_reset(void);
void sssv_audio_ai_bind(const SssvAudioAiHooks* hooks);
void sssv_audio_ai_get_metrics(SssvAudioAiMetrics* out);

/* N64 AI entry points (also called directly by the game). */
int32_t osAiSetFrequency(uint32_t frequency);
int32_t osAiSetNextBuffer(void* buff, uint32_t len);
uint32_t osAiGetLength(void);

#ifdef __cplusplus
}
#endif
