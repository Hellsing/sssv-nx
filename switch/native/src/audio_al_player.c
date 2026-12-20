/*
 * Public AL sequence-player event wrappers and the clean-room 2.0I ALSndPlayer
 * used by audiomgr.c (original project code). Shared channel/voice helpers
 * live in audio_al_seq_common.c; the compact sequence player is implemented
 * independently in audio_al_csplayer.c.
 */
#include <stdio.h>
#include <string.h>
#include <limits.h>

#include "audio_al_internal.h"

/* ---- public sequence player API ---------------------------------------- */

void alSeqpPlay(ALSeqPlayer* seqp) {
    if (seqp == NULL) {
        return;
    }
    sssv_al_lock();
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_PLAY_EVT;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

void alSeqpStop(ALSeqPlayer* seqp) {
    if (seqp == NULL) {
        return;
    }
    sssv_al_lock();
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_STOPPING_EVT;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

void alSeqpSetBank(ALSeqPlayer* seqp, ALBank* bank) {
    if (seqp == NULL) {
        return;
    }
    sssv_al_lock();
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_BANK_EVT;
    evt.msg.spbank.bank = bank;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

void alSeqpSetSeq(ALSeqPlayer* seqp, ALSeq* seq) {
    if (seqp == NULL) {
        return;
    }
    sssv_al_lock();
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_SEQ_EVT;
    evt.msg.spseq.seq = seq;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

void alSeqpSetVol(ALSeqPlayer* seqp, s16 vol) {
    if (seqp == NULL) {
        return;
    }
    sssv_al_lock();
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_SEQP_VOL_EVT;
    evt.msg.spvol.vol = vol;
    alEvtqPostEvent(&seqp->evtq, &evt, 0);
    sssv_al_unlock();
}

s32 alSeqpGetState(ALSeqPlayer* seqp) {
    s32 state = AL_STOPPED;
    sssv_al_lock();
    if (seqp != NULL) {
        state = seqp->state;
    }
    sssv_al_unlock();
    return state;
}

s16 alSeqpGetVol(ALSeqPlayer* seqp) {
    s16 vol = 0;
    sssv_al_lock();
    if (seqp != NULL) {
        vol = seqp->vol;
    }
    sssv_al_unlock();
    return vol;
}

/* ---- sound-effect player (ALSndPlayer) --------------------------------- */

typedef enum {
    AL_SNDP_PLAY_EVT = 0,
    AL_SNDP_STOP_EVT,
    AL_SNDP_PAN_EVT,
    AL_SNDP_VOL_EVT,
    AL_SNDP_PITCH_EVT,
    AL_SNDP_API_EVT,
    AL_SNDP_DECAY_EVT,
    AL_SNDP_END_EVT,
    AL_SNDP_FX_EVT
} ALSndpMsgType;

typedef struct {
    ALVoice voice;
    ALSound* sound;
    s16 priority;
    f32 pitch;
    s32 state;
    s16 vol;
    ALPan pan;
    u8 fxMix;
} ALSoundState;

typedef union {
    ALEvent msg;
    struct {
        s16 type;
        ALSoundState* state;
    } common;
    struct {
        s16 type;
        ALSoundState* state;
        s16 vol;
    } vol;
    struct {
        s16 type;
        ALSoundState* state;
        f32 pitch;
    } pitch;
    struct {
        s16 type;
        ALSoundState* state;
        ALPan pan;
    } pan;
    struct {
        s16 type;
        ALSoundState* state;
        u8 mix;
    } fx;
} ALSndpEvent;

#define MIN_RATIO 0.0001f

static s32 div_s32_by_f32(s32 value, f32 divisor) {
    if (divisor <= 0.0f) {
        divisor = MIN_RATIO;
    }
    const double result = (double)value / (double)divisor;
    if (result > (double)INT_MAX) {
        return INT_MAX;
    }
    if (result < 0.0) {
        return 0;
    }
    return (s32)result;
}

static void sndp_remove_events(ALEventQueue* evtq, ALSoundState* state) {
    ALLink* node = evtq->allocList.next;
    while (node != NULL) {
        ALLink* next = node->next;
        ALEventListItem* item = (ALEventListItem*)node;
        ALEventListItem* next_item = (ALEventListItem*)next;
        ALSndpEvent* event = (ALSndpEvent*)&item->evt;
        if (event->common.state == state) {
            if (next_item != NULL) {
                next_item->delta += item->delta;
            }
            alUnlink(node);
            alLink(node, &evtq->freeList);
            if (evtq->eventCount > 0) {
                --evtq->eventCount;
            }
        }
        node = next;
    }
}

static void sndp_purge_state(ALSndPlayer* sndp, ALSoundState* state) {
    sndp_remove_events(&sndp->evtq, state);
    /* sndp_voice_handler keeps one event latched ahead in nextEvent. */
    ALSndpEvent* latched = (ALSndpEvent*)&sndp->nextEvent;
    if (latched->common.type != AL_SNDP_API_EVT &&
        latched->common.state == state) {
        memset(&sndp->nextEvent, 0, sizeof(sndp->nextEvent));
        latched->common.type = AL_SNDP_API_EVT;
    }
}

static void sndp_handle_event(ALSndPlayer* sndp, ALSndpEvent* event) {
    ALSoundState* state = event->common.state;
    if (state == NULL) {
        return;
    }
    ALSound* snd = state->sound;
    switch (event->common.type) {
        case AL_SNDP_PLAY_EVT: {
            if (state->state != AL_STOPPED || snd == NULL) {
                return;
            }
            if (snd->envelope == NULL || snd->wavetable == NULL) {
                return;
            }
            ALVoiceConfig vc;
            vc.fxBus = 0;
            vc.priority = state->priority;
            vc.unityPitch = 0;
            ALVoice* voice = &state->voice;
            if (!alSynAllocVoice(sndp->drvr, voice, &vc)) {
                ++g_al.metrics.sfx_rejections;
                return;
            }
            sssv_al_synth_mark_sfx_voice(voice);
            const s16 vol =
                (s16)(((s32)snd->envelope->attackVolume * (s32)state->vol) /
                      AL_VOL_FULL);
            s32 tmp = (s32)state->pan - AL_PAN_CENTER + (s32)snd->samplePan;
            if (tmp < AL_PAN_LEFT) tmp = AL_PAN_LEFT;
            if (tmp > AL_PAN_RIGHT) tmp = AL_PAN_RIGHT;
            const ALPan pan = (ALPan)tmp;
            const f32 pitch = state->pitch;
            const ALMicroTime attack = snd->envelope->attackTime;
            alSynStartVoice(sndp->drvr, voice, snd->wavetable);
            state->state = AL_PLAYING;
            ++g_al.metrics.sfx_plays_started;
            alSynSetPan(sndp->drvr, voice, pan);
            alSynSetVol(sndp->drvr, voice, vol, attack);
            alSynSetPitch(sndp->drvr, voice, pitch);
            alSynSetFXMix(sndp->drvr, voice, state->fxMix);
            ALSndpEvent evt;
            memset(&evt, 0, sizeof(evt));
            evt.common.type = AL_SNDP_DECAY_EVT;
            evt.common.state = state;
            const ALMicroTime delta = div_s32_by_f32(attack, pitch);
            alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, delta);
            break;
        }
        case AL_SNDP_STOP_EVT: {
            if (state->state != AL_PLAYING || snd == NULL ||
                snd->envelope == NULL) {
                return;
            }
            const ALMicroTime delta = div_s32_by_f32(
                snd->envelope->releaseTime, state->pitch);
            alSynSetVol(sndp->drvr, &state->voice, 0, delta);
            ++g_al.metrics.sfx_plays_stopped;
            if (delta > 0) {
                ALSndpEvent evt;
                memset(&evt, 0, sizeof(evt));
                evt.common.type = AL_SNDP_END_EVT;
                evt.common.state = state;
                alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, delta);
                state->state = AL_STOPPING;
            } else {
                alSynStopVoice(sndp->drvr, &state->voice);
                alSynFreeVoice(sndp->drvr, &state->voice);
                sndp_purge_state(sndp, state);
                state->state = AL_STOPPED;
                ++g_al.metrics.sfx_plays_completed;
            }
            break;
        }
        case AL_SNDP_PAN_EVT: {
            state->pan = event->pan.pan;
            if (state->state == AL_PLAYING && snd != NULL) {
                s32 tmp = (s32)state->pan - AL_PAN_CENTER +
                          (s32)snd->samplePan;
                if (tmp < AL_PAN_LEFT) tmp = AL_PAN_LEFT;
                if (tmp > AL_PAN_RIGHT) tmp = AL_PAN_RIGHT;
                alSynSetPan(sndp->drvr, &state->voice, (ALPan)tmp);
            }
            break;
        }
        case AL_SNDP_PITCH_EVT: {
            state->pitch = event->pitch.pitch;
            if (state->pitch < MIN_RATIO) {
                state->pitch = MIN_RATIO;
            }
            if (state->state == AL_PLAYING) {
                alSynSetPitch(sndp->drvr, &state->voice, state->pitch);
            }
            break;
        }
        case AL_SNDP_FX_EVT: {
            state->fxMix = event->fx.mix;
            if (state->state == AL_PLAYING) {
                alSynSetFXMix(sndp->drvr, &state->voice, state->fxMix);
            }
            break;
        }
        case AL_SNDP_VOL_EVT: {
            state->vol = event->vol.vol;
            if (state->state == AL_PLAYING && snd != NULL &&
                snd->envelope != NULL) {
                const s32 vtmp = ((s32)snd->envelope->decayVolume *
                                  (s32)state->vol) / AL_VOL_FULL;
                alSynSetVol(sndp->drvr, &state->voice, (s16)vtmp, 1000);
            }
            break;
        }
        case AL_SNDP_DECAY_EVT: {
            if (snd == NULL || snd->envelope == NULL ||
                state->state != AL_PLAYING) {
                return;
            }
            if (snd->envelope->decayTime != -1) {
                const s32 vtmp = ((s32)snd->envelope->decayVolume *
                                  (s32)state->vol) / AL_VOL_FULL;
                const ALMicroTime delta = div_s32_by_f32(
                    snd->envelope->decayTime, state->pitch);
                alSynSetVol(sndp->drvr, &state->voice, (s16)vtmp, delta);
                ALSndpEvent evt;
                memset(&evt, 0, sizeof(evt));
                evt.common.type = AL_SNDP_STOP_EVT;
                evt.common.state = state;
                alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, delta);
            }
            break;
        }
        case AL_SNDP_END_EVT: {
            alSynStopVoice(sndp->drvr, &state->voice);
            alSynFreeVoice(sndp->drvr, &state->voice);
            sndp_purge_state(sndp, state);
            state->state = AL_STOPPED;
            ++g_al.metrics.sfx_plays_completed;
            break;
        }
        default:
            break;
    }
}

static ALMicroTime sndp_voice_handler(void* node) {
    ALSndPlayer* sndp = (ALSndPlayer*)node;
    if (sndp == NULL || sndp->sndState == NULL) {
        return AL_USEC_PER_FRAME;
    }
    int guard = 0;
    do {
        if (sndp->nextEvent.type == AL_SNDP_API_EVT) {
            ALSndpEvent evt;
            memset(&evt, 0, sizeof(evt));
            evt.common.type = AL_SNDP_API_EVT;
            alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, sndp->frameTime);
        } else if (sndp->nextEvent.type < 0) {
            ALSndpEvent evt;
            memset(&evt, 0, sizeof(evt));
            evt.common.type = AL_SNDP_API_EVT;
            alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, sndp->frameTime);
            sndp->nextDelta = sndp->frameTime;
            break;
        } else {
            sndp_handle_event(sndp, (ALSndpEvent*)&sndp->nextEvent);
        }
        sndp->nextDelta = alEvtqNextEvent(&sndp->evtq, &sndp->nextEvent);
        if (++guard > 1024) {
            sssv_audio_fail("sndp-event-loop");
            sndp->nextDelta = AL_USEC_PER_FRAME;
            break;
        }
    } while (sndp->nextDelta == 0);
    if (sndp->nextDelta < 0) {
        sndp->nextDelta = AL_USEC_PER_FRAME;
    }
    sndp->curTime += sndp->nextDelta;
    return sndp->nextDelta;
}

void alSndpNew(ALSndPlayer* sndp, ALSndpConfig* c) {
    sssv_al_lock();
    if (sndp == NULL || c == NULL || c->heap == NULL || c->maxSounds <= 0 ||
        c->maxEvents <= 0 || alGlobals == NULL) {
        sssv_audio_fail("sndp-new-invalid");
        sssv_al_unlock();
        return;
    }
    memset(sndp, 0, sizeof(*sndp));
    sndp->maxSounds = c->maxSounds;
    sndp->target = -1;
    sndp->frameTime = AL_USEC_PER_FRAME;
    ALSoundState* states = (ALSoundState*)alHeapDBAlloc(
        NULL, 0, c->heap, 1, (s32)((uint32_t)c->maxSounds * sizeof(ALSoundState)));
    ALEventListItem* items = (ALEventListItem*)alHeapDBAlloc(
        NULL, 0, c->heap, 1, (s32)((uint32_t)c->maxEvents * sizeof(ALEventListItem)));
    if (states == NULL || items == NULL) {
        sssv_al_unlock();
        return;
    }
    sndp->sndState = states;
    for (s32 i = 0; i < c->maxSounds; ++i) {
        states[i].sound = NULL;
    }
    alEvtqNew(&sndp->evtq, items, c->maxEvents);
    sndp->drvr = &alGlobals->drvr;
    sndp->node.next = NULL;
    sndp->node.handler = sndp_voice_handler;
    sndp->node.clientData = sndp;
    alSynAddPlayer(sndp->drvr, &sndp->node);
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.common.type = AL_SNDP_API_EVT;
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, sndp->frameTime);
    sndp->nextDelta = alEvtqNextEvent(&sndp->evtq, &sndp->nextEvent);
    sssv_al_unlock();
}

ALSndId alSndpAllocate(ALSndPlayer* sndp, ALSound* sound) {
    sssv_al_lock();
    if (sndp == NULL || sound == NULL || sndp->sndState == NULL) {
        ++g_al.metrics.sfx_allocation_failures;
        sssv_al_unlock();
        return -1;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    for (s32 i = 0; i < sndp->maxSounds; ++i) {
        if (states[i].sound == NULL) {
            /* Never let queued events from a previous occupant of this slot
               act on the new sound. */
            sndp_purge_state(sndp, &states[i]);
            states[i].sound = sound;
            states[i].priority = AL_DEFAULT_PRIORITY;
            states[i].state = AL_STOPPED;
            states[i].pitch = 1.0f;
            states[i].pan = AL_PAN_CENTER;
            states[i].fxMix = AL_DEFAULT_FXMIX;
            states[i].vol = (s16)((32767 * (s32)sound->sampleVolume) /
                                  AL_VOL_FULL);
            memset(&states[i].voice, 0, sizeof(states[i].voice));
            ++g_al.metrics.sfx_allocations;
            sssv_al_unlock();
            return (ALSndId)i;
        }
    }
    ++g_al.metrics.sfx_allocation_failures;
    sssv_al_unlock();
    return -1;
}

void alSndpDeallocate(ALSndPlayer* sndp, ALSndId id) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || id < 0 || id >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    if (states[id].state != AL_STOPPED) {
        sssv_al_unlock();
        return;
    }
    sndp_purge_state(sndp, &states[id]);
    states[id].sound = NULL;
    if (sndp->target == id) {
        sndp->target = -1;
    }
    sssv_al_unlock();
}

void alSndpSetSound(ALSndPlayer* sndp, ALSndId id) {
    sssv_al_lock();
    if (sndp == NULL || id < 0 || id >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    sndp->target = id;
    sssv_al_unlock();
}

ALSndId alSndpGetSound(ALSndPlayer* sndp) {
    ALSndId sound = -1;
    sssv_al_lock();
    if (sndp != NULL) {
        sound = (ALSndId)sndp->target;
    }
    sssv_al_unlock();
    return sound;
}

void alSndpPlay(ALSndPlayer* sndp) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    if (states[sndp->target].state != AL_STOPPED) {
        sssv_al_unlock();
        return;
    }
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.common.type = AL_SNDP_PLAY_EVT;
    evt.common.state = &states[sndp->target];
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, 0);
    sssv_al_unlock();
}

void alSndpPlayAt(ALSndPlayer* sndp, ALMicroTime delta) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    if (states[sndp->target].state != AL_STOPPED) {
        sssv_al_unlock();
        return;
    }
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.common.type = AL_SNDP_PLAY_EVT;
    evt.common.state = &states[sndp->target];
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, delta);
    sssv_al_unlock();
}

void alSndpStop(ALSndPlayer* sndp) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.common.type = AL_SNDP_STOP_EVT;
    evt.common.state = &states[sndp->target];
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, 0);
    sssv_al_unlock();
}

void alSndpSetVol(ALSndPlayer* sndp, s16 vol) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.vol.type = AL_SNDP_VOL_EVT;
    evt.vol.state = &states[sndp->target];
    evt.vol.vol = vol;
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, 0);
    sssv_al_unlock();
}

void alSndpSetPitch(ALSndPlayer* sndp, f32 pitch) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.pitch.type = AL_SNDP_PITCH_EVT;
    evt.pitch.state = &states[sndp->target];
    evt.pitch.pitch = pitch;
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, 0);
    sssv_al_unlock();
}

void alSndpSetPan(ALSndPlayer* sndp, ALPan pan) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.pan.type = AL_SNDP_PAN_EVT;
    evt.pan.state = &states[sndp->target];
    evt.pan.pan = pan;
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, 0);
    sssv_al_unlock();
}

void alSndpSetFXMix(ALSndPlayer* sndp, u8 mix) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    ALSndpEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.fx.type = AL_SNDP_FX_EVT;
    evt.fx.state = &states[sndp->target];
    evt.fx.mix = mix;
    alEvtqPostEvent(&sndp->evtq, (ALEvent*)&evt, 0);
    sssv_al_unlock();
}

void alSndpSetPriority(ALSndPlayer* sndp, ALSndId id, u8 priority) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || id < 0 ||
        id >= sndp->maxSounds) {
        sssv_al_unlock();
        return;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    states[id].priority = priority;
    sssv_al_unlock();
}

s32 alSndpGetState(ALSndPlayer* sndp) {
    sssv_al_lock();
    if (sndp == NULL || sndp->sndState == NULL || sndp->target < 0 ||
        sndp->target >= sndp->maxSounds) {
        sssv_al_unlock();
        return AL_STOPPED;
    }
    ALSoundState* states = (ALSoundState*)sndp->sndState;
    const s32 state = states[sndp->target].state;
    sssv_al_unlock();
    return state;
}
