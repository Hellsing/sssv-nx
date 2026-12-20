/*
 * SPDX-License-Identifier: MIT
 *
 * Shared sequence-player channel/voice helper layer for the SSSV-NX native
 * AL runtime. Project-owned helper names; behavior matches the documented AL
 * channel defaults, voice lists, volume/pan scaling and envelope release
 * contract.
 */
#include <stddef.h>
#include <string.h>
#include <limits.h>

#include "audio_al_internal.h"

void sssv_al_seq_reset_channel(ALSeqPlayer* seqp, s32 chan) {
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

void sssv_al_seq_init_channels(ALSeqPlayer* seqp) {
    if (seqp == NULL || seqp->chanState == NULL) {
        return;
    }
    const int channels = seqp->maxChannels > 16 ? 16 : seqp->maxChannels;
    for (int i = 0; i < channels; ++i) {
        seqp->chanState[i].instrument = NULL;
        sssv_al_seq_reset_channel(seqp, i);
    }
}

void sssv_al_seq_set_instrument_channel(ALSeqPlayer* seqp, ALInstrument* inst,
                                        s32 chan) {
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

void sssv_al_seq_init_from_bank(ALSeqPlayer* seqp, ALBank* bank) {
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
                sssv_al_seq_reset_channel(seqp, c);
                sssv_al_seq_set_instrument_channel(seqp, inst, c);
            }
        }
        if (bank->percussion != NULL && seqp->maxChannels > 9) {
            sssv_al_seq_reset_channel(seqp, 9);
            sssv_al_seq_set_instrument_channel(seqp, bank->percussion, 9);
        }
    }
}

ALVoiceState* sssv_al_seq_map_voice(ALSeqPlayer* seqp, u8 key, u8 vel,
                                    u8 channel) {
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

void sssv_al_seq_unmap_voice(ALSeqPlayer* seqp, ALVoice* voice) {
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

ALVoiceState* sssv_al_seq_lookup_voice(ALSeqPlayer* seqp, u8 key, u8 channel) {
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

ALSound* sssv_al_seq_lookup_sound_quick(ALSeqPlayer* seqp, u8 key, u8 vel,
                                        u8 chan) {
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

s16 sssv_al_seq_voice_volume(ALVoiceState* vs, ALSeqPlayer* seqp) {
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

ALMicroTime sssv_al_seq_voice_delta(ALVoiceState* vs, ALMicroTime t) {
    if (vs == NULL) {
        return AL_GAIN_CHANGE_TIME;
    }
    const int64_t delta = (int64_t)vs->envEndTime - (int64_t)t;
    if (delta >= 0) {
        return delta > 0x7FFFFFFFLL ? 0x7FFFFFFF : (ALMicroTime)delta;
    }
    return AL_GAIN_CHANGE_TIME;
}

ALPan sssv_al_seq_voice_pan(ALVoiceState* vs, ALSeqPlayer* seqp) {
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

void sssv_al_seq_release_voice(ALSeqPlayer* seqp, ALVoice* voice,
                               ALMicroTime deltaTime) {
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
    }
    if (deltaTime < 0) {
        deltaTime = 0;
    }
    vs->velocity = 0;
    vs->envPhase = AL_PHASE_RELEASE;
    vs->envGain = 0;
    vs->envEndTime = sssv_al_time_add(seqp->curTime, deltaTime);
    alSynSetPriority(seqp->drvr, voice, 0);
    alSynSetVol(seqp->drvr, voice, 0, deltaTime);
    ALEvent evt;
    memset(&evt, 0, sizeof(evt));
    evt.type = AL_NOTE_END_EVT;
    evt.msg.note.voice = voice;
    alEvtqPostEvent(&seqp->evtq, &evt, deltaTime);
    sssv_al_unlock();
}

char sssv_al_seq_voice_needs_note_kill(ALSeqPlayer* seqp, ALVoice* voice,
                                       ALMicroTime killTime) {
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
        item_time = sssv_al_time_add(item_time, item->delta);
        if (item->evt.type == AL_NOTE_END_EVT &&
            item->evt.msg.note.voice == voice) {
            if (item_time > killTime) {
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

void sssv_al_seq_stop_osc(ALSeqPlayer* seqp, ALVoiceState* vs) {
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
                next->delta = sssv_al_time_add(next->delta, node->delta);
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
