/*
 * Compact MIDI sequence (ALCSeq) parser for the SSSV native audio runtime.
 *
 * Original implementation of the documented compact sequence behaviour
 * (variable-length deltas, running status, backup/loop markers, tempo meta
 * and note duration). Every read is bounded against the registered sequence
 * buffer; malformed input fails closed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_al_internal.h"

typedef struct {
    ALCSeq* seq;
    const uint8_t* base;
    uint32_t len;
    int silent_fail;
} CSeqCtx;

static uint32_t cseq_buffer_size(const uint8_t* base) {
    for (uint32_t i = 0; i < g_al.seq_count; ++i) {
        if (g_al.seqs[i].ptr == base) {
            return g_al.seqs[i].bytes;
        }
    }
    return sssv_al_lookup_alloc(base);
}

static void cseq_fail_track(CSeqCtx* ctx, uint32_t track, const char* reason) {
    if (!ctx->silent_fail) {
        sssv_audio_fail(reason);
    }
    if (track < 16u) {
        ctx->seq->validTracks &= ~(1u << track);
    }
}

static int track_byte(CSeqCtx* ctx, uint32_t track, uint8_t* out) {
    ALCSeq* seq = ctx->seq;
    if (track >= 16u) {
        if (!ctx->silent_fail) {
            sssv_audio_fail("cseq-track-index");
        }
        return -1;
    }
    const uintptr_t begin = (uintptr_t)ctx->base;
    const uintptr_t end = begin + ctx->len;
    if (seq->curBULen[track] > 0) {
        const uintptr_t p = (uintptr_t)seq->curBUPtr[track];
        if (p < begin || p >= end) {
            cseq_fail_track(ctx, track, "cseq-backup-bounds");
            return -1;
        }
        *out = *(const uint8_t*)p;
        seq->curBUPtr[track] = (u8*)(p + 1);
        --seq->curBULen[track];
        return 0;
    }
    uintptr_t p = (uintptr_t)seq->curLoc[track];
    if (p < begin || p >= end) {
        cseq_fail_track(ctx, track, "cseq-track-bounds");
        return -1;
    }
    uint8_t byte = *(const uint8_t*)p;
    ++p;
    if (byte == AL_CMIDI_BLOCK_CODE) {
        if (p >= end) {
            cseq_fail_track(ctx, track, "cseq-backup-header");
            return -1;
        }
        const uint8_t next = *(const uint8_t*)p;
        ++p;
        if (next != AL_CMIDI_BLOCK_CODE) {
            if (p + 2 > end) {
                cseq_fail_track(ctx, track, "cseq-backup-header");
                return -1;
            }
            const uint8_t hi = next;
            const uint8_t lo = *(const uint8_t*)p;
            const uint8_t backup_len = *(const uint8_t*)(p + 1);
            p += 2;
            const uint32_t backup = ((uint32_t)hi << 8) | lo;
            if ((uintptr_t)p < begin + (uintptr_t)backup + 4) {
                cseq_fail_track(ctx, track, "cseq-backup-offset");
                return -1;
            }
            const uintptr_t target = p - (uintptr_t)backup - 4;
            if (target < begin || target > end) {
                cseq_fail_track(ctx, track, "cseq-backup-offset");
                return -1;
            }
            seq->curLoc[track] = (u8*)p;
            seq->curBUPtr[track] = (u8*)target;
            seq->curBULen[track] = backup_len;
            if (backup_len == 0) {
                seq->curLoc[track] = (u8*)p;
                return track_byte(ctx, track, out);
            }
            seq->curBUPtr[track] = (u8*)(target + 1);
            seq->curBULen[track] = (u8)(backup_len - 1);
            *out = *(const uint8_t*)target;
            return 0;
        }
        /* Double 0xFE is an escaped literal block code. */
        seq->curLoc[track] = (u8*)p;
        *out = byte;
        return 0;
    }
    seq->curLoc[track] = (u8*)p;
    *out = byte;
    return 0;
}

static int read_varlen(CSeqCtx* ctx, uint32_t track, uint32_t* value) {
    uint8_t byte = 0;
    if (track_byte(ctx, track, &byte) != 0) {
        return -1;
    }
    uint32_t result = byte;
    if (result & 0x80u) {
        result &= 0x7fu;
        for (int i = 0; i < 3; ++i) {
            if (track_byte(ctx, track, &byte) != 0) {
                return -1;
            }
            result = (result << 7) | (uint32_t)(byte & 0x7fu);
            if ((byte & 0x80u) == 0) {
                *value = result;
                return 0;
            }
        }
        cseq_fail_track(ctx, track, "cseq-varlen-overflow");
        return -1;
    }
    *value = result;
    return 0;
}

static int get_track_event(CSeqCtx* ctx, uint32_t track, ALEvent* event) {
    ALCSeq* seq = ctx->seq;
    memset(event, 0, sizeof(*event));
    uint8_t status = 0;
    if (track_byte(ctx, track, &status) != 0) {
        event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
        return -1;
    }
    if (status == AL_MIDI_Meta) {
        uint8_t type = 0;
        if (track_byte(ctx, track, &type) != 0) {
            event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
            return -1;
        }
        if (type == AL_MIDI_META_TEMPO) {
            uint8_t b1 = 0, b2 = 0, b3 = 0;
            if (track_byte(ctx, track, &b1) != 0 ||
                track_byte(ctx, track, &b2) != 0 ||
                track_byte(ctx, track, &b3) != 0) {
                event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                return -1;
            }
            event->type = AL_TEMPO_EVT;
            event->msg.tempo.status = status;
            event->msg.tempo.type = type;
            event->msg.tempo.len = 3;
            event->msg.tempo.byte1 = b1;
            event->msg.tempo.byte2 = b2;
            event->msg.tempo.byte3 = b3;
            seq->lastStatus[track] = 0;
            return 0;
        }
        if (type == AL_MIDI_META_EOT) {
            seq->validTracks &= ~(1u << track);
            event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
            event->msg.end.status = status;
            event->msg.end.type = type;
            seq->lastStatus[track] = 0;
            return 0;
        }
        if (type == AL_CMIDI_LOOPSTART_CODE) {
            uint8_t discard = 0;
            if (track_byte(ctx, track, &discard) != 0 ||
                track_byte(ctx, track, &discard) != 0) {
                event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                return -1;
            }
            seq->lastStatus[track] = 0;
            event->type = AL_CSP_LOOPSTART;
            return 0;
        }
        if (type == AL_CMIDI_LOOPEND_CODE) {
            uint8_t loop_ct = 0, cur_lp = 0;
            if (track_byte(ctx, track, &loop_ct) != 0 ||
                track_byte(ctx, track, &cur_lp) != 0) {
                event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                return -1;
            }
            const uintptr_t begin = (uintptr_t)ctx->base;
            const uintptr_t end = begin + ctx->len;
            uintptr_t p = (uintptr_t)seq->curLoc[track];
            if (p < begin || p > end) {
                cseq_fail_track(ctx, track, "cseq-loopend-bounds");
                event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                return -1;
            }
            uint8_t* count_ptr = (uint8_t*)(p - 1);
            if (cur_lp == 0) {
                *count_ptr = loop_ct;
                if (p + 4 > end) {
                    cseq_fail_track(ctx, track, "cseq-loopend-bounds");
                    event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                    return -1;
                }
                seq->curLoc[track] = (u8*)(p + 4);
            } else {
                if (cur_lp != 0xFFu) {
                    *count_ptr = (uint8_t)(cur_lp - 1);
                }
                if (p + 4 > end) {
                    cseq_fail_track(ctx, track, "cseq-loopend-bounds");
                    event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                    return -1;
                }
                const uint32_t rel =
                    ((uint32_t)*(const uint8_t*)(p + 0) << 24) |
                    ((uint32_t)*(const uint8_t*)(p + 1) << 16) |
                    ((uint32_t)*(const uint8_t*)(p + 2) << 8) |
                    (uint32_t)*(const uint8_t*)(p + 3);
                const uintptr_t after = p + 4;
                const uintptr_t data_begin = begin + 68u;
                if ((uintptr_t)rel > after - data_begin) {
                    cseq_fail_track(ctx, track, "cseq-loopend-target");
                    event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                    return -1;
                }
                const uintptr_t target = after - rel;
                if (target < data_begin || target > end) {
                    cseq_fail_track(ctx, track, "cseq-loopend-target");
                    event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                    return -1;
                }
                seq->curLoc[track] = (u8*)target;
            }
            seq->lastStatus[track] = 0;
            event->type = AL_CSP_LOOPEND;
            return 0;
        }
        cseq_fail_track(ctx, track, "cseq-meta-unknown");
        event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
        return -1;
    }

    event->type = AL_SEQ_MIDI_EVT;
    uint8_t byte1 = 0;
    if (status & 0x80u) {
        if (track_byte(ctx, track, &byte1) != 0) {
            event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
            return -1;
        }
        event->msg.midi.status = status;
        event->msg.midi.byte1 = byte1;
        seq->lastStatus[track] = status;
    } else {
        if (seq->lastStatus[track] == 0) {
            cseq_fail_track(ctx, track, "cseq-zero-status");
            event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
            return -1;
        }
        event->msg.midi.status = seq->lastStatus[track];
        event->msg.midi.byte1 = status;
    }
    const uint8_t kind = event->msg.midi.status & 0xF0u;
    if (kind != AL_MIDI_ProgramChange && kind != AL_MIDI_ChannelPressure) {
        uint8_t byte2 = 0;
        if (track_byte(ctx, track, &byte2) != 0) {
            event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
            return -1;
        }
        event->msg.midi.byte2 = byte2;
        if (kind == AL_MIDI_NoteOn) {
            uint32_t duration = 0;
            if (read_varlen(ctx, track, &duration) != 0) {
                event->type = seq->validTracks ? AL_TRACK_END : AL_SEQ_END_EVT;
                return -1;
            }
            event->msg.midi.duration = duration;
        }
    } else {
        event->msg.midi.byte2 = 0;
    }
    return 0;
}

static int cseq_init_locked(ALCSeq* seq, u8* ptr, uint32_t len,
                            int silent_fail) {
    if (seq == NULL || ptr == NULL) {
        if (!silent_fail) {
            sssv_audio_fail("cseq-null");
        }
        return -1;
    }
    memset(seq, 0, sizeof(*seq));
    if (len < 68u) {
        if (!silent_fail) {
            sssv_audio_fail("cseq-buffer-unknown");
        }
        return -1;
    }
    CSeqCtx ctx;
    ctx.seq = seq;
    ctx.base = ptr;
    ctx.len = len;
    ctx.silent_fail = silent_fail;
    seq->base = (ALCMidiHdr*)ptr;
    const uint32_t be_division =
        ((uint32_t)ptr[64] << 24) | ((uint32_t)ptr[65] << 16) |
        ((uint32_t)ptr[66] << 8) | (uint32_t)ptr[67];
    uint32_t host_stored = 0;
    memcpy(&host_stored, ptr + 64, sizeof(host_stored));
    uint32_t division = 0;
    if (be_division != 0 && be_division <= 0xFFFFu) {
        division = be_division;
        /* Store host-order division so seq->base->division reads correctly. */
        memcpy(ptr + 64, &division, sizeof(division));
    } else if (host_stored != 0 && host_stored <= 0xFFFFu) {
        /* Already converted by an earlier alCSeqNew on the same buffer. */
        division = host_stored;
    } else {
        if (!silent_fail) {
            sssv_audio_fail("cseq-division");
        }
        return -1;
    }
    seq->qnpt = 1.0f / (f32)division;
    seq->validTracks = 0;
    seq->lastTicks = 0;
    seq->lastDeltaTicks = 0;
    seq->deltaFlag = 0; /* retained ABI field; relative deltas need no flag */
    for (uint32_t i = 0; i < 16u; ++i) {
        seq->lastStatus[i] = 0;
        seq->curBUPtr[i] = NULL;
        seq->curBULen[i] = 0;
        const uint32_t off =
            ((uint32_t)ptr[i * 4u + 0] << 24) |
            ((uint32_t)ptr[i * 4u + 1] << 16) |
            ((uint32_t)ptr[i * 4u + 2] << 8) |
            (uint32_t)ptr[i * 4u + 3];
        if (off == 0) {
            seq->curLoc[i] = NULL;
            continue;
        }
        if (off < 68u || off >= len) {
            cseq_fail_track(&ctx, i, "cseq-track-offset");
            seq->curLoc[i] = NULL;
            continue;
        }
        seq->validTracks |= (1u << i);
        seq->curLoc[i] = ptr + off;
        uint32_t delta = 0;
        if (read_varlen(&ctx, i, &delta) != 0) {
            seq->curLoc[i] = NULL;
            continue;
        }
        seq->evtDeltaTicks[i] = delta;
    }
    return 0;
}

void alCSeqNew(ALCSeq* seq, u8* ptr) {
    sssv_al_lock();
    if (seq == NULL || ptr == NULL) {
        sssv_audio_fail("cseq-null");
        sssv_al_unlock();
        return;
    }
    const uint32_t len = cseq_buffer_size(ptr);
    (void)cseq_init_locked(seq, ptr, len, 0);
    sssv_al_unlock();
}

static char cseq_next_delta_locked(ALCSeq* seq, s32* pDeltaTicks) {
    if (seq == NULL || pDeltaTicks == NULL || seq->validTracks == 0) {
        return 0;
    }
    uint32_t first_time = 0xFFFFFFFFu;
    int found = 0;
    for (uint32_t i = 0; i < 16u; ++i) {
        if ((seq->validTracks & (1u << i)) == 0) {
            continue;
        }
        if (!found || seq->evtDeltaTicks[i] < first_time) {
            first_time = seq->evtDeltaTicks[i];
            found = 1;
        }
    }
    if (!found) {
        return 0;
    }
    *pDeltaTicks = (s32)first_time;
    return 1;
}

char sssv_al_cseq_next_delta(ALCSeq* seq, s32* pDeltaTicks) {
    sssv_al_lock();
    const char ok = cseq_next_delta_locked(seq, pDeltaTicks);
    sssv_al_unlock();
    return ok;
}

static void cseq_next_event_locked(ALCSeq* seq, ALEvent* evt, uint32_t len,
                                   int silent_fail) {
    if (seq == NULL || evt == NULL) {
        return;
    }
    memset(evt, 0, sizeof(*evt));
    if (seq->validTracks == 0) {
        evt->type = AL_SEQ_END_EVT;
        return;
    }
    if (len < 68u) {
        sssv_audio_fail("cseq-buffer-unknown");
        evt->type = AL_SEQ_END_EVT;
        seq->validTracks = 0;
        return;
    }
    CSeqCtx ctx;
    ctx.seq = seq;
    ctx.base = (const uint8_t*)seq->base;
    ctx.len = len;
    ctx.silent_fail = silent_fail;
    uint32_t first_time = 0xFFFFFFFFu;
    uint32_t first_track = 0;
    int found = 0;
    for (uint32_t i = 0; i < 16u; ++i) {
        if ((seq->validTracks & (1u << i)) == 0) {
            continue;
        }
        if (!found || seq->evtDeltaTicks[i] < first_time) {
            first_time = seq->evtDeltaTicks[i];
            first_track = i;
            found = 1;
        }
    }
    if (!found) {
        evt->type = AL_SEQ_END_EVT;
        return;
    }
    /* Advance sequence time: every pending per-track delta is relative to the
       current sequence time, so subtract this event's elapsed ticks. */
    for (uint32_t i = 0; i < 16u; ++i) {
        if ((seq->validTracks & (1u << i)) == 0) {
            continue;
        }
        if (seq->evtDeltaTicks[i] >= first_time) {
            seq->evtDeltaTicks[i] -= first_time;
        } else {
            seq->evtDeltaTicks[i] = 0;
        }
    }
    get_track_event(&ctx, first_track, evt);
    evt->msg.midi.ticks = (s32)first_time;
    seq->lastTicks += first_time;
    seq->lastDeltaTicks = first_time;
    if (evt->type != AL_TRACK_END && evt->type != AL_SEQ_END_EVT) {
        uint32_t next_delta = 0;
        if ((seq->validTracks & (1u << first_track)) != 0 &&
            read_varlen(&ctx, first_track, &next_delta) == 0) {
            /* The delta after this event is relative to the new sequence
               time, not to the previously stored delta. */
            seq->evtDeltaTicks[first_track] = next_delta;
        } else if (seq->validTracks & (1u << first_track)) {
            cseq_fail_track(&ctx, first_track, "cseq-next-delta");
        }
    } else if (seq->validTracks & (1u << first_track)) {
        /* Defensive: a terminal event must retire the track. */
        seq->validTracks &= ~(1u << first_track);
    }
}

void alCSeqNextEvent(ALCSeq* seq, ALEvent* evt) {
    sssv_al_lock();
    if (seq == NULL || evt == NULL) {
        sssv_al_unlock();
        return;
    }
    const uint32_t len = cseq_buffer_size((const uint8_t*)seq->base);
    cseq_next_event_locked(seq, evt, len, 0);
    sssv_al_unlock();
}

s32 alCSeqGetTicks(ALCSeq* seq) {
    if (seq == NULL) {
        return 0;
    }
    sssv_al_lock();
    const s32 ticks = (s32)seq->lastTicks;
    sssv_al_unlock();
    return ticks;
}

f32 alCSeqTicksToSec(ALCSeq* seq, s32 ticks, u32 tempo) {
    if (seq == NULL || ticks <= 0 || tempo == 0 || !(seq->qnpt > 0.0f)) {
        return 0.0f;
    }
    const double seconds =
        (double)ticks * (double)seq->qnpt * (double)tempo / 1000000.0;
    if (seconds > 3.402823466e38) {
        return 3.402823466e38f;
    }
    return (f32)seconds;
}

u32 alCSeqSecToTicks(ALCSeq* seq, f32 sec, u32 tempo) {
    if (seq == NULL || !(sec > 0.0f) || tempo == 0 || !(seq->qnpt > 0.0f)) {
        return 0;
    }
    const double denom = (double)tempo * (double)seq->qnpt;
    if (!(denom > 0.0)) {
        return 0;
    }
    const double value = (double)sec * 1000000.0 / denom;
    if (value >= 4294967295.0) {
        return 0xFFFFFFFFu;
    }
    if (value <= 0.0) {
        return 0;
    }
    return (u32)(value + 0.5);
}

void alCSeqNewMarker(ALCSeq* seq, ALCSeqMarker* m, u32 ticks) {
    sssv_al_lock();
    if (seq == NULL || m == NULL) {
        sssv_al_unlock();
        return;
    }
    memset(m, 0, sizeof(*m));
    const uint8_t* base = (const uint8_t*)seq->base;
    const uint32_t len = base != NULL ? cseq_buffer_size(base) : 0;
    if (base == NULL || len < 68u) {
        sssv_al_unlock();
        return;
    }
    /* Work on a private copy so marker construction never disturbs the live
       sequence's loop counters or running state. */
    uint8_t* copy = (uint8_t*)malloc(len);
    if (copy == NULL) {
        sssv_audio_fail("cseq-marker-alloc");
        sssv_al_unlock();
        return;
    }
    memcpy(copy, base, len);
    ALCSeq view;
    memset(&view, 0, sizeof(view));
    if (cseq_init_locked(&view, copy, len, 1) != 0) {
        free(copy);
        sssv_al_unlock();
        return;
    }
    uint64_t elapsed = 0;
    const uint64_t target = (uint64_t)(uint32_t)ticks;
    uint32_t guard = 0;
    int ok = 1;
    for (;;) {
        s32 dt = 0;
        if (!cseq_next_delta_locked(&view, &dt)) {
            break;
        }
        const uint64_t step = dt < 0 ? 0ULL : (uint64_t)(uint32_t)dt;
        if (elapsed + step >= target) {
            break;
        }
        ALEvent evt;
        cseq_next_event_locked(&view, &evt, len, 1);
        const uint64_t before = elapsed;
        elapsed += step;
        if (++guard > 262144u) {
            ok = 0;
            break;
        }
        if (elapsed == before && view.validTracks == 0) {
            break;
        }
    }
    if (ok) {
        const uint64_t remaining64 = target > elapsed ? target - elapsed : 0;
        const uint32_t remaining = remaining64 > 0xFFFFFFFFULL
            ? 0xFFFFFFFFu : (uint32_t)remaining64;
        m->validTracks = view.validTracks;
        const uint64_t total = (uint64_t)view.lastTicks + remaining64;
        m->lastTicks = (s32)(total > 0x7FFFFFFFULL ? 0x7FFFFFFF : total);
        m->lastDeltaTicks = (u32)remaining;
        for (int i = 0; i < 16; ++i) {
            m->curLoc[i] = NULL;
            m->curBUPtr[i] = NULL;
            if (view.curLoc[i] != NULL && view.curLoc[i] >= copy &&
                view.curLoc[i] <= copy + len) {
                m->curLoc[i] = (u8*)base + (view.curLoc[i] - copy);
            }
            if (view.curBUPtr[i] != NULL && view.curBUPtr[i] >= copy &&
                view.curBUPtr[i] <= copy + len) {
                m->curBUPtr[i] = (u8*)base + (view.curBUPtr[i] - copy);
            }
            m->curBULen[i] = view.curBULen[i];
            m->lastStatus[i] = view.lastStatus[i];
            m->evtDeltaTicks[i] = view.evtDeltaTicks[i];
            if ((m->validTracks & (1u << i)) != 0 &&
                m->evtDeltaTicks[i] >= remaining) {
                m->evtDeltaTicks[i] -= remaining;
            }
        }
    }
    free(copy);
    sssv_al_unlock();
}

void alCSeqGetLoc(ALCSeq* seq, ALCSeqMarker* marker) {
    sssv_al_lock();
    if (seq == NULL || marker == NULL) {
        sssv_al_unlock();
        return;
    }
    marker->validTracks = seq->validTracks;
    marker->lastTicks = (s32)seq->lastTicks;
    marker->lastDeltaTicks = seq->lastDeltaTicks;
    for (int i = 0; i < 16; ++i) {
        marker->curLoc[i] = seq->curLoc[i];
        marker->curBUPtr[i] = seq->curBUPtr[i];
        marker->curBULen[i] = seq->curBULen[i];
        marker->lastStatus[i] = seq->lastStatus[i];
        marker->evtDeltaTicks[i] = seq->evtDeltaTicks[i];
    }
    sssv_al_unlock();
}

void alCSeqSetLoc(ALCSeq* seq, ALCSeqMarker* marker) {
    sssv_al_lock();
    if (seq == NULL || marker == NULL) {
        sssv_al_unlock();
        return;
    }
    seq->validTracks = marker->validTracks;
    seq->lastTicks = (u32)marker->lastTicks;
    seq->lastDeltaTicks = marker->lastDeltaTicks;
    /* deltaFlag is retained in the public ALCSeq ABI but unused: per-track
       evtDeltaTicks are relative to lastTicks and updated on every event. */
    seq->deltaFlag = 0;
    for (int i = 0; i < 16; ++i) {
        seq->curLoc[i] = marker->curLoc[i];
        seq->curBUPtr[i] = marker->curBUPtr[i];
        seq->curBULen[i] = marker->curBULen[i];
        seq->lastStatus[i] = marker->lastStatus[i];
        seq->evtDeltaTicks[i] = marker->evtDeltaTicks[i];
    }
    sssv_al_unlock();
}
