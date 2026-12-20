/*
 * Host regression for the SSSV native 2.0I AL runtime.
 *
 * Uses deterministic synthetic big-endian bank, sequence and wavetable
 * fixtures (no ROM data): heap/list/event-queue semantics, bank/seqfile
 * parsing and malformed bounds, compact sequence parsing, voice allocation,
 * ADPCM/raw16 synthesis, pan/volume/pitch, looping and output-token resolution.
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

void sssv_al_synth_mark_sfx_voice(ALVoice* voice);

#define BE16P(p, v) do { (p)[0] = (uint8_t)(((uint16_t)(v) >> 8) & 0xFF); (p)[1] = (uint8_t)((v) & 0xFF); } while (0)
#define BE32P(p, v) do { (p)[0] = (uint8_t)(((uint32_t)(v) >> 24) & 0xFF); (p)[1] = (uint8_t)(((uint32_t)(v) >> 16) & 0xFF); (p)[2] = (uint8_t)(((uint32_t)(v) >> 8) & 0xFF); (p)[3] = (uint8_t)((uint32_t)(v) & 0xFF); } while (0)

static int g_checks;
static int g_failures;

static void expect_int(const char* label, int64_t got, int64_t want) {
    ++g_checks;
    if (got != want) {
        ++g_failures;
        printf("FAIL %s got=%lld want=%lld\n", label, (long long)got, (long long)want);
    }
}

static void expect_true(const char* label, int cond) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL %s\n", label);
    }
}

static void expect_near(const char* label, double got, double want, double tol) {
    ++g_checks;
    double d = got - want;
    if (d < 0) d = -d;
    if (d > tol) {
        ++g_failures;
        printf("FAIL %s got=%.3f want=%.3f tol=%.3f\n", label, got, want, tol);
    }
}

static int g_failure_hook_calls;
static char g_failure_reason[128];

static void on_failure(const char* reason) {
    ++g_failure_hook_calls;
    if (reason != NULL && reason[0] != '\0') {
        strncpy(g_failure_reason, reason, sizeof(g_failure_reason) - 1);
        g_failure_reason[sizeof(g_failure_reason) - 1] = '\0';
    }
}

static uint8_t g_rom[0x40000];
static void* g_out_buf;
static uint32_t g_out_token = 0x20000123u;
static int g_resolver_calls;

static void* resolve_token(uint32_t token) {
    ++g_resolver_calls;
    if (token == g_out_token) {
        return g_out_buf;
    }
    return NULL;
}

static void setup_runtime(void) {
    memset(g_rom, 0, sizeof(g_rom));
    sssv_audio_runtime_reset();
    g_failure_hook_calls = 0;
    memset(g_failure_reason, 0, sizeof(g_failure_reason));
    sssv_audio_runtime_set_rom(g_rom, sizeof(g_rom));
    sssv_audio_runtime_set_output_resolver(resolve_token);
    sssv_audio_runtime_set_failure_hook(on_failure);
    g_out_buf = NULL;
    g_resolver_calls = 0;
}

static void put_be16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put_be32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static void test_heap_list_events(void) {
    setup_runtime();
    ALHeap hp;
    uint8_t storage[256];
    memset(storage, 0xAA, sizeof(storage));
    /* Deliberately make the base not 16-byte aligned. */
    alHeapInit(&hp, storage + 3, (s32)(sizeof(storage) - 3));
    void* a = alHeapDBAlloc(NULL, 0, &hp, 1, 1);
    void* b = alHeapDBAlloc(NULL, 0, &hp, 3, 10);
    expect_true("heap a non-null", a != NULL);
    expect_true("heap b non-null", b != NULL);
    expect_int("heap a align", (int)((uintptr_t)a & 15u), 0);
    expect_int("heap b align", (int)((uintptr_t)b & 15u), 0);
    expect_int("heap a zeroed", ((uint8_t*)a)[0], 0);
    /* 3*10=30 aligned to 32; a got 16 bytes. */
    expect_int("heap b delta", (int)((uintptr_t)b - (uintptr_t)a), 16);
    void* c = alHeapDBAlloc(NULL, 0, &hp, 1, 230);
    expect_true("heap overflow returns null", c == NULL);
    expect_true("heap failure recorded", sssv_audio_failed() != 0);
    expect_true("heap failure hook called", g_failure_hook_calls >= 1);
    expect_true("heap check sane", alHeapCheck(&hp) >= 0);

    setup_runtime();
    ALLink head;
    memset(&head, 0, sizeof(head));
    ALLink n1, n2, n3;
    memset(&n1, 0, sizeof(n1));
    memset(&n2, 0, sizeof(n2));
    memset(&n3, 0, sizeof(n3));
    alLink(&n1, &head);
    alLink(&n2, &n1);
    alLink(&n3, &head);
    expect_true("link order", head.next == &n3 && n3.next == &n1 && n1.next == &n2 && n2.next == NULL);
    expect_true("link prev", n1.prev == &n3 && n2.prev == &n1);
    alUnlink(&n1);
    expect_true("unlink middle", n3.next == &n2 && n2.prev == &n3);
    alUnlink(&n3);
    expect_true("unlink head", head.next == &n2 && n2.prev == &head);

    /* Event queue: delta ordering, pop, flush-type preserving later delta. */
    ALEventQueue q;
    ALEventListItem items[4];
    memset(items, 0, sizeof(items));
    alEvtqNew(&q, items, 4);
    ALEvent e1, e2, e3;
    memset(&e1, 0, sizeof(e1)); memset(&e2, 0, sizeof(e2)); memset(&e3, 0, sizeof(e3));
    e1.type = 10; e2.type = 20; e3.type = 10;
    alEvtqPostEvent(&q, &e1, 100);
    alEvtqPostEvent(&q, &e2, 50);
    alEvtqPostEvent(&q, &e3, 25);
    ALEvent out;
    expect_int("evtq delta1", alEvtqNextEvent(&q, &out), 25);
    expect_int("evtq type1", out.type, 10);
    /* Remaining queue deltas were adjusted: e2 at 50 (25+25), e1 at 100 (50+50). */
    alEvtqFlushType(&q, 10);
    expect_int("evtq after flush delta", alEvtqNextEvent(&q, &out), 25);
    expect_int("evtq after flush type", out.type, 20);
    expect_int("evtq empty delta", alEvtqNextEvent(&q, &out), 0);
    expect_int("evtq empty type", out.type, -1);

    expect_near("cents 0", alCents2Ratio(0), 1.0, 0.0001);
    expect_near("cents +1200", alCents2Ratio(1200), 2.0, 0.01);
    expect_near("cents -1200", alCents2Ratio(-1200), 0.5, 0.01);
    expect_near("cents +100", alCents2Ratio(100), 1.05946, 0.005);
}

/* Build a synthetic bank file (one bank, one instrument, two sounds: ADPCM + raw16). */
#define TBASE 0x10000u
#define ADPCM_OFF 0x1000u
#define ADPCM_LEN 18u
#define RAW16_OFF 0x2000u
#define RAW16_LEN 16u

static void build_bank_file(uint8_t* b, size_t cap) {
    memset(b, 0, cap);
    /* Raw ALBankFile header: revision 'B1', bankCount=1, bankArray[0]. */
    put_be16(b + 0, 0x4231);
    put_be16(b + 2, 1);
    put_be32(b + 4, 0x10); /* bank */
    /* ALBank at 0x10 */
    put_be16(b + 0x10, 1);       /* instCount */
    b[0x12] = 0;                 /* flags: offsets */
    b[0x13] = 0;
    put_be32(b + 0x14, 44100);   /* sampleRate */
    put_be32(b + 0x18, 0);       /* percussion */
    put_be32(b + 0x1C, 0x20);    /* instArray[0] */
    /* ALInstrument at 0x20: 12 bytes tuning, bendRange, soundCount, soundArray[2] */
    b[0x20] = 127; b[0x21] = 64; b[0x22] = 5; b[0x23] = 0;
    /* trem/vib fields 0x24..0x2B default 0 */
    put_be16(b + 0x2C, 200);      /* bendRange */
    put_be16(b + 0x2E, 2);        /* soundCount */
    put_be32(b + 0x30, 0x38);     /* sound 0 */
    put_be32(b + 0x34, 0x48);     /* sound 1 */
    /* ALSound 0 at 0x38: ADPCM */
    put_be32(b + 0x38, 0x58);     /* envelope */
    put_be32(b + 0x3C, 0x78);     /* keymap */
    put_be32(b + 0x40, 0x88);     /* wavetable */
    b[0x44] = 64; b[0x45] = 127; b[0x46] = 0; /* pan/vol/flags */
    /* ALSound 1 at 0x48: raw16 */
    put_be32(b + 0x48, 0x68);
    put_be32(b + 0x4C, 0x80);
    put_be32(b + 0x50, 0xA0);
    b[0x54] = 32; b[0x55] = 100; b[0x56] = 0;
    /* Envelope 0 at 0x58 */
    put_be32(b + 0x58, 0);        /* attackTime */
    put_be32(b + 0x5C, 100000);   /* decayTime */
    put_be32(b + 0x60, 20000);    /* releaseTime */
    b[0x64] = 127; b[0x65] = 100;
    /* Envelope 1 at 0x68 */
    put_be32(b + 0x68, 10);
    put_be32(b + 0x6C, 200000);
    put_be32(b + 0x70, 5000);
    b[0x74] = 110; b[0x75] = 90;
    /* KeyMap 0 at 0x78 */
    b[0x78] = 0; b[0x79] = 127; b[0x7A] = 0; b[0x7B] = 127; b[0x7C] = 60; b[0x7D] = (uint8_t)-5;
    /* KeyMap 1 at 0x80 */
    b[0x80] = 0; b[0x81] = 127; b[0x82] = 0; b[0x83] = 127; b[0x84] = 60; b[0x85] = 3;
    /* WaveTable 0 at 0x88 */
    put_be32(b + 0x88, ADPCM_OFF);
    put_be32(b + 0x8C, ADPCM_LEN);
    b[0x90] = 0; b[0x91] = 0; /* ADPCM, offsets */
    put_be32(b + 0x94, 0xC0); /* loop */
    put_be32(b + 0x98, 0x100);/* book */
    /* WaveTable 1 at 0xA0 */
    put_be32(b + 0xA0, RAW16_OFF);
    put_be32(b + 0xA4, RAW16_LEN);
    b[0xA8] = 1; b[0xA9] = 0; /* raw16, offsets */
    put_be32(b + 0xAC, 0x130);/* raw loop */
    /* ADPCM loop at 0xC0 */
    put_be32(b + 0xC0, 4);       /* start sample */
    put_be32(b + 0xC4, 28);      /* end sample */
    put_be32(b + 0xC8, 0xFFFFFFFFu);
    for (int i = 0; i < 16; ++i) {
        put_be16(b + 0xCC + i * 2, (uint16_t)(i + 1));
    }
    /* Book at 0x100: order 2, npredictors 1, 16 coeffs zero */
    put_be32(b + 0x100, 2);
    put_be32(b + 0x104, 1);
    for (int i = 0; i < 16; ++i) {
        put_be16(b + 0x108 + i * 2, 0);
    }
    /* Raw loop at 0x130 */
    put_be32(b + 0x130, 2);
    put_be32(b + 0x134, 6);
    put_be32(b + 0x138, 0xFFFFFFFFu);
    (void)cap;
}

static void build_sample_data(void) {
    /* Two ADPCM frames (18 bytes): zero coefficients so output == signed nibbles.
       Frame 0: residual nibbles 1,2,3,4,5,6,7,-8,-7,-6,-5,-4,-3,-2,-1,0.
       Frame 1: 0x00 control and residuals 1,1,1,1,1,1,1,1,-1,-1,-1,-1,-1,-1,-1,-1. */
    uint8_t* f = g_rom + TBASE + ADPCM_OFF;
    const uint8_t frame0[9] = { 0x80, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
    const uint8_t frame1[9] = { 0x80, 0x11, 0x11, 0x11, 0x11, 0x88, 0x88, 0x88, 0x88 };
    memcpy(f, frame0, 9);
    memcpy(f + 9, frame1, 9);
    /* Raw16 sample at TBASE+RAW16_OFF: be 1000, -1000, 2000, -2000, ... */
    const int16_t raw[8] = { 1000, -1000, 2000, -2000, 3000, -3000, 4000, -4000 };
    for (int i = 0; i < 8; ++i) {
        put_be16(g_rom + TBASE + RAW16_OFF + i * 2, (uint16_t)raw[i]);
    }
}

static void test_bank_parse(void) {
    setup_runtime();
    build_sample_data();
    uint8_t raw[0x200];
    build_bank_file(raw, sizeof(raw));
    ALHeap hp;
    static uint8_t heap_storage[4096];
    alHeapInit(&hp, heap_storage, sizeof(heap_storage));
    uint8_t* filebuf = (uint8_t*)alHeapDBAlloc(NULL, 0, &hp, 1, sizeof(raw));
    expect_true("bank alloc", filebuf != NULL);
    memcpy(filebuf, raw, sizeof(raw));
    alBnkfNew((ALBankFile*)filebuf, (u8*)(uintptr_t)TBASE);
    expect_int("bank parse failed", sssv_audio_failed(), 0);
    ALBankFile* bf = (ALBankFile*)filebuf;
    expect_int("bankfile revision", bf->revision, 0x4231);
    expect_int("bankfile count", bf->bankCount, 1);
    ALBank* bank = bf->bankArray[0];
    expect_true("bank pointer", bank != NULL);
    expect_int("bank instCount", bank->instCount, 1);
    expect_int("bank rate", bank->sampleRate, 44100);
    expect_int("bank flags native ptrs", bank->flags, 1);
    ALInstrument* inst = bank->instArray[0];
    expect_true("inst pointer", inst != NULL);
    expect_int("inst volume", inst->volume, 127);
    expect_int("inst pan", inst->pan, 64);
    expect_int("inst bendRange", inst->bendRange, 200);
    expect_int("inst soundCount", inst->soundCount, 2);
    ALSound* s0 = inst->soundArray[0];
    ALSound* s1 = inst->soundArray[1];
    expect_true("sound0 pointer", s0 != NULL);
    expect_true("sound1 pointer", s1 != NULL);
    expect_int("env0 attack", s0->envelope->attackTime, 0);
    expect_int("env0 decay", s0->envelope->decayTime, 100000);
    expect_int("env0 release", s0->envelope->releaseTime, 20000);
    expect_int("env0 attackVol", s0->envelope->attackVolume, 127);
    expect_int("env0 decayVol", s0->envelope->decayVolume, 100);
    expect_int("km0 keyBase", s0->keyMap->keyBase, 60);
    expect_int("km0 detune", s0->keyMap->detune, -5);
    expect_int("s0 samplePan", s0->samplePan, 64);
    expect_int("s0 sampleVolume", s0->sampleVolume, 127);
    ALWaveTable* w0 = s0->wavetable;
    expect_int("w0 type", w0->type, AL_ADPCM_WAVE);
    expect_int("w0 len", w0->len, (s32)ADPCM_LEN);
    expect_int("w0 base", (int64_t)(uintptr_t)w0->base, (int64_t)(TBASE + ADPCM_OFF));
    expect_int("w0 loop start", (int)w0->waveInfo.adpcmWave.loop->start, 4);
    expect_int("w0 loop end", (int)w0->waveInfo.adpcmWave.loop->end, 28);
    expect_int("w0 loop count", (int64_t)(int32_t)w0->waveInfo.adpcmWave.loop->count, -1);
    expect_int("w0 loop state[0]", w0->waveInfo.adpcmWave.loop->state[0], 1);
    expect_int("w0 loop state[15]", w0->waveInfo.adpcmWave.loop->state[15], 16);
    expect_int("w0 book order", w0->waveInfo.adpcmWave.book->order, 2);
    expect_int("w0 book npred", w0->waveInfo.adpcmWave.book->npredictors, 1);
    expect_int("w0 book coef", w0->waveInfo.adpcmWave.book->book[0], 0);
    ALWaveTable* w1 = s1->wavetable;
    expect_int("w1 type", w1->type, AL_RAW16_WAVE);
    expect_int("w1 base", (int64_t)(uintptr_t)w1->base, (int64_t)(TBASE + RAW16_OFF));
    expect_int("w1 len", w1->len, (s32)RAW16_LEN);
    expect_int("w1 loop start", (int)w1->waveInfo.rawWave.loop->start, 2);
    expect_int("w1 loop end", (int)w1->waveInfo.rawWave.loop->end, 6);
    SssvAudioRuntimeMetrics m;
    sssv_audio_get_runtime_metrics(&m);
    expect_int("metrics bank files", m.bank_files, 1);
    expect_int("metrics banks", m.banks, 1);
    expect_int("metrics instruments", m.instruments, 1);
    expect_int("metrics sounds", m.sounds, 2);
    expect_true("metrics arena used", m.native_arena_used > 0);
}

static void test_bank_malformed(void) {
    /* Bad revision. */
    setup_runtime();
    uint8_t raw[0x200];
    build_bank_file(raw, sizeof(raw));
    raw[0] = 0x42; raw[1] = 0x32;
    ALHeap hp; static uint8_t hs[4096]; alHeapInit(&hp, hs, sizeof(hs));
    uint8_t* fb = (uint8_t*)alHeapDBAlloc(NULL, 0, &hp, 1, sizeof(raw));
    memcpy(fb, raw, sizeof(raw));
    alBnkfNew((ALBankFile*)fb, (u8*)(uintptr_t)TBASE);
    expect_true("bad revision fails", sssv_audio_failed() != 0);
    /* Failure must replace raw BE bytes with a safe native empty header. */
    expect_int("bad revision safe bankCount", ((ALBankFile*)fb)->bankCount, 1);
    expect_true("bad revision safe bankArray",
                ((ALBankFile*)fb)->bankArray[0] != NULL &&
                ((ALBankFile*)fb)->bankArray[0]->instCount == 0 &&
                ((ALBankFile*)fb)->bankArray[0]->sampleRate == 32000);

    /* Out-of-bounds sound pointer. */
    setup_runtime();
    build_bank_file(raw, sizeof(raw));
    put_be32(raw + 0x38, 0x00FFFFFFu);
    alHeapInit(&hp, hs, sizeof(hs));
    fb = (uint8_t*)alHeapDBAlloc(NULL, 0, &hp, 1, sizeof(raw));
    memcpy(fb, raw, sizeof(raw));
    alBnkfNew((ALBankFile*)fb, (u8*)(uintptr_t)TBASE);
    expect_true("oob offset fails", sssv_audio_failed() != 0);

    /* Unsupported wave type. */
    setup_runtime();
    build_bank_file(raw, sizeof(raw));
    raw[0x90] = 7;
    alHeapInit(&hp, hs, sizeof(hs));
    fb = (uint8_t*)alHeapDBAlloc(NULL, 0, &hp, 1, sizeof(raw));
    memcpy(fb, raw, sizeof(raw));
    alBnkfNew((ALBankFile*)fb, (u8*)(uintptr_t)TBASE);
    expect_true("bad wave type fails", sssv_audio_failed() != 0);

    /* Buffer not allocated from the tracked heap must fail closed. */
    setup_runtime();
    build_bank_file(raw, sizeof(raw));
    alBnkfNew((ALBankFile*)raw, (u8*)(uintptr_t)TBASE);
    expect_true("unknown buffer fails", sssv_audio_failed() != 0);
}

static void test_seqfile_parse(void) {
    setup_runtime();
    /* Raw sequence file at ROM offset 0x200: revision S1, count=2. */
    const uint32_t off = 0x200;
    uint8_t* sf = g_rom + off;
    put_be16(sf + 0, 0x5331);
    put_be16(sf + 2, 2);
    put_be32(sf + 4, 0x20);  put_be32(sf + 8, 0x10);
    put_be32(sf + 12, 0x30); put_be32(sf + 16, 0x08);
    expect_int("seqfile helper count", (int)sssvnx_audio_seqfile_count((const uint8_t*)(uintptr_t)off), 2);
    uint32_t native_size = sssvnx_audio_seqfile_size(2);
    uint32_t dma_size = sssvnx_audio_seqfile_dma_bytes(2);
    expect_int("seqfile native size", native_size, 8 + 2 * 16);
    expect_int("seqfile dma size", dma_size, 4 + 2 * 8);
    ALHeap hp; static uint8_t hs[4096]; alHeapInit(&hp, hs, sizeof(hs));
    ALSeqFile* f = (ALSeqFile*)alHeapDBAlloc(NULL, 0, &hp, 1, native_size);
    memcpy(f, sf, dma_size); /* simulate game dma_read */
    alSeqFileNew(f, (u8*)(uintptr_t)off);
    expect_int("seqfile new failed", sssv_audio_failed(), 0);
    expect_int("seqfile revision", f->revision, 0x5331);
    expect_int("seqfile seqCount", f->seqCount, 2);
    expect_int("seqfile entry0 len", f->seqArray[0].len, 0x10);
    expect_int("seqfile entry1 len", f->seqArray[1].len, 0x08);
    expect_int("seqfile entry0 off", (int64_t)(uintptr_t)f->seqArray[0].offset, (int64_t)(off + 0x20));
    expect_int("seqfile entry1 off", (int64_t)(uintptr_t)f->seqArray[1].offset, (int64_t)(off + 0x30));

    /* Malformed: count too large for allocation fails closed. */
    setup_runtime();
    sf = g_rom + off;
    put_be16(sf + 2, 900);
    alHeapInit(&hp, hs, sizeof(hs));
    f = (ALSeqFile*)alHeapDBAlloc(NULL, 0, &hp, 1, 32);
    memcpy(f, sf, 20);
    alSeqFileNew(f, (u8*)(uintptr_t)off);
    expect_true("seqfile oob count fails", sssv_audio_failed() != 0);
    expect_int("seqfile bad count safe header", (int)f->seqCount, 0);

    /* Malformed: length above the game's s16 width fails closed with a safe
       native header instead of registering a negative/truncated length. */
    setup_runtime();
    sf = g_rom + off;
    put_be16(sf + 0, 0x5331);
    put_be16(sf + 2, 1);
    put_be32(sf + 4, 0x20);
    put_be32(sf + 8, 0x8000);
    alHeapInit(&hp, hs, sizeof(hs));
    f = (ALSeqFile*)alHeapDBAlloc(NULL, 0, &hp, 1, 8 + 16);
    memcpy(f, sf, 12);
    alSeqFileNew(f, (u8*)(uintptr_t)off);
    expect_true("seqfile large length fails", sssv_audio_failed() != 0);
    expect_int("seqfile large length safe count", (int)f->seqCount, 0);
    expect_int("seqfile large length safe len0", (int)f->seqArray[0].len, 0);

    /* Registration bounds reject oversized/out-of-allocation buffers. */
    setup_runtime();
    alHeapInit(&hp, hs, sizeof(hs));
    uint8_t* alloc_buf = (uint8_t*)alHeapDBAlloc(NULL, 0, &hp, 1, 16);
    sssv_audio_register_sequence(alloc_buf, 32);
    expect_true("register beyond allocation fails", sssv_audio_failed() != 0);
    setup_runtime();
    {
        static uint8_t regbuf[512];
        sssv_audio_register_sequence(regbuf, 0x8000);
    }
    expect_true("register oversize fails", sssv_audio_failed() != 0);
}

static uint8_t g_seq_storage[512];

static void build_sequence(void) {
    memset(g_seq_storage, 0, sizeof(g_seq_storage));
    uint8_t* s = g_seq_storage;
    /* 16 track offsets then division (big-endian). */
    put_be32(s + 0, 0x44);   /* track0 */
    put_be32(s + 4, 0x70);   /* track1 */
    put_be32(s + 64, 480);   /* division */
    uint8_t* t0 = s + 0x44;
    int p = 0;
    /* loopstart meta: delta 0, ff 2e 00 00 */
    t0[p++] = 0x00; t0[p++] = 0xFF; t0[p++] = 0x2E; t0[p++] = 0x00; t0[p++] = 0x00;
    /* tempo meta 500000: delta 0, ff 51 07 a1 20 */
    t0[p++] = 0x00; t0[p++] = 0xFF; t0[p++] = 0x51; t0[p++] = 0x07; t0[p++] = 0xA1; t0[p++] = 0x20;
    /* program change 1: delta 0, c0 01 */
    t0[p++] = 0x00; t0[p++] = 0xC0; t0[p++] = 0x01;
    /* note on ch0 key60 vel100 duration 128: delta 0, 90 3C 64 81 00 */
    t0[p++] = 0x00; t0[p++] = 0x90; t0[p++] = 0x3C; t0[p++] = 0x64; t0[p++] = 0x81; t0[p++] = 0x00;
    /* running-status note on key62 vel90 duration 1: delta 0x10, 3E 5A 01 */
    t0[p++] = 0x10; t0[p++] = 0x3E; t0[p++] = 0x5A; t0[p++] = 0x01;
    /* EOT: delta 0, ff 2f 00 */
    t0[p++] = 0x00; t0[p++] = 0xFF; t0[p++] = 0x2F; t0[p++] = 0x00;
    /* track1: EOT at delta 200 so it does not interleave with tick-0 events */
    uint8_t* t1 = s + 0x70;
    t1[0] = 0x81; t1[1] = 0x48; t1[2] = 0xFF; t1[3] = 0x2F; t1[4] = 0x00;
    sssv_audio_register_sequence(g_seq_storage, 0x80);
}

static void test_cseq_parse(void) {
    setup_runtime();
    build_sequence();
    ALCSeq seq;
    memset(&seq, 0, sizeof(seq));
    alCSeqNew(&seq, g_seq_storage);
    expect_int("cseq failed", sssv_audio_failed(), 0);
    /* Re-running alCSeqNew on the same converted buffer must remain valid. */
    alCSeqNew(&seq, g_seq_storage);
    expect_int("cseq idempotent failed", sssv_audio_failed(), 0);
    expect_int("cseq division", (int)seq.base->division, 480);
    expect_int("cseq valid tracks", (int)seq.validTracks, 3);
    expect_true("cseq qnpt", fabs((double)seq.qnpt - 1.0 / 480.0) < 1e-6);

    ALEvent evt;
    s32 dt = 0;
    expect_true("cseq next delta 1 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("cseq first delta", dt, 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq evt loopstart", evt.type, AL_CSP_LOOPSTART);
    expect_true("cseq next delta 2 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("cseq second delta 0", dt, 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq evt tempo", evt.type, AL_TEMPO_EVT);
    expect_int("cseq tempo status", evt.msg.tempo.status, 0xFF);
    expect_int("cseq tempo type", evt.msg.tempo.type, 0x51);
    expect_int("cseq tempo b1", evt.msg.tempo.byte1, 0x07);
    expect_int("cseq tempo b2", evt.msg.tempo.byte2, 0xA1);
    expect_int("cseq tempo b3", evt.msg.tempo.byte3, 0x20);
    expect_true("cseq next delta 3 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq evt prog", evt.type, AL_SEQ_MIDI_EVT);
    expect_int("cseq prog status", evt.msg.midi.status, 0xC0);
    expect_int("cseq prog byte1", evt.msg.midi.byte1, 1);
    expect_int("cseq prog byte2", evt.msg.midi.byte2, 0);
    expect_true("cseq next delta 4 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq evt note", evt.type, AL_SEQ_MIDI_EVT);
    expect_int("cseq note status", evt.msg.midi.status, 0x90);
    expect_int("cseq note key", evt.msg.midi.byte1, 60);
    expect_int("cseq note vel", evt.msg.midi.byte2, 100);
    expect_int("cseq note dur", (int)evt.msg.midi.duration, 128);
    expect_true("cseq next delta 5 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("cseq delta ticks", dt, 0x10);
    /* Running status note-on, then track0 EOT -> AL_TRACK_END (track1 still live). */
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq running status", evt.msg.midi.status, 0x90);
    expect_int("cseq running key", evt.msg.midi.byte1, 62);
    expect_true("cseq next delta 6 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq track end", evt.type, AL_TRACK_END);
    expect_true("cseq next delta 7 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("cseq seq end", evt.type, AL_SEQ_END_EVT);
    expect_int("cseq no tracks", (int)seq.validTracks, 0);

    /* Malformed: truncated track fails closed without reading out of bounds. */
    setup_runtime();
    memset(g_seq_storage, 0, sizeof(g_seq_storage));
    put_be32(g_seq_storage + 0, 0x44);
    put_be32(g_seq_storage + 64, 480);
    g_seq_storage[0x44] = 0x00;
    g_seq_storage[0x45] = 0x90; /* note-on with missing bytes */
    sssv_audio_register_sequence(g_seq_storage, 0x47);
    memset(&seq, 0, sizeof(seq));
    alCSeqNew(&seq, g_seq_storage);
    for (int i = 0; i < 4 && seq.validTracks != 0; ++i) {
        if (!sssv_al_cseq_next_delta(&seq, &dt)) break;
        alCSeqNextEvent(&seq, &evt);
    }
    expect_int("cseq truncated no tracks", (int)seq.validTracks, 0);
    expect_true("cseq truncated failure recorded", sssv_audio_failed() != 0);
}

static void test_cseq_positive_delta_multitrack(void) {
    /* Regression: after an elapsed delta the remaining per-track deltas must
       stay relative to the current sequence time, not be clamped against the
       absolute accumulated tick count. */
    setup_runtime();
    memset(g_seq_storage, 0, sizeof(g_seq_storage));
    uint8_t* s = g_seq_storage;
    put_be32(s + 0, 0x44);   /* track0 */
    put_be32(s + 4, 0x60);   /* track1 */
    put_be32(s + 64, 480);   /* division */
    uint8_t* t0 = s + 0x44;
    int p = 0;
    /* t=5 note on ch0 key60 vel100 dur1: delta 5, 90 3C 64 01 */
    t0[p++] = 0x05; t0[p++] = 0x90; t0[p++] = 0x3C; t0[p++] = 0x64; t0[p++] = 0x01;
    /* delta 3, note off ch0 key60: 80 3C 00 */
    t0[p++] = 0x03; t0[p++] = 0x80; t0[p++] = 0x3C; t0[p++] = 0x00;
    /* delta 0, EOT */
    t0[p++] = 0x00; t0[p++] = 0xFF; t0[p++] = 0x2F; t0[p++] = 0x00;
    uint8_t* t1 = s + 0x60;
    p = 0;
    /* t=2 note on ch1 key40 vel80 dur1: delta 2, 91 28 50 01 */
    t1[p++] = 0x02; t1[p++] = 0x91; t1[p++] = 0x28; t1[p++] = 0x50; t1[p++] = 0x01;
    /* delta 10, EOT */
    t1[p++] = 0x0A; t1[p++] = 0xFF; t1[p++] = 0x2F; t1[p++] = 0x00;
    sssv_audio_register_sequence(g_seq_storage, 0x80);

    ALCSeq seq;
    memset(&seq, 0, sizeof(seq));
    alCSeqNew(&seq, g_seq_storage);
    expect_int("multi cseq failed", sssv_audio_failed(), 0);
    ALEvent evt;
    s32 dt = 0;
    expect_true("multi delta0 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("multi delta0", dt, 2);
    alCSeqNextEvent(&seq, &evt);
    expect_int("multi evt0 type", evt.type, AL_SEQ_MIDI_EVT);
    expect_int("multi evt0 key", evt.msg.midi.byte1, 40);
    expect_int("multi last ticks0", (int)seq.lastTicks, 2);
    expect_true("multi delta1 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("multi delta1", dt, 3);
    alCSeqNextEvent(&seq, &evt);
    expect_int("multi evt1 key", evt.msg.midi.byte1, 60);
    expect_int("multi last ticks1", (int)seq.lastTicks, 5);
    expect_true("multi delta2 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("multi delta2", dt, 3);
    alCSeqNextEvent(&seq, &evt);
    expect_int("multi evt2 status", evt.msg.midi.status, 0x80);
    expect_int("multi last ticks2", (int)seq.lastTicks, 8);
    expect_true("multi delta3 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("multi delta3", dt, 0);
    alCSeqNextEvent(&seq, &evt);
    expect_int("multi evt3 track end", evt.type, AL_TRACK_END);
    expect_true("multi delta4 ok", sssv_al_cseq_next_delta(&seq, &dt) != 0);
    expect_int("multi delta4", dt, 4);
    alCSeqNextEvent(&seq, &evt);
    expect_int("multi evt4 seq end", evt.type, AL_SEQ_END_EVT);
    expect_int("multi no tracks", (int)seq.validTracks, 0);
}

/* Synth helpers */
static ALGlobals g_globals;
static ALHeap g_synth_hp;
static ALPlayer g_idle_player;
static uint8_t g_synth_heap[16384];
static ALVoice g_voices[8];
static ALSynth* g_synth;

static ALMicroTime idle_handler(void* node) {
    (void)node;
    return 16000;
}

static ALSynConfig g_last_cfg;

static void synth_al_init_only(int pvoices) {
    memset(&g_synth_hp, 0, sizeof(g_synth_hp));
    alHeapInit(&g_synth_hp, g_synth_heap, sizeof(g_synth_heap));
    memset(&g_last_cfg, 0, sizeof(g_last_cfg));
    g_last_cfg.maxVVoices = 24;
    g_last_cfg.maxPVoices = pvoices;
    g_last_cfg.maxUpdates = 180;
    g_last_cfg.outputRate = 32000;
    g_last_cfg.fxType = AL_FX_NONE;
    g_last_cfg.heap = &g_synth_hp;
    memset(&g_globals, 0, sizeof(g_globals));
    alInit(&g_globals, &g_last_cfg);
    g_synth = &g_globals.drvr;
    memset(&g_idle_player, 0, sizeof(g_idle_player));
    g_idle_player.handler = idle_handler;
    g_idle_player.clientData = NULL;
    alSynAddPlayer(g_synth, &g_idle_player);
    memset(g_voices, 0, sizeof(g_voices));
}

static void init_synth(int pvoices) {
    setup_runtime();
    build_sample_data();
    synth_al_init_only(pvoices);
}

static int g_last_cmd_opcode = -1;

static int render_frames(s16* out, int frames) {
    Acmd cmds[4];
    s32 cmd_len = 0;
    memset(&out[0], 0xA5, (size_t)frames * 4);
    g_out_buf = out;
    Acmd* end = alAudioFrame(cmds, &cmd_len, (s16*)(uintptr_t)g_out_token, frames);
    (void)end;
    if (cmd_len > 0 && cmd_len <= 4) {
        g_last_cmd_opcode = (int)((cmds[0].words.w0 >> 24) & 0xFFu);
    } else {
        g_last_cmd_opcode = -1;
    }
    return (int)cmd_len;
}

static void test_synth_raw16_and_controls(void) {
    init_synth(4);
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    static ALRawLoop raw_loop;
    raw_loop.start = 0;
    raw_loop.end = 8;
    raw_loop.count = 0xFFFFFFFFu;
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("alloc v0", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoiceParams(g_synth, &g_voices[0], &wt, 1.0f, 0x4000, AL_PAN_CENTER, 0, 0);

    s16 out[64];
    int cmd_len = render_frames(out, 16);
    expect_int("audio frame cmdLen", cmd_len, 1);
    expect_int("audio frame opcode", g_last_cmd_opcode, 0);
    expect_int("resolver called", g_resolver_calls >= 1, 1);
    expect_int("out nonzero", out[0] != (s16)0xA5A5, 1);
    /* First raw sample is 1000. Volume 0x4000 -> squared volume 0x2000;
       center pan gains: L 0x5A02 (23042? use eqpower) -> check sign and
       approximate magnitude, left/right balanced. */
    long lval = out[0];
    long rval = out[1];
    if (lval < 0) lval = -lval;
    if (rval < 0) rval = -rval;
    expect_true("raw16 pcm magnitude", lval > 100 && lval < 300);
    expect_true("center pan balanced", (out[0] - out[1] <= 8) && (out[1] - out[0] <= 8));
    /* pan right: left becomes zero, right remains nonzero */
    alSynSetPan(g_synth, &g_voices[0], AL_PAN_RIGHT);
    cmd_len = render_frames(out, 16);
    expect_true("pan right left ~0", out[0] > -4 && out[0] < 4);
    expect_true("pan right right nonzero", out[1] > 100 || out[1] < -100);
    /* pan left */
    alSynSetPan(g_synth, &g_voices[0], AL_PAN_LEFT);
    render_frames(out, 16);
    expect_true("pan left left nonzero", out[0] > 100 || out[0] < -100);
    expect_true("pan left right ~0", out[1] > -4 && out[1] < 4);
    /* volume zero */
    alSynSetVol(g_synth, &g_voices[0], 0, 0);
    render_frames(out, 16);
    expect_true("vol zero silent", out[0] > -4 && out[0] < 4 && out[1] > -4 && out[1] < 4);

    /* Pitch 2 advances twice as fast: frame 1 is sample 1 (-1000) at pitch 1
       and sample 2 (+2000) at pitch 2. */
    alSynSetPitch(g_synth, &g_voices[0], 1.0f);
    alSynStartVoiceParams(g_synth, &g_voices[0], &wt, 1.0f, 0x4000, AL_PAN_LEFT, 0, 0);
    render_frames(out, 2);
    int p1 = out[2]; /* frame 1 left */
    alSynStartVoiceParams(g_synth, &g_voices[0], &wt, 2.0f, 0x4000, AL_PAN_LEFT, 0, 0);
    render_frames(out, 2);
    int p2 = out[2];
    expect_true("pitch1 frame1 negative", p1 < -100);
    expect_true("pitch2 advances two samples", p2 > 100);

    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);
    render_frames(out, 4);
    SssvAudioRuntimeMetrics m;
    sssv_audio_get_runtime_metrics(&m);
    expect_true("metrics frames generated", m.frames_generated >= 40);
    expect_true("metrics nonzero samples", m.nonzero_samples > 0);
    expect_true("metrics peak", m.peak_abs > 0);
    alClose(&g_globals);
}

static void test_synth_adpcm_loop_and_stealing(void) {
    init_synth(2);
    /* Parse the synthetic bank to get the ADPCM wave table. */
    uint8_t raw[0x200];
    build_bank_file(raw, sizeof(raw));
    static ALHeap bank_hp;
    static uint8_t bank_heap[4096];
    alHeapInit(&bank_hp, bank_heap, sizeof(bank_heap));
    uint8_t* fb = (uint8_t*)alHeapDBAlloc(NULL, 0, &bank_hp, 1, sizeof(raw));
    memcpy(fb, raw, sizeof(raw));
    /* Re-init runtime source/heap after init_synth reset? init_synth already
       reset runtime and built samples; we can parse now into a fresh heap
       without resetting runtime. */
    alBnkfNew((ALBankFile*)fb, (u8*)(uintptr_t)TBASE);
    ALBankFile* bf = (ALBankFile*)fb;
    ALSound* s0 = bf->bankArray[0]->instArray[0]->soundArray[0];
    ALWaveTable* w0 = s0->wavetable;

    ALVoiceConfig vc;
    vc.priority = 10; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("adpcm alloc v0", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoiceParams(g_synth, &g_voices[0], w0, 1.0f, 0x4000, AL_PAN_CENTER, 0, 0);
    s16 out[1024];
    render_frames(out, 32);
    long first_energy = 0;
    for (int i = 0; i < 64; ++i) first_energy += out[i] < 0 ? -out[i] : out[i];
    expect_true("adpcm first energy", first_energy > 1000);
    /* Run well past the 32-sample raw length: loop keeps producing audio. */
    long later_energy = 0;
    for (int f = 0; f < 20; ++f) {
        render_frames(out, 32);
        for (int i = 0; i < 64; ++i) later_energy += out[i] < 0 ? -out[i] : out[i];
    }
    expect_true("adpcm loop keeps sounding", later_energy > 1000);
    expect_int("adpcm loop no failure", sssv_audio_failed(), 0);

    /* Voice stealing: maxPVoices=2, v0 has priority 10; v1 gets priority 5;
       v2 with equal priority 5 steals the lowest-priority voice (v1); a
       lower-priority request 0 cannot steal either remaining voice. */
    vc.priority = 5;
    expect_int("alloc v1", alSynAllocVoice(g_synth, &g_voices[1], &vc), 1);
    vc.priority = 5;
    expect_int("alloc v2 steals", alSynAllocVoice(g_synth, &g_voices[2], &vc), 1);
    expect_true("steal cleared old pvoice", g_voices[1].pvoice == NULL);
    vc.priority = 0;
    expect_int("lower priority cannot steal", alSynAllocVoice(g_synth, &g_voices[3], &vc), 0);
    SssvAudioRuntimeMetrics m;
    sssv_audio_get_runtime_metrics(&m);
    expect_true("metrics voices stolen", m.voices_stolen >= 1);
    expect_true("metrics voices active peak", m.voices_active_peak >= 1);
    alClose(&g_globals);
}


/* Volume settings: master scales the final mix; music/SFX buses are
   independent; zero gain silences without changing voice timing. */
static int render_gain_case(float master, float music, float sfx, int mark_sfx) {
    static ALRawLoop raw_loop;
    static ALWaveTable wt;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;
    memset(g_voices, 0, sizeof(g_voices));
    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("gain voice alloc", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoiceParams(g_synth, &g_voices[0], &wt, 1.0f, 0x4000, AL_PAN_CENTER, 0, 0);
    if (mark_sfx) sssv_al_synth_mark_sfx_voice(&g_voices[0]);
    sssv_audio_set_output_gains(master, music, sfx);
    s16 out[64];
    render_frames(out, 16);
    const int v = out[0];
    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);
    return v;
}

static void test_output_gains(void) {
    init_synth(4);
    const int base = render_gain_case(1.0f, 1.0f, 1.0f, 0);
    expect_true("gain unity baseline audible", base > 100 && base < 300);
    const int half = render_gain_case(0.5f, 1.0f, 1.0f, 0);
    expect_true("gain master half scales", abs(half * 2 - base) <= 2);
    expect_int("gain master zero silences", render_gain_case(0.0f, 1.0f, 1.0f, 0), 0);
    expect_int("gain music zero silences music voice",
               render_gain_case(1.0f, 0.0f, 1.0f, 0), 0);
    expect_true("gain sfx voice ignores music zero",
                render_gain_case(1.0f, 0.0f, 1.0f, 1) == base);
    expect_int("gain sfx zero silences sfx voice",
               render_gain_case(1.0f, 1.0f, 0.0f, 1), 0);
    expect_true("gain sfx zero keeps music voice",
                render_gain_case(1.0f, 1.0f, 0.0f, 0) == base);
    expect_true("gain music zero keeps sfx voice (repeat)",
                render_gain_case(1.0f, 0.0f, 1.0f, 1) == base);
    expect_int("gain sfx zero keeps sfx timing state", sssv_audio_failed(), 0);
    sssv_audio_set_output_gains(1.0f, 1.0f, 1.0f);
    expect_int("gain runtime clear", sssv_audio_failed(), 0);
    alClose(&g_globals);
    /* Runtime reset explicitly restores unity gains; alInit preserves the
       configured gains across game-driven AL reinitialization. */
    sssv_audio_set_output_gains(0.5f, 0.25f, 0.75f);
    synth_al_init_only(4);
    expect_true("gain master survives alInit", g_al_synth.gain_master == 0.5f);
    expect_true("gain music survives alInit", g_al_synth.gain_music == 0.25f);
    expect_true("gain sfx survives alInit", g_al_synth.gain_sfx == 0.75f);
    alClose(&g_globals);
    sssv_audio_runtime_reset();
    expect_true("gain runtime reset unity master", g_al_synth.gain_master == 1.0f);
    expect_true("gain runtime reset unity music", g_al_synth.gain_music == 1.0f);
    expect_true("gain runtime reset unity sfx", g_al_synth.gain_sfx == 1.0f);
}

static int g_tiny_delta_calls;
static ALMicroTime tiny_delta_handler(void* node) {
    (void)node;
    ++g_tiny_delta_calls;
    return 1; /* 1 microsecond: positive but below one 32000 Hz sample. */
}

static void test_subsample_player_delta(void) {
    init_synth(1);
    g_idle_player.handler = tiny_delta_handler;
    g_tiny_delta_calls = 0;
    s16 out[32];
    const int cmd_len = render_frames(out, 16);
    expect_int("subsample frame cmdLen", cmd_len, 1);
    expect_int("subsample frame no failure", sssv_audio_failed(), 0);
    expect_true("subsample callbacks ran", g_tiny_delta_calls > 4);
    expect_true("subsample callbacks bounded", g_tiny_delta_calls < 2048);
    alClose(&g_globals);
}

static int pcm_peak(const s16* out, int frames, int channel) {
    int peak = 0;
    for (int i = 0; i < frames; ++i) {
        int v = out[i * 2 + channel];
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    return peak;
}

/* Session 55 regression: two alSynSetVol calls at the same synth callback
   time must apply sequentially. An immediate set (delta 0) followed by a
   long ramp to the same volume must remain at the immediate level, not ramp
   up from silence over the second call's ramp duration. */
static void test_synth_same_time_volume_order(void) {
    init_synth(4);
    static ALRawLoop raw_loop;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("same-time vol alloc", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoice(g_synth, &g_voices[0], &wt);
    alSynSetVol(g_synth, &g_voices[0], 0x4000, 0);
    alSynSetVol(g_synth, &g_voices[0], 0x4000, 500000);

    s16 out[1024];
    render_frames(out, 512);
    /* 0x4000 volume -> v^2/2^15 = 0x2000; center pan eqpower ~0x5A82;
       raw sample 1000 -> ~1000 * 0.25 * 0.7071 = ~177. */
    const int early = out[0];
    const int early_abs = early < 0 ? -early : early;
    expect_true("same-time vol immediate audible", early_abs > 150);
    expect_true("same-time vol immediate bounded", early_abs < 220);
    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);
    alClose(&g_globals);
}

/* Session 55: same-time volume update sequence immediate -> ramp -> immediate
   must execute in FIFO order. The trailing immediate update supersedes the
   pending ramp (upstream 2.0I appends every update; it never coalesces). */
static void test_synth_volume_sequence_fifo(void) {
    init_synth(4);
    static ALRawLoop raw_loop;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("vol-seq alloc", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoice(g_synth, &g_voices[0], &wt);
    alSynSetVol(g_synth, &g_voices[0], 0x4000, 0);
    alSynSetVol(g_synth, &g_voices[0], 0, 500000);
    alSynSetVol(g_synth, &g_voices[0], 0x4000, 0);

    s16 out[1024];
    for (int f = 0; f < 32; ++f) {
        render_frames(out, 512);
    }
    /* Global frame 16382 (510 within the last rendered frame) carries raw
       sample 4000; the final immediate 0x4000 set must keep it at the full
       target (~702). */
    const int v = out[510 * 2];
    const int av = v < 0 ? -v : v;
    expect_true("vol-seq trailing immediate wins", av > 640 && av < 760);
    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);
    alClose(&g_globals);
}

/* Session 55: a burst of >32 same-timestamp same-type parameter updates must
   stay bounded without hitting voice-event-queue-full; consecutive same-type
   same-timestamp scalar updates collapse to the last one. */
static void test_synth_many_zero_delta_events(void) {
    init_synth(4);
    static ALRawLoop raw_loop;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("burst alloc", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoice(g_synth, &g_voices[0], &wt);
    for (int i = 0; i < 40; ++i) {
        alSynSetVol(g_synth, &g_voices[0], i == 39 ? 0x4000 : 0x2000, 0);
    }
    for (int i = 0; i < 40; ++i) {
        alSynSetPitch(g_synth, &g_voices[0], 1.0f);
    }
    for (int i = 0; i < 40; ++i) {
        alSynSetPan(g_synth, &g_voices[0], AL_PAN_CENTER);
    }
    for (int i = 0; i < 40; ++i) {
        alSynSetFXMix(g_synth, &g_voices[0], 0);
    }
    /* Alternating ramp/immediate volume pairs must remain distinct FIFO
       events; 29 pairs plus START and the four coalesced scalar events stay
       within the 64-entry queue (63 events) and exceed the old 32 limit. */
    for (int i = 0; i < 29; ++i) {
        alSynSetVol(g_synth, &g_voices[0], 0, 500000);
        alSynSetVol(g_synth, &g_voices[0], 0x4000, 0);
    }
    s16 out[1024];
    render_frames(out, 512);
    expect_int("burst runtime clear", sssv_audio_failed(), 0);
    const int v = out[0];
    const int av = v < 0 ? -v : v;
    expect_true("burst final immediate volume audible", av > 150 && av < 220);
    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);
    alClose(&g_globals);
}

/* Negative control for the same-time ordering fix: a single nonzero-delta
   volume ramp from silence must still ramp instead of jumping immediately. */
static void test_synth_volume_ramp_still_ramps(void) {
    init_synth(4);
    static ALRawLoop raw_loop;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("ramp alloc", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoice(g_synth, &g_voices[0], &wt);
    alSynSetVol(g_synth, &g_voices[0], 0x4000, 500000);

    s16 out[1024];
    render_frames(out, 512);
    const int early = out[0] < 0 ? -out[0] : out[0];
    expect_true("nonzero ramp starts near silence", early < 20);
    /* After ~0.5 s the ramp reaches the target (peak sample 4000 -> ~707). */
    int late = 0;
    for (int i = 0; i < 32; ++i) {
        render_frames(out, 512);
        const int p = pcm_peak(out, 512, 0);
        if (p > late) late = p;
    }
    expect_true("nonzero ramp reaches target", late > 600);
    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);
    alClose(&g_globals);
}

/* Session 55: original sound-player sequence (allocate -> select -> pitch ->
   volume -> play) with an envelope whose attack is zero and whose decay
   volume equals its attack volume must start at full level, not fade in over
   the decay time. */
static void test_sndp_preplay_volume_semantics(void) {
    init_synth(4);
    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 8;
    scfg.maxEvents = 64;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);
    expect_int("sndp new no failure", sssv_audio_failed(), 0);

    static ALRawLoop raw_loop;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALEnvelope env;
    memset(&env, 0, sizeof(env));
    env.attackTime = 0;
    env.decayTime = 500000;
    env.releaseTime = 10000;
    env.attackVolume = 127;
    env.decayVolume = 127;

    ALKeyMap km;
    memset(&km, 0, sizeof(km));
    km.velocityMin = 0; km.velocityMax = 127;
    km.keyMin = 0; km.keyMax = 127;
    km.keyBase = 60;

    ALSound sound;
    memset(&sound, 0, sizeof(sound));
    sound.envelope = &env;
    sound.keyMap = &km;
    sound.wavetable = &wt;
    sound.samplePan = AL_PAN_CENTER;
    sound.sampleVolume = AL_VOL_FULL;
    sound.flags = 1;

    const ALSndId id = alSndpAllocate(&sndp, &sound);
    expect_true("sndp allocate id", id >= 0);
    alSndpSetSound(&sndp, id);
    alSndpSetPitch(&sndp, 1.0f);
    alSndpSetVol(&sndp, 0x5500);
    alSndpSetFXMix(&sndp, 0);
    alSndpPlay(&sndp);
    expect_int("sndp state stopped before callback", alSndpGetState(&sndp), AL_STOPPED);

    s16 out[1024];
    render_frames(out, 512);
    expect_int("sndp state playing after callback", alSndpGetState(&sndp), AL_PLAYING);
    const int early_raw = out[0] < 0 ? -out[0] : out[0];
    /* 0x5500 volume: (0x5500/32767)^2 * 0.7071 * 1000 = ~312. */
    expect_true("sndp preplay volume immediate audible", early_raw > 260);
    expect_true("sndp preplay volume immediate bounded", early_raw < 360);

    /* The first-frame level must not drift upward over time (the regression
       produced a slow fade-in over the 500 ms decay). */
    render_frames(out, 512);
    const int second = out[0] < 0 ? -out[0] : out[0];
    expect_true("sndp level stable on second frame", second > 260 && second < 360);

    alSndpStop(&sndp);
    for (int i = 0; i < 8; ++i) render_frames(out, 512);
    expect_int("sndp stopped after stop/release", alSndpGetState(&sndp), AL_STOPPED);
    alClose(&g_globals);
}

static void make_test_sound(ALSound* sound, ALEnvelope* env, ALKeyMap* km,
                            ALWaveTable* wt, ALRawLoop* loop,
                            ALMicroTime attack, ALMicroTime decay,
                            ALMicroTime release, u8 attack_vol, u8 decay_vol) {
    memset(wt, 0, sizeof(*wt));
    wt->base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt->len = RAW16_LEN;
    wt->type = AL_RAW16_WAVE;
    wt->flags = 1;
    wt->waveInfo.rawWave.loop = loop;
    memset(env, 0, sizeof(*env));
    env->attackTime = attack;
    env->decayTime = decay;
    env->releaseTime = release;
    env->attackVolume = attack_vol;
    env->decayVolume = decay_vol;
    memset(km, 0, sizeof(*km));
    km->velocityMin = 0; km->velocityMax = 127;
    km->keyMin = 0; km->keyMax = 127; km->keyBase = 60;
    memset(sound, 0, sizeof(*sound));
    sound->envelope = env;
    sound->keyMap = km;
    sound->wavetable = wt;
    sound->samplePan = AL_PAN_CENTER;
    sound->sampleVolume = AL_VOL_FULL;
    sound->flags = 1;
}

/* Session 55: stop during the pending PLAY/DECAY callback must not let the
   queued decay event override the release ramp. */
static void test_sndp_stop_before_callback_release(void) {
    init_synth(4);
    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 8;
    scfg.maxEvents = 64;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);

    static ALRawLoop loop;
    loop.start = 0; loop.end = 8; loop.count = 0xFFFFFFFFu;
    ALEnvelope env; ALKeyMap km; ALWaveTable wt; ALSound sound;
    make_test_sound(&sound, &env, &km, &wt, &loop,
                    0, 500000, 50000, 127, 127);

    const ALSndId id = alSndpAllocate(&sndp, &sound);
    expect_true("stop-before-callback alloc", id >= 0);
    alSndpSetSound(&sndp, id);
    alSndpSetPitch(&sndp, 1.0f);
    alSndpSetVol(&sndp, 0x4000);
    alSndpSetFXMix(&sndp, 0);
    alSndpPlay(&sndp);
    alSndpStop(&sndp); /* queued behind PLAY in the same callback */

    s16 out[1024];
    render_frames(out, 512);
    /* The release ramp (50 ms = 1600 samples) must have pulled the signal
       close to silence by sample 300..511; an unguarded decay event would
       keep the voice at full volume. */
    int late_peak = 0;
    for (int i = 300; i < 512; ++i) {
        int v = out[i * 2];
        if (v < 0) v = -v;
        if (v > late_peak) late_peak = v;
    }
    expect_true("stop-before-callback release decays", late_peak < 100);
    for (int f = 0; f < 24 && alSndpGetState(&sndp) != AL_STOPPED; ++f) {
        render_frames(out, 512);
    }
    expect_int("stop-before-callback reaches stopped",
               alSndpGetState(&sndp), AL_STOPPED);
    alClose(&g_globals);
}

/* Session 55: deallocating a stopped slot with a pending PLAY event must not
   leave stale events that start the next sound allocated in the same slot. */
static void test_sndp_deallocate_purges_pending_events(void) {
    init_synth(4);
    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 8;
    scfg.maxEvents = 64;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);

    static ALRawLoop loop;
    loop.start = 0; loop.end = 8; loop.count = 0xFFFFFFFFu;
    ALEnvelope env; ALKeyMap km; ALWaveTable wt; ALSound sound_a, sound_b;
    make_test_sound(&sound_a, &env, &km, &wt, &loop,
                    0, 500000, 10000, 127, 127);
    ALEnvelope env_b; ALKeyMap km_b; ALWaveTable wt_b;
    make_test_sound(&sound_b, &env_b, &km_b, &wt_b, &loop,
                    0, 500000, 10000, 127, 127);

    const ALSndId ida = alSndpAllocate(&sndp, &sound_a);
    expect_true("purge alloc a", ida >= 0);
    alSndpSetSound(&sndp, ida);
    alSndpSetVol(&sndp, 0x4000);
    alSndpPlay(&sndp);
    /* Slot state is still AL_STOPPED before the audio callback runs. */
    expect_int("purge state stopped before callback",
               alSndpGetState(&sndp), AL_STOPPED);
    alSndpDeallocate(&sndp, ida);
    const ALSndId idb = alSndpAllocate(&sndp, &sound_b);
    expect_int("purge slot reused", idb, ida);
    alSndpSetSound(&sndp, idb);
    /* Deliberately do not call alSndpPlay for sound B. */
    SssvAudioRuntimeMetrics m0, m1;
    sssv_audio_get_runtime_metrics(&m0);
    s16 out[64];
    render_frames(out, 16);
    sssv_audio_get_runtime_metrics(&m1);
    expect_int("purge stale play does not start new sound",
               alSndpGetState(&sndp), AL_STOPPED);
    expect_int("purge no voice started",
               (int)(m1.sfx_voices_started - m0.sfx_voices_started), 0);
    alSndpDeallocate(&sndp, idb);
    alClose(&g_globals);
}

/* Session 55: an event already latched ahead in sndp->nextEvent must also be
   purged when its slot is deallocated/reused. */
static void test_sndp_purge_latched_event(void) {
    init_synth(4);
    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 4;
    scfg.maxEvents = 64;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);

    static ALRawLoop loop;
    loop.start = 0; loop.end = 8; loop.count = 0xFFFFFFFFu;
    ALEnvelope env; ALKeyMap km; ALWaveTable wt; ALSound sound_a, sound_b;
    make_test_sound(&sound_a, &env, &km, &wt, &loop,
                    0, 500000, 10000, 127, 127);
    ALEnvelope env_b; ALKeyMap km_b; ALWaveTable wt_b;
    make_test_sound(&sound_b, &env_b, &km_b, &wt_b, &loop,
                    0, 500000, 10000, 127, 127);

    const ALSndId ida = alSndpAllocate(&sndp, &sound_a);
    expect_true("latched alloc a", ida >= 0);
    alSndpSetSound(&sndp, ida);
    alSndpSetVol(&sndp, 0x4000);
    alSndpPlayAt(&sndp, 32000);
    s16 out[1024];
    render_frames(out, 512);
    render_frames(out, 512);
    /* The delayed PLAY event is now latched ahead in nextEvent. */
    expect_int("latched play event pending", sndp.nextEvent.type, 0);
    expect_int("latched state still stopped", alSndpGetState(&sndp), AL_STOPPED);
    alSndpDeallocate(&sndp, ida);
    const ALSndId idb = alSndpAllocate(&sndp, &sound_b);
    expect_int("latched slot reused", idb, ida);
    alSndpSetSound(&sndp, idb);
    SssvAudioRuntimeMetrics m0, m1;
    sssv_audio_get_runtime_metrics(&m0);
    for (int i = 0; i < 4; ++i) {
        render_frames(out, 512);
    }
    sssv_audio_get_runtime_metrics(&m1);
    expect_int("latched stale play does not start new sound",
               alSndpGetState(&sndp), AL_STOPPED);
    expect_int("latched no voice started",
               (int)(m1.sfx_voices_started - m0.sfx_voices_started), 0);
    expect_int("latched no play started",
               (int)(m1.sfx_plays_started - m0.sfx_plays_started), 0);
    alSndpDeallocate(&sndp, idb);
    expect_int("latched runtime clear", sssv_audio_failed(), 0);
    alClose(&g_globals);
}

/* Session 55: eight-slot utilization, multiple sounds starting in one audio
   frame, completion and slot recycling. */
static void test_sndp_eight_slots_and_recycling(void) {
    init_synth(20);
    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 8;
    scfg.maxEvents = 256;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);

    static ALRawLoop loop;
    loop.start = 0; loop.end = 8; loop.count = 0xFFFFFFFFu;
    ALEnvelope env; ALKeyMap km; ALWaveTable wt; ALSound sound;
    make_test_sound(&sound, &env, &km, &wt, &loop,
                    0, 30000, 5000, 127, 127);

    ALSndId ids[8];
    for (int i = 0; i < 8; ++i) {
        ids[i] = alSndpAllocate(&sndp, &sound);
        expect_int("eight-slot allocate id", ids[i], i);
    }
    expect_int("ninth allocation rejected", alSndpAllocate(&sndp, &sound), -1);
    for (int i = 0; i < 8; ++i) {
        alSndpSetSound(&sndp, ids[i]);
        alSndpSetPitch(&sndp, 1.0f);
        alSndpSetVol(&sndp, 0x5500);
        alSndpSetFXMix(&sndp, 0);
        alSndpPlay(&sndp);
    }
    SssvAudioRuntimeMetrics m0, m1;
    sssv_audio_get_runtime_metrics(&m0);
    s16 out[1024];
    render_frames(out, 512);
    sssv_audio_get_runtime_metrics(&m1);
    expect_int("eight simultaneous sfx voices started",
               (int)(m1.sfx_voices_started - m0.sfx_voices_started), 8);
    expect_int("eight simultaneous sfx plays started",
               (int)(m1.sfx_plays_started - m0.sfx_plays_started), 8);
    expect_int("eight simultaneous no steal",
               (int)(m1.voices_stolen - m0.voices_stolen), 0);
    for (int i = 0; i < 8; ++i) {
        alSndpSetSound(&sndp, ids[i]);
        expect_int("eight slot playing", alSndpGetState(&sndp), AL_PLAYING);
    }
    /* Let the finite decay (30 ms) and release finish, then recycle. */
    for (int f = 0; f < 16; ++f) {
        render_frames(out, 512);
    }
    for (int i = 0; i < 8; ++i) {
        alSndpSetSound(&sndp, ids[i]);
        expect_int("eight slot completed", alSndpGetState(&sndp), AL_STOPPED);
        alSndpDeallocate(&sndp, ids[i]);
    }
    sssv_audio_get_runtime_metrics(&m1);
    expect_int("eight slots freed voices",
               (int)(m1.sfx_voices_freed - m0.sfx_voices_freed), 8);
    expect_int("eight slots completed",
               (int)(m1.sfx_plays_completed - m0.sfx_plays_completed), 8);
    ALSndId reused[8];
    for (int i = 0; i < 8; ++i) {
        reused[i] = alSndpAllocate(&sndp, &sound);
        expect_int("eight-slot recycle id", reused[i], i);
    }
    for (int i = 0; i < 8; ++i) {
        alSndpDeallocate(&sndp, reused[i]);
    }
    expect_int("eight-slot runtime clear", sssv_audio_failed(), 0);
    alClose(&g_globals);
}

/* Session 55: repeated playback of one sample and rapid alternating sounds. */
static void test_sndp_repeated_and_alternating(void) {
    init_synth(20);
    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 8;
    scfg.maxEvents = 256;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);

    static ALRawLoop loop;
    loop.start = 0; loop.end = 8; loop.count = 0xFFFFFFFFu;
    ALEnvelope env_a; ALKeyMap km_a; ALWaveTable wt_a; ALSound sound_a;
    make_test_sound(&sound_a, &env_a, &km_a, &wt_a, &loop,
                    0, 120000, 4000, 127, 127);
    ALEnvelope env_b; ALKeyMap km_b; ALWaveTable wt_b; ALSound sound_b;
    make_test_sound(&sound_b, &env_b, &km_b, &wt_b, &loop,
                    0, 120000, 4000, 127, 127);

    s16 out[1024];
    SssvAudioRuntimeMetrics m0, m1;
    sssv_audio_get_runtime_metrics(&m0);
    for (int rep = 0; rep < 4; ++rep) {
        const ALSndId id = alSndpAllocate(&sndp, &sound_a);
        expect_true("repeat allocate", id >= 0);
        alSndpSetSound(&sndp, id);
        alSndpSetPitch(&sndp, 1.0f + 0.25f * (float)rep);
        alSndpSetVol(&sndp, 0x5000);
        alSndpSetFXMix(&sndp, 0);
        alSndpPlay(&sndp);
        render_frames(out, 512);
        for (int f = 0; f < 24 && alSndpGetState(&sndp) != AL_STOPPED; ++f) {
            render_frames(out, 512);
        }
        expect_int("repeat completed", alSndpGetState(&sndp), AL_STOPPED);
        alSndpDeallocate(&sndp, id);
    }
    sssv_audio_get_runtime_metrics(&m1);
    expect_int("repeat four voices",
               (int)(m1.sfx_voices_started - m0.sfx_voices_started), 4);

    /* Rapidly alternate two sounds started in the same audio frame. */
    sssv_audio_get_runtime_metrics(&m0);
    const ALSndId a = alSndpAllocate(&sndp, &sound_a);
    const ALSndId b = alSndpAllocate(&sndp, &sound_b);
    expect_true("alternate allocs", a >= 0 && b >= 0 && a != b);
    alSndpSetSound(&sndp, a);
    alSndpSetPitch(&sndp, 0.75f);
    alSndpSetVol(&sndp, 0x5000);
    alSndpPlay(&sndp);
    alSndpSetSound(&sndp, b);
    alSndpSetPitch(&sndp, 1.5f);
    alSndpSetVol(&sndp, 0x4000);
    alSndpPlay(&sndp);
    render_frames(out, 512);
    alSndpSetSound(&sndp, a);
    expect_int("alternate a playing", alSndpGetState(&sndp), AL_PLAYING);
    alSndpSetSound(&sndp, b);
    expect_int("alternate b playing", alSndpGetState(&sndp), AL_PLAYING);
    sssv_audio_get_runtime_metrics(&m1);
    expect_int("alternate two voices started",
               (int)(m1.sfx_voices_started - m0.sfx_voices_started), 2);
    expect_int("alternate two plays started",
               (int)(m1.sfx_plays_started - m0.sfx_plays_started), 2);
    int alt_peak = 0;
    for (int i = 0; i < 512 * 2; ++i) {
        int v = out[i];
        if (v < 0) v = -v;
        if (v > alt_peak) alt_peak = v;
    }
    expect_true("alternate produced mixed PCM", alt_peak > 50);
    alSndpSetSound(&sndp, a);
    alSndpStop(&sndp);
    alSndpSetSound(&sndp, b);
    alSndpStop(&sndp);
    for (int f = 0; f < 16; ++f) {
        render_frames(out, 512);
    }
    alSndpSetSound(&sndp, a);
    expect_int("alternate a completed", alSndpGetState(&sndp), AL_STOPPED);
    alSndpSetSound(&sndp, b);
    expect_int("alternate b completed", alSndpGetState(&sndp), AL_STOPPED);
    alSndpDeallocate(&sndp, a);
    alSndpDeallocate(&sndp, b);
    expect_int("alternate runtime clear", sssv_audio_failed(), 0);
    alClose(&g_globals);
}

/* Session 55: same-timestamp scalar controls stay FIFO (last pan/pitch wins)
   and the SNDP pitch value affects decoded resampling. */
static void test_synth_scalar_order_and_sndp_pitch(void) {
    init_synth(4);
    static ALRawLoop raw_loop;
    raw_loop.start = 0; raw_loop.end = 8; raw_loop.count = 0xFFFFFFFFu;
    ALWaveTable wt;
    memset(&wt, 0, sizeof(wt));
    wt.base = (u8*)(uintptr_t)(TBASE + RAW16_OFF);
    wt.len = RAW16_LEN;
    wt.type = AL_RAW16_WAVE;
    wt.flags = 1;
    wt.waveInfo.rawWave.loop = &raw_loop;

    ALVoiceConfig vc;
    vc.priority = 5; vc.fxBus = 0; vc.unityPitch = 0;
    expect_int("scalar alloc", alSynAllocVoice(g_synth, &g_voices[0], &vc), 1);
    alSynStartVoice(g_synth, &g_voices[0], &wt);
    alSynSetPan(g_synth, &g_voices[0], AL_PAN_LEFT);
    alSynSetPitch(g_synth, &g_voices[0], 1.0f);
    alSynSetPan(g_synth, &g_voices[0], AL_PAN_RIGHT);
    alSynSetPitch(g_synth, &g_voices[0], 2.0f);
    alSynSetVol(g_synth, &g_voices[0], 0x4000, 0);
    s16 out[1024];
    render_frames(out, 512);
    expect_true("scalar final pan right silences left",
                out[0] > -4 && out[0] < 4);
    expect_true("scalar final pan right audible right",
                out[1] > 230 && out[1] < 270);
    /* Pitch 2 advances two samples: frame 1 uses raw sample index 2 (+2000)
       instead of index 1 (-1000), so it stays positive at 0x4000 gain. */
    expect_true("scalar final pitch 2 advances two samples", out[3] > 100);
    alSynStopVoice(g_synth, &g_voices[0]);
    alSynFreeVoice(g_synth, &g_voices[0]);

    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 4;
    scfg.maxEvents = 64;
    scfg.heap = &g_synth_hp;
    ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);
    ALEnvelope env; ALKeyMap km; ALSound sound;
    make_test_sound(&sound, &env, &km, &wt, &raw_loop,
                    0, 100000, 10000, 127, 127);
    const ALSndId id = alSndpAllocate(&sndp, &sound);
    expect_true("sndp pitch alloc", id >= 0);
    alSndpSetSound(&sndp, id);
    alSndpSetPitch(&sndp, 2.0f);
    alSndpSetVol(&sndp, 0x4000);
    alSndpPlay(&sndp);
    render_frames(out, 512);
    expect_true("sndp pitch 2 advances two samples", out[3] > 100);
    alSndpStop(&sndp);
    for (int f = 0; f < 8; ++f) render_frames(out, 512);
    alSndpDeallocate(&sndp, id);
    expect_int("scalar/sndp pitch runtime clear", sssv_audio_failed(), 0);
    alClose(&g_globals);
}

int main(void) {
    test_heap_list_events();
    test_bank_parse();
    test_bank_malformed();
    test_seqfile_parse();
    test_cseq_parse();
    test_cseq_positive_delta_multitrack();
    test_synth_raw16_and_controls();
    test_synth_adpcm_loop_and_stealing();
    test_subsample_player_delta();
    test_synth_same_time_volume_order();
    test_output_gains();
    test_synth_volume_sequence_fifo();
    test_synth_many_zero_delta_events();
    test_synth_volume_ramp_still_ramps();
    test_sndp_preplay_volume_semantics();
    test_sndp_stop_before_callback_release();
    test_sndp_deallocate_purges_pending_events();
    test_sndp_purge_latched_event();
    test_sndp_eight_slots_and_recycling();
    test_sndp_repeated_and_alternating();
    test_synth_scalar_order_and_sndp_pitch();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
