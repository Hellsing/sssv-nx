/*
 * Host-side mirror of switch/native/compat/sssvnx_gbi_compat.h for the staged
 * game headers, used by the Sprite2D producer fixture.
 *
 * The production compat header includes <ultra64.h>, which uses
 * `#include_next` and cannot be preprocessed by MSVC. This header reproduces
 * only the address-tokenizing GBI macros the sprite path uses, with the same
 * bit layout as the compat header. The staged 2.0I headers are the ones the
 * game target compiles against; the build-owned stage must exist:
 *
 *   out/native/staged/sssv/sssv/include/2.0I/PR/gbi.h
 *
 * Keep the macro bodies in sync with sssvnx_gbi_compat.h.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define _LANGUAGE_C 1
#define F3DEX_GBI 1

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef short s16;
typedef signed int s32;
typedef long long int s64;
typedef float f32;
typedef double f64;

#define _SHIFTL(v, s, w) \
    ((unsigned int)((((unsigned int)(v)) & ((1U << (w)) - 1U)) << (s)))
#define _SHIFTR(v, s, w) \
    ((unsigned int)((((unsigned int)(v)) >> (s)) & ((1U << (w)) - 1U)))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

/* Include the staged 2.0I GBI header through the tree root. Do not add
   .../include/2.0I itself to the host include path: it also contains the N64
   libc headers (stdlib.h, string.h, ...), which must not shadow the host CRT. */
#include <2.0I/PR/gbi.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Test-owned interner: mirrors sssvnx_gfx_token_from_ptr for the host proof. */
uint32_t sssvnx_test_token(const void* ptr);

enum {
    SSSVNX_TEST_TEXRECT = 0,
    SSSVNX_TEST_SCIS_TEXRECT = 1,
    SSSVNX_TEST_TEXRECT_FLIP = 2,
};

unsigned sssvnx_test_texture_rect(Gfx* out, int variant);
unsigned sssvnx_test_scis_texture_rect(Gfx* out, int xl, int yl, int xh, int yh,
                                       int s, int t, int dsdx, int dtdy);
unsigned sssvnx_test_texture_rect_args(Gfx* out, int xl, int yl, int xh, int yh,
                                       int s, int t, int dsdx, int dtdy);
void sssvnx_test_sprite_init(uSprite* sprite, void* image, void* tlut, int stride,
                             int width, int height, int fmt, int siz, int offset_s,
                             int offset_t);
unsigned sssvnx_test_sprite_sequence(Gfx* out, const uSprite* descriptor, int sx,
                                     int sy, int flip_x, int flip_y, int px, int py);
unsigned sssvnx_test_sprite_commands(Gfx* out, const uSprite* descriptor, int sx,
                                     int sy, int flip_x, int flip_y, int px, int py);
unsigned sssvnx_test_load_ucode(Gfx* out, const void* text, const void* data,
                                int data_size);
unsigned sssvnx_test_cull_pop(Gfx* out, unsigned short first, unsigned short last,
                              int pop_count);
unsigned sssvnx_test_segment(Gfx* out, int segment, const void* base);
unsigned sssvnx_test_scissor(Gfx* out, int x0, int y0, int x1, int y1);
unsigned sssvnx_test_set_prim_depth(Gfx* out, int z);
unsigned sssvnx_test_set_depth_source(Gfx* out, unsigned int source);
unsigned sssvnx_test_set_render_mode(Gfx* out, unsigned int mode1, unsigned int mode2);
unsigned sssvnx_test_set_texture_filter(Gfx* out, unsigned int filter);
unsigned sssvnx_test_chunked_image(Gfx* out, int start_x, int start_y, int width,
                                   int height, void* image);
unsigned sssvnx_test_pipe_sync(Gfx* out);
unsigned sssvnx_test_enddl(Gfx* out);
unsigned sssvnx_test_display_list(Gfx* out, const void* list);
unsigned sssvnx_test_set_texture_image(Gfx* out, int fmt, int siz, int width,
                                       const void* image);
unsigned sssvnx_test_sprite_descriptor_bytes(void);
unsigned sssvnx_test_sprite_base_length(const uSprite* descriptor);

#ifdef __cplusplus
}
#endif

#define SSSVNX_TEST_ADDR(x) \
    ((unsigned int)sssvnx_test_token((const void*)(uintptr_t)(x)))

/* Same bodies as switch/native/compat/sssvnx_gbi_compat.h (gDma0p, gDma1p,
   gDma2p, gSetImage, gMoveWd, gSPLoadUcodeEx). */
#undef gDma0p
#define gDma0p(pkt, c, s, l)                                                    \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL((c), 24, 8) | _SHIFTL((l), 0, 24);              \
        _g->words.w1 = (unsigned int)SSSVNX_TEST_ADDR(s);                       \
    }

#undef gDma1p
#define gDma1p(pkt, c, s, l, p)                                                 \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL((c), 24, 8) | _SHIFTL((l), 0, 24);              \
        _g->words.w1 = (((c) == G_MTX) || ((c) == G_MOVEMEM) ||                \
                        ((c) == G_VTX) || ((c) == G_DL) ||                      \
                        ((c) == G_SPRITE2D_BASE) || ((c) == 5))                 \
                           ? (unsigned int)SSSVNX_TEST_ADDR(s)                   \
                           : (unsigned int)(s);                                 \
    }

#undef gDma2p
#define gDma2p(pkt, c, adrs, len, idx, ofs)                                     \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = (_SHIFTL((c), 24, 8) | _SHIFTL((ofs) / 8, 16, 8) |      \
                        _SHIFTL(((len) - 1) / 8, 8, 8) | _SHIFTL((idx), 0, 8)); \
        _g->words.w1 = (((c) == G_MOVEMEM) || ((c) == G_MTX))                   \
                           ? (unsigned int)SSSVNX_TEST_ADDR(adrs)                \
                           : (unsigned int)(adrs);                              \
    }

#undef gSetImage
#define gSetImage(pkt, cmd, fmt, siz, width, i)                                 \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(cmd, 24, 8) | _SHIFTL(fmt, 21, 3) |             \
                       _SHIFTL(siz, 19, 2) | _SHIFTL((width) - 1, 0, 12);       \
        _g->words.w1 = (unsigned int)SSSVNX_TEST_ADDR(i);                       \
    }

#undef gMoveWd
#define gMoveWd(pkt, index, offset, data)                                       \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(G_MOVEWORD, 24, 8) | _SHIFTL((offset), 8, 16) |  \
                       _SHIFTL((index), 0, 8);                                  \
        _g->words.w1 = (((index) == G_MW_SEGMENT)                               \
                            ? (unsigned int)SSSVNX_TEST_ADDR(data)               \
                            : (unsigned int)(data));                            \
    }

#undef gSPLoadUcodeEx
#define gSPLoadUcodeEx(pkt, uc_start, uc_dstart, uc_dsize)                      \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(G_RDPHALF_1, 24, 8);                             \
        _g->words.w1 = (unsigned int)SSSVNX_TEST_ADDR(uc_dstart);               \
        _g = (Gfx *)(pkt);                                                      \
        _g->words.w0 = (_SHIFTL(G_LOAD_UCODE, 24, 8) |                          \
                        _SHIFTL((int)(uc_dsize) - 1, 0, 16));                   \
        _g->words.w1 = (unsigned int)SSSVNX_TEST_ADDR(uc_start);                \
    }
