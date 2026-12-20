/*
 * SPDX-License-Identifier: MIT
 *
 * Independently implemented N64 2.0I AL compressed MIDI sequence player
 * (ALCSPlayer) for SSSV-NX.
 *
 * This implementation is authored from the public AL API/compressed MIDI
 * behavior and the project's own AL runtime. It registers as an ALPlayer,
 * consumes ALCSeq events, drives the native synth and exposes the public
 * alCSP* API. Game-specific music-track/beat hooks are supplied through a
 * narrow host-ops callback so this module stays host-testable.
 */
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "audio_al_internal.h"

/* Fixed rodata provenance marker required by the native audio provenance audit
   in both the audio-enabled ELF and packaged NRO. */
const char sssv_al_csp_cleanroom_marker[] =
    "SSSV_NATIVE_ALCSPLAYER_CLEANROOM_V1";
static const char* volatile s_provenance_marker_ref;

#define SSSV_CSP_MAX_EVENTS 4096
#define SSSV_CSP_MAX_ZERO_EVENTS 4096
#define SSSV_CSP_DEFAULT_TEMPO_US 500000u
#define SSSV_CSP_TEMPO_SCALE_Q12 2048u
#define SSSV_CSP_EVENT_TAG_ENV 1u
#define SSSV_CSP_EVENT_TAG_NOTEOFF 2u
#define SSSV_CSP_EVENT_TAG_NOTEEND 3u

typedef struct {
    uint32_t generation;
    uint8_t active;
    uint8_t note_on;
    uint8_t sustrel;
    uint8_t reserved;
} SssvCspVoiceMeta;

typedef struct SssvCspPlayerExt {
    ALCSPlayer* pub;
    ALHeap* heap;
    s32 max_voices;
    s32 max_events;
    s32 max_channels;
    ALVoiceState* voices;
    SssvCspVoiceMeta* voice_meta;
    ALEventListItem* evt_items;
    uint32_t next_generation;
    uint32_t seq_tempo_us;
    uint32_t tempo_override_us;
    uint32_t division;
    s32 uspt;
    int api_scheduled;
    int seq_running;
    int end_stop_posted;
    int latched;
    int initialized;
    int stopped_after_release;
    uint64_t current_us;
    ALMicroTime last_delta;
    char magic[4];
} SssvCspPlayerExt;

static SssvAlCspHostOps g_host_ops;
static void* g_host_ctx;
#define SSSV_CSP_MAX_REGISTERED_PLAYERS 32
static ALCSPlayer* g_registered_players[SSSV_CSP_MAX_REGISTERED_PLAYERS];

static SssvCspPlayerExt* csp_ext(ALCSPlayer* seqp) {
    if (seqp == NULL) {
        return NULL;
    }
    SssvCspPlayerExt* ext = (SssvCspPlayerExt*)seqp->node.clientData;
    if (ext == NULL || memcmp(ext->magic, "CSP1", 4) != 0 || ext->pub != seqp) {
        return NULL;
    }
    return ext;
}

static void csp_post(ALCSPlayer* seqp, ALEvent* evt, ALMicroTime delta) {
    alEvtqPostEvent(&seqp->evtq, evt, delta);
}

static void csp_registry_remove(ALCSPlayer* seqp) {
    for (int i = 0; i < SSSV_CSP_MAX_REGISTERED_PLAYERS; ++i) {
        if (g_registered_players[i] == seqp) {
            g_registered_players[i] = NULL;
        }
    }
}

static int csp_registry_add(ALCSPlayer* seqp) {
    for (int i = 0; i < SSSV_CSP_MAX_REGISTERED_PLAYERS; ++i) {
        if (g_registered_players[i] == NULL) {
            g_registered_players[i] = seqp;
            return 0;
        }
    }
    return -1;
}

static void csp_cancel_pending_seq_events(ALCSPlayer* seqp,
                                          SssvCspPlayerExt* ext) {
    if (seqp == NULL) {
        return;
    }
    alEvtqFlushType(&seqp->evtq, AL_SEQ_REF_EVT);
    alEvtqFlushType(&seqp->evtq, AL_SEQP_STOP_EVT);
    alEvtqFlushType(&seqp->evtq, AL_SEQ_END_EVT);
    if (seqp->nextEvent.type == AL_SEQ_REF_EVT ||
        seqp->nextEvent.type == AL_SEQP_STOP_EVT ||
        seqp->nextEvent.type == AL_SEQ_END_EVT) {
        memset(&seqp->nextEvent, 0, sizeof(seqp->nextEvent));
        seqp->nextEvent.type = -1;
        seqp->nextDelta = 0;
        if (ext != NULL) {
            ext->latched = 0;
        }
    }
}

static void csp_post_custom(ALCSPlayer* seqp, s16 type, ALVoice* voice,
                            uint32_t generation, uint32_t tag,
                            ALMicroTime delta) {
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = type;
    evt.msg.csp.voice = voice;
    evt.msg.csp.generation = generation;
    evt.msg.csp.tag = tag;
    csp_post(seqp, &evt, delta);
}

static uint32_t csp_tempo_scale(ALCSPlayer* seqp) {
    (void)seqp;
    uint32_t scale = SSSV_CSP_TEMPO_SCALE_Q12;
    if (g_host_ops.tempo_scale_q12 != NULL) {
        scale = g_host_ops.tempo_scale_q12(g_host_ctx);
    }
    if (scale == 0) {
        scale = SSSV_CSP_TEMPO_SCALE_Q12;
    }
    if (scale > 65536u) {
        scale = 65536u;
    }
    return scale;
}

static void csp_update_tempo(SssvCspPlayerExt* ext) {
    ALCSPlayer* seqp = ext->pub;
    uint32_t division = ext->division;
    if (seqp->target != NULL && seqp->target->base != NULL &&
        seqp->target->base->division != 0) {
        division = seqp->target->base->division;
    }
    if (division == 0 || division > 0xFFFFu) {
        division = 1;
    }
    const uint32_t tempo = ext->tempo_override_us != 0
        ? ext->tempo_override_us
        : (ext->seq_tempo_us != 0 ? ext->seq_tempo_us : SSSV_CSP_DEFAULT_TEMPO_US);
    const uint32_t scale = csp_tempo_scale(seqp);
    const uint64_t num = (uint64_t)tempo * SSSV_CSP_TEMPO_SCALE_Q12;
    const uint64_t den = (uint64_t)division * (uint64_t)scale;
    uint64_t uspt = den != 0 ? num / den : 0;
    if (uspt == 0) {
        uspt = 1;
    }
    if (uspt > 0x7FFFFFFFu) {
        uspt = 0x7FFFFFFFu;
    }
    ext->division = division;
    ext->uspt = (s32)uspt;
    seqp->uspt = ext->uspt;
}

static void csp_purge_voice_events(ALCSPlayer* seqp, ALVoice* voice) {
    if (seqp == NULL || voice == NULL) {
        return;
    }
    ALLink* node = seqp->evtq.allocList.next;
    while (node != NULL) {
        ALLink* next = node->next;
        ALEventListItem* item = (ALEventListItem*)node;
        ALEvent* evt = &item->evt;
        int matches = 0;
        if (evt->type == AL_SEQP_ENV_EVT || evt->type == AL_CSP_NOTEOFF_EVT ||
            evt->type == AL_NOTE_END_EVT) {
            if (evt->msg.csp.voice == voice) {
                matches = 1;
            } else if (evt->type == AL_NOTE_END_EVT &&
                       evt->msg.note.voice == voice) {
                matches = 1;
            }
        }
        if (matches) {
            if (next != NULL) {
                ((ALEventListItem*)next)->delta =
                    sssv_al_time_add(((ALEventListItem*)next)->delta,
                                     item->delta);
            }
            alUnlink(node);
            alLink(node, &seqp->evtq.freeList);
            if (seqp->evtq.eventCount > 0) {
                --seqp->evtq.eventCount;
            }
        }
        node = next;
    }
    if (seqp->nextEvent.msg.csp.voice == voice &&
        (seqp->nextEvent.type == AL_SEQP_ENV_EVT ||
         seqp->nextEvent.type == AL_CSP_NOTEOFF_EVT ||
         seqp->nextEvent.type == AL_NOTE_END_EVT)) {
        memset(&seqp->nextEvent, 0, sizeof(seqp->nextEvent));
        seqp->nextEvent.type = -1;
        seqp->nextDelta = 0;
    }
}

static s32 csp_voice_index(SssvCspPlayerExt* ext, ALVoiceState* vs) {
    if (ext == NULL || vs == NULL || ext->voices == NULL) {
        return -1;
    }
    const ptrdiff_t index = vs - ext->voices;
    if (index < 0 || index >= (ptrdiff_t)ext->max_voices) {
        return -1;
    }
    return (s32)index;
}

static void csp_release_voice(SssvCspPlayerExt* ext, ALVoiceState* vs,
                              uint32_t generation, ALMicroTime delta) {
    ALCSPlayer* seqp = ext->pub;
    if (vs == NULL || vs->sound == NULL) {
        return;
    }
    const s32 idx = csp_voice_index(ext, vs);
    if (idx < 0) {
        return;
    }
    SssvCspVoiceMeta* meta = &ext->voice_meta[idx];
    if (!meta->active || meta->generation != generation) {
        return;
    }
    if (delta < 0) {
        delta = 0;
    }
    if (vs->envPhase == AL_PHASE_ATTACK || vs->voice.pvoice == NULL) {
        csp_purge_voice_events(seqp, &vs->voice);
    }
    meta->sustrel = 0;
    if (vs->voice.pvoice == NULL) {
        /* The synth may have stolen this physical voice already (pvoice is
           cleared by alSynAllocVoice). Release the player-side voice-state
           entry so it cannot exhaust the ALCSPlayer free list. */
        meta->active = 0;
        meta->note_on = 0;
        meta->generation = 0;
        vs->sound = NULL;
        vs->velocity = 0;
        vs->envGain = 0;
        vs->voice.clientPrivate = NULL;
        sssv_al_seq_unmap_voice((ALSeqPlayer*)seqp, &vs->voice);
        return;
    }
    vs->velocity = 0;
    vs->envGain = 0;
    vs->envPhase = AL_PHASE_RELEASE;
    vs->phase = AL_PHASE_RELEASE;
    vs->envEndTime = sssv_al_time_add(seqp->curTime, delta);
    if (seqp->drvr != NULL) {
        alSynSetPriority(seqp->drvr, &vs->voice, 0);
        alSynSetVol(seqp->drvr, &vs->voice, 0, delta);
    }
    csp_post_custom(seqp, AL_NOTE_END_EVT, &vs->voice, generation,
                    SSSV_CSP_EVENT_TAG_NOTEEND, delta);
}

static void csp_release_voice_for_off(SssvCspPlayerExt* ext, ALVoiceState* vs,
                                      uint32_t generation) {
    ALCSPlayer* seqp = ext->pub;
    if (vs == NULL || vs->sound == NULL) {
        return;
    }
    const ALEnvelope* env = vs->sound->envelope;
    ALMicroTime release = env != NULL ? env->releaseTime : 0;
    if (release < 0) {
        release = 0;
    }
    const s32 idx = csp_voice_index(ext, vs);
    const ALChanState* cs = (seqp->chanState != NULL && vs->channel < 16)
        ? &seqp->chanState[vs->channel] : NULL;
    if (idx >= 0 && cs != NULL && cs->sustain != 0 &&
        vs->voice.pvoice != NULL) {
        SssvCspVoiceMeta* meta = &ext->voice_meta[idx];
        if (meta->active && meta->generation == generation) {
            vs->phase = AL_PHASE_SUSTREL;
            vs->envPhase = AL_PHASE_SUSTREL;
            meta->sustrel = 1;
        }
        return;
    }
    csp_release_voice(ext, vs, generation, release);
}

static void csp_stop_voice_immediate(SssvCspPlayerExt* ext, ALVoiceState* vs) {
    ALCSPlayer* seqp = ext->pub;
    if (vs == NULL) {
        return;
    }
    const s32 idx = csp_voice_index(ext, vs);
    if (idx >= 0) {
        SssvCspVoiceMeta* meta = &ext->voice_meta[idx];
        meta->active = 0;
        meta->note_on = 0;
        meta->sustrel = 0;
        meta->generation = 0;
    }
    csp_purge_voice_events(seqp, &vs->voice);
    if (vs->voice.pvoice != NULL && seqp->drvr != NULL) {
        alSynStopVoice(seqp->drvr, &vs->voice);
        alSynFreeVoice(seqp->drvr, &vs->voice);
    }
    vs->voice.pvoice = NULL;
    vs->voice.clientPrivate = NULL;
    vs->sound = NULL;
    vs->velocity = 0;
    vs->envGain = 0;
    sssv_al_seq_unmap_voice((ALSeqPlayer*)seqp, &vs->voice);
}

static void csp_stop_all_voices(SssvCspPlayerExt* ext, int immediate) {
    ALCSPlayer* seqp = ext->pub;
    ALVoiceState* vs = seqp->vAllocHead;
    while (vs != NULL) {
        ALVoiceState* next = vs->next;
        const s32 idx = csp_voice_index(ext, vs);
        if (idx >= 0) {
            SssvCspVoiceMeta* meta = &ext->voice_meta[idx];
            if (meta->active) {
                if (immediate) {
                    csp_stop_voice_immediate(ext, vs);
                } else if (vs->phase != AL_PHASE_RELEASE) {
                    if (vs->phase == AL_PHASE_SUSTREL) {
                        meta->sustrel = 0;
                    }
                    ALMicroTime release =
                        (vs->sound != NULL && vs->sound->envelope != NULL)
                            ? vs->sound->envelope->releaseTime : 0;
                    if (release < 0) {
                        release = 0;
                    }
                    csp_release_voice(ext, vs, meta->generation, release);
                }
            }
        }
        vs = next;
    }
}

static void csp_schedule_next_seq(ALCSPlayer* seqp, SssvCspPlayerExt* ext) {
    if (seqp->target == NULL || !ext->seq_running) {
        return;
    }
    s32 ticks = 0;
    if (!sssv_al_cseq_next_delta(seqp->target, &ticks)) {
        if (seqp->target->validTracks == 0) {
            ALEvent evt;
            memset(&evt, 0, sizeof(evt));
            evt.type = AL_SEQ_END_EVT;
            csp_post(seqp, &evt, 0);
        }
        return;
    }
    if (ticks < 0) {
        ticks = 0;
    }
    const uint64_t micros = (uint64_t)(uint32_t)ticks * (uint64_t)ext->uspt;
    ALMicroTime delta = micros > 0x7FFFFFFFULL ? 0x7FFFFFFF : (ALMicroTime)micros;
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQ_REF_EVT;
    csp_post(seqp, &evt, delta);
}

static void csp_post_end_stop(ALCSPlayer* seqp, SssvCspPlayerExt* ext) {
    if (ext->end_stop_posted) {
        return;
    }
    ext->end_stop_posted = 1;
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_STOP_EVT;
    csp_post(seqp, &evt, AL_EVTQ_END);
}

static f32 csp_compute_pitch(const ALSound* sound, const ALChanState* cs,
                             u8 key) {
    s32 cents = 0;
    if (sound != NULL && sound->keyMap != NULL) {
        cents = ((s32)key - (s32)sound->keyMap->keyBase) * 100 +
                (s32)sound->keyMap->detune;
    } else {
        cents = ((s32)key - 60) * 100;
    }
    f32 ratio = alCents2Ratio(cents);
    if (cs != NULL && cs->pitchBend > 0.0f) {
        ratio *= cs->pitchBend;
    }
    if (!(ratio > 0.0001f)) {
        ratio = 0.0001f;
    }
    if (ratio > 1.99996f) {
        ratio = 1.99996f;
    }
    return ratio;
}

static void csp_update_active_voices(SssvCspPlayerExt* ext, u8 channel,
                                     int update_vol, int update_pan,
                                     int update_pitch, int update_fx,
                                     int update_prio) {
    ALCSPlayer* seqp = ext->pub;
    for (ALVoiceState* vs = seqp->vAllocHead; vs != NULL; vs = vs->next) {
        if (channel != 0xFF && vs->channel != channel) {
            continue;
        }
        const s32 idx = csp_voice_index(ext, vs);
        if (idx < 0 || !ext->voice_meta[idx].active ||
            vs->voice.pvoice == NULL) {
            continue;
        }
        if (vs->phase == AL_PHASE_RELEASE || vs->phase == AL_PHASE_SUSTREL ||
            vs->velocity == 0) {
            continue;
        }
        if (update_vol) {
            const ALMicroTime ramp = sssv_al_seq_voice_delta(vs,
                                                             seqp->curTime);
            alSynSetVol(seqp->drvr, &vs->voice,
                        sssv_al_seq_voice_volume(vs, (ALSeqPlayer*)seqp), ramp);
        }
        if (update_pan) {
            alSynSetPan(seqp->drvr, &vs->voice,
                        sssv_al_seq_voice_pan(vs, (ALSeqPlayer*)seqp));
        }
        if (update_pitch && seqp->chanState != NULL && vs->channel < 16) {
            const f32 pitch = csp_compute_pitch(vs->sound,
                                                &seqp->chanState[vs->channel],
                                                vs->key);
            vs->pitch = pitch;
            alSynSetPitch(seqp->drvr, &vs->voice, pitch);
        }
        if (update_fx && seqp->chanState != NULL && vs->channel < 16) {
            alSynSetFXMix(seqp->drvr, &vs->voice,
                          seqp->chanState[vs->channel].fxmix);
        }
        if (update_prio && seqp->chanState != NULL && vs->channel < 16) {
            alSynSetPriority(seqp->drvr, &vs->voice,
                             (s16)seqp->chanState[vs->channel].priority);
        }
    }
}

#define SSSV_CSP_DURATION_HELD 0xFFFFFFFFu

static void csp_handle_note_on(SssvCspPlayerExt* ext, u8 channel, u8 key,
                               u8 vel, uint32_t duration_ticks) {
    ALCSPlayer* seqp = ext->pub;
    if (vel == 0) {
        ALVoiceState* vs = sssv_al_seq_lookup_voice((ALSeqPlayer*)seqp, key,
                                                    channel);
        if (vs != NULL) {
            const s32 idx = csp_voice_index(ext, vs);
            if (idx >= 0 && ext->voice_meta[idx].active) {
                csp_release_voice_for_off(ext, vs,
                                          ext->voice_meta[idx].generation);
            }
        }
        return;
    }
    if (seqp->chanState == NULL || channel >= 16 ||
        channel >= seqp->maxChannels) {
        return;
    }
    if (channel >= 9u && channel <= 11u) {
        /* Observed legacy SSSV AL behavior: note-on events on channel indices
           9, 10 and 11 are not voiced (and do not pulse the music note flags).
           The original sequence data uses channel index 10 among these. */
        return;
    }
    if (g_host_ops.note_on != NULL) {
        g_host_ops.note_on(g_host_ctx, channel, key, vel);
    }
    ALSound* sound = sssv_al_seq_lookup_sound_quick(
        (ALSeqPlayer*)seqp, key, vel, channel);
    if (sound == NULL || sound->envelope == NULL ||
        sound->wavetable == NULL) {
        return;
    }
    ALVoiceState* vs = sssv_al_seq_map_voice((ALSeqPlayer*)seqp, key, vel,
                                             channel);
    if (vs == NULL) {
        return;
    }
    const s32 idx = csp_voice_index(ext, vs);
    if (idx < 0) {
        sssv_al_seq_unmap_voice((ALSeqPlayer*)seqp, &vs->voice);
        return;
    }
    SssvCspVoiceMeta* meta = &ext->voice_meta[idx];
    uint32_t generation = ++ext->next_generation;
    if (generation == 0) {
        generation = ++ext->next_generation;
    }
    meta->generation = generation;
    meta->active = 1;
    meta->note_on = 1;
    meta->sustrel = 0;
    csp_purge_voice_events(seqp, &vs->voice);
    memset(&vs->voice, 0, sizeof(vs->voice));
    vs->voice.clientPrivate = vs;
    vs->sound = sound;
    vs->envPhase = AL_PHASE_ATTACK;
    vs->phase = AL_PHASE_NOTEON;
    vs->envGain = sound->envelope->attackVolume;
    vs->velocity = vel;
    vs->tremelo = 127;
    vs->vibrato = 1.0f;
    vs->flags = 0;
    const ALChanState* cs = &seqp->chanState[channel];
    const f32 pitch = csp_compute_pitch(sound, cs, key);
    vs->pitch = pitch;

    ALVoiceConfig vc;
    memset(&vc, 0, sizeof(vc));
    vc.priority = (s16)cs->priority;
    vc.fxBus = 0;
    vc.unityPitch = 0;
    if (!alSynAllocVoice(seqp->drvr, &vs->voice, &vc)) {
        meta->active = 0;
        meta->note_on = 0;
        meta->generation = 0;
        vs->sound = NULL;
        vs->voice.clientPrivate = NULL;
        sssv_al_seq_unmap_voice((ALSeqPlayer*)seqp, &vs->voice);
        return;
    }
    vs->voice.clientPrivate = vs;
    const ALMicroTime attack = sound->envelope->attackTime;
    const s16 vol = sssv_al_seq_voice_volume(vs, (ALSeqPlayer*)seqp);
    const ALPan pan = sssv_al_seq_voice_pan(vs, (ALSeqPlayer*)seqp);
    vs->envEndTime = sssv_al_time_add(seqp->curTime, attack);
    alSynStartVoiceParams(seqp->drvr, &vs->voice, sound->wavetable, pitch,
                          vol, pan, cs->fxmix, attack);
    csp_post_custom(seqp, AL_SEQP_ENV_EVT, &vs->voice, generation,
                    SSSV_CSP_EVENT_TAG_ENV, attack);
    if (duration_ticks != SSSV_CSP_DURATION_HELD) {
        const uint64_t duration_us =
            (uint64_t)(uint32_t)duration_ticks * (uint64_t)ext->uspt;
        const ALMicroTime noteoff_delta = duration_us > 0x7FFFFFFFULL
            ? 0x7FFFFFFF : (ALMicroTime)duration_us;
        csp_post_custom(seqp, AL_CSP_NOTEOFF_EVT, &vs->voice, generation,
                        SSSV_CSP_EVENT_TAG_NOTEOFF, noteoff_delta);
    }
}

static void csp_handle_control(SssvCspPlayerExt* ext, u8 channel, u8 ctrl,
                               u8 value) {
    ALCSPlayer* seqp = ext->pub;
    if (seqp->chanState == NULL || channel >= 16) {
        return;
    }
    ALChanState* cs = &seqp->chanState[channel];
    switch (ctrl) {
        case AL_MIDI_VOLUME_CTRL:
            cs->vol = value > 127 ? 127 : value;
            csp_update_active_voices(ext, channel, 1, 0, 0, 0, 0);
            break;
        case AL_MIDI_PAN_CTRL:
            cs->pan = value > 127 ? 127 : value;
            csp_update_active_voices(ext, channel, 0, 1, 0, 0, 0);
            break;
        case AL_MIDI_PRIORITY_CTRL:
            cs->priority = value > 127 ? 127 : value;
            csp_update_active_voices(ext, channel, 0, 0, 0, 0, 1);
            break;
        case AL_MIDI_FX1_CTRL:
            cs->fxmix = value > 127 ? 127 : value;
            csp_update_active_voices(ext, channel, 0, 0, 0, 1, 0);
            break;
        case AL_MIDI_SUSTAIN_CTRL: {
            const u8 down = value >= 64 ? 1 : 0;
            const u8 was_down = cs->sustain;
            cs->sustain = down;
            if (!down && was_down) {
                for (ALVoiceState* vs = seqp->vAllocHead; vs != NULL; ) {
                    ALVoiceState* next = vs->next;
                    if (vs->channel == channel) {
                        const s32 idx = csp_voice_index(ext, vs);
                        if (idx >= 0 && ext->voice_meta[idx].active &&
                            ext->voice_meta[idx].sustrel) {
                            ext->voice_meta[idx].sustrel = 0;
                            csp_release_voice_for_off(
                                ext, vs, ext->voice_meta[idx].generation);
                        }
                    }
                    vs = next;
                }
            }
            break;
        }
        case 120: /* All Sound Off: immediate, ignores sustain pedal. */
            for (ALVoiceState* vs = seqp->vAllocHead; vs != NULL; ) {
                ALVoiceState* next = vs->next;
                if (vs->channel == channel) {
                    const s32 idx = csp_voice_index(ext, vs);
                    if (idx >= 0 && ext->voice_meta[idx].active) {
                        csp_stop_voice_immediate(ext, vs);
                    }
                }
                vs = next;
            }
            break;
        case 123: /* All Notes Off: normal release, pedal still holds sustain. */
            for (ALVoiceState* vs = seqp->vAllocHead; vs != NULL; ) {
                ALVoiceState* next = vs->next;
                if (vs->channel == channel) {
                    const s32 idx = csp_voice_index(ext, vs);
                    if (idx >= 0 && ext->voice_meta[idx].active) {
                        csp_release_voice_for_off(
                            ext, vs, ext->voice_meta[idx].generation);
                    }
                }
                vs = next;
            }
            break;
        default:
            break;
    }
}

static void csp_handle_midi(SssvCspPlayerExt* ext, const ALMIDIEvent* midi) {
    ALCSPlayer* seqp = ext->pub;
    const u8 status = midi->status;
    const u8 channel = status & 0x0F;
    const u8 kind = status & 0xF0;
    if (channel >= 16 || channel >= seqp->maxChannels) {
        return;
    }
    switch (kind) {
        case AL_MIDI_NoteOn:
            csp_handle_note_on(ext, channel, midi->byte1, midi->byte2,
                               midi->duration);
            break;
        case AL_MIDI_NoteOff: {
            ALVoiceState* vs = sssv_al_seq_lookup_voice(
                (ALSeqPlayer*)seqp, midi->byte1, channel);
            if (vs != NULL) {
                const s32 idx = csp_voice_index(ext, vs);
                if (idx >= 0 && ext->voice_meta[idx].active) {
                    csp_release_voice_for_off(ext, vs,
                                              ext->voice_meta[idx].generation);
                }
            }
            break;
        }
        case AL_MIDI_ControlChange:
            csp_handle_control(ext, channel, midi->byte1, midi->byte2);
            break;
        case AL_MIDI_ProgramChange: {
            if (seqp->chanState == NULL || seqp->bank == NULL ||
                channel == 9) {
                break;
            }
            const s32 prog = (s32)midi->byte1;
            if (prog >= 0 && prog < seqp->bank->instCount &&
                seqp->bank->instArray[prog] != NULL) {
                sssv_al_seq_set_instrument_channel(
                    (ALSeqPlayer*)seqp, seqp->bank->instArray[prog], channel);
            }
            break;
        }
        case AL_MIDI_PitchBendChange: {
            if (seqp->chanState == NULL) {
                break;
            }
            ALChanState* cs = &seqp->chanState[channel];
            const s32 value = ((s32)midi->byte2 << 7) | (s32)midi->byte1;
            const s32 centered = value - 8192;
            const s32 bend_range = cs->bendRange;
            const s32 cents = (centered * bend_range) / 8192;
            cs->pitchBend = alCents2Ratio(cents);
            csp_update_active_voices(ext, channel, 0, 0, 1, 0, 0);
            break;
        }
        default:
            break;
    }
}

static void csp_dispatch_seq_event(SssvCspPlayerExt* ext, const ALEvent* evt) {
    ALCSPlayer* seqp = ext->pub;
    switch (evt->type) {
        case AL_TEMPO_EVT: {
            const uint32_t tempo = ((uint32_t)evt->msg.tempo.byte1 << 16) |
                                   ((uint32_t)evt->msg.tempo.byte2 << 8) |
                                   (uint32_t)evt->msg.tempo.byte3;
            if (tempo != 0) {
                ext->seq_tempo_us = tempo;
                csp_update_tempo(ext);
            }
            break;
        }
        case AL_SEQ_MIDI_EVT:
            csp_handle_midi(ext, &evt->msg.midi);
            break;
        case AL_CSP_LOOPSTART:
        case AL_CSP_LOOPEND:
        case AL_TRACK_END:
        case AL_SEQP_META_EVT:
            break;
        case AL_SEQ_END_EVT:
        default:
            break;
    }
    (void)seqp;
}

static void csp_process_seq_ref(SssvCspPlayerExt* ext) {
    ALCSPlayer* seqp = ext->pub;
    if (seqp->target == NULL || !ext->seq_running) {
        return;
    }
    ALEvent evt;
    alCSeqNextEvent(seqp->target, &evt);
    csp_dispatch_seq_event(ext, &evt);
    if (evt.type == AL_SEQ_END_EVT || seqp->target->validTracks == 0) {
        ext->seq_running = 0;
        csp_post_end_stop(seqp, ext);
        return;
    }
    if (seqp->target->validTracks != 0) {
        csp_schedule_next_seq(seqp, ext);
    }
}

static void csp_start_sequence(ALCSPlayer* seqp, SssvCspPlayerExt* ext) {
    if (seqp->target == NULL) {
        return;
    }
    csp_cancel_pending_seq_events(seqp, ext);
    ext->seq_running = 1;
    ext->end_stop_posted = 0;
    csp_update_tempo(ext);
    csp_schedule_next_seq(seqp, ext);
}

static void csp_stop_sequence(ALCSPlayer* seqp, SssvCspPlayerExt* ext,
                              int immediate_voices) {
    ext->seq_running = 0;
    csp_cancel_pending_seq_events(seqp, ext);
    const int was_playing = seqp->state != AL_STOPPED;
    csp_stop_all_voices(ext, immediate_voices);
    if (immediate_voices || seqp->vAllocHead == NULL) {
        seqp->state = AL_STOPPED;
    } else if (was_playing) {
        seqp->state = AL_STOPPING;
    }
}

static void csp_process_env(ALCSPlayer* seqp, SssvCspPlayerExt* ext,
                            uint32_t generation, ALVoice* voice) {
    if (voice == NULL || voice->clientPrivate == NULL) {
        return;
    }
    ALVoiceState* vs = (ALVoiceState*)voice->clientPrivate;
    const s32 idx = csp_voice_index(ext, vs);
    if (idx < 0 || !ext->voice_meta[idx].active ||
        ext->voice_meta[idx].generation != generation) {
        return;
    }
    if (vs->envPhase != AL_PHASE_ATTACK || vs->sound == NULL ||
        vs->sound->envelope == NULL) {
        return;
    }
    const ALEnvelope* env = vs->sound->envelope;
    vs->envPhase = AL_PHASE_DECAY;
    if (env->decayTime == (ALMicroTime)-1) {
        /* No decay: hold the attack level (consistent with the untouched
           synth voice and with the ALSndPlayer decay == -1 path). */
        vs->envPhase = AL_PHASE_SUSTAIN;
        return;
    }
    vs->envGain = env->decayVolume;
    ALMicroTime decay = env->decayTime;
    if (decay < 0) {
        decay = 0;
    }
    const s16 vol = sssv_al_seq_voice_volume(vs, (ALSeqPlayer*)seqp);
    alSynSetVol(seqp->drvr, &vs->voice, vol, decay);
    vs->envEndTime = sssv_al_time_add(seqp->curTime, decay);
}

static void csp_process_note_end(ALCSPlayer* seqp, SssvCspPlayerExt* ext,
                                 uint32_t generation, ALVoice* voice) {
    if (voice == NULL || voice->clientPrivate == NULL) {
        return;
    }
    ALVoiceState* vs = (ALVoiceState*)voice->clientPrivate;
    const s32 idx = csp_voice_index(ext, vs);
    if (idx < 0 || !ext->voice_meta[idx].active ||
        ext->voice_meta[idx].generation != generation) {
        return;
    }
    csp_stop_voice_immediate(ext, vs);
    if (seqp->state == AL_STOPPING && seqp->vAllocHead == NULL) {
        seqp->state = AL_STOPPED;
    }
}

static void csp_handle_api_event(ALCSPlayer* seqp, SssvCspPlayerExt* ext,
                                 const ALEvent* evt) {
    switch (evt->type) {
        case AL_SEQP_BANK_EVT:
            seqp->bank = evt->msg.spbank.bank;
            if (seqp->bank != NULL) {
                sssv_al_seq_init_from_bank((ALSeqPlayer*)seqp, seqp->bank);
            }
            break;
        case AL_SEQP_SEQ_EVT: {
            ALCSeq* new_seq = (ALCSeq*)evt->msg.spseq.seq;
            if (seqp->state != AL_STOPPED) {
                csp_stop_sequence(seqp, ext, 1);
                seqp->state = AL_PLAYING;
            }
            seqp->target = new_seq;
            if (new_seq != NULL && new_seq->base != NULL) {
                ext->division = new_seq->base->division != 0
                    ? new_seq->base->division : 480;
            } else {
                ext->division = 480;
            }
            ext->seq_tempo_us = SSSV_CSP_DEFAULT_TEMPO_US;
            csp_update_tempo(ext);
            if (seqp->bank != NULL) {
                sssv_al_seq_init_from_bank((ALSeqPlayer*)seqp, seqp->bank);
            }
            if (seqp->state == AL_PLAYING && seqp->target != NULL) {
                csp_start_sequence(seqp, ext);
            }
            break;
        }
        case AL_SEQP_PLAY_EVT:
            if (seqp->target != NULL &&
                (seqp->state == AL_STOPPED ||
                 seqp->state == AL_STOPPING)) {
                seqp->state = AL_PLAYING;
                csp_start_sequence(seqp, ext);
            }
            break;
        case AL_SEQP_STOPPING_EVT:
        case AL_SEQP_STOP_EVT:
            csp_stop_sequence(seqp, ext, 0);
            break;
        case AL_SEQP_VOL_EVT: {
            s16 vol = evt->msg.spvol.vol;
            if (vol < 0) {
                vol = 0;
            }
            seqp->vol = vol;
            csp_update_active_voices(ext, 0xFF, 1, 0, 0, 0, 0);
            break;
        }
        case AL_SEQP_API_EVT: {
            ALEvent poll;
            memset(&poll, 0, sizeof(poll));
            poll.type = AL_SEQP_API_EVT;
            csp_post(seqp, &poll, seqp->frameTime > 0
                                      ? seqp->frameTime
                                      : AL_USEC_PER_FRAME);
            break;
        }
        case AL_SEQP_LOOP_EVT:
        case AL_SEQP_PRIORITY_EVT:
        case AL_SEQP_PROG_EVT:
        case AL_SEQP_META_EVT:
        default:
            break;
    }
}

static void csp_process_event(ALCSPlayer* seqp, SssvCspPlayerExt* ext,
                              ALEvent* evt) {
    if (evt == NULL) {
        return;
    }
    switch (evt->type) {
        case AL_SEQ_REF_EVT:
            csp_process_seq_ref(ext);
            break;
        case AL_SEQP_ENV_EVT:
            csp_process_env(seqp, ext, evt->msg.csp.generation,
                            evt->msg.csp.voice);
            break;
        case AL_CSP_NOTEOFF_EVT: {
            ALVoice* voice = evt->msg.csp.voice;
            uint32_t generation = evt->msg.csp.generation;
            if (voice == NULL) {
                voice = evt->msg.note.voice;
                if (voice != NULL && voice->clientPrivate != NULL) {
                    ALVoiceState* vs = (ALVoiceState*)voice->clientPrivate;
                    const s32 idx = csp_voice_index(ext, vs);
                    if (idx >= 0) {
                        generation = ext->voice_meta[idx].generation;
                    }
                }
            }
            if (voice != NULL && voice->clientPrivate != NULL) {
                ALVoiceState* vs = (ALVoiceState*)voice->clientPrivate;
                const s32 idx = csp_voice_index(ext, vs);
                if (idx >= 0 && ext->voice_meta[idx].active &&
                    ext->voice_meta[idx].generation == generation) {
                    csp_release_voice_for_off(ext, vs, generation);
                }
            }
            break;
        }
        case AL_NOTE_END_EVT:
            csp_process_note_end(seqp, ext, evt->msg.csp.generation,
                                 evt->msg.csp.voice != NULL
                                     ? evt->msg.csp.voice
                                     : evt->msg.note.voice);
            break;
        case AL_SEQ_END_EVT:
            ext->seq_running = 0;
            csp_post_end_stop(seqp, ext);
            break;
        case AL_SEQP_MIDI_EVT: {
            ALMIDIEvent midi = evt->msg.midi;
            if ((midi.status & 0xF0u) == AL_MIDI_NoteOn &&
                midi.byte2 != 0) {
                csp_handle_note_on(ext, midi.status & 0x0Fu, midi.byte1,
                                   midi.byte2, SSSV_CSP_DURATION_HELD);
            } else {
                csp_handle_midi(ext, &midi);
            }
            break;
        }
        case AL_TRACK_END:
        case AL_CSP_LOOPSTART:
        case AL_CSP_LOOPEND:
        case AL_TEMPO_EVT:
        case AL_SEQ_MIDI_EVT:
            csp_dispatch_seq_event(ext, evt);
            break;
        default:
            csp_handle_api_event(seqp, ext, evt);
            break;
    }
}

static ALMicroTime csp_voice_handler(void* node) {
    SssvCspPlayerExt* ext = (SssvCspPlayerExt*)node;
    if (ext == NULL || memcmp(ext->magic, "CSP1", 4) != 0) {
        return AL_USEC_PER_FRAME;
    }
    ALCSPlayer* seqp = ext->pub;
    sssv_al_lock();
    if (ext->initialized) {
        ext->current_us += (uint64_t)(uint32_t)(ext->last_delta > 0
                                                    ? ext->last_delta : 0);
        seqp->curTime = (ALMicroTime)(ext->current_us > 0x7FFFFFFFULL
                                          ? 0x7FFFFFFF : ext->current_us);
    } else {
        ext->initialized = 1;
        ext->current_us = 0;
        seqp->curTime = 0;
    }
    if (g_host_ops.service != NULL) {
        g_host_ops.service(g_host_ctx, seqp,
                           (uint32_t)(ext->last_delta > 0 ? ext->last_delta
                                                          : 0));
        csp_update_tempo(ext);
    }
    if (!ext->api_scheduled) {
        ext->api_scheduled = 1;
        ALEvent poll;
        memset(&poll, 0, sizeof(poll));
        poll.type = AL_SEQP_API_EVT;
        csp_post(seqp, &poll,
                 seqp->frameTime > 0 ? seqp->frameTime : AL_USEC_PER_FRAME);
    }

    int guard = 0;
    if (ext->latched) {
        ext->latched = 0;
        ALEvent evt = seqp->nextEvent;
        memset(&seqp->nextEvent, 0, sizeof(seqp->nextEvent));
        csp_process_event(seqp, ext, &evt);
    }
    for (;;) {
        if (++guard > SSSV_CSP_MAX_ZERO_EVENTS) {
            sssv_audio_fail("alcsp-event-loop");
            csp_stop_sequence(seqp, ext, 1);
            break;
        }
        ALEvent evt;
        memset(&evt, 0, sizeof(evt));
        ALMicroTime delta = alEvtqNextEvent(&seqp->evtq, &evt);
        if (delta < 0) {
            delta = 0;
        }
        if (evt.type == (s16)-1) {
            /* Queue empty; post a positive poll event and read it normally. */
            ALEvent poll;
            memset(&poll, 0, sizeof(poll));
            poll.type = AL_SEQP_API_EVT;
            const ALMicroTime frame = seqp->frameTime > 0
                ? seqp->frameTime : AL_USEC_PER_FRAME;
            csp_post(seqp, &poll, frame);
            ext->api_scheduled = 1;
            continue;
        }
        if (delta == 0) {
            csp_process_event(seqp, ext, &evt);
            if (seqp->state == AL_STOPPING && seqp->vAllocHead == NULL) {
                seqp->state = AL_STOPPED;
            }
            continue;
        }
        seqp->nextEvent = evt;
        seqp->nextDelta = delta;
        ext->latched = 1;
        ext->last_delta = delta;
        if (seqp->state == AL_STOPPING && seqp->vAllocHead == NULL) {
            seqp->state = AL_STOPPED;
        }
        sssv_al_unlock();
        return delta;
    }
    const ALMicroTime fallback = seqp->frameTime > 0
        ? seqp->frameTime : AL_USEC_PER_FRAME;
    ext->last_delta = fallback;
    sssv_al_unlock();
    return fallback;
}

void sssv_al_csp_set_host_ops(const SssvAlCspHostOps* ops, void* ctx) {
    sssv_al_lock();
    if (ops != NULL) {
        g_host_ops = *ops;
    } else {
        memset(&g_host_ops, 0, sizeof(g_host_ops));
    }
    g_host_ctx = ctx;
    sssv_al_unlock();
}

void sssv_al_csp_default_host_ops(SssvAlCspHostOps* ops) {
    if (ops != NULL) {
        memset(ops, 0, sizeof(*ops));
    }
}

void sssv_al_csp_reset(void) {
    sssv_al_lock();
    memset(&g_host_ops, 0, sizeof(g_host_ops));
    g_host_ctx = NULL;
    memset(g_registered_players, 0, sizeof(g_registered_players));
    sssv_al_unlock();
}

void alCSPNew(ALCSPlayer* seqp, ALSeqpConfig* config) {
    s_provenance_marker_ref = sssv_al_csp_cleanroom_marker;
    sssv_al_lock();
    if (seqp == NULL || config == NULL || config->heap == NULL ||
        config->maxVoices <= 0 || config->maxEvents <= 0 ||
        config->maxChannels == 0 || config->maxChannels > 16 ||
        config->maxVoices > 64 || config->maxEvents > SSSV_CSP_MAX_EVENTS ||
        alGlobals == NULL) {
        sssv_audio_fail("alcsp-new-invalid");
        sssv_al_unlock();
        return;
    }
    /* Repeated initialization of the same player: detach the previous
       instance (it was previously registered with this seqp pointer). */
    for (int i = 0; i < SSSV_CSP_MAX_REGISTERED_PLAYERS; ++i) {
        if (g_registered_players[i] == seqp) {
            SssvCspPlayerExt* old_ext = csp_ext(seqp);
            if (old_ext != NULL) {
                csp_stop_sequence(seqp, old_ext, 1);
                alEvtqFlush(&seqp->evtq);
                if (seqp->drvr != NULL) {
                    alSynRemovePlayer(seqp->drvr, &seqp->node);
                }
                memset(old_ext->magic, 0, sizeof(old_ext->magic));
            }
            g_registered_players[i] = NULL;
            break;
        }
    }
    memset(seqp, 0, sizeof(*seqp));
    ALHeap* heap = config->heap;
    SssvCspPlayerExt* ext = (SssvCspPlayerExt*)alHeapDBAlloc(
        NULL, 0, heap, 1, (s32)sizeof(SssvCspPlayerExt));
    ALVoiceState* voices = (ALVoiceState*)alHeapDBAlloc(
        NULL, 0, heap, 1,
        (s32)((uint32_t)config->maxVoices * (uint32_t)sizeof(ALVoiceState)));
    SssvCspVoiceMeta* meta = (SssvCspVoiceMeta*)alHeapDBAlloc(
        NULL, 0, heap, 1,
        (s32)((uint32_t)config->maxVoices * (uint32_t)sizeof(SssvCspVoiceMeta)));
    ALChanState* chans = (ALChanState*)alHeapDBAlloc(
        NULL, 0, heap, 1, (s32)(16u * (uint32_t)sizeof(ALChanState)));
    ALEventListItem* items = (ALEventListItem*)alHeapDBAlloc(
        NULL, 0, heap, 1,
        (s32)((uint32_t)config->maxEvents * (uint32_t)sizeof(ALEventListItem)));
    if (ext == NULL || voices == NULL || meta == NULL || chans == NULL ||
        items == NULL) {
        sssv_audio_fail("alcsp-new-alloc");
        sssv_al_unlock();
        return;
    }
    memset(ext, 0, sizeof(*ext));
    memcpy(ext->magic, "CSP1", 4);
    ext->pub = seqp;
    ext->heap = heap;
    ext->max_voices = config->maxVoices;
    ext->max_events = config->maxEvents;
    ext->max_channels = config->maxChannels;
    ext->voices = voices;
    ext->voice_meta = meta;
    ext->evt_items = items;
    ext->seq_tempo_us = SSSV_CSP_DEFAULT_TEMPO_US;
    ext->division = 480;
    ext->uspt = (s32)((uint64_t)SSSV_CSP_DEFAULT_TEMPO_US /
                      (uint64_t)ext->division);
    ext->next_generation = 0;

    seqp->node.next = NULL;
    seqp->node.clientData = ext;
    seqp->node.handler = csp_voice_handler;
    seqp->node.callTime = 0;
    seqp->node.samplesLeft = 0;
    seqp->drvr = &alGlobals->drvr;
    seqp->target = NULL;
    seqp->curTime = 0;
    seqp->bank = NULL;
    seqp->uspt = ext->uspt;
    seqp->nextDelta = 0;
    seqp->state = AL_STOPPED;
    seqp->chanMask = 0;
    seqp->vol = 0;
    seqp->maxChannels = config->maxChannels;
    seqp->debugFlags = config->debugFlags;
    memset(&seqp->nextEvent, 0, sizeof(seqp->nextEvent));
    seqp->nextEvent.type = -1;
    alEvtqNew(&seqp->evtq, items, config->maxEvents);
    seqp->frameTime = AL_USEC_PER_FRAME;
    seqp->chanState = chans;
    seqp->vAllocHead = NULL;
    seqp->vAllocTail = NULL;
    seqp->vFreeList = NULL;
    seqp->initOsc = NULL;
    seqp->updateOsc = NULL;
    seqp->stopOsc = NULL;

    for (s32 i = 0; i < config->maxVoices; ++i) {
        memset(&voices[i], 0, sizeof(voices[i]));
        memset(&meta[i], 0, sizeof(meta[i]));
        if (seqp->vFreeList == NULL) {
            seqp->vFreeList = &voices[i];
        } else {
            ALVoiceState* tail = seqp->vFreeList;
            while (tail->next != NULL) {
                tail = tail->next;
            }
            tail->next = &voices[i];
        }
    }
    sssv_al_seq_init_channels((ALSeqPlayer*)seqp);
    csp_update_tempo(ext);
    if (csp_registry_add(seqp) != 0) {
        sssv_audio_fail("alcsp-registry-full");
        memset(ext->magic, 0, sizeof(ext->magic));
        sssv_al_unlock();
        return;
    }
    alSynAddPlayer(&alGlobals->drvr, &seqp->node);
    sssv_al_unlock();
}

void alCSPDelete(ALCSPlayer* seqp) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext == NULL) {
        sssv_al_unlock();
        return;
    }
    csp_stop_sequence(seqp, ext, 1);
    alEvtqFlush(&seqp->evtq);
    if (seqp->drvr != NULL) {
        alSynRemovePlayer(seqp->drvr, &seqp->node);
    }
    memset(ext->magic, 0, sizeof(ext->magic));
    csp_registry_remove(seqp);
    seqp->node.clientData = NULL;
    seqp->node.handler = NULL;
    seqp->state = AL_STOPPED;
    sssv_al_unlock();
}

void alCSPSetSeq(ALCSPlayer* seqp, ALCSeq* seq) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return;
    }
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_SEQ_EVT;
    evt.msg.spseq.seq = seq;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

ALCSeq* alCSPGetSeq(ALCSPlayer* seqp) {
    ALCSeq* seq = NULL;
    sssv_al_lock();
    if (seqp != NULL) {
        seq = seqp->target;
    }
    sssv_al_unlock();
    return seq;
}

void alCSPPlay(ALCSPlayer* seqp) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return;
    }
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_PLAY_EVT;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

void alCSPStop(ALCSPlayer* seqp) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return;
    }
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_STOPPING_EVT;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

s32 alCSPGetState(ALCSPlayer* seqp) {
    s32 state = AL_STOPPED;
    sssv_al_lock();
    if (seqp != NULL) {
        state = seqp->state;
    }
    sssv_al_unlock();
    return state;
}

void alCSPSetBank(ALCSPlayer* seqp, ALBank* bank) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return;
    }
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_BANK_EVT;
    evt.msg.spbank.bank = bank;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

void alCSPSetTempo(ALCSPlayer* seqp, s32 tempo) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext == NULL) {
        sssv_al_unlock();
        return;
    }
    if (tempo > 0) {
        ext->tempo_override_us = (uint32_t)tempo;
        csp_update_tempo(ext);
    }
    sssv_al_unlock();
}

s32 alCSPGetTempo(ALCSPlayer* seqp) {
    sssv_al_lock();
    s32 tempo = 0;
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext != NULL) {
        tempo = (s32)(ext->tempo_override_us != 0
                          ? ext->tempo_override_us
                          : ext->seq_tempo_us);
    }
    sssv_al_unlock();
    return tempo;
}

s16 alCSPGetVol(ALCSPlayer* seqp) {
    s16 vol = 0;
    sssv_al_lock();
    if (seqp != NULL) {
        vol = seqp->vol;
    }
    sssv_al_unlock();
    return vol;
}

void alCSPSetVol(ALCSPlayer* seqp, s16 vol) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return;
    }
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_VOL_EVT;
    evt.msg.spvol.vol = vol;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

static void csp_set_channel_program(ALCSPlayer* seqp, u8 chan, u8 prog) {
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext == NULL || seqp->chanState == NULL || chan >= 16 ||
        chan >= seqp->maxChannels) {
        return;
    }
    if (chan == 9) {
        return;
    }
    if (seqp->bank != NULL && prog < seqp->bank->instCount &&
        seqp->bank->instArray[prog] != NULL) {
        sssv_al_seq_set_instrument_channel((ALSeqPlayer*)seqp,
                                           seqp->bank->instArray[prog], chan);
    }
}

void alCSPSetChlProgram(ALCSPlayer* seqp, u8 chan, u8 prog) {
    sssv_al_lock();
    if (seqp != NULL) {
        csp_set_channel_program(seqp, chan, prog);
    }
    sssv_al_unlock();
}

s32 alCSPGetChlProgram(ALCSPlayer* seqp, u8 chan) {
    s32 program = 0;
    sssv_al_lock();
    if (seqp != NULL && seqp->chanState != NULL && seqp->bank != NULL &&
        chan < 16) {
        ALInstrument* inst = seqp->chanState[chan].instrument;
        for (s32 i = 0; i < seqp->bank->instCount; ++i) {
            if (seqp->bank->instArray[i] == inst) {
                program = i;
                break;
            }
        }
    }
    sssv_al_unlock();
    return program;
}

void alCSPSetChlFXMix(ALCSPlayer* seqp, u8 chan, u8 fxmix) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext != NULL && seqp->chanState != NULL && chan < 16) {
        seqp->chanState[chan].fxmix = fxmix;
        csp_update_active_voices(ext, chan, 0, 0, 0, 1, 0);
    }
    sssv_al_unlock();
}

u8 alCSPGetChlFXMix(ALCSPlayer* seqp, u8 chan) {
    u8 value = 0;
    sssv_al_lock();
    if (seqp != NULL && seqp->chanState != NULL && chan < 16) {
        value = seqp->chanState[chan].fxmix;
    }
    sssv_al_unlock();
    return value;
}

void alCSPSetChlPan(ALCSPlayer* seqp, u8 chan, ALPan pan) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext != NULL && seqp->chanState != NULL && chan < 16) {
        seqp->chanState[chan].pan = pan;
        csp_update_active_voices(ext, chan, 0, 1, 0, 0, 0);
    }
    sssv_al_unlock();
}

ALPan alCSPGetChlPan(ALCSPlayer* seqp, u8 chan) {
    ALPan value = AL_PAN_CENTER;
    sssv_al_lock();
    if (seqp != NULL && seqp->chanState != NULL && chan < 16) {
        value = seqp->chanState[chan].pan;
    }
    sssv_al_unlock();
    return value;
}

void alCSPSetChlVol(ALCSPlayer* seqp, u8 chan, u8 vol) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext != NULL && seqp->chanState != NULL && chan < 16) {
        seqp->chanState[chan].vol = vol > 127 ? 127 : vol;
        csp_update_active_voices(ext, chan, 1, 0, 0, 0, 0);
    }
    sssv_al_unlock();
}

u8 alCSPGetChlVol(ALCSPlayer* seqp, u8 chan) {
    u8 value = 0;
    sssv_al_lock();
    if (seqp != NULL && seqp->chanState != NULL && chan < 16) {
        value = seqp->chanState[chan].vol;
    }
    sssv_al_unlock();
    return value;
}

void alCSPSetChlPriority(ALCSPlayer* seqp, u8 chan, u8 priority) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext != NULL && seqp->chanState != NULL && chan < 16) {
        seqp->chanState[chan].priority = priority;
        csp_update_active_voices(ext, chan, 0, 0, 0, 0, 1);
    }
    sssv_al_unlock();
}

u8 alCSPGetChlPriority(ALCSPlayer* seqp, u8 chan) {
    u8 value = 0;
    sssv_al_lock();
    if (seqp != NULL && seqp->chanState != NULL && chan < 16) {
        value = seqp->chanState[chan].priority;
    }
    sssv_al_unlock();
    return value;
}

void alCSPSendMidi(ALCSPlayer* seqp, s32 ticks, u8 status, u8 byte1,
                   u8 byte2) {
    sssv_al_lock();
    SssvCspPlayerExt* ext = csp_ext(seqp);
    if (ext == NULL) {
        sssv_al_unlock();
        return;
    }
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_MIDI_EVT;
    evt.msg.midi.status = status;
    evt.msg.midi.byte1 = byte1;
    evt.msg.midi.byte2 = byte2;
    evt.msg.midi.duration = 0;
    ALMicroTime delta = 0;
    if (ticks > 0) {
        const uint64_t micros =
            (uint64_t)(uint32_t)ticks * (uint64_t)ext->uspt;
        delta = micros > 0x7FFFFFFFULL ? 0x7FFFFFFF : (ALMicroTime)micros;
    }
    csp_post(seqp, &evt, delta);
    sssv_al_unlock();
}
