/* Portable VADPCM/raw16/pan/interpolation primitives (original code). */
#include "audio_mixer.h"

#include <stddef.h>

static int16_t clamp16(int64_t value) {
    if (value > 32767) {
        return 32767;
    }
    if (value < -32768) {
        return -32768;
    }
    return (int16_t)value;
}

static int decode_vector(const SssvVadpcmBook* book, int32_t predictor,
                         int32_t scale, const int32_t residual[8],
                         SssvVadpcmState* state, int16_t out[8]) {
    const int32_t order = book->order;
    const int16_t* coef = book->book +
        ((size_t)predictor * (size_t)order * 8u);
    int64_t acc[8];
    for (int j = 0; j < 8; ++j) {
        acc[j] = 0;
    }
    for (int i = 0; i < order; ++i) {
        const int64_t prev = state->last8[8 - order + i];
        const int16_t* row = coef + (size_t)i * 8u;
        for (int j = 0; j < 8; ++j) {
            acc[j] += (int64_t)row[j] * prev;
        }
    }
    const int16_t* lastrow = coef + (size_t)(order - 1) * 8u;
    for (int i = 0; i < 8; ++i) {
        const int64_t scaled = (int64_t)residual[i] * ((int64_t)1 << scale);
        const int64_t value = (acc[i] >> 11) + scaled;
        const int16_t sample = clamp16(value);
        out[i] = sample;
        for (int j = 0; j < 7 - i; ++j) {
            acc[i + 1 + j] += (int64_t)lastrow[j] * scaled;
        }
    }
    for (int j = 0; j < 8; ++j) {
        state->last8[j] = out[j];
    }
    return 0;
}

int sssv_vadpcm_decode_frame(const SssvVadpcmBook* book,
                             const uint8_t frame[9],
                             SssvVadpcmState* state,
                             int16_t out[16]) {
    if (book == NULL || frame == NULL || state == NULL || out == NULL ||
        book->book == NULL) {
        return -1;
    }
    if (book->order < 0 || book->order > 8) {
        return -1;
    }
    if (book->npredictors < 1 || book->npredictors > 16) {
        return -1;
    }
    const uint8_t control = frame[0];
    const int32_t scale = (int32_t)(control >> 4);
    const int32_t predictor = (int32_t)(control & 0x0f);
    if (scale > 12 || predictor >= book->npredictors) {
        return -1;
    }
    if (book->order == 0) {
        /* Order zero predicts nothing; coefficients are unused. */
        for (int i = 0; i < 16; ++i) {
            const uint8_t byte = frame[1 + (i >> 1)];
            const uint8_t nibble = (i & 1) ? (byte & 0x0f) : (byte >> 4);
            const int32_t signed_nibble = (nibble & 0x08) ? (int32_t)nibble - 16
                                                          : (int32_t)nibble;
            const int32_t sample = (int32_t)(signed_nibble * (int32_t)(1u << scale));
            out[i] = clamp16(sample);
            if (i >= 8) {
                state->last8[i - 8] = out[i];
            }
        }
        return 0;
    }
    int32_t residual[16];
    for (int i = 0; i < 16; ++i) {
        const uint8_t byte = frame[1 + (i >> 1)];
        const uint8_t nibble = (i & 1) ? (byte & 0x0f) : (byte >> 4);
        residual[i] = (nibble & 0x08) ? (int32_t)nibble - 16 : (int32_t)nibble;
    }
    int16_t vec0[8];
    if (decode_vector(book, predictor, scale, residual, state, vec0) != 0) {
        return -1;
    }
    for (int i = 0; i < 8; ++i) {
        out[i] = vec0[i];
    }
    int16_t vec1[8];
    if (decode_vector(book, predictor, scale, residual + 8, state, vec1) != 0) {
        return -1;
    }
    for (int i = 0; i < 8; ++i) {
        out[8 + i] = vec1[i];
    }
    return 0;
}

int16_t sssv_pcm16_be(const uint8_t* bytes) {
    if (bytes == NULL) {
        return 0;
    }
    return (int16_t)(((uint16_t)bytes[0] << 8) | (uint16_t)bytes[1]);
}

int16_t sssv_audio_clip16(int32_t value) {
    if (value > 32767) {
        return 32767;
    }
    if (value < -32768) {
        return -32768;
    }
    return (int16_t)value;
}

/* round(32767 * cos(pi * i / 254)) for i = 0..127, generated from the
   documented equal-power pan law; values are mathematical constants. */
static const int16_t kEqPower[128] = {
    32767, 32764, 32757, 32744, 32727, 32704, 32677, 32644,
    32607, 32564, 32517, 32464, 32407, 32344, 32277, 32205,
    32127, 32045, 31958, 31866, 31770, 31668, 31561, 31450,
    31334, 31213, 31087, 30957, 30822, 30682, 30537, 30388,
    30234, 30075, 29912, 29744, 29572, 29395, 29214, 29028,
    28838, 28643, 28444, 28241, 28033, 27821, 27605, 27385,
    27160, 26931, 26698, 26461, 26220, 25975, 25726, 25473,
    25216, 24956, 24691, 24423, 24151, 23875, 23596, 23313,
    23026, 22736, 22442, 22145, 21845, 21541, 21234, 20924,
    20610, 20294, 19974, 19651, 19325, 18997, 18665, 18331,
    17993, 17653, 17310, 16965, 16617, 16266, 15913, 15558,
    15200, 14840, 14477, 14113, 13746, 13377, 13006, 12633,
    12258, 11881, 11503, 11122, 10740, 10357,  9971,  9584,
     9196,  8806,  8415,  8023,  7630,  7235,  6839,  6442,
     6044,  5646,  5246,  4845,  4444,  4042,  3640,  3237,
     2833,  2429,  2025,  1620,  1216,   810,   405,     0
};

int16_t sssv_eqpower(int index) {
    if (index < 0) {
        return kEqPower[0];
    }
    if (index > 127) {
        return kEqPower[127];
    }
    return kEqPower[index];
}

int16_t sssv_audio_interp16(int16_t s0, int16_t s1, uint32_t frac16) {
    const int64_t diff = (int64_t)s1 - (int64_t)s0;
    const int64_t delta = (diff * (int64_t)(frac16 & 0xffffu)) >> 16;
    return clamp16((int64_t)s0 + delta);
}
