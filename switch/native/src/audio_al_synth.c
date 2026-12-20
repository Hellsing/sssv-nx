/*
 * Native 2.0I AL synthesizer driver for SSSV-NX (original project code).
 *
 * Candidate C architecture: alAudioFrame runs the ALPlayer callbacks
 * (independent compressed-sequence player + the 2.0I sound player), then
 * performs the equivalent CPU voice decoding/resampling/envelope/pan/mix into
 * the 32000 Hz signed stereo 16-bit output buffer directly instead of emitting
 * a full Acmd/RSP program. A one-command A_SPNOOP list preserves the game's M_AUDTASK /
 * completion / double-buffer contract; the audio task path validates it.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "audio_al_internal.h"
#include "audio_mixer.h"

SssvAlSynthState g_al_synth;

/* Configured output gains live outside the AL runtime state so the game's own
   alInit() reinitializing the synth cannot wipe persisted menu settings.
   sssv_audio_runtime_reset() explicitly resets them to unity; game_glue then
   applies the persisted GUI settings before game code calls alInit(). */
static float g_output_gain_master = 1.0f;
static float g_output_gain_music = 1.0f;
static float g_output_gain_sfx = 1.0f;

static void push_output_gains_locked(void) {
    g_al_synth.gain_master = g_output_gain_master;
    g_al_synth.gain_music = g_output_gain_music;
    g_al_synth.gain_sfx = g_output_gain_sfx;
}

static int32_t time_to_samples_no_round(const ALSynth* synth, ALMicroTime micros) {
    if (micros <= 0) {
        return 0;
    }
    const double value = ((double)micros * (double)synth->outputRate) / 1000000.0;
    if (value >= 2147483647.0) {
        return 2147483647;
    }
    return (int32_t)(value + 0.5);
}

static int32_t time_to_samples(const ALSynth* synth, ALMicroTime micros) {
    const int32_t samples = time_to_samples_no_round(synth, micros);
    return samples > 0 ? (samples & ~0xf) : 0;
}

void sssv_al_synth_reset(void) {
    memset(&g_al_synth, 0, sizeof(g_al_synth));
    push_output_gains_locked();
}

void sssv_al_synth_reset_output_gains(void) {
    g_output_gain_master = 1.0f;
    g_output_gain_music = 1.0f;
    g_output_gain_sfx = 1.0f;
    push_output_gains_locked();
}

void sssv_audio_set_output_gains(float master, float music, float sfx) {
    if (!(master >= 0.0f)) master = 0.0f;
    if (!(music >= 0.0f)) music = 0.0f;
    if (!(sfx >= 0.0f)) sfx = 0.0f;
    if (master > 2.0f) master = 2.0f;
    if (music > 2.0f) music = 2.0f;
    if (sfx > 2.0f) sfx = 2.0f;
    sssv_al_lock();
    g_output_gain_master = master;
    g_output_gain_music = music;
    g_output_gain_sfx = sfx;
    push_output_gains_locked();
    sssv_al_unlock();
}

void sssv_al_synth_shutdown(void) {
    if (g_al_synth.synth != NULL) {
        g_al_synth.synth->head = NULL;
        g_al_synth.synth = NULL;
    }
    g_al_synth.initialized = 0;
    g_al_synth.in_callback = 0;
    g_al_synth.param_sample_time = 0;
}

int sssv_al_synth_initialised(void) { return g_al_synth.initialized; }

static int64_t current_event_time(void) {
    if (g_al_synth.in_callback) {
        return g_al_synth.param_sample_time;
    }
    if (g_al_synth.synth != NULL) {
        return g_al_synth.synth->curSamples;
    }
    return 0;
}

static void compute_targets(float vol, int32_t pan, float* out_l, float* out_r) {
    int32_t v = (int32_t)vol;
    if (v < 0) v = 0;
    if (v > 32767) v = 32767;
    if (pan < 0) pan = 0;
    if (pan > 127) pan = 127;
    const int32_t sq = (int32_t)(((int64_t)v * v) >> 15);
    const int32_t l = (int32_t)(((int64_t)sq * sssv_eqpower(pan)) >> 15);
    const int32_t r = (int32_t)(((int64_t)sq * sssv_eqpower(127 - pan)) >> 15);
    *out_l = (float)l;
    *out_r = (float)r;
}

static void start_gain_ramp(SssvAlPVoice* pv, float target_l, float target_r,
                            int32_t samples) {
    pv->target_l = target_l;
    pv->target_r = target_r;
    if (samples <= 0) {
        pv->gain_l = target_l;
        pv->gain_r = target_r;
        pv->ramp_left = 0;
        pv->mul_l = 1.0f;
        pv->mul_r = 1.0f;
        return;
    }
    /* Small positive floor keeps the multiplicative ramp defined while
       allowing releases toward silence without jumping to full unity. */
    const double floor_gain = 1e-4;
    const double start_l = pv->gain_l > floor_gain ? (double)pv->gain_l : floor_gain;
    const double start_r = pv->gain_r > floor_gain ? (double)pv->gain_r : floor_gain;
    const double end_l = target_l > floor_gain ? (double)target_l : floor_gain;
    const double end_r = target_r > floor_gain ? (double)target_r : floor_gain;
    pv->gain_l = (float)start_l;
    pv->gain_r = (float)start_r;
    pv->mul_l = (float)pow(end_l / start_l, 1.0 / (double)samples);
    pv->mul_r = (float)pow(end_r / start_r, 1.0 / (double)samples);
    pv->ramp_left = samples;
}

static void set_pitch_step(SssvAlPVoice* pv, float ratio, int unity) {
    if (unity) {
        pv->step_q32 = (int64_t)1 << 32;
        return;
    }
    if (!(ratio > 0.0f)) {
        ratio = 0.0001f;
    }
    if (ratio > 1.99996f) {
        ratio = 1.99996f;
    }
    int32_t q15 = (int32_t)(ratio * 32768.0f);
    if (q15 < 1) q15 = 1;
    if (q15 > 65535) q15 = 65535;
    pv->step_q32 = ((int64_t)q15) << 17;
}

static int vev_is_scalar_param(uint8_t type) {
    return type == SSSV_AL_VEV_SET_VOL || type == SSSV_AL_VEV_SET_PAN ||
           type == SSSV_AL_VEV_SET_PITCH || type == SSSV_AL_VEV_SET_FXMIX;
}

static int pv_push_event(SssvAlPVoice* pv, const SssvAlVoiceEvent* ev) {
    /* 2.0I AL synthesis parameters execute in FIFO call order. An immediate
       volume set followed by a ramp (or a ramp followed by an immediate set)
       at the same timestamp must stay distinct: the immediate set commits the
       gain the ramp starts from, and a trailing immediate set supersedes an
       earlier pending ramp.

       Consecutive same-type scalar updates at the same timestamp are the one
       provably equivalent case: with zero samples between them the later one
       fully supersedes the earlier one (both immediate or both ramp for
       volume). Collapsing that pair bounds long same-type update bursts;
       interleaved distinct updates rely on the 64-entry queue margin (traced
       game paths stay around 10-16 events per voice per callback). */
    if (ev->generation == pv->generation && vev_is_scalar_param(ev->type) &&
        pv->event_count > 0) {
        SssvAlVoiceEvent* prev = &pv->events[pv->event_count - 1];
        if (prev->type == ev->type && prev->time == ev->time &&
            prev->generation == ev->generation &&
            (ev->type != SSSV_AL_VEV_SET_VOL ||
             (prev->ramp_samples > 0) == (ev->ramp_samples > 0))) {
            *prev = *ev;
            return 0;
        }
    }
    if (pv->event_count >= SSSV_AL_MAX_VOICE_EVENTS) {
        sssv_audio_fail("voice-event-queue-full");
        return -1;
    }
    pv->events[pv->event_count++] = *ev;
    return 0;
}

/* ---- synthesis state helpers ------------------------------------------- */

static int decode_frame_at(SssvAlPVoice* pv, uint32_t frame, int16_t out[16]) {
    const uint32_t base = (uint32_t)(uintptr_t)pv->table->base;
    const uint32_t frame_off = frame * 9u;
    if (frame_off > 0xFFFFFFFFu - base) {
        pv->bad_data = 1;
        sssv_audio_fail("audio-frame-offset");
        return -1;
    }
    const uint8_t* slice = sssv_al_rom_slice(base + frame_off, 9);
    if (slice == NULL) {
        pv->bad_data = 1;
        sssv_audio_fail("audio-frame-bounds");
        return -1;
    }
    if (sssv_vadpcm_decode_frame(&pv->book, slice, &pv->vstate, out) != 0) {
        pv->bad_data = 1;
        sssv_audio_fail("adpcm-decode");
        return -1;
    }
    return 0;
}

static int ensure_frame(SssvAlPVoice* pv, uint32_t frame) {
    if (frame >= pv->total_samples / 16u + 1u) {
        return -1;
    }
    if (pv->cache_valid_frames > 0) {
        const uint32_t last = pv->cache_frame0 + (uint32_t)pv->cache_valid_frames - 1u;
        if (frame >= pv->cache_frame0 && frame <= last) {
            return 0;
        }
        if (frame < pv->cache_frame0) {
            pv->bad_data = 1;
            sssv_audio_fail("audio-decode-backward");
            return -1;
        }
    }
    int guard = 0;
    for (;;) {
        uint32_t next_frame = pv->cache_valid_frames > 0
            ? pv->cache_frame0 + (uint32_t)pv->cache_valid_frames
            : frame;
        if (pv->cache_valid_frames == 0) {
            pv->cache_frame0 = frame;
        }
        if (next_frame > frame) {
            break;
        }
        int16_t tmp[16];
        if (decode_frame_at(pv, next_frame, tmp) != 0) {
            return -1;
        }
        if (pv->cache_valid_frames == 0) {
            memcpy(&pv->cache[0], tmp, sizeof(tmp));
            pv->cache_valid_frames = 1;
        } else if (pv->cache_valid_frames == 1) {
            memcpy(&pv->cache[16], tmp, sizeof(tmp));
            pv->cache_valid_frames = 2;
        } else {
            memmove(&pv->cache[0], &pv->cache[16], sizeof(tmp));
            memcpy(&pv->cache[16], tmp, sizeof(tmp));
            ++pv->cache_frame0;
        }
        if (++guard > 64) {
            pv->bad_data = 1;
            sssv_audio_fail("audio-decode-runaway");
            return -1;
        }
    }
    return (frame >= pv->cache_frame0 &&
            frame < pv->cache_frame0 + (uint32_t)pv->cache_valid_frames)
        ? 0 : -1;
}

static int16_t fetch_raw16(SssvAlPVoice* pv, uint32_t index) {
    const uint32_t base = (uint32_t)(uintptr_t)pv->table->base;
    if (pv->loop_enabled && pv->loop_end > pv->loop_start &&
        index >= pv->loop_end) {
        const uint32_t span = pv->loop_end - pv->loop_start;
        index = pv->loop_start + (index - pv->loop_end) % span;
    }
    if (index >= pv->total_samples) {
        return 0;
    }
    const uint32_t off = base + index * 2u;
    if (off < base) {
        pv->bad_data = 1;
        sssv_audio_fail("raw16-offset");
        return 0;
    }
    const uint8_t* slice = sssv_al_rom_slice(off, 2);
    if (slice == NULL) {
        pv->bad_data = 1;
        sssv_audio_fail("raw16-bounds");
        return 0;
    }
    return sssv_pcm16_be(slice);
}

static int16_t fetch_adpcm(SssvAlPVoice* pv, uint32_t index) {
    if (pv->loop_tail_active) {
        if (index >= pv->loop_tail_start && index < pv->loop_tail_end) {
            return pv->loop_tail[index - pv->loop_tail_start];
        }
    }
    if (index >= pv->total_samples) {
        return 0;
    }
    const uint32_t frame = index >> 4;
    const uint32_t offset = index & 15u;
    if (ensure_frame(pv, frame) != 0) {
        return 0;
    }
    const uint32_t rel = frame - pv->cache_frame0;
    return pv->cache[rel * 16u + offset];
}

static void setup_loop_restart(SssvAlPVoice* pv) {
    if (pv->raw16) {
        pv->loop_tail_active = 0;
        return;
    }
    ALADPCMloop* loop = pv->table->waveInfo.adpcmWave.loop;
    if (loop != NULL) {
        for (int i = 0; i < 16; ++i) {
            pv->loop_tail[i] = loop->state[i];
        }
        for (int i = 0; i < 8; ++i) {
            pv->vstate.last8[i] = loop->state[8 + i];
        }
    }
    const uint32_t frame_start = (pv->loop_start >> 4) << 4;
    const uint32_t frame_end = frame_start + 16u;
    pv->loop_tail_start = pv->loop_start;
    pv->loop_tail_end = frame_end;
    pv->loop_tail_active = pv->loop_start < frame_end ? 1 : 0;
    pv->cache_valid_frames = 0;
    pv->cache_frame0 = (pv->loop_start >> 4) + 1u;
}

static void start_voice_playback(SssvAlPVoice* pv, ALWaveTable* table) {
    pv->table = table;
    pv->playing = 0;
    pv->stopped = 0;
    pv->bad_data = 0;
    pv->raw16 = 0;
    pv->loop_enabled = 0;
    pv->loop_start = 0;
    pv->loop_end = 0;
    pv->loop_count = 0;
    pv->cache_valid_frames = 0;
    pv->cache_frame0 = 0;
    pv->loop_tail_active = 0;
    pv->pos_q32 = 0;
    pv->step_q32 = (int64_t)1 << 32;
    memset(&pv->vstate, 0, sizeof(pv->vstate));
    memset(&pv->book, 0, sizeof(pv->book));
    if (table == NULL || table->base == NULL || table->len <= 0) {
        pv->bad_data = 1;
        sssv_audio_fail("audio-wavetable-invalid");
        return;
    }
    const uint32_t base = (uint32_t)(uintptr_t)table->base;
    const uint32_t len = (uint32_t)table->len;
    if (!sssv_al_rom_range_ok(base, len)) {
        pv->bad_data = 1;
        sssv_audio_fail("audio-wavetable-rom-bounds");
        return;
    }
    if (table->type == AL_ADPCM_WAVE) {
        ALADPCMBook* book = table->waveInfo.adpcmWave.book;
        if (book == NULL || book->order < 0 || book->order > 8 ||
            book->npredictors < 1 || book->npredictors > 16) {
            pv->bad_data = 1;
            sssv_audio_fail("audio-book-invalid");
            return;
        }
        pv->book.order = book->order;
        pv->book.npredictors = book->npredictors;
        pv->book.book = &book->book[0];
        pv->total_samples = (len / 9u) * 16u;
        ALADPCMloop* loop = table->waveInfo.adpcmWave.loop;
        if (loop != NULL && loop->count != 0 && loop->start < loop->end &&
            loop->end <= pv->total_samples) {
            pv->loop_enabled = 1;
            pv->loop_start = loop->start;
            pv->loop_end = loop->end;
            pv->loop_count = loop->count;
        }
    } else if (table->type == AL_RAW16_WAVE) {
        pv->raw16 = 1;
        pv->total_samples = len / 2u;
        ALRawLoop* loop = table->waveInfo.rawWave.loop;
        if (loop != NULL && loop->count != 0 && loop->start < loop->end &&
            loop->end <= pv->total_samples) {
            pv->loop_enabled = 1;
            pv->loop_start = loop->start;
            pv->loop_end = loop->end;
            pv->loop_count = loop->count;
        }
    } else {
        pv->bad_data = 1;
        sssv_audio_fail("audio-wavetable-type");
        return;
    }
    if (pv->total_samples == 0) {
        pv->bad_data = 1;
        sssv_audio_fail("audio-wavetable-empty");
        return;
    }
    pv->playing = 1;
}

static int16_t render_voice_sample(SssvAlPVoice* pv) {
    if (!pv->playing || pv->stopped || pv->bad_data || pv->table == NULL) {
        return 0;
    }
    uint32_t index = (uint32_t)(pv->pos_q32 >> 32);
    if (pv->loop_enabled && index >= pv->loop_end) {
        const uint64_t end_q = ((uint64_t)pv->loop_end) << 32;
        uint64_t overshoot = pv->pos_q32 > end_q ? pv->pos_q32 - end_q : 0;
        if (pv->loop_count != 0xFFFFFFFFu) {
            if (pv->loop_count > 0) {
                --pv->loop_count;
            }
            if (pv->loop_count == 0) {
                pv->loop_enabled = 0;
            }
        }
        if (pv->loop_enabled) {
            pv->pos_q32 = (((uint64_t)pv->loop_start) << 32) + overshoot;
            setup_loop_restart(pv);
            index = (uint32_t)(pv->pos_q32 >> 32);
        }
    }
    if (!pv->loop_enabled && index >= pv->total_samples) {
        return 0;
    }
    int16_t s0 = 0;
    int16_t s1 = 0;
    if (pv->raw16) {
        s0 = fetch_raw16(pv, index);
        uint32_t next = index + 1u;
        if (pv->loop_enabled && next >= pv->loop_end) {
            next = pv->loop_start;
        }
        s1 = fetch_raw16(pv, next);
    } else {
        s0 = fetch_adpcm(pv, index);
        uint32_t next = index + 1u;
        if (pv->loop_enabled && next >= pv->loop_end) {
            next = index;
        }
        s1 = fetch_adpcm(pv, next);
    }
    const uint32_t frac = (uint32_t)((pv->pos_q32 >> 16) & 0xFFFFu);
    const int16_t sample = sssv_audio_interp16(s0, s1, frac);
    pv->pos_q32 += (uint64_t)pv->step_q32;
    return sample;
}

static void apply_voice_event(SssvAlPVoice* pv, const SssvAlVoiceEvent* ev) {
    if (ev->generation != pv->generation) {
        return;
    }
    switch (ev->type) {
        case SSSV_AL_VEV_START_PARAMS:
        case SSSV_AL_VEV_START: {
            start_voice_playback(pv, ev->table);
            pv->unity = ev->unity ? 1 : 0;
            pv->pan = ev->pan < 0 ? 0 : (ev->pan > 127 ? 127 : ev->pan);
            pv->vol_param = (float)(ev->vol < 0 ? 0 : (ev->vol > 32767 ? 32767 : ev->vol));
            if (ev->type == SSSV_AL_VEV_START) {
                pv->pan = AL_PAN_CENTER;
                pv->vol_param = 0.0f;
                pv->fxmix = 0;
                set_pitch_step(pv, 1.0f, pv->unity);
            } else {
                pv->fxmix = ev->fxmix;
                set_pitch_step(pv, ev->pitch, pv->unity);
            }
            float tl, tr;
            compute_targets(pv->vol_param, pv->pan, &tl, &tr);
            if (ev->type == SSSV_AL_VEV_START_PARAMS && ev->ramp_samples > 0) {
                pv->gain_l = 1.0f;
                pv->gain_r = 1.0f;
                start_gain_ramp(pv, tl, tr, ev->ramp_samples);
            } else {
                pv->gain_l = tl;
                pv->gain_r = tr;
                pv->target_l = tl;
                pv->target_r = tr;
                pv->ramp_left = 0;
            }
            if (pv->playing) {
                ++g_al.metrics.voices_started;
                if (pv->is_sfx) {
                    ++g_al.metrics.sfx_voices_started;
                } else {
                    ++g_al.metrics.music_voices_started;
                }
            }
            if (pv->vvoice != NULL) {
                pv->vvoice->state = AL_PLAYING;
                pv->vvoice->table = pv->table;
            }
            int active = 0;
            for (int i = 0; i < g_al_synth.pvoice_count; ++i) {
                if (g_al_synth.pvoices[i].used && g_al_synth.pvoices[i].playing) {
                    ++active;
                }
            }
            if ((uint64_t)active > g_al.metrics.voices_active_peak) {
                g_al.metrics.voices_active_peak = (uint64_t)active;
            }
            break;
        }
        case SSSV_AL_VEV_SET_VOL: {
            int32_t v = ev->vol;
            if (v < 0) v = 0;
            if (v > 32767) v = 32767;
            pv->vol_param = (float)v;
            float tl, tr;
            compute_targets(pv->vol_param, pv->pan, &tl, &tr);
            start_gain_ramp(pv, tl, tr, ev->ramp_samples);
            break;
        }
        case SSSV_AL_VEV_SET_PITCH:
            set_pitch_step(pv, ev->pitch, pv->unity);
            break;
        case SSSV_AL_VEV_SET_PAN: {
            int32_t pan = ev->pan;
            if (pan < 0) pan = 0;
            if (pan > 127) pan = 127;
            pv->pan = pan;
            float tl, tr;
            compute_targets(pv->vol_param, pv->pan, &tl, &tr);
            if (pv->ramp_left > 0) {
                const int32_t left = pv->ramp_left;
                start_gain_ramp(pv, tl, tr, left);
            } else {
                pv->gain_l = tl;
                pv->gain_r = tr;
                pv->target_l = tl;
                pv->target_r = tr;
            }
            break;
        }
        case SSSV_AL_VEV_SET_FXMIX:
            pv->fxmix = ev->fxmix;
            break;
        case SSSV_AL_VEV_STOP:
            pv->playing = 0;
            pv->stopped = 1;
            if (pv->vvoice != NULL) {
                pv->vvoice->state = AL_STOPPED;
            }
            break;
        case SSSV_AL_VEV_FREE:
            if (pv->vvoice != NULL && pv->vvoice->pvoice == (void*)pv) {
                pv->vvoice->pvoice = NULL;
            }
            pv->vvoice = NULL;
            pv->used = 0;
            pv->playing = 0;
            pv->stopped = 1;
            pv->event_count = 0;
            ++g_al.metrics.voices_freed;
            if (pv->is_sfx) {
                ++g_al.metrics.sfx_voices_freed;
            } else {
                ++g_al.metrics.music_voices_freed;
            }
            break;
        default:
            break;
    }
}

void sssv_al_synth_mark_sfx_voice(ALVoice* voice) {
    sssv_al_lock();
    if (voice != NULL && voice->pvoice != NULL) {
        SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
        pv->is_sfx = 1;
    }
    sssv_al_unlock();
}

/* ---- public synth API --------------------------------------------------- */

void alInit(ALGlobals* glob, ALSynConfig* c) {
    sssv_al_lock();
    if (glob == NULL || c == NULL) {
        sssv_audio_fail("alInit-invalid");
        sssv_al_unlock();
        return;
    }
    alGlobals = glob;
    sssv_al_synth_reset();
    memset(&glob->drvr, 0, sizeof(glob->drvr));
    ALSynth* synth = &glob->drvr;
    synth->outputRate = c->outputRate > 0 ? c->outputRate : 32000;
    synth->numPVoices = c->maxPVoices;
    synth->maxOutSamples = 160;
    synth->maxAuxBusses = 1;
    synth->heap = c->heap;
    synth->dma = (ALDMANew)c->dmaproc;
    synth->curSamples = 0;
    synth->paramSamples = 0;
    synth->head = NULL;
    g_al_synth.synth = synth;
    int count = c->maxPVoices;
    if (count < 1) count = 1;
    if (count > SSSV_AL_MAX_PVOICES) count = SSSV_AL_MAX_PVOICES;
    g_al_synth.pvoice_count = count;
    g_al_synth.initialized = 1;
    printf("SSSV_NATIVE_AUDIO_INIT engine=native-2.0i rate=%d pvoices=%d "
           "vvoices=%d banks=%u instruments=%u sounds=%u loops=%u books=%u "
           "seqs=%u fx=%d\n",
           (int)synth->outputRate, count, (int)c->maxVVoices,
           g_al.metrics.banks, g_al.metrics.instruments, g_al.metrics.sounds,
           g_al.metrics.loops, g_al.metrics.books, g_al.metrics.sequences,
           (int)c->fxType);
    fflush(stdout);
    sssv_al_unlock();
}

void alClose(ALGlobals* glob) {
    sssv_al_lock();
    if (glob == NULL) {
        sssv_al_unlock();
        return;
    }
    glob->drvr.head = NULL;
    if (alGlobals == glob) {
        g_al_synth.initialized = 0;
        g_al_synth.synth = NULL;
    }
    sssv_al_unlock();
}

void alSynAddPlayer(ALSynth* s, ALPlayer* client) {
    sssv_al_lock();
    if (s == NULL || client == NULL) {
        sssv_al_unlock();
        return;
    }
    client->callTime = 0;
    client->samplesLeft = 0;
    client->next = s->head;
    s->head = client;
    sssv_al_unlock();
}

void alSynRemovePlayer(ALSynth* s, ALPlayer* client) {
    sssv_al_lock();
    if (s == NULL || client == NULL) {
        sssv_al_unlock();
        return;
    }
    ALPlayer** pp = &s->head;
    while (*pp != NULL) {
        if (*pp == client) {
            *pp = client->next;
            client->next = NULL;
            break;
        }
        pp = &(*pp)->next;
    }
    sssv_al_unlock();
}

s32 alSynAllocVoice(ALSynth* s, ALVoice* voice, ALVoiceConfig* vc) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || vc == NULL || !g_al_synth.initialized ||
        s != g_al_synth.synth) {
        sssv_al_unlock();
        return 0;
    }
    voice->priority = vc->priority;
    voice->unityPitch = vc->unityPitch;
    voice->table = NULL;
    voice->fxBus = vc->fxBus;
    voice->state = AL_STOPPED;
    voice->pvoice = NULL;

    SssvAlPVoice* victim = NULL;
    for (int i = 0; i < g_al_synth.pvoice_count; ++i) {
        if (!g_al_synth.pvoices[i].used) {
            victim = &g_al_synth.pvoices[i];
            break;
        }
    }
    int stolen = 0;
    if (victim == NULL) {
        for (int i = 0; i < g_al_synth.pvoice_count; ++i) {
            SssvAlPVoice* pv = &g_al_synth.pvoices[i];
            if (pv->used && pv->priority <= vc->priority) {
                if (victim == NULL || pv->priority < victim->priority) {
                    victim = pv;
                }
            }
        }
        if (victim == NULL) {
            sssv_al_unlock();
            return 0;
        }
        stolen = 1;
        if (victim->vvoice != NULL &&
            victim->vvoice->pvoice == (void*)victim) {
            victim->vvoice->pvoice = NULL;
        }
        ++g_al.metrics.voices_stolen;
    }
    memset(victim, 0, sizeof(*victim));
    victim->used = 1;
    victim->vvoice = voice;
    victim->priority = vc->priority;
    victim->generation = ++g_al_synth.next_generation;
    if (victim->generation == 0) {
        victim->generation = ++g_al_synth.next_generation;
    }
    voice->pvoice = (void*)victim;
    (void)stolen;
    sssv_al_unlock();
    return 1;
}

void alSynFreeVoice(ALSynth* s, ALVoice* voice) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    if (pv->used && pv->vvoice == voice) {
        SssvAlVoiceEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.time = current_event_time();
        ev.generation = pv->generation;
        ev.type = SSSV_AL_VEV_FREE;
        if (pv_push_event(pv, &ev) != 0) {
            pv->used = 0;
            pv->vvoice = NULL;
            pv->playing = 0;
            pv->stopped = 1;
            ++g_al.metrics.voices_freed;
            if (pv->is_sfx) {
                ++g_al.metrics.sfx_voices_freed;
            } else {
                ++g_al.metrics.music_voices_freed;
            }
        }
    }
    voice->pvoice = NULL;
    sssv_al_unlock();
}

void alSynStartVoice(ALSynth* s, ALVoice* voice, ALWaveTable* table) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_START;
    ev.table = table;
    ev.unity = voice->unityPitch;
    ev.pan = AL_PAN_CENTER;
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynStartVoiceParams(ALSynth* s, ALVoice* voice, ALWaveTable* w,
                           f32 pitch, s16 vol, ALPan pan, u8 fxmix,
                           ALMicroTime t) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_START_PARAMS;
    ev.unity = voice->unityPitch;
    ev.table = w;
    ev.pitch = pitch;
    ev.vol = vol;
    ev.pan = pan;
    ev.fxmix = fxmix;
    ev.ramp_samples = time_to_samples(s, t);
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynStopVoice(ALSynth* s, ALVoice* voice) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_STOP;
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynSetVol(ALSynth* s, ALVoice* voice, s16 vol, ALMicroTime t) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_SET_VOL;
    ev.vol = vol;
    ev.ramp_samples = time_to_samples(s, t);
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynSetPitch(ALSynth* s, ALVoice* voice, f32 ratio) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_SET_PITCH;
    ev.pitch = ratio;
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynSetPan(ALSynth* s, ALVoice* voice, ALPan pan) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_SET_PAN;
    ev.pan = pan;
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynSetFXMix(ALSynth* s, ALVoice* voice, u8 fxmix) {
    sssv_al_lock();
    if (s == NULL || voice == NULL || voice->pvoice == NULL) {
        sssv_al_unlock();
        return;
    }
    SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
    SssvAlVoiceEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.time = current_event_time();
    ev.generation = pv->generation;
    ev.type = SSSV_AL_VEV_SET_FXMIX;
    ev.fxmix = fxmix;
    pv_push_event(pv, &ev);
    sssv_al_unlock();
}

void alSynSetPriority(ALSynth* s, ALVoice* voice, s16 priority) {
    sssv_al_lock();
    if (s == NULL || voice == NULL) {
        sssv_al_unlock();
        return;
    }
    voice->priority = priority;
    if (voice->pvoice != NULL) {
        SssvAlPVoice* pv = (SssvAlPVoice*)voice->pvoice;
        if (pv->generation != 0) {
            pv->priority = priority;
        }
    }
    sssv_al_unlock();
}

s16 alSynGetPriority(ALSynth* s, ALVoice* voice) {
    (void)s;
    return voice != NULL ? voice->priority : 0;
}

Acmd* alAudioFrame(Acmd* cmdList, s32* cmdLen, s16* outBuf, s32 outLen) {
    sssv_al_lock();
    if (cmdLen == NULL) {
        sssv_al_unlock();
        return cmdList;
    }
    *cmdLen = 0;
    ALSynth* synth = g_al_synth.synth;
    if (!g_al_synth.initialized || synth == NULL || alGlobals == NULL ||
        synth->head == NULL) {
        sssv_al_unlock();
        return cmdList;
    }
    if (cmdList == NULL || outBuf == NULL || outLen <= 0 || outLen > 4096) {
        sssv_audio_fail("audio-frame-args");
        sssv_al_unlock();
        return cmdList;
    }
    void* out_ptr = NULL;
    if (g_al.resolver != NULL) {
        out_ptr = g_al.resolver((uint32_t)(uintptr_t)outBuf);
    } else if ((uintptr_t)outBuf > 0xFFFFFFFFULL) {
        out_ptr = (void*)outBuf;
    }
    if (out_ptr == NULL) {
        sssv_audio_fail("audio-output-token");
        /* Keep the task contract alive with silence so the game can fail
           cleanly through the run-state check instead of hanging. */
        if (g_al.resolver == NULL) {
            out_ptr = (void*)outBuf;
        }
    }
    int16_t* out = (int16_t*)out_ptr;
    if (out == NULL) {
        sssv_audio_fail("audio-output-null");
        sssv_al_unlock();
        return cmdList;
    }
    memset(out, 0, (size_t)outLen * 4u);

    /* 1. Run ALPlayer callbacks due within this frame (stock timing rule). */
    int guard = 0;
    for (;;) {
        ALPlayer* client = NULL;
        int64_t best = 0x7fffffffLL;
        for (ALPlayer* p = synth->head; p != NULL; p = p->next) {
            const int64_t diff = (int64_t)p->samplesLeft - (int64_t)synth->curSamples;
            if (diff < best) {
                best = diff;
                client = p;
            }
        }
        if (client == NULL) {
            break;
        }
        if ((int64_t)client->samplesLeft - (int64_t)synth->curSamples >= (int64_t)outLen) {
            break;
        }
        if (client->samplesLeft < 0) {
            client->samplesLeft = 0;
        }
        synth->paramSamples = client->samplesLeft & ~0xf;
        if (synth->paramSamples < synth->curSamples) {
            synth->paramSamples = synth->curSamples & ~0xf;
            if (synth->paramSamples < synth->curSamples) {
                synth->paramSamples += 16;
            }
        }
        g_al_synth.in_callback = 1;
        g_al_synth.param_sample_time = synth->paramSamples;
        ++g_al.metrics.player_callbacks;
        ALMicroTime delta = 16000;
        if (client->handler != NULL) {
            delta = client->handler(client->clientData);
        }
        g_al_synth.in_callback = 0;
        if (delta < 0) {
            delta = 0;
        }
        if (delta <= 0) {
            sssv_audio_fail("player-nonpositive-delta");
            break;
        }
        /* A positive sub-sample delta (for example a very short game envelope
           step) advances the callback by one output sample instead of being
           treated as a fatal zero-progress callback. */
        int32_t samples = time_to_samples_no_round(synth, delta);
        if (samples <= 0) {
            samples = 1;
        }
        const int64_t next = (int64_t)client->samplesLeft + samples;
        client->samplesLeft = next > 0x7fffffffLL ? 0x7fffffff : (s32)next;
        if (++guard > 2048) {
            sssv_audio_fail("player-callback-loop");
            break;
        }
    }
    synth->paramSamples &= ~0xf;

    /* 2. Render outLen stereo frames directly into the AV output buffer. */
    const float g_master = g_al_synth.gain_master > 0.0f ? g_al_synth.gain_master : 0.0f;
    const float g_sfx = g_master * (g_al_synth.gain_sfx > 0.0f ? g_al_synth.gain_sfx : 0.0f);
    const float g_music = g_master * (g_al_synth.gain_music > 0.0f ? g_al_synth.gain_music : 0.0f);
    const int unity_gains = (g_sfx == 1.0f && g_music == 1.0f);
    const int64_t base = synth->curSamples;
    for (int32_t i = 0; i < outLen; ++i) {
        const int64_t t = base + i;
        int64_t sfx_l = 0;
        int64_t sfx_r = 0;
        int64_t mus_l = 0;
        int64_t mus_r = 0;
        for (int v = 0; v < g_al_synth.pvoice_count; ++v) {
            SssvAlPVoice* pv = &g_al_synth.pvoices[v];
            if (!pv->used) {
                continue;
            }
            for (;;) {
                int found = -1;
                int64_t best_time = 0;
                for (int e = 0; e < pv->event_count; ++e) {
                    if (pv->events[e].time <= t &&
                        (found < 0 || pv->events[e].time < best_time)) {
                        found = e;
                        best_time = pv->events[e].time;
                    }
                }
                if (found < 0) {
                    break;
                }
                SssvAlVoiceEvent ev = pv->events[found];
                for (int e = found; e + 1 < pv->event_count; ++e) {
                    pv->events[e] = pv->events[e + 1];
                }
                --pv->event_count;
                apply_voice_event(pv, &ev);
                if (!pv->used) {
                    break;
                }
            }
            if (!pv->used || !pv->playing || pv->stopped) {
                continue;
            }
            const int16_t sample = render_voice_sample(pv);
            if (pv->ramp_left > 0) {
                pv->gain_l *= pv->mul_l;
                pv->gain_r *= pv->mul_r;
                --pv->ramp_left;
                if (pv->ramp_left == 0) {
                    pv->gain_l = pv->target_l;
                    pv->gain_r = pv->target_r;
                }
            }
            const int64_t gl = (int64_t)(pv->gain_l + (pv->gain_l >= 0 ? 0.5f : -0.5f));
            const int64_t gr = (int64_t)(pv->gain_r + (pv->gain_r >= 0 ? 0.5f : -0.5f));
            const int64_t dl = ((int64_t)sample * gl) >> 15;
            const int64_t dr = ((int64_t)sample * gr) >> 15;
            if (pv->is_sfx) {
                sfx_l += dl;
                sfx_r += dr;
            } else {
                mus_l += dl;
                mus_r += dr;
            }
        }
        int64_t mix_l;
        int64_t mix_r;
        if (unity_gains) {
            mix_l = sfx_l + mus_l;
            mix_r = sfx_r + mus_r;
        } else {
            const double sl = (double)sfx_l * (double)g_sfx + (double)mus_l * (double)g_music;
            const double sr = (double)sfx_r * (double)g_sfx + (double)mus_r * (double)g_music;
            mix_l = (int64_t)(sl >= 0.0 ? sl + 0.5 : sl - 0.5);
            mix_r = (int64_t)(sr >= 0.0 ? sr + 0.5 : sr - 0.5);
        }
        /* Diagnostic-only per-source taps before final summation/clipping. */
        if (sfx_l != 0 || sfx_r != 0) ++g_al.metrics.sfx_frames_nonzero;
        if (sfx_l != 0) ++g_al.metrics.sfx_l_nonzero;
        if (sfx_r != 0) ++g_al.metrics.sfx_r_nonzero;
        /* Per-source pre-summation range crossings (not final output
           clipping; the mix below is what determines clipped_samples). */
        if (sfx_l > 32767 || sfx_l < -32768) ++g_al.metrics.sfx_preclip_samples;
        if (sfx_r > 32767 || sfx_r < -32768) ++g_al.metrics.sfx_preclip_samples;
        {
            const uint64_t al = sfx_l < 0 ? (uint64_t)(-sfx_l) : (uint64_t)sfx_l;
            const uint64_t ar = sfx_r < 0 ? (uint64_t)(-sfx_r) : (uint64_t)sfx_r;
            if (al > g_al.metrics.sfx_peak_l) g_al.metrics.sfx_peak_l = al;
            if (ar > g_al.metrics.sfx_peak_r) g_al.metrics.sfx_peak_r = ar;
            g_al.metrics.sfx_sum_squares_l += (double)sfx_l * (double)sfx_l;
            g_al.metrics.sfx_sum_squares_r += (double)sfx_r * (double)sfx_r;
        }
        if (mus_l != 0 || mus_r != 0) ++g_al.metrics.music_frames_nonzero;
        if (mus_l != 0) ++g_al.metrics.music_l_nonzero;
        if (mus_r != 0) ++g_al.metrics.music_r_nonzero;
        if (mus_l > 32767 || mus_l < -32768) ++g_al.metrics.music_preclip_samples;
        if (mus_r > 32767 || mus_r < -32768) ++g_al.metrics.music_preclip_samples;
        {
            const uint64_t al = mus_l < 0 ? (uint64_t)(-mus_l) : (uint64_t)mus_l;
            const uint64_t ar = mus_r < 0 ? (uint64_t)(-mus_r) : (uint64_t)mus_r;
            if (al > g_al.metrics.music_peak_l) g_al.metrics.music_peak_l = al;
            if (ar > g_al.metrics.music_peak_r) g_al.metrics.music_peak_r = ar;
            g_al.metrics.music_sum_squares_l += (double)mus_l * (double)mus_l;
            g_al.metrics.music_sum_squares_r += (double)mus_r * (double)mus_r;
        }
        if (mix_l > 32767 || mix_l < -32768) ++g_al.metrics.clipped_samples;
        if (mix_r > 32767 || mix_r < -32768) ++g_al.metrics.clipped_samples;
        const int16_t left = sssv_audio_clip16((int32_t)(mix_l > 2147483647LL
            ? 2147483647LL : (mix_l < -2147483648LL ? -2147483648LL : mix_l)));
        const int16_t right = sssv_audio_clip16((int32_t)(mix_r > 2147483647LL
            ? 2147483647LL : (mix_r < -2147483648LL ? -2147483648LL : mix_r)));
        out[i * 2] = left;
        out[i * 2 + 1] = right;
        if (left != 0) ++g_al.metrics.nonzero_samples;
        if (right != 0) ++g_al.metrics.nonzero_samples;
        const uint64_t al = left < 0 ? (uint64_t)(-(int64_t)left) : (uint64_t)left;
        const uint64_t ar = right < 0 ? (uint64_t)(-(int64_t)right) : (uint64_t)right;
        if (al > g_al.metrics.peak_abs) g_al.metrics.peak_abs = al;
        if (ar > g_al.metrics.peak_abs) g_al.metrics.peak_abs = ar;
        g_al.metrics.sum_squares += (double)left * (double)left +
                                    (double)right * (double)right;
    }
    synth->curSamples += outLen;
    g_al.metrics.frames_generated += (uint64_t)outLen;
    g_al.metrics.samples_generated += (uint64_t)outLen * 2u;

    /* 3. Minimal 2.0I command marker (A_SPNOOP); PCM is already in outBuf. */
    cmdList[0].words.w0 = ((u32)A_SPNOOP) << 24;
    cmdList[0].words.w1 = 0;
    *cmdLen = 1;

    g_al_synth.progress_since_report += outLen;
    if (g_al_synth.progress_since_report >= 360 * 544) {
        g_al_synth.progress_since_report = 0;
        sssv_audio_progress_report();
    }
    sssv_al_unlock();
    return cmdList + 1;
}
