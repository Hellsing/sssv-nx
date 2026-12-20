/*
 * SSSV-NX native audio runtime public hooks (Session 54).
 *
 * Shared by the staged game audio manager (big-endian/N64-idx helpers) and
 * the native platform glue. Original project code; no ROM-derived data.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- staged game-source helpers (sssvnx_audio_hooks.h) ----------------- */

/* Read the big-endian seqCount from the raw sequence file at a ROM offset. */
uint32_t sssvnx_audio_seqfile_count(const uint8_t* rom_base);
/* Native ALSeqFile allocation size for seq_count entries (8 + 16*count). */
uint32_t sssvnx_audio_seqfile_size(uint32_t seq_count);
/* Bytes copied by the game's dma_read for the raw sequence table (4 + 8*n). */
uint32_t sssvnx_audio_seqfile_dma_bytes(uint32_t seq_count);

/* Register the loaded compact sequence buffer bounds for alCSeqNew/parsing. */
void sssv_audio_register_sequence(const void* buffer, uint32_t bytes);

/* ---- runtime control / diagnostics ------------------------------------- */

/* Game SFX IDs are 0..298 (D_80154C4C[299], D_801546E8[345] bank table);
   no game code references bank slots 299..344. */
#define SSSV_AUDIO_SFX_ID_COUNT 299u
#define SSSV_AUDIO_SFX_REQUEST_LOG_CAP 512u
#define SSSV_AUDIO_SFX_SCHED_LOG_CAP 512u
#define SSSV_AUDIO_SFX_REJECT_LOG_CAP 256u
#define SSSV_AUDIO_SFX_EXPIRE_LOG_CAP 256u

typedef struct {
    uint64_t frames_generated;
    uint64_t samples_generated;
    uint64_t nonzero_samples;
    uint64_t clipped_samples;
    uint64_t peak_abs;
    double sum_squares;
    uint64_t voices_started;
    uint64_t voices_stolen;
    uint64_t voices_freed;
    uint64_t voices_active_peak;
    uint64_t player_callbacks;
    uint64_t events_posted;
    uint64_t event_overflows;
    uint64_t audio_tasks;
    uint32_t bank_files;
    uint32_t banks;
    uint32_t instruments;
    uint32_t sounds;
    uint32_t envelopes;
    uint32_t keymaps;
    uint32_t wavetables;
    uint32_t loops;
    uint32_t books;
    uint32_t sequences;
    uint32_t native_arena_used;
    uint32_t native_arena_peak;
    uint32_t heap_used;
    uint32_t heap_peak;
    uint32_t failures;
    /* Session 55 bounded source diagnostics. In SSSV the original game uses
       ALSndPlayer exclusively for SFX and ALCSPlayer exclusively for music;
       these counters separate the two without changing mixing behavior.
       RMS values are computed over total generated frames (including
       silence); *_voices_freed count FREE events and exclude stolen voices
       (total steals are in the global voices_stolen counter). */
    uint64_t sfx_requests;
    uint64_t sfx_requests_invalid;
    uint64_t sfx_scheduled;
    uint64_t sfx_allocations;
    uint64_t sfx_allocation_failures;
    uint64_t sfx_plays_started;
    uint64_t sfx_plays_stopped;
    uint64_t sfx_plays_completed;
    uint64_t sfx_rejections;
    uint64_t sfx_expirations;
    uint64_t sfx_voices_started;
    uint64_t sfx_voices_freed;
    uint64_t music_voices_started;
    uint64_t music_voices_freed;
    uint64_t sfx_frames_nonzero;
    uint64_t sfx_l_nonzero;
    uint64_t sfx_r_nonzero;
    uint64_t sfx_peak_l;
    uint64_t sfx_peak_r;
    /* Per-source pre-summation samples whose magnitude exceeds s16 range;
       not the final mixed output clipping counter (clipped_samples). */
    uint64_t sfx_preclip_samples;
    double sfx_sum_squares_l;
    double sfx_sum_squares_r;
    uint64_t music_frames_nonzero;
    uint64_t music_l_nonzero;
    uint64_t music_r_nonzero;
    uint64_t music_peak_l;
    uint64_t music_peak_r;
    uint64_t music_preclip_samples;
    double music_sum_squares_l;
    double music_sum_squares_r;
    int32_t last_sfx_request_id;
    int32_t last_sfx_request_volume;
    int32_t last_sfx_request_pitch_milli;
    int32_t last_sfx_request_pan;
    uint32_t sfx_request_counts[SSSV_AUDIO_SFX_ID_COUNT];
} SssvAudioRuntimeMetrics;

typedef void* (*SssvAudioOutputResolveFn)(uint32_t token);
typedef void (*SssvAudioFailureHook)(const char* reason);

void sssv_audio_runtime_reset(void);
/* Install the game-side audiomgr music bridge for the native ALCSPlayer. */
void sssv_al_music_bridge_install(void);
void sssv_audio_runtime_set_rom(const void* base, uint32_t size);
void sssv_audio_runtime_set_output_resolver(SssvAudioOutputResolveFn resolver);
void sssv_audio_runtime_set_failure_hook(SssvAudioFailureHook hook);
int sssv_audio_failed(void);
const char* sssv_audio_failure_reason(void);
void sssv_audio_get_runtime_metrics(SssvAudioRuntimeMetrics* out);
void sssv_audio_report(void);
/* User volume settings (0..1 each; unity = original mix).  Applied to the
   final stereo mix without changing AL voice/envelope timing. */
void sssv_audio_set_output_gains(float master, float music, float sfx);


/* Failure recording API used by the runtime modules and the audio task path. */
void sssv_audio_fail(const char* reason);
void sssv_audio_note_task(void);

/* Session 55 bounded original-SFX diagnostics (read-only counters + capped
   markers; no gameplay/audio state is changed). */
void sssv_audio_note_sfx_request(int32_t id, int32_t volume, float pitch, int32_t pan);
void sssv_audio_note_sfx_allocated(int32_t id, int32_t volume, float pitch);
void sssv_audio_note_sfx_rejected(int32_t id, const char* reason);
void sssv_audio_note_sfx_expired(int32_t id);

#ifdef __cplusplus
}
#endif
