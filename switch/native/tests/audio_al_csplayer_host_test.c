/*
 * Host regression for the independently implemented native ALCSPlayer.
 *
 * Synthetic, independently authored banks/sequences only; no ROM data and no
 * pinned/SGI audio implementation or headers. Covers creation, playback,
 * multi-channel/program/controller timing, envelopes/sustain/loops, stop and
 * replacement, exhaustion/malformed/zero-progress guards, long-run timing,
 * game-visible music flags/beat/track handshake and ABI layout assertions.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "sssvnx_al_audio.h"
#include "sssvnx_audio_hooks.h"
#include "audio_mixer.h"
#include "audio_al_internal.h"

/* ---- game-side symbols used by audio_al_music_bridge.c ------------------ */
s16 D_801546E0 = 2048;
s32 D_80155160 = 0;
s8 D_80155164[2] = { -1, 0 };
s8 D_80155168[2] = { 0, 0 };
s8 D_80155170 = -1;
s8 D_80155174 = 0;
u8 D_80286458 = 0;
u8 gMusicChannel1NoteOn = 0;
u8 gMusicChannels3PlusNoteOn = 0;
ALSeqPlayer* D_802863C8[1];
ALCSeq* D_802863CC[1];
extern s16 gMusicBeatPhase;
extern s16 gPreviousMusicBeatPhase;

static int g_bridge_326a8_calls;
static int g_bridge_326a8_src;
static int g_bridge_326a8_dest;
static int g_bridge_32c48_calls;
static int g_bridge_32c48_idx;
void func_801326A8(s8 src, s8 dest) {
    ++g_bridge_326a8_calls;
    g_bridge_326a8_src = src;
    g_bridge_326a8_dest = dest;
    D_80155168[dest & 1] = 1;
}
void func_80132C48(s8 idx) {
    ++g_bridge_32c48_calls;
    g_bridge_32c48_idx = idx;
    D_80155168[idx & 1] = 0;
}
static ALCSPlayer* g_state_probe_player;
s32 get_seqp_state(s8 idx) {
    (void)idx;
    return g_state_probe_player != NULL ? g_state_probe_player->state : 0;
}

/* Compile-time ABI / type guarantees (LP64 project ABI). */
_Static_assert(sizeof(gMusicChannel1NoteOn) == 1, "note flag is u8");
_Static_assert(sizeof(gMusicChannels3PlusNoteOn) == 1, "note flag is u8");
_Static_assert(sizeof(gMusicBeatPhase) == 2, "beat phase is s16");
_Static_assert(sizeof(ALMicroTime) == 4, "ALMicroTime 32-bit");
_Static_assert(sizeof(ALVoice) == 48, "ALVoice layout");
_Static_assert(sizeof(ALVoiceState) == 88, "ALVoiceState layout");
_Static_assert(sizeof(ALChanState) == 24, "ALChanState layout");
_Static_assert(sizeof(ALCMidiHdr) == 68, "compact MIDI header layout");
_Static_assert(sizeof(ALSeqpConfig) == 48, "ALSeqpConfig layout");
_Static_assert(offsetof(ALCSPlayer, node) == 0, "ALPlayer must be first");
_Static_assert(offsetof(ALCSPlayer, state) ==
               offsetof(ALSeqPlayer, state), "shared state prefix");
_Static_assert(offsetof(ALCSPlayer, evtq) ==
               offsetof(ALSeqPlayer, evtq), "shared evtq prefix");
_Static_assert(offsetof(ALCSPlayer, stopOsc) ==
               offsetof(ALSeqPlayer, stopOsc), "shared osc prefix");
_Static_assert(sizeof(ALCSPlayer) ==
               offsetof(ALCSPlayer, stopOsc) + sizeof(ALOscStop),
               "ALCSPlayer ends at stopOsc");
_Static_assert(sizeof(Acmd) == 8, "Acmd command size");

/* ---- checks -------------------------------------------------------------- */
static int g_checks;
static int g_failures;
static void expect_int(const char* label, int64_t got, int64_t want) {
    ++g_checks;
    if (got != want) {
        ++g_failures;
        printf("FAIL %s got=%lld want=%lld\n", label, (long long)got,
               (long long)want);
    }
}
static void expect_true(const char* label, int cond) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL %s\n", label);
    }
}
static void expect_near(const char* label, double got, double want,
                        double tol) {
    ++g_checks;
    double d = got - want;
    if (d < 0) d = -d;
    if (d > tol) {
        ++g_failures;
        printf("FAIL %s got=%.3f want=%.3f tol=%.3f\n", label, got, want, tol);
    }
}

/* ---- synthetic ROM + bank ------------------------------------------------ */
#define TBASE 0x10000u
#define SAMPLE_REL_BASE 0x2000u
#define BANK_RAW_SIZE 0x230u
static uint8_t g_rom[0x40000];
static uint8_t g_bank_raw[BANK_RAW_SIZE];

static void put_be16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void build_rom_samples(void) {
    memset(g_rom, 0, sizeof(g_rom));
    for (uint32_t inst = 0; inst < 4u; ++inst) {
        const uint32_t off = TBASE + SAMPLE_REL_BASE + inst * 0x100u;
        const int16_t amp = inst == 1 ? 2000 : 1000;
        for (int i = 0; i < 16; ++i) {
            put_be16(g_rom + off + (uint32_t)i * 2u,
                     (uint16_t)((i & 1) ? -amp : amp));
        }
    }
}

/* Four-program bank:
 *   0: sustain envelope, center, amplitude 1000
 *   1: sustain envelope, right, amplitude 2000
 *   2: 100 ms decay to silence
 *   3: 10 ms attack / sustain / 20 ms release
 */
static void build_bank(void) {
    memset(g_bank_raw, 0, sizeof(g_bank_raw));
    uint8_t* b = g_bank_raw;
    put_be16(b + 0, 0x4231);
    put_be16(b + 2, 1);
    put_be32(b + 4, 0x10);
    put_be16(b + 0x10, 4);
    b[0x12] = 0; b[0x13] = 0;
    put_be32(b + 0x14, 44100);
    put_be32(b + 0x18, 0);
    for (int i = 0; i < 4; ++i) {
        put_be32(b + 0x1C + i * 4, (uint32_t)(0x30 + i * 0x70));
    }
    for (int i = 0; i < 4; ++i) {
        const uint32_t base = 0x30u + (uint32_t)i * 0x70u;
        uint8_t* in = b + base;
        in[0] = 127; in[1] = (uint8_t)(i == 1 ? 127 : 64); in[2] = 5; in[3] = 0;
        put_be16(in + 12, 200);
        put_be16(in + 14, 1);
        put_be32(in + 16, base + 0x20);
        uint8_t* snd = b + base + 0x20;
        put_be32(snd + 0, base + 0x30);
        put_be32(snd + 4, base + 0x40);
        put_be32(snd + 8, base + 0x48);
        snd[12] = 64; snd[13] = 127; snd[14] = 0;
        uint8_t* env = b + base + 0x30;
        if (i == 2) {
            put_be32(env + 0, 0);
            put_be32(env + 4, 100000);
            put_be32(env + 8, 20000);
            env[12] = 127; env[13] = 0;
        } else if (i == 3) {
            put_be32(env + 0, 10000);
            put_be32(env + 4, (uint32_t)-1);
            put_be32(env + 8, 20000);
            env[12] = 127; env[13] = 64;
        } else {
            put_be32(env + 0, 0);
            put_be32(env + 4, (uint32_t)-1);
            put_be32(env + 8, 16000);
            env[12] = 127; env[13] = 127;
        }
        uint8_t* km = b + base + 0x40;
        km[0] = 0; km[1] = 127; km[2] = 0; km[3] = 127; km[4] = 60; km[5] = 0;
        uint8_t* wt = b + base + 0x48;
        put_be32(wt + 0, SAMPLE_REL_BASE + (uint32_t)i * 0x100u);
        put_be32(wt + 4, 32);
        wt[8] = 1; wt[9] = 0;
        put_be32(wt + 12, base + 0x5C);
        uint8_t* loop = b + base + 0x5C;
        put_be32(loop + 0, 0);
        put_be32(loop + 4, 8);
        put_be32(loop + 8, 0xFFFFFFFFu);
    }
}

/* ---- compact sequence builder ------------------------------------------- */
#define SB_TRACK_CAP 1024
typedef struct {
    uint8_t bytes[16][SB_TRACK_CAP];
    int len[16];
    int active;
    int loop_start[16];
    int has_loop[16];
    uint8_t seq_out[4096];
    uint32_t out_len;
} SeqBuilder;

static void sb_reset(SeqBuilder* sb) {
    memset(sb, 0, sizeof(*sb));
    sb->active = 0;
    for (int i = 0; i < 16; ++i) {
        sb->loop_start[i] = -1;
    }
}
static uint8_t* sb_track(SeqBuilder* sb, int t) {
    sb->active = t;
    return sb->bytes[t];
}
static void sb_put8(SeqBuilder* sb, uint8_t v) {
    if (sb->len[sb->active] < SB_TRACK_CAP) {
        sb->bytes[sb->active][sb->len[sb->active]++] = v;
    }
}
static void sb_vl(SeqBuilder* sb, uint32_t v) {
    if (v >= 0x80u) {
        if (v >= 0x4000u) {
            sb_put8(sb, (uint8_t)(0x80u | ((v >> 14) & 0x7Fu)));
            sb_put8(sb, (uint8_t)(0x80u | ((v >> 7) & 0x7Fu)));
            sb_put8(sb, (uint8_t)(v & 0x7Fu));
        } else {
            sb_put8(sb, (uint8_t)(0x80u | ((v >> 7) & 0x7Fu)));
            sb_put8(sb, (uint8_t)(v & 0x7Fu));
        }
    } else {
        sb_put8(sb, (uint8_t)v);
    }
}
static void sb_tempo(SeqBuilder* sb, uint32_t delta, uint32_t tempo_us) {
    sb_vl(sb, delta);
    sb_put8(sb, 0xFF); sb_put8(sb, 0x51);
    sb_put8(sb, (uint8_t)(tempo_us >> 16));
    sb_put8(sb, (uint8_t)(tempo_us >> 8));
    sb_put8(sb, (uint8_t)tempo_us);
}
static void sb_program(SeqBuilder* sb, uint32_t delta, uint8_t ch, uint8_t prog) {
    sb_vl(sb, delta);
    sb_put8(sb, (uint8_t)(0xC0 | (ch & 0x0Fu)));
    sb_put8(sb, prog);
}
static void sb_note(SeqBuilder* sb, uint32_t delta, uint8_t ch, uint8_t key,
                    uint8_t vel, uint32_t dur) {
    sb_vl(sb, delta);
    sb_put8(sb, (uint8_t)(0x90 | (ch & 0x0Fu)));
    sb_put8(sb, key); sb_put8(sb, vel);
    sb_vl(sb, dur);
}
static void sb_cc(SeqBuilder* sb, uint32_t delta, uint8_t ch, uint8_t ctrl,
                  uint8_t val) {
    sb_vl(sb, delta);
    sb_put8(sb, (uint8_t)(0xB0 | (ch & 0x0Fu)));
    sb_put8(sb, ctrl); sb_put8(sb, val);
}
static void sb_bend(SeqBuilder* sb, uint32_t delta, uint8_t ch, uint16_t val) {
    sb_vl(sb, delta);
    sb_put8(sb, (uint8_t)(0xE0 | (ch & 0x0Fu)));
    sb_put8(sb, (uint8_t)(val & 0x7Fu));
    sb_put8(sb, (uint8_t)((val >> 7) & 0x7Fu));
}
static void sb_loop_start(SeqBuilder* sb, uint32_t delta) {
    sb_vl(sb, delta);
    sb_put8(sb, 0xFF); sb_put8(sb, 0x2E);
    sb_put8(sb, 0x00); sb_put8(sb, 0x00);
    /* The loopend relative offset targets the next event's delta byte. */
    sb->loop_start[sb->active] = sb->len[sb->active];
    sb->has_loop[sb->active] = 1;
}
static void sb_loop_end(SeqBuilder* sb, uint32_t delta, uint8_t loop_ct,
                        uint8_t cur_lp) {
    sb_vl(sb, delta);
    sb_put8(sb, 0xFF); sb_put8(sb, 0x2D);
    sb_put8(sb, loop_ct); sb_put8(sb, cur_lp);
    const int rel_pos = sb->len[sb->active];
    const uint32_t rel = (uint32_t)(rel_pos + 4 -
                                    (sb->loop_start[sb->active] >= 0
                                         ? sb->loop_start[sb->active] : 0));
    put_be32(&sb->bytes[sb->active][rel_pos], rel);
    sb->len[sb->active] += 4;
}
static void sb_eot(SeqBuilder* sb, uint32_t delta) {
    sb_vl(sb, delta);
    sb_put8(sb, 0xFF); sb_put8(sb, 0x2F); sb_put8(sb, 0x00);
}
static uint32_t sb_finish(SeqBuilder* sb, uint32_t* out_len) {
    memset(sb->seq_out, 0, sizeof(sb->seq_out));
    uint32_t cursor = 68;
    for (int t = 0; t < 16; ++t) {
        if (sb->len[t] > 0) {
            put_be32(sb->seq_out + t * 4, cursor);
            if (cursor + (uint32_t)sb->len[t] > sizeof(sb->seq_out)) {
                return 0;
            }
            memcpy(sb->seq_out + cursor, sb->bytes[t], (size_t)sb->len[t]);
            cursor += (uint32_t)sb->len[t];
        }
    }
    put_be32(sb->seq_out + 64, 480);
    sb->out_len = cursor;
    *out_len = cursor;
    return cursor;
}

/* ---- rig ----------------------------------------------------------------- */
#define RIG_OUT_FRAMES 512
static int16_t g_out[RIG_OUT_FRAMES * 2];
static uint32_t g_out_token = 0x20000123u;
static void* resolve_token(uint32_t token) {
    return token == g_out_token ? (void*)g_out : NULL;
}

typedef struct {
    ALGlobals globals;
    ALHeap hp;
    uint8_t heap[65536];
    ALCSPlayer player;
    ALBankFile* bank_file;
    ALBank* bank;
    SeqBuilder sb;
    ALCSeq seq;
} Rig;

static Rig g_rig;
static long g_last_peak;
static long g_max_peak;
static int g_render_calls;

static void rig_reset(int pvoices, int max_voices, int max_events) {
    sssv_audio_runtime_reset();
    build_rom_samples();
    sssv_audio_runtime_set_rom(g_rom, sizeof(g_rom));
    sssv_audio_runtime_set_output_resolver(resolve_token);
    memset(&g_rig, 0, sizeof(g_rig));
    alHeapInit(&g_rig.hp, g_rig.heap, sizeof(g_rig.heap));
    ALSynConfig sc;
    memset(&sc, 0, sizeof(sc));
    sc.maxVVoices = 24;
    sc.maxPVoices = pvoices > 0 ? pvoices : 20;
    sc.maxUpdates = 180;
    sc.outputRate = 32000;
    sc.fxType = AL_FX_NONE;
    sc.heap = &g_rig.hp;
    alInit(&g_rig.globals, &sc);
    build_bank();
    uint8_t* fb = (uint8_t*)alHeapDBAlloc(NULL, 0, &g_rig.hp, 1,
                                          (s32)sizeof(g_bank_raw));
    expect_true("bank file allocation", fb != NULL);
    memcpy(fb, g_bank_raw, sizeof(g_bank_raw));
    alBnkfNew((ALBankFile*)fb, (u8*)(uintptr_t)TBASE);
    expect_int("bank parse clean", sssv_audio_failed(), 0);
    g_rig.bank_file = (ALBankFile*)fb;
    g_rig.bank = g_rig.bank_file->bankArray[0];
    ALSeqpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.maxVoices = max_voices > 0 ? max_voices : 12;
    cfg.maxEvents = max_events > 0 ? max_events : 64;
    cfg.maxChannels = 16;
    cfg.heap = &g_rig.hp;
    g_rig.player.node.clientData = NULL;
    alCSPNew(&g_rig.player, &cfg);
    g_state_probe_player = &g_rig.player;
    g_last_peak = 0; g_max_peak = 0; g_render_calls = 0;
}

static void rig_register_seq(SeqBuilder* sb) {
    uint32_t len = 0;
    sb_finish(sb, &len);
    sssv_audio_register_sequence(sb->seq_out, len);
    memset(&g_rig.seq, 0, sizeof(g_rig.seq));
    alCSeqNew(&g_rig.seq, sb->seq_out);
}

static void rig_start_seq(SeqBuilder* sb) {
    rig_register_seq(sb);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetSeq(&g_rig.player, &g_rig.seq);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPPlay(&g_rig.player);
}

static long render_frames(int frames) {
    Acmd cmds[8];
    s32 cmd_len = 0;
    long peak = 0;
    for (int f = 0; f < frames; ++f) {
        memset(g_out, 0, sizeof(g_out));
        cmd_len = 0;
        alAudioFrame(cmds, &cmd_len, (s16*)(uintptr_t)g_out_token,
                     RIG_OUT_FRAMES);
        if (cmd_len != 1) {
            expect_int("render cmd_len", cmd_len, 1);
        }
        for (int i = 0; i < RIG_OUT_FRAMES * 2; ++i) {
            long v = g_out[i] < 0 ? -g_out[i] : g_out[i];
            if (v > peak) peak = v;
        }
        ++g_render_calls;
    }
    g_last_peak = peak;
    if (peak > g_max_peak) g_max_peak = peak;
    return peak;
}

static SssvAudioRuntimeMetrics metrics(void) {
    SssvAudioRuntimeMetrics m;
    memset(&m, 0, sizeof(m));
    sssv_audio_get_runtime_metrics(&m);
    return m;
}

/* ---- tests --------------------------------------------------------------- */
static void test_init_and_repeated(void) {
    rig_reset(20, 12, 64);
    expect_int("init state stopped", alCSPGetState(&g_rig.player), AL_STOPPED);
    expect_int("init tempo default", alCSPGetTempo(&g_rig.player), 500000);
    /* Repeated initialization on the same object must detach the old node. */
    ALSeqpConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.maxVoices = 4; cfg.maxEvents = 16; cfg.maxChannels = 16;
    cfg.heap = &g_rig.hp;
    alCSPNew(&g_rig.player, &cfg);
    expect_int("reinit clean", sssv_audio_failed(), 0);
    expect_int("reinit state stopped", alCSPGetState(&g_rig.player),
               AL_STOPPED);
    /* Invalid configurations fail closed. */
    sssv_audio_runtime_reset();
    alCSPNew(NULL, &cfg);
    expect_int("new null player failed", sssv_audio_failed(), 1);
    rig_reset(8, 4, 32);
    ALSeqpConfig bad;
    memset(&bad, 0, sizeof(bad));
    bad.heap = &g_rig.hp;
    alCSPNew(&g_rig.player, &bad);
    expect_int("new invalid cfg failed", sssv_audio_failed(), 1);
    rig_reset(8, 4, 32);
    alCSPDelete(&g_rig.player);
    expect_int("delete clean", sssv_audio_failed(), 0);
}

static void test_single_note_and_timing(void) {
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_program(sb, 0, 0, 0);
    sb_note(sb, 0, 0, 60, 100, 48);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    long peak = render_frames(20);
    (void)peak;
    SssvAudioRuntimeMetrics m = metrics();
    expect_true("single note produced PCM", g_max_peak > 50);
    expect_int("single note started one voice", m.voices_started, 1);
    expect_int("single note freed", m.voices_freed, 1);
    expect_int("single note no failure", sssv_audio_failed(), 0);
    expect_int("single note ended stopped", alCSPGetState(&g_rig.player),
               AL_STOPPED);
}

static void test_chord_and_channels(void) {
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    /* Three simultaneous notes on track 0 same delta/tick. */
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_note(sb, 0, 0, 64, 100, 40);
    sb_note(sb, 0, 0, 67, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    SssvAudioRuntimeMetrics m = metrics();
    expect_int("chord voices", m.voices_started, 3);
    expect_true("chord active peak", m.voices_active_peak >= 3);
    expect_true("chord PCM", g_max_peak > 50);
    expect_int("chord no failure", sssv_audio_failed(), 0);

    /* Multiple channels, programs and the legacy silent channel index 10. */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_program(sb, 0, 0, 1);
    sb_program(sb, 0, 1, 0);
    sb_program(sb, 0, 2, 1);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_note(sb, 0, 1, 60, 100, 40);
    sb_note(sb, 0, 2, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    m = metrics();
    expect_int("multi-channel voices", m.voices_started, 3);
    expect_int("right program pan reaches right channel",
               (g_rig.player.chanState[0].pan), 127);
    expect_int("channel1 program pan center", g_rig.player.chanState[1].pan, 64);

    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 10, 60, 100, 40); /* legacy silent channel index */
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    m = metrics();
    expect_int("channel10 legacy silent", m.voices_started, 0);

    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 9, 60, 100, 40); /* legacy silent channel index */
    sb_note(sb, 0, 10, 60, 100, 40); /* legacy silent channel index */
    sb_note(sb, 0, 11, 60, 100, 40); /* legacy silent channel index */
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    m = metrics();
    expect_int("channels 9-11 legacy silent", m.voices_started, 0);

    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 12, 60, 100, 40); /* other high channels voice normally */
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    m = metrics();
    expect_int("channel12 voices", m.voices_started, 1);
}

static void test_same_timestamp_and_programs(void) {
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_cc(sb, 0, 0, AL_MIDI_VOLUME_CTRL, 0);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    expect_int("CC7 zero before same-tick note silences",
               (int)g_max_peak, 0);
    expect_int("CC7 zero note still allocated a voice",
               metrics().voices_started, 1);

    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_program(sb, 0, 0, 1);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    expect_true("program change same tick selects right sample",
                g_max_peak > 200);
    expect_int("program getter", alCSPGetChlProgram(&g_rig.player, 0), 1);

    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 20);
    sb_program(sb, 1, 0, 1);
    sb_note(sb, 0, 0, 60, 100, 20);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(10);
    SssvAudioRuntimeMetrics m = metrics();
    expect_int("program change affects later note", m.voices_started, 2);
    expect_int("live program change getter", alCSPGetChlProgram(&g_rig.player, 0), 1);
}

static void test_tempo_and_overrides(void) {
    for (int fast = 0; fast < 2; ++fast) {
        rig_reset(20, 12, 64);
        SeqBuilder* sb = &g_rig.sb;
        sb_reset(sb);
        sb_track(sb, 0);
        sb_tempo(sb, 0, fast ? 250000u : 500000u);
        /* Note scheduled 480 ticks after sequence start (1 quarter note). */
        sb_note(sb, 480, 0, 60, 100, 20);
        sb_eot(sb, 1000);
        rig_start_seq(sb);
        int frames = 0;
        for (; frames < 80; ++frames) {
            render_frames(1);
            if (metrics().voices_started > 0) {
                ++frames;
                break;
            }
        }
        if (fast) {
            expect_true("fast tempo onset ~0.25s", frames >= 14 && frames <= 22);
        } else {
            expect_true("normal tempo onset ~0.5s", frames >= 28 && frames <= 37);
        }
    }
    /* API tempo override wins over sequence tempo changers. */
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000u);
    sb_tempo(sb, 48, 500000u);
    sb_note(sb, 432, 0, 60, 100, 20);
    sb_eot(sb, 1000);
    rig_register_seq(sb);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetSeq(&g_rig.player, &g_rig.seq);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPSetTempo(&g_rig.player, 250000);
    expect_int("tempo override getter", alCSPGetTempo(&g_rig.player), 250000);
    alCSPPlay(&g_rig.player);
    int frames = 0;
    while (frames < 80 && metrics().voices_started == 0) {
        render_frames(1);
        ++frames;
    }
    expect_true("overridden tempo fast onset", frames >= 14 && frames <= 22);
    expect_int("tempo override survives meta", alCSPGetTempo(&g_rig.player),
               250000);
    expect_int("tempo sequence clean", sssv_audio_failed(), 0);
}

static void test_volume_pitch_pan_and_bend(void) {
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_cc(sb, 0, 0, AL_MIDI_VOLUME_CTRL, 127);
    sb_note(sb, 0, 0, 60, 100, 400);
    sb_cc(sb, 80, 0, AL_MIDI_VOLUME_CTRL, 32);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(4);
    long loud = g_max_peak;
    render_frames(8);
    long quiet = render_frames(4);
    expect_true("volume CC change audible", loud > 50);
    expect_true("volume CC change lowers output", quiet < loud);
    expect_int("volume change clean", sssv_audio_failed(), 0);

    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 400);
    sb_eot(sb, 100);
    rig_register_seq(sb);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetSeq(&g_rig.player, &g_rig.seq);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPPlay(&g_rig.player);
    render_frames(2);
    long base_peak = g_max_peak;
    alCSPSetVol(&g_rig.player, 0x4000);
    render_frames(4);
    long low_peak = render_frames(2);
    expect_true("alCSPSetVol changes active output", low_peak < base_peak);
    alCSPSetChlVol(&g_rig.player, 0, 127);
    alCSPSetChlPan(&g_rig.player, 0, AL_PAN_LEFT);
    render_frames(3);
    expect_int("pan setter getter", alCSPGetChlPan(&g_rig.player, 0),
               AL_PAN_LEFT);
    expect_int("fx setter getter", alCSPGetChlFXMix(&g_rig.player, 0), 0);
    alCSPSetChlFXMix(&g_rig.player, 0, 64);
    expect_int("fx update getter", alCSPGetChlFXMix(&g_rig.player, 0), 64);
    alCSPSetChlPriority(&g_rig.player, 0, 9);
    expect_int("priority getter", alCSPGetChlPriority(&g_rig.player, 0), 9);
    expect_int("volume/pitch path clean", sssv_audio_failed(), 0);

    /* Pitch bend changes playback rate (zero-crossing / sample transition). */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_bend(sb, 0, 0, 16383); /* up 2 semitones at bendRange 200 cents */
    sb_note(sb, 0, 0, 60, 100, 400);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(4);
    expect_true("pitch bend audible", g_max_peak > 50);
    expect_true("pitch bend raised active voice pitch",
                g_rig.player.vAllocHead != NULL &&
                g_rig.player.vAllocHead->pitch > 1.01f);
    expect_int("pitch bend clean", sssv_audio_failed(), 0);
}

static void test_duration_release_and_sustain(void) {
    /* Program 2 has a 100 ms decay to silence. */
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_program(sb, 0, 0, 2);
    sb_note(sb, 0, 0, 60, 100, 100);
    sb_eot(sb, 400);
    rig_start_seq(sb);
    render_frames(4);
    int64_t early = metrics().voices_started;
    render_frames(20);
    SssvAudioRuntimeMetrics m = metrics();
    expect_int("decay note started", early, 1);
    expect_true("decay note freed after release", m.voices_freed >= 1);

    /* decayTime == -1 holds the attack level (no unannounced decayVolume
       jump) even when attackVolume != decayVolume. */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_program(sb, 0, 0, 3);
    sb_note(sb, 0, 0, 60, 100, 1000);
    sb_eot(sb, 2000);
    rig_start_seq(sb);
    render_frames(2);
    expect_true("decay=-1 voice active", g_rig.player.vAllocHead != NULL);
    if (g_rig.player.vAllocHead != NULL) {
        expect_int("decay=-1 holds attack envGain",
                   g_rig.player.vAllocHead->envGain, 127);
        expect_int("decay=-1 reaches sustain phase",
                   g_rig.player.vAllocHead->envPhase, AL_PHASE_SUSTAIN);
    }
    expect_int("decay=-1 clean", sssv_audio_failed(), 0);

    /* Sustain pedal holds a note well past its own duration (~8 ms) until
       pedal-up (~125 ms); the 3-frame point (~48 ms) is while still held. */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_cc(sb, 0, 0, AL_MIDI_SUSTAIN_CTRL, 127);
    sb_note(sb, 0, 0, 60, 100, 8);
    sb_cc(sb, 120, 0, AL_MIDI_SUSTAIN_CTRL, 0);
    sb_eot(sb, 600);
    rig_start_seq(sb);
    render_frames(3);
    m = metrics();
    expect_int("sustain note started", m.voices_started, 1);
    expect_int("sustain note held while pedal down", m.voices_freed, 0);
    expect_true("sustain held voice active",
                g_rig.player.vAllocHead != NULL);
    render_frames(15);
    m = metrics();
    expect_true("sustain note freed after pedal up", m.voices_freed >= 1);
    expect_true("sustain alloc list empty after release",
                g_rig.player.vAllocHead == NULL);
    expect_int("sustain clean", sssv_audio_failed(), 0);

    /* Stopping a sequence while sustain is still down must release the held
       voice and reach AL_STOPPED (no pending pedal-up event remains). */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_cc(sb, 0, 0, AL_MIDI_SUSTAIN_CTRL, 127);
    sb_note(sb, 0, 0, 60, 100, 8);
    sb_eot(sb, 600);
    rig_start_seq(sb);
    render_frames(3);
    expect_true("stop-while-sustained active",
                g_rig.player.vAllocHead != NULL);
    alCSPStop(&g_rig.player);
    render_frames(8);
    m = metrics();
    expect_int("stop-while-sustained reaches stopped",
               alCSPGetState(&g_rig.player), AL_STOPPED);
    expect_true("stop-while-sustained frees voice", m.voices_freed >= 1);
    expect_true("stop-while-sustained no allocated voices",
                g_rig.player.vAllocHead == NULL);
    expect_int("stop-while-sustained clean", sssv_audio_failed(), 0);

    /* CC123 honors sustain; CC120 All Sound Off ignores sustain and stops. */
    rig_reset(20, 12, 64);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPSendMidi(&g_rig.player, 0, 0xB0, AL_MIDI_SUSTAIN_CTRL, 127);
    alCSPSendMidi(&g_rig.player, 0, 0x90, 60, 100);
    render_frames(2);
    expect_int("CC120 fixture note started", metrics().voices_started, 1);
    alCSPSendMidi(&g_rig.player, 0, 0x80, 60, 0);
    render_frames(1);
    expect_int("sustained note not freed on note-off",
               metrics().voices_freed, 0);
    alCSPSendMidi(&g_rig.player, 0, 0xB0, 123, 0);
    render_frames(2);
    expect_int("CC123 still sustained", metrics().voices_freed, 0);
    expect_true("CC123 voice list still active",
                g_rig.player.vAllocHead != NULL);
    alCSPSendMidi(&g_rig.player, 0, 0xB0, 120, 0);
    render_frames(2);
    expect_true("CC120 stops ignoring sustain", metrics().voices_freed >= 1);
    expect_true("CC120 voice list empty", g_rig.player.vAllocHead == NULL);
    expect_int("CC120/123 clean", sssv_audio_failed(), 0);

    /* Explicit MIDI note-off releases a held SendMidi note. */
    rig_reset(20, 12, 64);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPSendMidi(&g_rig.player, 0, 0x90, 60, 100);
    render_frames(2);
    m = metrics();
    expect_int("sendmidi note-on starts voice", m.voices_started, 1);
    alCSPSendMidi(&g_rig.player, 0, 0x80, 60, 0);
    render_frames(10);
    m = metrics();
    expect_true("sendmidi note-off frees voice", m.voices_freed >= 1);
    expect_int("sendmidi clean", sssv_audio_failed(), 0);
}

static void test_stolen_pvoice_releases_voice_state(void) {
    rig_reset(1, 2, 64);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPSetChlPriority(&g_rig.player, 1, 9);
    alCSPSendMidi(&g_rig.player, 0, 0x90, 60, 100);
    render_frames(1);
    SssvAudioRuntimeMetrics m = metrics();
    expect_int("steal fixture first note started", m.voices_started, 1);
    expect_int("steal fixture one pvoice", g_al_synth.pvoice_count, 1);
    /* Higher-priority second note steals the single synth pvoice while the
       player-side first voice-state entry remains allocated. */
    alCSPSendMidi(&g_rig.player, 0, 0x91, 62, 100);
    render_frames(1);
    m = metrics();
    expect_int("steal fixture second note started", m.voices_started, 2);
    expect_true("steal fixture synth stole pvoice", m.voices_stolen >= 1);
    /* Releasing the stolen note must clean up the player voice-state/free
       list even though vs->voice.pvoice was cleared by the synth steal. */
    alCSPSendMidi(&g_rig.player, 0, 0x80, 60, 0);
    render_frames(1);
    expect_true("stolen note state returned to player free list",
                g_rig.player.vFreeList != NULL);
    expect_int("steal cleanup no failure", sssv_audio_failed(), 0);
    alCSPSendMidi(&g_rig.player, 0, 0x80, 62, 0);
    render_frames(2);
    expect_int("steal cleanup remaining clean", sssv_audio_failed(), 0);
}

static void test_loops_stop_restart_replace(void) {
    /* Finite loop: loop count 2 -> three note starts. */
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_loop_start(sb, 0);
    sb_note(sb, 0, 0, 60, 100, 20);
    sb_loop_end(sb, 20, 2, 2);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(25);
    SssvAudioRuntimeMetrics m = metrics();
    expect_int("finite loop repeats count+1", m.voices_started, 3);
    expect_int("finite loop clean", sssv_audio_failed(), 0);

    /* Infinite loop: runs until stopped and ignores legacy channel after stop. */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_loop_start(sb, 0);
    sb_note(sb, 0, 0, 60, 100, 20);
    sb_loop_end(sb, 20, 0, 0xFF);
    rig_start_seq(sb);
    render_frames(20);
    expect_true("infinite loop plays repeatedly", metrics().voices_started >= 4);
    alCSPStop(&g_rig.player);
    render_frames(12);
    expect_int("stop reaches stopped", alCSPGetState(&g_rig.player), AL_STOPPED);
    int64_t after_stop = metrics().voices_started;
    render_frames(5);
    expect_int("stop halts sequence events", metrics().voices_started,
               after_stop);
    expect_int("stop clean", sssv_audio_failed(), 0);

    /* Restart from retained location: after stop, play does not replay past. */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_note(sb, 480, 0, 62, 100, 40);
    sb_eot(sb, 1000);
    rig_start_seq(sb);
    render_frames(5);
    alCSPStop(&g_rig.player);
    render_frames(5);
    expect_int("stop clean2", sssv_audio_failed(), 0);
    alCSPPlay(&g_rig.player);
    render_frames(40);
    expect_int("restart later note only", metrics().voices_started, 2);

    /* Sequence replacement while playing releases old voices and starts new. */
    rig_reset(20, 12, 64);
    SeqBuilder* a = (SeqBuilder*)malloc(sizeof(SeqBuilder));
    SeqBuilder* b = (SeqBuilder*)malloc(sizeof(SeqBuilder));
    expect_true("seq builder alloc", a != NULL && b != NULL);
    sb_reset(a);
    sb_track(a, 0); sb_tempo(a, 0, 500000);
    sb_note(a, 0, 0, 60, 100, 3000);
    sb_eot(a, 100);
    sb_reset(b);
    sb_track(b, 0); sb_tempo(b, 0, 500000);
    sb_note(b, 0, 0, 67, 100, 400);
    sb_eot(b, 1000);
    uint32_t len_a = 0, len_b = 0;
    sb_finish(a, &len_a); sb_finish(b, &len_b);
    sssv_audio_register_sequence(a->seq_out, len_a);
    sssv_audio_register_sequence(b->seq_out, len_b);
    static ALCSeq seq_a, seq_b;
    memset(&seq_a, 0, sizeof(seq_a)); memset(&seq_b, 0, sizeof(seq_b));
    alCSeqNew(&seq_a, a->seq_out);
    alCSeqNew(&seq_b, b->seq_out);
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetSeq(&g_rig.player, &seq_a);
    alCSPSetVol(&g_rig.player, 0x7FFF);
    alCSPPlay(&g_rig.player);
    render_frames(3);
    expect_int("replace old started", metrics().voices_started, 1);
    alCSPSetSeq(&g_rig.player, &seq_b);
    render_frames(4);
    expect_int("replace new sequence playing",
               alCSPGetState(&g_rig.player), AL_PLAYING);
    expect_true("replace started new note", metrics().voices_started >= 2);
    expect_true("replace freed old voice", metrics().voices_freed >= 1);
    expect_true("replace active voice is new key",
                g_rig.player.vAllocHead != NULL &&
                g_rig.player.vAllocHead->key == 67);
    expect_true("replace get seq", alCSPGetSeq(&g_rig.player) == &seq_b);
    expect_int("replace clean", sssv_audio_failed(), 0);
    free(a); free(b);
}

static void test_exhaustion_and_malformed(void) {
    /* Player voice-state exhaustion: maxVoices=2 with a four-note chord. */
    rig_reset(4, 2, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_note(sb, 0, 1, 62, 100, 40);
    sb_note(sb, 0, 2, 64, 100, 40);
    sb_note(sb, 0, 3, 67, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(8);
    SssvAudioRuntimeMetrics m = metrics();
    expect_true("voice limit bounds starts", m.voices_started <= 2 &&
                m.voices_started >= 1);
    expect_int("voice exhaustion clean", sssv_audio_failed(), 0);
    render_frames(15);
    expect_true("voice exhaustion recovers/frees", metrics().voices_freed >= 1);

    /* Event queue exhaustion: tiny runtime queue fails closed and bounded. */
    rig_reset(4, 4, 2);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(4);
    expect_true("queue exhaustion recorded failure", sssv_audio_failed() != 0);
    expect_int("queue exhaustion reason", sssv_audio_failure_reason()[0] != 0, 1);

    /* Malformed sequence bounds fail closed and do not start voices. */
    rig_reset(8, 4, 32);
    static uint8_t bad[68];
    memset(bad, 0, sizeof(bad));
    put_be32(bad + 64, 0); /* illegal division */
    sssv_audio_register_sequence(bad, sizeof(bad));
    static ALCSeq bseq;
    memset(&bseq, 0, sizeof(bseq));
    alCSeqNew(&bseq, bad);
    expect_true("malformed division fails", sssv_audio_failed() != 0);
    rig_reset(8, 4, 32);
    sb_reset(sb);
    sb_track(sb, 0);
    /* valid empty player/null sequence ignores safely */
    alCSPSetBank(&g_rig.player, g_rig.bank);
    alCSPSetSeq(&g_rig.player, NULL);
    alCSPPlay(&g_rig.player);
    render_frames(2);
    expect_int("null target play ignored", metrics().voices_started, 0);
    expect_int("null target clean", sssv_audio_failed(), 0);

    /* Zero-progress infinite loop must be bounded and reported, never hang. */
    rig_reset(8, 4, 32);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_loop_start(sb, 0);
    sb_note(sb, 0, 0, 60, 100, 0);
    sb_loop_end(sb, 0, 0, 0xFF);
    rig_start_seq(sb);
    render_frames(2);
    expect_true("zero-progress guard fails closed", sssv_audio_failed() != 0);
    expect_true("zero-progress reason",
                strcmp(sssv_audio_failure_reason(), "alcsp-event-loop") == 0);
}

static void test_time_boundary_saturation(void) {
    /* ALMicroTime is a signed 32-bit microsecond counter: INT32_MAX is
       2,147,483,647 us = 35 min 47.483647 s. The shared helpers saturate
       instead of wrapping; no crash is implied by reaching this boundary. */
    const ALMicroTime kMax = (ALMicroTime)0x7FFFFFFF;
    expect_int("time boundary seconds", (int64_t)(kMax / 1000000), 2147);
    expect_int("time boundary remainder", (int64_t)(kMax % 1000000), 483647);
    expect_int("time add near boundary saturates",
               (int64_t)sssv_al_time_add((ALMicroTime)(kMax - 999), 1000),
               (int64_t)kMax);
    expect_int("time add past boundary saturates",
               (int64_t)sssv_al_time_add(kMax, 1000), (int64_t)kMax);
    expect_int("time add negative keeps saturated value",
               (int64_t)sssv_al_time_add(kMax, -1), (int64_t)kMax);
    expect_int("time add from negative returns delta",
               (int64_t)sssv_al_time_add(-10, 5), 5);
    expect_int("u64 clamp below boundary",
               (int64_t)sssv_al_time_from_u64((uint64_t)kMax - 1),
               (int64_t)kMax - 1);
    expect_int("u64 clamp at boundary",
               (int64_t)sssv_al_time_from_u64((uint64_t)kMax), (int64_t)kMax);
    expect_int("u64 clamp above boundary",
               (int64_t)sssv_al_time_from_u64((uint64_t)kMax + 1),
               (int64_t)kMax);
    expect_int("u64 clamp max",
               (int64_t)sssv_al_time_from_u64(UINT64_MAX), (int64_t)kMax);
}

static void test_long_running_stability(void) {
    rig_reset(20, 12, 128);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_loop_start(sb, 0);
    sb_note(sb, 0, 0, 60, 100, 20);
    sb_loop_end(sb, 20, 0, 0xFF);
    rig_start_seq(sb);
    render_frames(600); /* ~9.6 s of audio at 60 Hz frame cadence */
    SssvAudioRuntimeMetrics m = metrics();
    expect_true("long run keeps starting notes", m.voices_started > 40);
    expect_true("long run frees voices", m.voices_freed > 30);
    expect_int("long run no failures", sssv_audio_failed(), 0);
    expect_int("long run no event overflow", (int)m.event_overflows, 0);
    expect_true("long run peak stable", g_max_peak > 50);
    render_frames(200);
    expect_int("long run still clean", sssv_audio_failed(), 0);
}

static void test_game_bridge_flags_beat_and_track(void) {
    rig_reset(20, 12, 64);
    D_801546E0 = 2048;
    D_80155160 = 0;
    D_80155164[0] = -1;
    D_80155168[0] = 0;
    D_80155170 = -1;
    D_80155174 = 0;
    D_80286458 = 0;
    gMusicChannel1NoteOn = 0;
    gMusicChannels3PlusNoteOn = 0;
    g_bridge_326a8_calls = 0;
    g_bridge_32c48_calls = 0;
    sssv_al_music_bridge_install();
    D_80155168[0] = 1;

    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_note(sb, 0, 1, 60, 100, 40);
    sb_note(sb, 0, 2, 60, 100, 40);
    sb_note(sb, 0, 3, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(1);
    expect_int("flag channel1 set", (int)gMusicChannel1NoteOn, 1);
    expect_int("flag channels3plus set", (int)gMusicChannels3PlusNoteOn, 1);
    gMusicChannel1NoteOn = 0;
    gMusicChannels3PlusNoteOn = 0;
    render_frames(1);
    expect_int("flags are consumer-cleared", (int)gMusicChannel1NoteOn, 0);
    expect_int("flags stay cleared after notes", (int)gMusicChannels3PlusNoteOn, 0);

    /* Legacy channel 10 note does not voice and does not pulse music flags. */
    rig_reset(20, 12, 64);
    D_801546E0 = 2048;
    D_80155164[0] = -1;
    D_80155168[0] = 0;
    gMusicChannel1NoteOn = 0;
    gMusicChannels3PlusNoteOn = 0;
    sssv_al_music_bridge_install();
    sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 10, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    render_frames(1);
    expect_int("channel10 silent in bridge", metrics().voices_started, 0);
    expect_int("channel10 does not pulse channel1 flag",
               (int)gMusicChannel1NoteOn, 0);
    expect_int("channel10 does not pulse channels3plus flag",
               (int)gMusicChannels3PlusNoteOn, 0);

    /* Per-channel flag matrix: 0/2 set neither; 1 sets only flag1; 3+ sets
       only flag3plus. */
    for (int ch = 0; ch <= 4; ++ch) {
        rig_reset(20, 12, 64);
        D_801546E0 = 2048;
        D_80155164[0] = -1;
        D_80155168[0] = 0;
        gMusicChannel1NoteOn = 0;
        gMusicChannels3PlusNoteOn = 0;
        sssv_al_music_bridge_install();
        sb = &g_rig.sb;
        sb_reset(sb);
        sb_track(sb, 0);
        sb_tempo(sb, 0, 500000);
        sb_note(sb, 0, (uint8_t)ch, 60, 100, 40);
        sb_eot(sb, 100);
        rig_start_seq(sb);
        render_frames(1);
        expect_int("flag matrix ch1", (int)gMusicChannel1NoteOn,
                   ch == 1 ? 1 : 0);
        expect_int("flag matrix ch3plus", (int)gMusicChannels3PlusNoteOn,
                   ch >= 3 ? 1 : 0);
    }

    /* Beat phase advances in 0..63 with active music slot. */
    rig_reset(20, 12, 64);
    D_801546E0 = 2048;
    D_80155160 = 0;
    D_80155164[0] = -1;
    D_80155168[0] = 0;
    D_80155170 = -1;
    D_80155174 = 0;
    D_80286458 = 0;
    gMusicChannel1NoteOn = 0;
    gMusicChannels3PlusNoteOn = 0;
    g_bridge_326a8_calls = 0;
    g_bridge_32c48_calls = 0;
    sssv_al_music_bridge_install();
    D_80155168[0] = 1;
    sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 0, 0, 60, 100, 40);
    sb_eot(sb, 100);
    rig_start_seq(sb);
    for (int i = 0; i < 80; ++i) {
        render_frames(1);
    }
    expect_true("beat phase bounds", gMusicBeatPhase >= 0 &&
                gMusicBeatPhase < 64);
    expect_int("beat phase moved", gMusicBeatPhase != 0, 1);
    expect_int("previous beat phase remains game-owned",
               gPreviousMusicBeatPhase, 0);
    expect_int("bridge clean", sssv_audio_failed(), 0);

    /* Track-request handshake: start requested track when slot idle. */
    g_al.metrics.sequences = 30;
    D_80155168[0] = 0;
    D_80155164[0] = 19;
    render_frames(1);
    expect_int("bridge starts requested track", g_bridge_326a8_calls, 1);
    expect_int("bridge maps track-1", g_bridge_326a8_src, 18);
    expect_int("bridge dest slot", g_bridge_326a8_dest, 0);
    expect_int("bridge clears request", (int)D_80155164[0], -1);
    /* Out-of-range request is discarded without invoking the game helper. */
    D_80155168[0] = 0;
    D_80155164[0] = 31;
    render_frames(1);
    expect_int("bridge rejects out-of-range request", g_bridge_326a8_calls, 1);
    expect_int("bridge clears rejected request", (int)D_80155164[0], -1);
    /* No loaded sequence table: fail closed instead of passing any track. */
    g_al.metrics.sequences = 0;
    D_80155168[0] = 0;
    D_80155164[0] = 5;
    render_frames(1);
    expect_int("bridge rejects request with no sequences",
               g_bridge_326a8_calls, 1);
    expect_int("bridge clears no-sequence request", (int)D_80155164[0], -1);
    g_al.metrics.sequences = 30;
    /* Request while active stops slot first, then starts after stopped. */
    D_80155168[0] = 1;
    D_80155164[0] = 5;
    render_frames(1);
    expect_int("bridge stops active slot", g_bridge_32c48_calls, 1);
    expect_int("bridge stop idx", g_bridge_32c48_idx, 0);
    expect_int("bridge keeps pending request while stopping",
               (int)D_80155164[0], 5);
}

static void test_cseq_public_conversions(void) {
    rig_reset(20, 12, 64);
    SeqBuilder* sb = &g_rig.sb;
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_note(sb, 480, 0, 60, 100, 480);
    sb_eot(sb, 960);
    rig_register_seq(sb);
    ALCSeq* seq = &g_rig.seq;
    expect_int("default get ticks", alCSeqGetTicks(seq), 0);
    expect_near("ticks to seconds", alCSeqTicksToSec(seq, 480, 500000),
                0.5, 0.001);
    expect_int("seconds to ticks", (int64_t)alCSeqSecToTicks(seq, 0.5f, 500000),
               480);
    static ALCSeqMarker m;
    memset(&m, 0, sizeof(m));
    alCSeqNewMarker(seq, &m, 480);
    expect_int("marker constructed", m.lastTicks, 480);
    static ALCSeqMarker loc;
    alCSeqGetLoc(seq, &loc);
    expect_int("getloc copy", loc.validTracks, seq->validTracks);
    alCSeqSetLoc(seq, &m);
    expect_int("setloc ticks", alCSeqGetTicks(seq), 480);
    ALEvent evt;
    alCSeqNextEvent(seq, &evt);
    expect_int("marker resumes at note", evt.type, AL_SEQ_MIDI_EVT);
    expect_int("marker note key", evt.msg.midi.byte1, 60);

    /* Marker query on a valid zero-delta infinite loop must stay local and
       never mark the global audio runtime failed or hang. */
    rig_reset(20, 12, 64);
    sb_reset(sb);
    sb_track(sb, 0);
    sb_tempo(sb, 0, 500000);
    sb_loop_start(sb, 0);
    sb_note(sb, 0, 0, 60, 100, 0);
    sb_loop_end(sb, 0, 0, 0xFF);
    rig_register_seq(sb);
    static ALCSeqMarker loop_marker;
    memset(&loop_marker, 0x5A, sizeof(loop_marker));
    alCSeqNewMarker(&g_rig.seq, &loop_marker, 480);
    expect_int("marker loop does not poison runtime", sssv_audio_failed(), 0);
    expect_int("marker loop bounded result", loop_marker.lastTicks, 0);
}

int main(void) {
    test_init_and_repeated();
    test_single_note_and_timing();
    test_chord_and_channels();
    test_same_timestamp_and_programs();
    test_tempo_and_overrides();
    test_volume_pitch_pan_and_bend();
    test_duration_release_and_sustain();
    test_stolen_pvoice_releases_voice_state();
    test_loops_stop_restart_replace();
    test_exhaustion_and_malformed();
    test_time_boundary_saturation();
    test_long_running_stability();
    test_game_bridge_flags_beat_and_track();
    test_cseq_public_conversions();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
