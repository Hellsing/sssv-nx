/*
 * ROM-free host regression for the fixed-point FracIntHelper layout.
 *
 * The pinned mkst/sssv header defines FracIntHelper as a union of two s32
 * words and four u16 halves. On the N64 big-endian layout h.unk0/unk4 alias
 * the high halves of w.unk0/unk4 and h.unk2/unk6 alias the low halves. On the
 * little-endian native target the staging transform must reorder the physical
 * halfword fields to unk2, unk0, unk6, unk4 so that the same alias semantics
 * hold while the two signed 32-bit words stay at offsets 0 and 4.
 *
 * build_mtx_layout_host_test.py generates producers.inc from the pinned
 * mtx.c/gu_compat.c functions and compiles this file against the actual staged
 * include/structs.h. No ROM bytes are embedded or committed.
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ultratypes.h"

typedef struct { u64 words[2]; } Vtx, Hilite, Light;
typedef u64 Gfx, Ambient;
typedef struct { u64 words[15]; } Lights7;
typedef struct { u64 words[5]; } uSprite;
typedef struct { u64 words[4]; } LookAt;

#include "matrix_types.inc"
#include "structs.h"

_Static_assert(sizeof(Mtx) == 64, "Mtx must remain 64 bytes");
_Static_assert(sizeof(FracIntHelper) == 8, "FracIntHelper must remain 8 bytes");

static LimbConfig D_80203FE0[34] = {{2, 3, 0, 0}, {2, 3, 6, 0}};
static s16 gSineTable256[256]; /* never indexed: roll is zero in the fixtures */

#include "producers.inc"

int mtx_produce(int which, u32 *out, float *decoded) {
    Mtx m;
    float mf[4][4];
    memset(&m, 0xA5, sizeof m);
    memset(mf, 0, sizeof mf);
    switch (which) {
        case 0:
            if (func_80127994(0, 0, 1024, &m) != 1) {
                return 0;
            }
            break;
        case 1:
            if (func_80126388(0, 1, 65536, 65536, 65536, 0, 0, 0, 1, &m) != 1) {
                return 0;
            }
            break;
        case 2:
            build_ship_window_z_projection_matrix(&m, 8);
            break;
        case 3:
            build_ship_window_x_projection_matrix(&m, 8);
            break;
        case 4: {
            float identity[4][4] = {
                {1.0f, 0.0f, 0.0f, 0.0f},
                {0.0f, 1.0f, 0.0f, 0.0f},
                {0.0f, 0.0f, 1.0f, 0.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
            };
            guMtxF2L(identity, &m);
            break;
        }
        default:
            return 0;
    }
    guMtxL2F(mf, &m);
    memcpy(decoded, mf, sizeof mf);
    memcpy(out, &m, sizeof m);
    return 1;
}

int mtx_layout_mismatches(void) {
    int bad = 0;
    u32 i;
    for (i = 0; i < 65536u; ++i) {
        FracIntHelper t;
        u32 a = (i << 16) | (65535u - i);
        u32 b = (i ^ 0x5a5au) | ((i ^ 0xa5a5u) << 16);
        memcpy(&t.w.unk0, &a, 4);
        memcpy(&t.w.unk4, &b, 4);
        bad += t.h.unk0 != (u16)(a >> 16) ||
               t.h.unk2 != (u16)(a & 0xFFFFu) ||
               t.h.unk4 != (u16)(b >> 16) ||
               t.h.unk6 != (u16)(b & 0xFFFFu);
    }
    return bad;
}

int mtx_layout_write_mismatches(void) {
    int bad = 0;
    u32 i;
    for (i = 0; i < 65536u; ++i) {
        FracIntHelper t;
        const u16 hi0 = (u16)i;
        const u16 lo0 = (u16)(i ^ 0x5a5au);
        const u16 hi4 = (u16)(i ^ 0xffffu);
        const u16 lo4 = (u16)((i ^ 0xa5a5u) + 1u);
        u32 a = 0;
        u32 b = 0;
        memset(&t, 0, sizeof(t));
        t.h.unk0 = hi0;
        t.h.unk2 = lo0;
        t.h.unk4 = hi4;
        t.h.unk6 = lo4;
        memcpy(&a, &t.w.unk0, 4);
        memcpy(&b, &t.w.unk4, 4);
        bad += a != (((u32)hi0 << 16) | lo0) ||
               b != (((u32)hi4 << 16) | lo4);
    }
    return bad;
}

void mtx_layout_offsets(int *offsets, int *sizes) {
    offsets[0] = (int)offsetof(FracIntHelper, h.unk0);
    offsets[1] = (int)offsetof(FracIntHelper, h.unk2);
    offsets[2] = (int)offsetof(FracIntHelper, h.unk4);
    offsets[3] = (int)offsetof(FracIntHelper, h.unk6);
    offsets[4] = (int)offsetof(FracIntHelper, w.unk0);
    offsets[5] = (int)offsetof(FracIntHelper, w.unk4);
    sizes[0] = (int)sizeof(FracIntHelper);
    sizes[1] = (int)_Alignof(FracIntHelper);
}
