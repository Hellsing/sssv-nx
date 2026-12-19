/* Internal declarations shared by the SSSV-NX 2.0I AL runtime modules. */
#pragma once

#include <stdint.h>
#include <stddef.h>

#include <ultra64.h>
#include <PR/libaudio.h>
#include "seqp.h"
#include "cseq.h"
#include "sssvnx_audio_hooks.h"
#include "audio_mixer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_AL_ARENA_BYTES (384u * 1024u)
#define SSSV_AL_MAX_ALLOCS 512u
#define SSSV_AL_MAX_SEQ_BUFFERS 8u
#define SSSV_AL_MAX_PVOICES 32
#define SSSV_AL_MAX_PLAYERS 8
/* Traced SSSV same-tick update bursts stay well below this bound; same-type
   same-timestamp scalar updates also coalesce in pv_push_event(). */
#define SSSV_AL_MAX_VOICE_EVENTS 64

typedef struct {
    const void* ptr;
    uint32_t bytes;
} SssvAlAllocRecord;

typedef struct {
    const uint8_t* ptr;
    uint32_t bytes;
} SssvAlSeqRecord;

typedef struct {
    SssvAudioFailureHook failure_hook;
    char failure_reason[96];
    int failed;
    const uint8_t* rom;
    uint32_t rom_size;
    SssvAudioOutputResolveFn resolver;
    uint8_t arena[SSSV_AL_ARENA_BYTES];
    uint32_t arena_used;
    uint32_t arena_peak;
    SssvAlAllocRecord allocs[SSSV_AL_MAX_ALLOCS];
    uint32_t alloc_count;
    SssvAlSeqRecord seqs[SSSV_AL_MAX_SEQ_BUFFERS];
    uint32_t seq_count;
    uint32_t sfx_request_logs;
    uint32_t sfx_sched_logs;
    uint32_t sfx_reject_logs;
    uint32_t sfx_expire_logs;
    SssvAudioRuntimeMetrics metrics;
} SssvAlRuntimeState;

extern SssvAlRuntimeState g_al;

void sssv_al_lock(void);
void sssv_al_unlock(void);
void* sssv_al_arena_alloc(uint32_t bytes, uint32_t align);
uint32_t sssv_al_lookup_alloc(const void* ptr);
const uint8_t* sssv_al_rom_slice(uint32_t offset, uint32_t bytes);
int sssv_al_rom_range_ok(uint32_t offset, uint32_t bytes);

/* Runtime reset hooks implemented by the bank/synth modules. */
void sssv_al_bank_reset(void);
void sssv_al_synth_reset(void);
void sssv_al_synth_reset_output_gains(void);
void sssv_al_synth_shutdown(void);

/* Synth-side voice events (scheduled at absolute output-sample timestamps). */
enum {
    SSSV_AL_VEV_START_PARAMS = 1,
    SSSV_AL_VEV_START = 2,
    SSSV_AL_VEV_SET_VOL = 3,
    SSSV_AL_VEV_SET_PITCH = 4,
    SSSV_AL_VEV_SET_PAN = 5,
    SSSV_AL_VEV_SET_FXMIX = 6,
    SSSV_AL_VEV_STOP = 7,
    SSSV_AL_VEV_FREE = 8
};

typedef struct {
    int64_t time;
    uint32_t generation;
    uint8_t type;
    uint8_t unity;
    uint8_t reserved[2];
    ALWaveTable* table;
    float pitch;
    int32_t vol;
    int32_t pan;
    int32_t fxmix;
    int32_t ramp_samples;
} SssvAlVoiceEvent;

typedef struct {
    int used;
    int playing;
    int stopped;
    int is_sfx;
    ALVoice* vvoice;
    uint32_t generation;
    int16_t priority;
    ALWaveTable* table;
    /* decoding state */
    SssvVadpcmState vstate;
    SssvVadpcmBook book;
    uint32_t total_samples;
    uint32_t loop_start;
    uint32_t loop_end;
    uint32_t loop_count;
    int loop_enabled;
    int raw16;
    int bad_data;
    /* two-frame decode cache */
    int cache_valid_frames;
    uint32_t cache_frame0;
    int16_t cache[32];
    int16_t loop_tail[16];
    int loop_tail_active;
    uint32_t loop_tail_start;
    uint32_t loop_tail_end;
    /* playback position in 32.32 fixed point */
    uint64_t pos_q32;
    int64_t step_q32;
    /* envelope/pan gains in AL 0..32767 scale */
    float gain_l;
    float gain_r;
    float target_l;
    float target_r;
    float mul_l;
    float mul_r;
    int32_t ramp_left;
    float vol_param;
    int32_t pan;
    int32_t fxmix;
    int32_t last_update_was_pan;
    int unity;
    /* pending events */
    SssvAlVoiceEvent events[SSSV_AL_MAX_VOICE_EVENTS];
    int event_count;
} SssvAlPVoice;

typedef struct {
    int initialized;
    ALSynth* synth;
    SssvAlPVoice pvoices[SSSV_AL_MAX_PVOICES];
    int pvoice_count;
    uint32_t next_generation;
    int progress_printed;
    int progress_since_report;
    int in_callback;
    int64_t param_sample_time;
    float gain_master;
    float gain_music;
    float gain_sfx;
} SssvAlSynthState;

extern SssvAlSynthState g_al_synth;

int sssv_al_synth_initialised(void);
void sssv_audio_progress_report(void);
void sssv_al_synth_mark_sfx_voice(ALVoice* voice);

#ifdef __cplusplus
}
#endif
