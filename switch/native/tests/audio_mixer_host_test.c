/*
 * Host regression for the original SSSV-NX audio mixer primitives.
 *
 * Checks the VADPCM frame decoder against hand-derived vectors, signed
 * nibble handling, predictor state carry-over, saturation, big-endian raw16
 * samples, equal-power pan table and linear interpolation. No ROM data.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio_mixer.h"

static int g_checks;
static int g_failures;

static void expect_int(const char* label, int64_t got, int64_t want) {
    ++g_checks;
    if (got != want) {
        ++g_failures;
        printf("FAIL %s got=%lld want=%lld\n", label, (long long)got, (long long)want);
    }
}

static void make_predictor_book(int16_t* coefficients, int order, int npred) {
    memset(coefficients, 0, sizeof(int16_t) * (size_t)(order * npred * 8));
}

static void test_vadpcm_zero_predictor_frame(void) {
    int16_t coeffs[16];
    make_predictor_book(coeffs, 2, 1);
    SssvVadpcmBook book = { 2, 1, coeffs };
    SssvVadpcmState state;
    memset(&state, 0, sizeof(state));
    /* Scale=0, predictor=0; nibbles 1,2,3,4,5,6,7,8,-7,-6,-5,-4,-3,-2,-1,0. */
    const uint8_t frame[9] = { 0x00, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
    int16_t out[16];
    int rc = sssv_vadpcm_decode_frame(&book, frame, &state, out);
    expect_int("zero_pred rc", rc, 0);
    const int16_t want[16] = { 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1, 0 };
    for (int i = 0; i < 16; ++i) {
        char label[48];
        snprintf(label, sizeof(label), "zero_pred[%d]", i);
        expect_int(label, out[i], want[i]);
    }
    expect_int("state tail[0]", state.last8[0], -7);
    expect_int("state tail[7]", state.last8[7], 0);
}

static void test_vadpcm_scale_and_negative_nibbles(void) {
    int16_t coeffs[16];
    make_predictor_book(coeffs, 2, 1);
    SssvVadpcmBook book = { 2, 1, coeffs };
    SssvVadpcmState state;
    memset(&state, 0, sizeof(state));
    /* Scale=2, predictor=0; residuals 1,-1,2,-2,3,-3,4,-4 then 0. */
    const uint8_t frame[9] = { 0x20, 0x1F, 0x2E, 0x3D, 0x4C, 0x00, 0x00, 0x00, 0x00 };
    int16_t out[16];
    int rc = sssv_vadpcm_decode_frame(&book, frame, &state, out);
    expect_int("scale rc", rc, 0);
    const int16_t want[8] = { 4, -4, 8, -8, 12, -12, 16, -16 };
    for (int i = 0; i < 8; ++i) {
        char label[48];
        snprintf(label, sizeof(label), "scale[%d]", i);
        expect_int(label, out[i], want[i]);
    }
    for (int i = 8; i < 16; ++i) {
        expect_int("scale zero tail", out[i], 0);
    }
}

static void test_vadpcm_predictor_and_state_carry(void) {
    int16_t coeffs[16];
    make_predictor_book(coeffs, 2, 1);
    /* order 2: vector 0 contributes state[6], vector 1 contributes state[7]. */
    coeffs[0] = 1024; /* predictor[0][0] */
    coeffs[8] = 2048; /* predictor[1][0] */
    SssvVadpcmBook book = { 2, 1, coeffs };
    SssvVadpcmState state;
    memset(&state, 0, sizeof(state));
    state.last8[6] = 100;
    state.last8[7] = 200;
    /* frame: scale=0 pred=0; res0=1, res1..7=0, res8..14=0, res15=2. */
    const uint8_t frame[9] = { 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02 };
    int16_t out[16];
    int rc = sssv_vadpcm_decode_frame(&book, frame, &state, out);
    expect_int("pred rc", rc, 0);
    const int16_t want[16] = { 251, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2 };
    for (int i = 0; i < 16; ++i) {
        char label[48];
        snprintf(label, sizeof(label), "pred[%d]", i);
        expect_int(label, out[i], want[i]);
    }
    /* Second frame reuses the last 8 output samples of the first frame. */
    const uint8_t frame2[9] = { 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    rc = sssv_vadpcm_decode_frame(&book, frame2, &state, out);
    expect_int("pred2 rc", rc, 0);
    /* state[7] is 2, predictor[1][0]=2048 -> acc[0]=4096 -> 2; plus res0=1 -> 3. */
    expect_int("pred2 out0", out[0], 3);
    expect_int("pred2 out1", out[1], 1);
    expect_int("pred2 out7", out[7], 0);
}

static void test_vadpcm_invalid_data(void) {
    int16_t coeffs[16];
    make_predictor_book(coeffs, 2, 1);
    SssvVadpcmBook book = { 2, 1, coeffs };
    SssvVadpcmState state;
    memset(&state, 0, sizeof(state));
    int16_t out[16];
    /* Predictor index 3 is out of range for npredictors=1. */
    const uint8_t bad_pred[9] = { 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    expect_int("bad_pred rc", sssv_vadpcm_decode_frame(&book, bad_pred, &state, out), -1);
    /* Unsupported order (SSSV banks use order 2; codebooks may be up to 8). */
    SssvVadpcmBook bad_order = { 9, 1, coeffs };
    const uint8_t ok[9] = { 0 };
    expect_int("bad_order rc", sssv_vadpcm_decode_frame(&bad_order, ok, &state, out), -1);
    /* Scale 13 is rejected as malformed (documented range 0..12). */
    const uint8_t bad_scale[9] = { 0xD0, 0, 0, 0, 0, 0, 0, 0, 0 };
    expect_int("bad_scale rc", sssv_vadpcm_decode_frame(&book, bad_scale, &state, out), -1);
    /* Null pointers fail closed. */
    expect_int("null frame", sssv_vadpcm_decode_frame(&book, NULL, &state, out), -1);
    expect_int("null state", sssv_vadpcm_decode_frame(&book, ok, NULL, out), -1);
    expect_int("null out", sssv_vadpcm_decode_frame(&book, ok, &state, NULL), -1);
}

static void test_vadpcm_saturation(void) {
    int16_t coeffs[16];
    make_predictor_book(coeffs, 2, 1);
    coeffs[0] = 32767;
    coeffs[8] = 32767;
    SssvVadpcmBook book = { 2, 1, coeffs };
    SssvVadpcmState state;
    memset(&state, 0, sizeof(state));
    state.last8[6] = 32767;
    state.last8[7] = 32767;
    /* scale=12 residual 7 (max positive) on top of an overflowing prediction. */
    const uint8_t frame[9] = { 0xC0, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77 };
    int16_t out[16];
    expect_int("sat rc", sssv_vadpcm_decode_frame(&book, frame, &state, out), 0);
    expect_int("sat clamp hi", out[0], 32767);
    expect_int("sat clamp hi last", out[15], 32767);
    /* Negative overflow clamps to -32768 for both vectors. */
    coeffs[0] = 32767;
    coeffs[8] = 32767;
    memset(&state, 0, sizeof(state));
    state.last8[6] = -32768;
    state.last8[7] = -32768;
    const uint8_t frame_neg[9] = { 0xC0, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88 };
    expect_int("sat neg rc", sssv_vadpcm_decode_frame(&book, frame_neg, &state, out), 0);
    expect_int("sat clamp lo", out[0], -32768);
    expect_int("sat clamp lo last", out[15], -32768);
}

static void test_raw16_and_helpers(void) {
    const uint8_t a[2] = { 0x12, 0x34 };
    const uint8_t b[2] = { 0x80, 0x00 };
    const uint8_t c[2] = { 0xFF, 0xFF };
    expect_int("be 1234", sssv_pcm16_be(a), 0x1234);
    expect_int("be 8000", sssv_pcm16_be(b), -32768);
    expect_int("be ffff", sssv_pcm16_be(c), -1);
    expect_int("expect be null", sssv_pcm16_be(NULL), 0);

    expect_int("clip hi", sssv_audio_clip16(40000), 32767);
    expect_int("clip lo", sssv_audio_clip16(-40000), -32768);
    expect_int("clip in", sssv_audio_clip16(-123), -123);

    expect_int("eqpower0", sssv_eqpower(0), 32767);
    expect_int("eqpower64", sssv_eqpower(64), 23026);
    expect_int("eqpower127", sssv_eqpower(127), 0);
    expect_int("eqpower oob lo", sssv_eqpower(-1), 32767);
    expect_int("eqpower oob hi", sssv_eqpower(200), 0);

    expect_int("interp frac0", sssv_audio_interp16(1000, -1000, 0), 1000);
    expect_int("interp fracmax", sssv_audio_interp16(1000, -1000, 65535), -1000);
    expect_int("interp mid", sssv_audio_interp16(0, 1000, 32768), 500);
    expect_int("interp neg", sssv_audio_interp16(-1000, 1000, 16384), -500);
}

int main(void) {
    test_vadpcm_zero_predictor_frame();
    test_vadpcm_scale_and_negative_nibbles();
    test_vadpcm_predictor_and_state_carry();
    test_vadpcm_invalid_data();
    test_vadpcm_saturation();
    test_raw16_and_helpers();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
