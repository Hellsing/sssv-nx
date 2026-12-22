/*
 * World-space textured rectangle emitter for staged game code.
 *
 * Standard RDP TEXRECT coordinates are 12-bit and gSPScisTextureRectangle
 * clamps negative positions. Expanded 16:9 visibility can place world
 * billboards/particles/starfield sprites into the side margins with negative
 * or out-of-range coordinates. Emit the OTR_G_TEXRECT_WIDE three-command unit
 * when necessary; otherwise keep the stock three-command TEXRECT path.
 *
 * The caller must pass a pointer to the current display-list cursor. The
 * helper advances it by exactly three Gfx packets in both paths.
 */
#pragma once

#include <ultra64.h>

static inline int32_t sssvnx_texrect_clamp_s24(int32_t value) {
    if (value < -8388608) {
        return -8388608;
    }
    if (value > 8388607) {
        return 8388607;
    }
    return value;
}

static inline void sssvnx_world_texrect(Gfx** dlp,
                                        int32_t xl, int32_t yl,
                                        int32_t xh, int32_t yh,
                                        uint32_t tile,
                                        int32_t s, int32_t t,
                                        int32_t dsdx, int32_t dtdy) {
    Gfx* g = *dlp;
    const int wide = (xl < 0 || yl < 0 || xh < 0 || yh < 0 ||
                      xl > 4095 || yl > 4095 || xh > 4095 || yh > 4095);
    if (wide) {
        const uint32_t cxl = (uint32_t)sssvnx_texrect_clamp_s24(xl) & 0xFFFFFFu;
        const uint32_t cyl = (uint32_t)sssvnx_texrect_clamp_s24(yl) & 0xFFFFFFu;
        const uint32_t cxh = (uint32_t)sssvnx_texrect_clamp_s24(xh) & 0xFFFFFFu;
        const uint32_t cyh = (uint32_t)sssvnx_texrect_clamp_s24(yh) & 0xFFFFFFu;
        g[0].words.w0 = (0x37u << 24) | cxh;
        g[0].words.w1 = cyh;
        g[1].words.w0 = (((uint32_t)tile & 7u) << 24) | cxl;
        g[1].words.w1 = cyl;
        g[2].words.w0 = (_SHIFTL((uint32_t)s, 16, 16) |
                         _SHIFTL((uint32_t)t, 0, 16));
        g[2].words.w1 = (_SHIFTL((uint32_t)dsdx, 16, 16) |
                         _SHIFTL((uint32_t)dtdy, 0, 16));
    } else {
        g[0].words.w0 = (_SHIFTL(G_TEXRECT, 24, 8) |
                         _SHIFTL((uint32_t)xh, 12, 12) |
                         _SHIFTL((uint32_t)yh, 0, 12));
        g[0].words.w1 = (_SHIFTL(tile & 7u, 24, 3) |
                         _SHIFTL((uint32_t)xl, 12, 12) |
                         _SHIFTL((uint32_t)yl, 0, 12));
        g[1].words.w0 = _SHIFTL(G_RDPHALF_1, 24, 8);
        g[1].words.w1 = (_SHIFTL((uint32_t)s, 16, 16) |
                         _SHIFTL((uint32_t)t, 0, 16));
        g[2].words.w0 = _SHIFTL(G_RDPHALF_2, 24, 8);
        g[2].words.w1 = (_SHIFTL((uint32_t)dsdx, 16, 16) |
                         _SHIFTL((uint32_t)dtdy, 0, 16));
    }
    *dlp = g + 3;
}
