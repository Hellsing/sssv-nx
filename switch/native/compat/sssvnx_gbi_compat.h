#pragma once

/*
 * Force-included after (and only after) the pinned GBI macros are available.
 *
 * The game builds N64 F3DEX GBI1 packets with 32-bit operands. The native
 * renderer consumes host pointers, so the runtime `g*` macros intern address
 * operands as 32-bit tokens. `gs*` macros are left alone: the extracted data
 * files are transformed to constant tokens by stage_game_sources.py, and a
 * function call cannot appear in a static initializer.
 *
 * Only address positions are touched. G_MOVEWORD is split by index because
 * G_MW_SEGMENT carries an address while G_MW_CLIP / G_MW_NUMLIGHT / G_MW_FOG
 * carry scalar data through the same macro.
 */

#include <ultra64.h>
#include <PR/gbi.h>

#include "sssvnx_gfx_token.h"
#include "sssvnx_abi_contract.h"

#define SSSVNX_GFX_ADDR(x) ((unsigned int)sssvnx_gfx_token_from_ptr((const void *)(uintptr_t)(x)))

/*
 * Sprite2D descriptors are built in the game's single `sprites[]` array and
 * reset/rewritten every frame on the game thread. The guest worker translates
 * the previous frame's list concurrently, so reading the live descriptor is a
 * data race (a torn read could pair a new image pointer with old dimensions and
 * make Fast3D over-read the image). Every BASE macro stages a 32-byte copy into
 * a ring at send time; the translator reads the stable copy. The ring is large
 * enough that a slot is not reused until long after the frame has been
 * translated and presented.
 */
void *sssvnx_sprite_stage(const void *descriptor);

#undef gSPSprite2DBase
#define gSPSprite2DBase(pkt, s)                                                 \
    gDma1p(pkt, G_SPRITE2D_BASE, sssvnx_sprite_stage(s), sizeof(uSprite), 0)

#undef gDma0p
#define gDma0p(pkt, c, s, l)                                                    \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL((c), 24, 8) | _SHIFTL((l), 0, 24);              \
        _g->words.w1 = (unsigned int)SSSVNX_GFX_ADDR(s);                        \
    }

#undef gDma1p
#define gDma1p(pkt, c, s, l, p)                                                 \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = (_SHIFTL((c), 24, 8) | _SHIFTL((p), 16, 8) |            \
                        _SHIFTL((l), 0, 16));                                   \
        _g->words.w1 = (((c) == G_MTX) || ((c) == G_MOVEMEM) ||                \
                        ((c) == G_VTX) || ((c) == G_DL) ||                      \
                        ((c) == G_SPRITE2D_BASE) || ((c) == 5))                 \
                           ? (unsigned int)SSSVNX_GFX_ADDR(s)                   \
                           : (unsigned int)(s);                                 \
    }

#undef gDma2p
#define gDma2p(pkt, c, adrs, len, idx, ofs)                                     \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = (_SHIFTL((c), 24, 8) | _SHIFTL((ofs) / 8, 16, 8) |      \
                        _SHIFTL(((len) - 1) / 8, 8, 8) | _SHIFTL((idx), 0, 8)); \
        _g->words.w1 = (((c) == G_MOVEMEM) || ((c) == G_MTX))                   \
                           ? (unsigned int)SSSVNX_GFX_ADDR(adrs)                \
                           : (unsigned int)(adrs);                              \
    }

#undef gSetImage
#define gSetImage(pkt, cmd, fmt, siz, width, i)                                 \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(cmd, 24, 8) | _SHIFTL(fmt, 21, 3) |             \
                       _SHIFTL(siz, 19, 2) | _SHIFTL((width) - 1, 0, 12);       \
        _g->words.w1 = (unsigned int)SSSVNX_GFX_ADDR(i);                        \
    }

/* GBI1 gMoveWd uses gImmp21: offset in bits 8..23, index in bits 0..7.
   Do not reuse gDma1p here; that is the F3DEX_GBI_2x layout. */
#undef gMoveWd
#define gMoveWd(pkt, index, offset, data)                                       \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(G_MOVEWORD, 24, 8) | _SHIFTL((offset), 8, 16) |  \
                       _SHIFTL((index), 0, 8);                                  \
        _g->words.w1 = (((index) == G_MW_SEGMENT)                               \
                            ? (unsigned int)SSSVNX_GFX_ADDR(data)               \
                            : (unsigned int)(data));                            \
    }

/* gSPLoadUcodeEx emits an RDPHALF_1 packet carrying the ucode data pointer and
   a G_LOAD_UCODE packet carrying the text pointer. Both are addresses. */
#undef gSPLoadUcodeEx
#define gSPLoadUcodeEx(pkt, uc_start, uc_dstart, uc_dsize)                      \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(G_RDPHALF_1, 24, 8);                             \
        _g->words.w1 = (unsigned int)SSSVNX_GFX_ADDR(uc_dstart);                \
        _g = (Gfx *)(pkt);                                                      \
        _g->words.w0 = (_SHIFTL(G_LOAD_UCODE, 24, 8) |                          \
                        _SHIFTL((int)(uc_dsize) - 1, 0, 16));                   \
        _g->words.w1 = (unsigned int)SSSVNX_GFX_ADDR(uc_start);                 \
    }

/* OTR_G_INVALTEXCACHE (0x34, free in F3DEX/Sprite2D GBI1 and F3DEX2):
   existing encodings carry zero low bits and mean exact-address delete or
   full clear. The low 24 bits optionally carry a byte-range length (as in
   libultraship-nx gsSPInvalidateTexCacheRange) for mutable source buffers
   whose cached texture keys live at base + offset. */
#define SSSVNX_GFX_INVALTEXCACHE_OPCODE 0x34u
#define sssvnx_gfx_invalidate_tex_cache_range(pkt, addr, length)                \
    {                                                                           \
        Gfx *_g = (Gfx *)(pkt);                                                 \
        _g->words.w0 = _SHIFTL(SSSVNX_GFX_INVALTEXCACHE_OPCODE, 24, 8) |        \
                       _SHIFTL((unsigned int)(length) & 0x00FFFFFFu, 0, 24);     \
        _g->words.w1 = (unsigned int)SSSVNX_GFX_ADDR(addr);                     \
    }
