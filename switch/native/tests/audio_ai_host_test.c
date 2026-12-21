/*
 * Host regression for the SSSV-NX AI buffer timing and submission module.
 *
 * Uses an injected monotonic clock and submit sink so every queue transition,
 * osAiGetLength byte value, underrun, overrun, dropped submission and the
 * long-duration sample clock are deterministic and independent of SDL.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio_ai.h"

/* Test-controlled fast-forward speed hook (strong definition overrides the
   weak reference in audio_ai.c, which is standalone in host builds). */
static int g_ff_speed = 1;
int sssv_native_mods_fast_forward_speed(void) {
    return g_ff_speed;
}

static int g_checks;
static int g_failures;

static void expect_int(const char* label, int64_t got, int64_t want) {
    ++g_checks;
    if (got != want) {
        ++g_failures;
        printf("FAIL %s got=%lld want=%lld\n", label, (long long)got, (long long)want);
    }
}

static uint64_t g_now_ns;
static uint64_t now_ns(void* user) {
    (void)user;
    return g_now_ns;
}

typedef struct {
    int calls;
    int reject_calls;
    int reject_after;
    uint32_t frames[32];
    uint32_t accepted[32];
    int16_t first_sample[32];
    int16_t last_sample[32];
    uint32_t total_frames;
    uint32_t total_accepted;
} FakeSink;

static FakeSink g_sink;

static int sink_submit(void* user, const int16_t* pcm, uint32_t frames, uint32_t* accepted) {
    FakeSink* s = (FakeSink*)user;
    int idx = s->calls;
    if (idx < 32) {
        s->frames[idx] = frames;
        s->first_sample[idx] = frames ? pcm[0] : 0;
        s->last_sample[idx] = frames ? pcm[(frames * 2) - 1] : 0;
    }
    ++s->calls;
    if (s->reject_calls && idx >= s->reject_after) {
        if (accepted) *accepted = 0;
        if (idx < 32) s->accepted[idx] = 0;
        expect_int("reject path invoked", 1, 1);
        return -1;
    }
    uint32_t acc = frames;
    if (accepted) *accepted = acc;
    if (idx < 32) s->accepted[idx] = acc;
    s->total_frames += frames;
    s->total_accepted += acc;
    return 0;
}

static void reset_all(uint32_t rate) {
    g_ff_speed = 1;
    SssvAudioAiHooks hooks;
    hooks.now_ns = now_ns;
    hooks.submit = sink_submit;
    hooks.user = &g_sink;
    memset(&g_sink, 0, sizeof(g_sink));
    g_now_ns = 0;
    sssv_audio_ai_reset();
    sssv_audio_ai_bind(&hooks);
    int32_t rc = osAiSetFrequency(rate);
    expect_int("set frequency", rc, (int32_t)rate);
}

static void submit_buffer(int16_t* pcm, uint32_t frames) {
    for (uint32_t i = 0; i < frames * 2; ++i) {
        pcm[i] = (int16_t)(i + 1);
    }
    int32_t rc = osAiSetNextBuffer(pcm, frames * 4);
    expect_int("submit accepted", rc, 0);
}

static void test_validation_and_rate(void) {
    reset_all(32000);
    int16_t pcm[256];
    expect_int("null buffer rejected", osAiSetNextBuffer(NULL, 640), -1);
    expect_int("zero len rejected", osAiSetNextBuffer(pcm, 0), -1);
    expect_int("len multiple 8", osAiSetNextBuffer(pcm, 12), -1);
    expect_int("len max", osAiSetNextBuffer(pcm, 262144u + 8u), -1);
    /* 8-byte aligned but not 16 is valid hardware alignment. */
    expect_int("freq too low", osAiSetFrequency(1000), 0);
    expect_int("freq too high", osAiSetFrequency(192000), 0);
    expect_int("no submit on reject", g_sink.calls, 0);
    expect_int("fake clock kept", g_now_ns, 0);
}

static void test_current_buffer_and_double_buffering(void) {
    int16_t a[640], b[640];
    reset_all(32000);
    submit_buffer(a, 160); /* 5 ms at 32000 Hz */
    expect_int("submit calls 1", g_sink.calls, 1);
    expect_int("submit frames 1", g_sink.frames[0], 160);
    expect_int("submit sample first", g_sink.first_sample[0], 1);
    expect_int("submit sample last", g_sink.last_sample[0], 320);
    expect_int("immediate length", osAiGetLength(), 640);

    g_now_ns = 2000000ULL; /* 2 ms = 64 frames consumed, 96 remain */
    expect_int("length at 2ms", osAiGetLength(), 96 * 4);

    submit_buffer(b, 160); /* queued behind a; a still has 96 frames */
    expect_int("queued length unchanged", osAiGetLength(), 96 * 4);

    g_now_ns = 5000000ULL; /* a ends exactly at 5ms; b becomes current */
    expect_int("promoted full length", osAiGetLength(), 640);

    g_now_ns = 6000000ULL; /* 1ms = 32 frames consumed from b */
    expect_int("b remaining", osAiGetLength(), (160 - 32) * 4);

    g_now_ns = 10000000ULL; /* b ended at 10ms */
    expect_int("empty length", osAiGetLength(), 0);

    SssvAudioAiMetrics m;
    sssv_audio_ai_get_metrics(&m);
    expect_int("metrics submitted frames", m.submitted_frames, 320);
    expect_int("metrics accepted frames", m.accepted_frames, 320);
    expect_int("metrics current pushes", m.buffers_completed, 2);
    expect_int("metrics underrun 0 before overrun", m.underrun_frames, 0);
    g_now_ns = 12000000ULL; /* 2ms into silence -> 64 frames underrun */
    expect_int("underrun length zero", osAiGetLength(), 0);
    sssv_audio_ai_get_metrics(&m);
    expect_int("underrun frames counted", m.underrun_frames, 64);
}

static void test_queue_capacity_and_rejections(void) {
    int16_t pcm[64];
    reset_all(32000);
    for (uint32_t i = 0; i < SSSV_AUDIO_AI_MAX_BUFFERS; ++i) {
        submit_buffer(pcm, 16);
    }
    expect_int("queue full submits", g_sink.calls, SSSV_AUDIO_AI_MAX_BUFFERS);
    int32_t rc = osAiSetNextBuffer(pcm, 16 * 4);
    expect_int("queue full returns -1", rc, -1);
    expect_int("queue full no sink call", g_sink.calls, SSSV_AUDIO_AI_MAX_BUFFERS);
    SssvAudioAiMetrics m;
    sssv_audio_ai_get_metrics(&m);
    expect_int("queue overrun count", m.overrun_buffers, 1);
    expect_int("queue overrun frames", m.overrun_frames, 16);
}

static void test_submit_failure_diagnostics(void) {
    int16_t pcm[64];
    reset_all(32000);
    g_sink.reject_calls = 1;
    g_sink.reject_after = 1;
    submit_buffer(pcm, 16); /* accepted */
    int32_t rc = osAiSetNextBuffer(pcm, 16 * 4);
    expect_int("sink failure returns -1", rc, -1);
    SssvAudioAiMetrics m;
    sssv_audio_ai_get_metrics(&m);
    expect_int("submit error count", m.submit_errors, 1);
    expect_int("dropped frames counted", m.rejected_frames, 16);
    expect_int("accepted frames only first", m.accepted_frames, 16);
    expect_int("device not fed on reject", osAiGetLength(), 16 * 4);
}

static void test_rate_change(void) {
    int16_t pcm[128];
    reset_all(32000);
    submit_buffer(pcm, 32); /* 1 ms at 32000 */
    g_now_ns = 1000000ULL;
    expect_int("32000 drained", osAiGetLength(), 0);
    expect_int("rate 16000", osAiSetFrequency(16000), 16000);
    g_now_ns = 2000000ULL;
    submit_buffer(pcm, 32); /* 2 ms at 16000 */
    g_now_ns = 2000000ULL + 1000000ULL;
    expect_int("16000 half drained", osAiGetLength(), 16 * 4);
}

static void test_long_duration_clock(void) {
    int16_t pcm[1200];
    reset_all(32000);
    /* Ten minutes simulated at exactly 60 Hz with 16-sample-aligned frames
       544,528,528 repeating (average 533.333 = 32000/60). The fixed-point
       nanosecond clock must not drift and the queue must stay bounded. */
    uint64_t total_submitted = 0;
    const int ticks = 600 * 60;
    for (int tick = 0; tick < ticks; ++tick) {
        g_now_ns = ((uint64_t)tick * 1000000000ULL) / 60ULL;
        uint32_t frames = (tick % 3 == 0) ? 544 : 528;
        submit_buffer(pcm, frames);
        total_submitted += frames;
        uint32_t len = osAiGetLength();
        if (len == 0 || len > 4u * 1200u) {
            char label[64];
            snprintf(label, sizeof(label), "long tick queue len at %d", tick);
            expect_int(label, len, 4u * 533u);
            break;
        }
    }
    SssvAudioAiMetrics m;
    sssv_audio_ai_get_metrics(&m);
    expect_int("long submitted frames", m.submitted_frames, total_submitted);
    expect_int("long exact 600s frames", total_submitted, 19200000ULL);
    expect_int("long all accepted", m.accepted_frames, total_submitted);
    expect_int("long no overruns", m.overrun_buffers, 0);
    expect_int("long no submit errors", m.submit_errors, 0);
    expect_int("long no underruns", m.underrun_frames, 0);
    expect_int("long buffers completed > 1000", m.buffers_completed > 1000, 1);
}

static void test_fast_forward_clock_and_clean_return(void) {
    int16_t pcm[1200];
    reset_all(32000);
    g_ff_speed = 2;
    submit_buffer(pcm, 320); /* 10 ms at 1x, drains in 5 ms at 2x */
    g_now_ns = 5000000ULL;
    expect_int("ff2x drains buffer at doubled clock", osAiGetLength(), 0);
    submit_buffer(pcm, 320);
    g_now_ns = 7500000ULL; /* 2.5 ms * 2x = 160 frames consumed */
    expect_int("ff2x half buffer remains", osAiGetLength(), 160 * 4);
    g_ff_speed = 4;
    g_now_ns = 8750000ULL; /* 1.25 ms * 4x = 160 frames consumed */
    expect_int("ff4x drains remaining buffer", osAiGetLength(), 0);
    g_ff_speed = 1;
    submit_buffer(pcm, 320);
    g_now_ns = 11250000ULL; /* 2.5 ms at 1x = 80 frames consumed */
    expect_int("return to 1x consumes normal rate", osAiGetLength(),
               (320 - 80) * 4);
    SssvAudioAiMetrics m;
    sssv_audio_ai_get_metrics(&m);
    expect_int("ff no submit errors", m.submit_errors, 0);
    expect_int("ff no dropped frames", m.dropped_frames, 0);
    expect_int("ff no overruns", m.overrun_buffers, 0);

    /* 4x wall-clock cadence with game-rate submissions stays bounded. */
    reset_all(32000);
    g_ff_speed = 4;
    const uint64_t tick_ns = 1000000000ULL / (60ULL * 4ULL);
    for (int tick = 0; tick < 600; ++tick) {
        g_now_ns = tick_ns * (uint64_t)tick;
        const uint32_t frames = (tick % 3 == 0) ? 544 : 528;
        submit_buffer(pcm, frames);
        const uint32_t len = osAiGetLength();
        if (len == 0 || len > 4u * 544u) {
            char label[64];
            snprintf(label, sizeof(label), "ff4x queue len at tick %d", tick);
            expect_int(label, len, 0);
            break;
        }
    }
    sssv_audio_ai_get_metrics(&m);
    expect_int("ff4x no overruns", m.overrun_buffers, 0);
    expect_int("ff4x no submit errors", m.submit_errors, 0);
    expect_int("ff4x no underruns", m.underrun_frames, 0);
    expect_int("ff4x pending bounded", m.pending_buffers <= 1, 1);
    {
        const uint32_t before_len = osAiGetLength();
        g_ff_speed = 1;
        g_now_ns += 1000000000ULL / 60ULL;
        const uint32_t after_len = osAiGetLength();
        expect_int("ff4x clean return to 1x does not grow queue",
                   after_len <= before_len, 1);
    }
}

int main(void) {
    test_validation_and_rate();
    test_current_buffer_and_double_buffering();
    test_queue_capacity_and_rejections();
    test_submit_failure_diagnostics();
    test_rate_change();
    test_long_duration_clock();
    test_fast_forward_clock_and_clean_return();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
