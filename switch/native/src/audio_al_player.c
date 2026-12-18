/*
 * Sequence-player helpers, sound-effect player and AL seqp API for the
 * native 2.0I audio runtime (original project code, Session 54).
 *
 * The compact sequence player itself is the pinned csplayer.c; this module
 * provides the standard AL sequence-player helpers it calls and a clean
 * implementation of the 2.0I ALSndPlayer semantics used by audiomgr.c.
 */
#include <stdio.h>
#include <string.h>
#include <limits.h>

#include "audio_al_internal.h"

/* ---- sequence player helpers ------------------------------------------- */

void __resetPerfChanState(ALSeqPlayer* seqp, s32 chan) {
    if (seqp == NULL || seqp->chanState == NULL || chan < 0 || chan >= 16) {
        return;
    }
    ALChanState* cs = &seqp->chanState[chan];
    cs->fxId = AL_FX_NONE;
    cs->fxmix = AL_DEFAULT_FXMIX;
    cs->pan = AL_PAN_CENTER;
    cs->vol = AL_VOL_FULL;
    cs->priority = AL_DEFAULT_PRIORITY;
    cs->sustain = 0;
    cs->bendRange = 200;
    cs->pitchBend = 1.0f;
}

void __initChanState(ALSeqPlayer* seqp) {
    if (seqp == NULL || seqp->chanState == NULL) {
        return;
    }
    const int channels = seqp->maxChannels > 16 ? 16 : seqp->maxChannels;
    for (int i = 0; i < channels; ++i) {
        seqp->chanState[i].instrument = NULL;
        __resetPerfChanState(seqp, i);
    }
}

void __setInstChanState(ALSeqPlayer* seqp, ALInstrument* inst, s32 chan) {
    if (seqp == NULL || seqp->chanState == NULL || inst == NULL ||
        chan < 0 || chan >= 16) {
        return;
    }
    ALChanState* cs = &seqp->chanState[chan];
    cs->instrument = inst;
    cs->pan = inst->pan;
    cs->vol = inst->volume;
    cs->priority = inst->priority;
    cs->bendRange = inst->bendRange;
}

void __initFromBank(ALSeqPlayer* seqp, ALBank* bank) {
    if (seqp == NULL || seqp->chanState == NULL) {
        return;
    }
    ALInstrument* inst = NULL;
    if (bank != NULL) {
        const s32 count = bank->instCount;
        for (s32 i = 0; i < count && i < 1024; ++i) {
            if (bank->instArray[i] != NULL) {
                inst = bank->instArray[i];
                break;
            }
        }
        if (inst != NULL) {
            const int channels =
                seqp->maxChannels > 16 ? 16 : seqp->maxChannels;
            for (int c = 0; c < channels; ++c) {
                __resetPerfChanState(seqp, c);
                __setInstChanState(seqp, inst, c);
            }
        }
        if (bank->percussion != NULL &&
            seqp->maxChannels > 9) {
            __resetPerfChanState(seqp, 9);
            __setInstChanState(seqp, bank->percussion, 9);
        }
    }
}

ALVoiceState* __mapVoice(ALSeqPlayer* seqp, u8 key, u8 vel, u8 channel) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return NULL;
    }
    ALVoiceState* vs = seqp->vFreeList;
    if (vs != NULL) {
        seqp->vFreeList = vs->next;
        vs->next = NULL;
        if (seqp->vAllocHead == NULL) {
            seqp->vAllocHead = vs;
        } else {
            seqp->vAllocTail->next = vs;
        }
        seqp->vAllocTail = vs;
        vs->channel = channel;
        vs->key = key;
        vs->velocity = vel;
        vs->voice.clientPrivate = vs;
    }
    sssv_al_unlock();
    return vs;
}

void __unmapVoice(ALSeqPlayer* seqp, ALVoice* voice) {
    sssv_al_lock();
    if (seqp == NULL || voice == NULL) {
        sssv_al_unlock();
        return;
    }
    ALVoiceState* prev = NULL;
    for (ALVoiceState* vs = seqp->vAllocHead; vs != NULL; vs = vs->next) {
        if (&vs->voice == voice) {
            if (prev != NULL) {
                prev->next = vs->next;
            } else {
                seqp->vAllocHead = vs->next;
            }
            if (vs == seqp->vAllocTail) {
                seqp->vAllocTail = prev;
            }
            vs->next = seqp->vFreeList;
            seqp->vFreeList = vs;
            sssv_al_unlock();
            return;
        }
        prev = vs;
    }
    sssv_al_unlock();
}

ALVoiceState* __lookupVoice(ALSeqPlayer* seqp, u8 key, u8 channel) {
    sssv_al_lock();
    if (seqp == NULL) {
        sssv_al_unlock();
        return NULL;
    }
    for (ALVoiceState* vs = seqp->vAllocHead; vs != NULL; vs = vs->next) {
        if (vs->key == key && vs->channel == channel &&
            vs->phase != AL_PHASE_RELEASE && vs->phase != AL_PHASE_SUSTREL) {
            sssv_al_unlock();
            return vs;
        }
    }
    sssv_al_unlock();
    return NULL;
}

ALSound* __lookupSoundQuick(ALSeqPlayer* seqp, u8 key, u8 vel, u8 chan) {
    sssv_al_lock();
    if (seqp == NULL || seqp->chanState == NULL || chan >= 16) {
        sssv_al_unlock();
        return NULL;
    }
    ALInstrument* inst = seqp->chanState[chan].instrument;
    if (inst == NULL || inst->soundCount <= 0) {
        sssv_al_unlock();
        return NULL;
    }
    s32 l = 1;
    s32 r = inst->soundCount;
    while (r >= l) {
        const s32 i = (l + r) / 2;
        if (i < 1 || i > inst->soundCount) {
            break;
        }
        ALSound* sound = inst->soundArray[i - 1];
        if (sound == NULL || sound->keyMap == NULL) {
            break;
        }
        const ALKeyMap* km = sound->keyMap;
        if (key >= km->keyMin && key <= km->keyMax &&
            vel >= km->velocityMin && vel <= km->velocityMax) {
            sssv_al_unlock();
            return sound;
        }
        if (key < km->keyMin ||
            (vel < km->velocityMin && key <= km->keyMax)) {
            r = i - 1;
        } else {
            l = i + 1;
        }
    }
    sssv_al_unlock();
    return NULL;
}

s16 __vsVol(ALVoiceState* vs, ALSeqPlayer* seqp) {
    if (vs == NULL || seqp == NULL || vs->sound == NULL ||
        seqp->chanState == NULL || vs->channel >= 16) {
        return 0;
    }
    const uint64_t t1 = ((uint64_t)vs->tremelo * (uint64_t)vs->velocity *
                         (uint64_t)vs->envGain) >> 6;
    const uint64_t t2 = ((uint64_t)vs->sound->sampleVolume *
                         (uint64_t)(uint32_t)(s32)seqp->vol *
                         (uint64_t)seqp->chanState[vs->channel].vol) >> 14;
    uint64_t t = t1 * t2;
    t >>= 15;
    return (s16)(uint32_t)t;
}

ALMicroTime __vsDelta(ALVoiceState* vs, ALMicroTime t) {
    if (vs == NULL) {
        return AL_GAIN_CHANGE_TIME;
    }
    const s32 delta = vs->envEndTime - t;
    if (delta >= 0) {
        return delta;
    }
    return AL_GAIN_CHANGE_TIME;
}

ALPan __vsPan(ALVoiceState* vs, ALSeqPlayer* seqp) {
    if (vs == NULL || seqp == NULL || seqp->chanState == NULL ||
        vs->sound == NULL || vs->channel >= 16) {
        return AL_PAN_CENTER;
    }
    s32 tmp = (s32)seqp->chanState[vs->channel].pan - AL_PAN_CENTER +
              (s32)vs->sound->samplePan;
    if (tmp < AL_PAN_LEFT) {
        tmp = AL_PAN_LEFT;
    }
    if (tmp > AL_PAN_RIGHT) {
        tmp = AL_PAN_RIGHT;
    }
    return (ALPan)tmp;
}

void __seqpReleaseVoice(ALSeqPlayer* seqp, ALVoice* voice, ALMicroTime deltaTime) {
    if (seqp == NULL || voice == NULL) {
        return;
    }
    sssv_al_lock();
    ALVoiceState* vs = (ALVoiceState*)voice->clientPrivate;
    if (vs == NULL) {
        sssv_al_unlock();
        return;
    }
    if (vs->envPhase == AL_PHASE_ATTACK) {
        ALLink* node = seqp->evtq.allocList.next;
        while (node != NULL) {
            ALLink* next = node->next;
            ALEventListItem* item = (ALEventListItem*)node;
            if (item->evt.type == AL_SEQP_ENV_EVT &&
                item->evt.msg.vol.voice == voice) {
                if (next != NULL) {
                    ((ALEventListItem*)next)->delta += item->delta;
                }
                alUnlink(node);
                alLink(node, &seqp->evtq.freeList);
                if (seqp->evtq.eventCount > 0) {
                    --seqp->evtq.eventCount;
                }
            }
            node = next;
        }
    }
    vs->velocity = 0;
    vs->envPhase = AL_PHASE_RELEASE;
    vs->envGain = 0;
    vs->envEndTime = seqp->curTime + deltaTime;
    alSynSetPriority(seqp->drvr, voice, 0);
    alSynSetVol(seqp->drvr, voice, 0, deltaTime);
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_NOTE_END_EVT;
    evt.msg.note.voice = voice;
    alEvtqPostEvent(&seqp->evtq, &evt, deltaTime);
    sssv_al_unlock();
}

char __voiceNeedsNoteKill(ALSeqPlayer* seqp, ALVoice* voice, ALMicroTime killTime) {
    if (seqp == NULL || voice == NULL) {
        return 1;
    }
    sssv_al_lock();
    char needs_kill = 1;
    ALMicroTime item_time = 0;
    ALLink* node = seqp->evtq.allocList.next;
    while (node != NULL) {
        ALLink* next = node->next;
        ALEventListItem* item = (ALEventListItem*)node;
        item_time += item->delta;
        if (item->evt.type == AL_NOTE_END_EVT &&
            item->evt.msg.note.voice == voice) {
            if (item_time > killTime) {
                if (next != NULL) {
                    ((ALEventListItem*)next)->delta += item->delta;
                }
                alUnlink(node);
                alLink(node, &seqp->evtq.freeList);
                if (seqp->evtq.eventCount > 0) {
                    --seqp->evtq.eventCount;
                }
            } else {
                needs_kill = 0;
            }
            break;
        }
        node = next;
    }
    sssv_al_unlock();
    return needs_kill;
}

void __seqpStopOsc(ALSeqPlayer* seqp, ALVoiceState* vs) {
    if (seqp == NULL || vs == NULL) {
        return;
    }
    sssv_al_lock();
    ALEventListItem* node = (ALEventListItem*)seqp->evtq.allocList.next;
    while (node != NULL) {
        ALEventListItem* next = (ALEventListItem*)node->node.next;
        const s16 evt_type = node->evt.type;
        if ((evt_type == AL_TREM_OSC_EVT || evt_type == AL_VIB_OSC_EVT) &&
            node->evt.msg.osc.vs == vs) {
            if (seqp->stopOsc != NULL) {
                (*seqp->stopOsc)(node->evt.msg.osc.oscState);
            }
            alUnlink((ALLink*)node);
            if (next != NULL) {
                next->delta += node->delta;
            }
            alLink((ALLink*)node, &seqp->evtq.freeList);
            if (seqp->evtq.eventCount > 0) {
                --seqp->evtq.eventCount;
            }
            if (evt_type == AL_TREM_OSC_EVT) {
                vs->flags &= (u8)~0x01u;
            } else {
                vs->flags &= (u8)~0x02u;
            }
        }
        node = next;
    }
    sssv_al_unlock();
}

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
    return seqp != NULL ? seqp->state : AL_STOPPED;
}

s16 alSeqpGetVol(ALSeqPlayer* seqp) {
    return seqp != NULL ? seqp->vol : 0;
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
    return sndp != NULL ? (ALSndId)sndp->target : -1;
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
