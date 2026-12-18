/*
 * Portable audio sample primitives for the SSSV native audio runtime.
 *
 * Original project code (Session 54). No SGI or third-party source was copied.
 * The VADPCM decoder implements the codec equations documented by the VADPCM
 * format description: predictor order K, 8-sample vectors, 9-byte frames with
 * a scale/predictor control byte and 16 signed 4-bit residuals.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t order;          /* predictor order (SSSV banks use 2) */
    int32_t npredictors;    /* 1..16, selected by the 4-bit frame index */
    const int16_t* book;    /* native-endian: order*npredictors*8 coefficients */
} SssvVadpcmBook;

typedef struct {
    int32_t last8[8];       /* last eight decoded samples of the previous vector */
} SssvVadpcmState;

/*
 * Decode one 9-byte VADPCM frame into 16 signed 16-bit samples.
 * Returns 0 on success, -1 for malformed input (null pointers, unsupported
 * order, predictor out of range, scaling factor above 12). Output is
 * saturated to the signed 16-bit range.
 */
int sssv_vadpcm_decode_frame(const SssvVadpcmBook* book,
                             const uint8_t frame[9],
                             SssvVadpcmState* state,
                             int16_t out[16]);

/* Big-endian signed 16-bit sample (raw16 wave tables are N64 big-endian). */
int16_t sssv_pcm16_be(const uint8_t* bytes);

/* Clamp an accumulator to signed 16-bit. */
int16_t sssv_audio_clip16(int32_t value);

/* Equal-power pan coefficient round(32767*cos(pi*index/254)), index 0..127. */
int16_t sssv_eqpower(int index);

/* Linear 16-bit interpolation, frac16 in 0..65535. */
int16_t sssv_audio_interp16(int16_t s0, int16_t s1, uint32_t frac16);

#ifdef __cplusplus
}
#endif
