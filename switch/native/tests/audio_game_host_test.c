/*
 * Host integration regression for the original SSSV audio manager and compact
 * sequence player running on the native 2.0I AL runtime.
 *
 * Compiles the real staged audiomgr.c and pinned csplayer.c with host doubles
 * for the OS/DMA layer and synthetic AI hooks. Reads the owner-provided ROM
 * only when passed on the command line (never committed); reports only counts
 * and PCM statistics and optionally writes local-only WAV evidence.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <ultra64.h>
#include <PR/sched.h>
#include <PR/libaudio.h>

#include "sssvnx_audio_hooks.h"
#include "audio_ai.h"

#define EXTRA_SAMPLES 180

/* ---- host game symbols / declarations ---------------------------------- */
s32 gRefreshRate = 60;
OSSched sc;

typedef struct {
    void (*entry)(void*);
    void* arg;
    int started;
} HostThreadState;
static HostThreadState g_last_thread;

/* Host OSMesgQueue replacement (minimal non-blocking shell for init). */
void osCreateMesgQueue(OSMesgQueue* mq, OSMesg* msgBuf, s32 count) {
    if (mq != NULL) {
        mq->mtqueue = NULL;
        mq->fullqueue = NULL;
        mq->validCount = 0;
        mq->first = 0;
        mq->msgCount = count;
        mq->msg = msgBuf;
    }
}
s32 osRecvMesg(OSMesgQueue* mq, OSMesg* msg, s32 flag) {
    (void)mq; (void)msg; (void)flag;
    return -1;
}
s32 osSendMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    (void)mq; (void)msg; (void)flag;
    return 0;
}
s32 osJamMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    (void)mq; (void)msg; (void)flag;
    return 0;
}
void osCreateThread(OSThread* t, OSId id, void (*entry)(void*), void* arg,
                    void* sp, OSPri p) {
    (void)t; (void)id; (void)sp; (void)p;
    g_last_thread.entry = entry;
    g_last_thread.arg = arg;
    g_last_thread.started = 0;
}
void osStartThread(OSThread* t) {
    (void)t;
    g_last_thread.started = 1;
}
void osScAddClient(OSSched* s, OSScClient* c, OSMesgQueue* msgQ) {
    (void)s; (void)c; (void)msgQ;
}
OSMesgQueue* osScGetCmdQ(OSSched* s) {
    (void)s;
    return NULL;
}
u32 osSetIntMask(u32 mask) {
    (void)mask;
    return 0;
}
void osWritebackDCacheAll(void) {}
void osSyncPrintf(const char* fmt, ...) {
    (void)fmt;
}
s32 osPiStartDma(OSIoMesg* mb, s32 priority, s32 direction, u32 devAddr,
                 void* vAddr, u32 nbytes, OSMesgQueue* mq) {
    (void)mb; (void)priority; (void)direction; (void)devAddr;
    (void)vAddr; (void)nbytes; (void)mq;
    return 0;
}

/* Long-lived ucode identifiers (pointer comparisons only). */
long long int aspMainTextStart[1] = { 0 };
long long int aspMainDataStart[1] = { 0 };
long long int rspbootTextStart[1] = { 0 };
long long int rspbootTextEnd[1] = { 0 };

/* ROM backing read by the host DMA shim. */
static uint8_t* g_rom;
static uint32_t g_rom_size;

void dma_read(u8* devAddr, void* vAddr, s32 nbytes) {
    const uint32_t off = (uint32_t)(uintptr_t)devAddr;
    if (nbytes < 0 || vAddr == NULL || off > g_rom_size ||
        (uint32_t)nbytes > g_rom_size - off) {
        printf("HOST_DMA_REJECT off=0x%X bytes=%d\n", (unsigned)off, (int)nbytes);
        return;
    }
    memcpy(vAddr, g_rom + off, (size_t)nbytes);
}

/* Token map for the audio output buffer pointer passed through
   osVirtualToPhysical(). */
static void* g_tokens[32];
static uint32_t g_token_count;
u32 osVirtualToPhysical(void* addr) {
    for (uint32_t i = 0; i < g_token_count; ++i) {
        if (g_tokens[i] == addr) {
            return 0x20000000u + i;
        }
    }
    if (g_token_count >= 32) {
        return 0;
    }
    const uint32_t idx = g_token_count++;
    g_tokens[idx] = addr;
    return 0x20000000u + idx;
}
static void* resolve_token(uint32_t token) {
    if (token < 0x20000000u) {
        return NULL;
    }
    const uint32_t idx = token - 0x20000000u;
    if (idx >= g_token_count) {
        return NULL;
    }
    return g_tokens[idx];
}

/* ---- original game entry points under test ------------------------------ */
extern void initialise_audio(s32* arg0);
extern void func_801328F8(void);
extern void play_sound_effect(s16 id, s16 arg1, s16 volume, f32 pitch, u8 pan);
extern void stop_all_sounds(void);
extern s16 get_used_sound_count(void);
extern s16 gCurrentMusicTrack;
extern s16 frameSize;
extern s16 minFrameSize;
extern s16 gMusicChannel1NoteOn;
extern f32 gMusicSpeakerVolumeScale;
extern s16 gMusicVolumeScale;
extern s16 D_801546E0;

#define MUSIC_TRACK_TITLE_SCREEN 19

/* ---- fake AI clock and sink -------------------------------------------- */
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

static uint64_t g_now_ns;
static uint64_t host_now_ns(void* user) { (void)user; return g_now_ns; }
typedef struct {
    uint32_t calls;
    uint32_t frames;
    uint32_t last_frames;
    uint32_t nonzero_frames;
} HostSink;
static HostSink g_sink;
static int host_submit(void* user, const int16_t* pcm, uint32_t frames,
                       uint32_t* accepted) {
    HostSink* s = (HostSink*)user;
    ++s->calls;
    s->frames += frames;
    s->last_frames = frames;
    for (uint32_t i = 0; i < frames * 2u; ++i) {
        if (pcm[i] != 0) {
            ++s->nonzero_frames;
        }
    }
    if (accepted != NULL) {
        *accepted = frames;
    }
    return 0;
}

/* ---- WAV capture ------------------------------------------------------- */
typedef struct {
    int16_t* samples;
    size_t count;      /* stereo sample pairs */
    size_t capacity;
    uint64_t nonzero;
    uint64_t peak;
    double sum_sq;
} PcmCapture;

static void capture_init(PcmCapture* c, size_t max_frames) {
    memset(c, 0, sizeof(*c));
    c->samples = (int16_t*)malloc(max_frames * 4u);
    c->capacity = max_frames;
}
static void capture_add(PcmCapture* c, const int16_t* pcm, uint32_t frames) {
    for (uint32_t i = 0; i < frames && c->count < c->capacity; ++i) {
        const int16_t l = pcm[i * 2];
        const int16_t r = pcm[i * 2 + 1];
        c->samples[c->count * 2] = l;
        c->samples[c->count * 2 + 1] = r;
        ++c->count;
        if (l != 0) ++c->nonzero;
        if (r != 0) ++c->nonzero;
        const uint64_t al = l < 0 ? (uint64_t)(-(int64_t)l) : (uint64_t)l;
        const uint64_t ar = r < 0 ? (uint64_t)(-(int64_t)r) : (uint64_t)r;
        if (al > c->peak) c->peak = al;
        if (ar > c->peak) c->peak = ar;
        c->sum_sq += (double)l * l + (double)r * r;
    }
}
static void capture_stats(const char* label, PcmCapture* c) {
    double rms = 0.0;
    if (c->count > 0) {
        rms = sqrt(c->sum_sq / (double)(c->count * 2u));
    }
    printf("HOST_PCM %s frames=%zu nonzero=%llu peak=%llu rms_milli=%llu\n",
           label, c->count, (unsigned long long)c->nonzero,
           (unsigned long long)c->peak, (unsigned long long)(rms * 1000.0));
}
static void write_wav(const char* path, const PcmCapture* c) {
    if (path == NULL || path[0] == '\0') {
        return;
    }
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        printf("HOST_WAV open_failed=%s\n", path);
        return;
    }
    const uint32_t data_bytes = (uint32_t)(c->count * 4u);
    const uint32_t riff_size = 36u + data_bytes;
    uint8_t h[44];
    memcpy(h + 0, "RIFF", 4);
    h[4] = (uint8_t)(riff_size); h[5] = (uint8_t)(riff_size >> 8);
    h[6] = (uint8_t)(riff_size >> 16); h[7] = (uint8_t)(riff_size >> 24);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16; h[17] = 0; h[18] = 0; h[19] = 0;
    h[20] = 1; h[21] = 0;              /* PCM */
    h[22] = 2; h[23] = 0;              /* channels */
    h[24] = 0x00; h[25] = 0x7D; h[26] = 0; h[27] = 0; /* 32000 Hz */
    h[28] = 0x00; h[29] = 0xF4; h[30] = 0x01; h[31] = 0; /* byte rate 128000 */
    h[32] = 4; h[33] = 0;
    h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4);
    h[40] = (uint8_t)(data_bytes); h[41] = (uint8_t)(data_bytes >> 8);
    h[42] = (uint8_t)(data_bytes >> 16); h[43] = (uint8_t)(data_bytes >> 24);
    fwrite(h, 1, sizeof(h), f);
    fwrite(c->samples, 1, data_bytes, f);
    fclose(f);
    printf("HOST_WAV path=%s frames=%zu bytes=%u\n", path, c->count, data_bytes);
}

/* ---- simulated 60 Hz game retrace driving the original audio path ------ */
static int16_t g_audio_buf[2][2048 * 2];
static int g_cur_buf;
static int g_have_prev;
static int g_prev_buf;
static uint32_t g_prev_frames;
static uint64_t g_tick;

static void run_audio_ticks(int ticks, PcmCapture* capture) {
    Acmd cmds[4];
    for (int t = 0; t < ticks; ++t) {
        g_now_ns = (g_tick * 1000000000ULL) / 60ULL;
        ++g_tick;
        if (g_have_prev) {
            const int32_t rc = osAiSetNextBuffer(
                g_audio_buf[g_prev_buf], g_prev_frames * 4u);
            expect_int("AI submit accepted", rc, 0);
        }
        const int samples_left = (int)(osAiGetLength() >> 2);
        int frame_samples =
            (16 + ((int)frameSize - samples_left + EXTRA_SAMPLES)) & ~0xf;
        if (frame_samples < (int)minFrameSize) {
            frame_samples = (int)minFrameSize;
        }
        func_801328F8();
        s32 cmd_len = 0;
        /* The shim interns only the current output buffer; the token resolver
           maps it back to the exact host pointer passed to alAudioFrame. */
        g_token_count = 0;
        const u32 token = osVirtualToPhysical(g_audio_buf[g_cur_buf]);
        Acmd* end = alAudioFrame(cmds, &cmd_len,
                                 (s16*)(uintptr_t)token, frame_samples);
        (void)end;
        expect_int("audio frame cmdLen", cmd_len, 1);
        expect_int("audio frame opcode", (int)((cmds[0].words.w0 >> 24) & 0xFF), 0);
        if (capture != NULL) {
            capture_add(capture, g_audio_buf[g_cur_buf], (uint32_t)frame_samples);
        }
        g_prev_buf = g_cur_buf;
        g_prev_frames = (uint32_t)frame_samples;
        g_have_prev = 1;
        g_cur_buf ^= 1;
    }
}

static void flush_last_buffer(void) {
    if (g_have_prev) {
        g_now_ns = (g_tick * 1000000000ULL) / 60ULL;
        ++g_tick;
        const int32_t rc = osAiSetNextBuffer(g_audio_buf[g_prev_buf],
                                             g_prev_frames * 4u);
        expect_int("AI flush accepted", rc, 0);
        g_have_prev = 0;
    }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: audio_game_host_test <rom.z64> [title.wav] [sfx.wav]\n");
        return 2;
    }
    FILE* rf = fopen(argv[1], "rb");
    if (rf == NULL) {
        printf("RESULT: SKIP missing_rom\n");
        return 77;
    }
    fseek(rf, 0, SEEK_END);
    long rom_len = ftell(rf);
    fseek(rf, 0, SEEK_SET);
    if (rom_len <= 0) {
        fclose(rf);
        printf("RESULT: FAIL rom_empty\n");
        return 1;
    }
    g_rom = (uint8_t*)malloc((size_t)rom_len);
    g_rom_size = (uint32_t)rom_len;
    if (fread(g_rom, 1, (size_t)rom_len, rf) != (size_t)rom_len) {
        fclose(rf);
        printf("RESULT: FAIL rom_read\n");
        return 1;
    }
    fclose(rf);

    sssv_audio_runtime_reset();
    sssv_audio_runtime_set_rom(g_rom, g_rom_size);
    sssv_audio_runtime_set_output_resolver(resolve_token);
    sssv_audio_ai_reset();
    SssvAudioAiHooks hooks;
    hooks.now_ns = host_now_ns;
    hooks.submit = host_submit;
    hooks.user = &g_sink;
    sssv_audio_ai_bind(&hooks);
    memset(&g_sink, 0, sizeof(g_sink));
    g_tick = 0;
    g_have_prev = 0;

    initialise_audio(NULL); /* original entry point, no OS thread started here */
    expect_int("audio runtime not failed after init", sssv_audio_failed(), 0);
    expect_true("audio initialise marker path executed", g_last_thread.started != 0);

    SssvAudioRuntimeMetrics m;
    sssv_audio_get_runtime_metrics(&m);
    printf("HOST_INIT banks=%u instruments=%u sounds=%u loops=%u books=%u "
           "sequences=%u heap_used=%u heap_peak=%u arena_peak=%u\n",
           m.banks, m.instruments, m.sounds, m.loops, m.books, m.sequences,
           m.heap_used, m.heap_peak, m.native_arena_peak);
    expect_int("bank files parsed", m.bank_files, 2);
    expect_int("banks parsed", m.banks, 2);
    expect_int("instruments parsed", m.instruments, 318);
    expect_int("sounds parsed", m.sounds, 381);
    expect_int("loops parsed", m.loops, 110);
    expect_int("books parsed", m.books, 381);
    expect_int("sequences registered", m.sequences, 30);
    expect_true("heap fits original budget", m.heap_used <= 278000);

    /* Title-screen music: track 19 -> sequence index 18 through the original
       game music-selection and alCSeq/alCSP player path. */
    PcmCapture title;
    capture_init(&title, 32000u * 5u);
    /* Title screen setup (overlay1_6384F0.c case 3). */
    gMusicSpeakerVolumeScale = 1.0f;
    D_801546E0 = 2048;
    gMusicVolumeScale = 2048;
    gCurrentMusicTrack = MUSIC_TRACK_TITLE_SCREEN;
    run_audio_ticks(240, &title);
    capture_stats("title", &title);
    expect_int("title runtime clear of failure", sssv_audio_failed(), 0);
    expect_true("title music produced PCM", title.peak > 200);
    expect_true("title music nonzero", title.nonzero > title.count / 4u);
    sssv_audio_get_runtime_metrics(&m);
    printf("HOST_TITLE voices_started=%llu voices_freed=%llu frames=%llu "
           "clipped=%llu events=%llu\n",
           (unsigned long long)m.voices_started,
           (unsigned long long)m.voices_freed,
           (unsigned long long)m.frames_generated,
           (unsigned long long)m.clipped_samples,
           (unsigned long long)m.events_posted);
    expect_true("title music allocated notes/voices", m.voices_started >= 4);
    expect_true("title music no audio failure", sssv_audio_failed() == 0);
    write_wav(argc > 2 ? argv[2] : NULL, &title);
    free(title.samples);

    /* Stop music and drain before testing an original game-triggered SFX. */
    stop_all_sounds();
    gCurrentMusicTrack = 0;
    run_audio_ticks(90, NULL);
    expect_int("post-stop runtime clear of failure", sssv_audio_failed(), 0);

    PcmCapture sfx;
    capture_init(&sfx, 32000u * 3u);
    const uint64_t voices_before = m.voices_started;
    const uint32_t sink_calls_before = g_sink.calls;
    play_sound_effect(143, 0, 0x5000, 1.0f, 64);
    run_audio_ticks(120, &sfx);
    capture_stats("sfx", &sfx);
    sssv_audio_get_runtime_metrics(&m);
    printf("HOST_SFX voices_started=%llu voices_freed=%llu failed=%d "
           "sink_calls_delta=%u used_sound_count=%d\n",
           (unsigned long long)m.voices_started,
           (unsigned long long)m.voices_freed, sssv_audio_failed(),
           (unsigned)(g_sink.calls - sink_calls_before),
           (int)get_used_sound_count());
    expect_true("SFX produced nonzero PCM", sfx.nonzero > 0 && sfx.peak > 100);
    expect_true("SFX allocated a voice through original player",
                m.voices_started > voices_before);
    expect_true("SFX freed voice after release", m.voices_freed > 0);
    expect_int("SFX runtime clear of failure", sssv_audio_failed(), 0);
    write_wav(argc > 3 ? argv[3] : NULL, &sfx);
    free(sfx.samples);

    flush_last_buffer();
    SssvAudioAiMetrics ai;
    sssv_audio_ai_get_metrics(&ai);
    printf("HOST_AI submitted=%llu accepted=%llu rejected=%llu underrun=%llu "
           "overrun=%llu errors=%llu sink_frames=%u sink_nonzero=%u\n",
           (unsigned long long)ai.submitted_frames,
           (unsigned long long)ai.accepted_frames,
           (unsigned long long)ai.rejected_frames,
           (unsigned long long)ai.underrun_frames,
           (unsigned long long)ai.overrun_frames,
           (unsigned long long)ai.submit_errors,
           g_sink.frames, g_sink.nonzero_frames);
    expect_true("AI accepted submitted PCM", ai.accepted_frames > 100000);
    expect_int("AI no rejected frames", ai.rejected_frames, 0);
    expect_int("AI no submit errors", ai.submit_errors, 0);
    expect_true("AI sink saw nonzero PCM", g_sink.nonzero_frames > 1000);

    free(g_rom);
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
