/*
 * SPDX-License-Identifier: MIT
 *
 * SSSV-NX game-side music bridge for the native ALCSPlayer.
 *
 * This adapter reproduces the externally observable audiomgr.c music-track
 * handshake, per-frame note-on pulses and 64-step beat phase for the game,
 * while keeping the core sequence player free of game globals.
 */
#include <stdint.h>
#include <string.h>

#include "audio_al_internal.h"

/* Game-visible globals owned by this module (declared in variables.us.h).
   gPreviousMusicBeatPhase is game-owned state (overlay2_6D9AF0 copies
   gMusicBeatPhase into it); the audio bridge defines its ABI storage in fallback
   and keeps it untouched here. */
s16 gMusicBeatPhase = 0;
s16 gPreviousMusicBeatPhase = 0;

/* audiomgr.c symbols (game source, CC0). The game allocates one ALCSPlayer
   slot (`D_802863C8[1]`) and uses slot 0 for the single music track. */
extern s16 D_801546E0;
extern s8 D_80155164[2];
extern s8 D_80155168[2];
extern u8 gMusicChannel1NoteOn;
extern u8 gMusicChannels3PlusNoteOn;
extern void func_801326A8(s8 src, s8 dest);
extern void func_80132C48(s8 idx);
extern s32 get_seqp_state(s8 idx);

static double g_beat_accum;
static uint32_t g_last_scale = 2048u;

static uint32_t bridge_tempo_scale(void* ctx) {
    (void)ctx;
    const s16 raw = D_801546E0;
    if (raw <= 0) {
        return 2048u;
    }
    g_last_scale = (uint32_t)raw > 65536u ? 65536u : (uint32_t)raw;
    return g_last_scale;
}

static void bridge_note_on(void* ctx, uint8_t channel, uint8_t key,
                           uint8_t velocity) {
    (void)ctx;
    (void)key;
    (void)velocity;
    if (channel == 1u) {
        gMusicChannel1NoteOn = 1;
    } else if (channel >= 3u) {
        gMusicChannels3PlusNoteOn = 1;
    }
}

static void bridge_service(void* ctx, ALCSPlayer* seqp, uint32_t elapsed_us) {
    (void)ctx;
    if (seqp == NULL) {
        return;
    }
    /* Track-request handshake: stop the active slot first (game helper clears
       D_80155168), then wait for AL_STOPPED before starting the requested
       track (1-based track id maps to sequence index track-1). */
    if (D_80155164[0] != (s8)-1) {
        if (D_80155168[0] != 0) {
            func_80132C48(0);
        } else if (get_seqp_state(0) == AL_STOPPED) {
            const s32 requested = (s32)D_80155164[0];
            const s32 seq_count = (s32)g_al.metrics.sequences;
            if (requested >= 1 && seq_count > 0 && requested <= seq_count) {
                func_801326A8((s8)(requested - 1), 0);
            }
            D_80155164[0] = (s8)-1;
        }
    }

    /* Observed beat phase: 64 steps per quarter note, paced by the sequence's
       effective microsecond-per-tick and the host refresh tempo scale, only
       while the game marks the music slot active. */
    if (D_80155168[0] != 0 && elapsed_us > 0 && seqp->target != NULL &&
        seqp->target->qnpt > 0.0f && seqp->uspt > 0) {
        const double step = (double)elapsed_us * 64.0 *
                            (double)seqp->target->qnpt /
                            (double)seqp->uspt;
        if (step > 0.0 && step < 1000000.0) {
            g_beat_accum += step;
            if (g_beat_accum >= 4294967296.0) {
                g_beat_accum -= 4294967296.0;
            }
            const s32 phase = (s32)((int64_t)g_beat_accum & 0x3FL);
            gMusicBeatPhase = (s16)phase;
        }
    }
}

void sssv_al_music_bridge_install(void) {
    SssvAlCspHostOps ops;
    memset(&ops, 0, sizeof(ops));
    ops.tempo_scale_q12 = bridge_tempo_scale;
    ops.service = bridge_service;
    ops.note_on = bridge_note_on;
    g_beat_accum = 0.0;
    g_last_scale = 2048u;
    sssv_al_csp_set_host_ops(&ops, NULL);
}
