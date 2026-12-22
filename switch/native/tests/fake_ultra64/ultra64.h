#pragma once

/* Minimal GBI1 packet definitions for the host world-texrect helper test. */
#include <stdint.h>

typedef struct Gfx {
    struct {
        uint32_t w0;
        uint32_t w1;
    } words;
} Gfx;

static inline uint32_t sssv_test_shift_left(uint32_t value, int shift, int bits) {
    const uint32_t mask = bits >= 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    return (value & mask) << shift;
}

#define _SHIFTL(v, s, l) sssv_test_shift_left((uint32_t)(v), (s), (l))
#define G_TEXRECT 0xE4u
#define G_RDPHALF_1 0xB4u
#define G_RDPHALF_2 0xB3u
