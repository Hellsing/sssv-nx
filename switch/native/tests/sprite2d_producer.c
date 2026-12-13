/*
 * Real staged-macro producer for the Sprite2D host proof.
 *
 * This translation unit is C and includes the same 2.0I GBI headers the game
 * compiles against (the build-owned stage). The test feeds its output to the
 * production translator in gfx_translate.cpp with the real static F3DEX/RDP
 * acceptance callback enabled.
 *
 * The macros evaluate their `pkt` argument once per internal use, so the real
 * sender idiom `gSPTextureRectangle(p++, ...)` advances three packets and
 * `gSPSprite2D*` advances one each. That is exactly what the game does.
 */

#include "sprite2d_producer.h"

#include <string.h>

unsigned sssvnx_test_texture_rect(Gfx* out, int variant) {
    Gfx* p = out;
    if (variant == SSSVNX_TEST_SCIS_TEXRECT) {
        gSPScisTextureRectangle(p++, 0, 0, 16, 16, 0, 0, 0, 1024, 1024);
    } else if (variant == SSSVNX_TEST_TEXRECT_FLIP) {
        gSPTextureRectangleFlip(p++, 0, 0, 16, 16, 0, 0, 0, 1024, 1024);
    } else {
        gSPTextureRectangle(p++, 0, 0, 16, 16, 0, 0, 0, 1024, 1024);
    }
    gSPEndDisplayList(p++);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_scis_texture_rect(Gfx* out, int xl, int yl, int xh, int yh,
                                       int s, int t, int dsdx, int dtdy) {
    Gfx* p = out;
    gSPScisTextureRectangle(p++, xl, yl, xh, yh, G_TX_RENDERTILE, s, t, dsdx, dtdy);
    gSPEndDisplayList(p++);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_texture_rect_args(Gfx* out, int xl, int yl, int xh, int yh,
                                       int s, int t, int dsdx, int dtdy) {
    Gfx* p = out;
    gSPTextureRectangle(p++, xl, yl, xh, yh, G_TX_RENDERTILE, s, t, dsdx, dtdy);
    gSPEndDisplayList(p++);
    return (unsigned)(p - out);
}

/* guSprite2DInit's stores, exactly as switch/native/src/gu_compat.c performs
   them and as the recompiled libultra function (SSSV-upstream funcs_5.c
   0x8013E360) writes them: stride@8, width@A, height@C, type@E, bitsize@F,
   offsetS@10, offsetT@12. */
void sssvnx_test_sprite_init(uSprite* sprite, void* image, void* tlut, int stride,
                             int width, int height, int fmt, int siz, int offset_s,
                             int offset_t) {
    memset(sprite, 0, sizeof(*sprite));
    sprite->s.SourceImagePointer = image;
    sprite->s.TlutPointer = tlut;
    sprite->s.Stride = (short)stride;
    sprite->s.SubImageWidth = (short)width;
    sprite->s.SubImageHeight = (short)height;
    sprite->s.SourceImageType = (char)fmt;
    sprite->s.SourceImageBitSize = (char)siz;
    sprite->s.SourceImageOffsetS = (short)offset_s;
    sprite->s.SourceImageOffsetT = (short)offset_t;
}

unsigned sssvnx_test_sprite_sequence(Gfx* out, const uSprite* descriptor, int sx,
                                     int sy, int flip_x, int flip_y, int px, int py) {
    Gfx* p = out;
    gSPSprite2DBase(p++, descriptor);
    gSPSprite2DScaleFlip(p++, sx, sy, flip_x, flip_y);
    gSPSprite2DDraw(p++, px, py);
    gSPEndDisplayList(p++);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_sprite_commands(Gfx* out, const uSprite* descriptor, int sx,
                                     int sy, int flip_x, int flip_y, int px, int py) {
    Gfx* p = out;
    gSPSprite2DBase(p++, descriptor);
    gSPSprite2DScaleFlip(p++, sx, sy, flip_x, flip_y);
    gSPSprite2DDraw(p++, px, py);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_load_ucode(Gfx* out, const void* text, const void* data,
                                int data_size) {
    Gfx* p = out;
    gSPLoadUcodeEx(p++, (void*)text, (void*)data, data_size);
    return (unsigned)(p - out);
}

/* Real F3DEX macro output for the opcodes that collide with Sprite2D. */
unsigned sssvnx_test_cull_pop(Gfx* out, unsigned short first, unsigned short last,
                              int pop_count) {
    Gfx* p = out;
    gSPCullDisplayList(p++, first, last);
    gSPPopMatrix(p++, pop_count);
    gSPEndDisplayList(p++);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_segment(Gfx* out, int segment, const void* base) {
    Gfx* p = out;
    gSPSegment(p++, segment, base);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_scissor(Gfx* out, int x0, int y0, int x1, int y1) {
    Gfx* p = out;
    gDPSetScissor(p++, G_SC_NON_INTERLACE, x0, y0, x1, y1);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_set_prim_depth(Gfx* out, int z) {
    Gfx* p = out;
    gDPSetPrimDepth(p++, (u16)z, 0);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_set_depth_source(Gfx* out, unsigned int source) {
    Gfx* p = out;
    gDPSetDepthSource(p++, (u32)source);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_set_render_mode(Gfx* out, unsigned int mode1, unsigned int mode2) {
    Gfx* p = out;
    gDPSetRenderMode(p++, (u32)mode1, (u32)mode2);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_set_texture_filter(Gfx* out, unsigned int filter) {
    Gfx* p = out;
    gDPSetTextureFilter(p++, (u32)filter);
    return (unsigned)(p - out);
}

/* The macro sequence of draw_chunked_image (src.us/main_10DC0.c:52-120) for a
   32x32-chunk image, used as the ordinary-rectangle regression. */
unsigned sssvnx_test_chunked_image(Gfx* out, int start_x, int start_y, int width,
                                   int height, void* image) {
    Gfx* p = out;
    int x;
    int y;
    unsigned sp8c = (unsigned)width / 32u;

    gDPPipeSync(p++);
    y = start_y;
    while ((unsigned)y < (unsigned)(start_y + height)) {
        int y_offset;
        x = start_x;
        if ((start_y + height) < (y + 32)) {
            y_offset = (start_y - y) + height;
        } else {
            y_offset = 32;
        }
        while ((unsigned)x < (unsigned)(start_x + width)) {
            s16 xx;
            s8 yy;
            u8* img_addr;

            yy = (s8)((y - start_y) / 32);
            xx = (s16)((x - start_x) / 32);
            img_addr = (u8*)image;
            img_addr += (u8)((yy * (s8)sp8c) + xx) * (32 * 32 * 2);

            gDPSetTextureImage(p++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, img_addr);
            gDPLoadSync(p++);
            gDPLoadTextureBlock(p++, img_addr, G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32, 0,
                                G_TX_NOMIRROR | G_TX_CLAMP,
                                G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSPScisTextureRectangle(p++, x << 2, y << 2, (x + 32) << 2,
                                    (y + y_offset) << 2, G_TX_RENDERTILE, 0, 0, 0x400,
                                    0x400);
            x += 32;
        }
        y += 32;
    }
    gDPPipeSync(p++);
    gDPSetCycleType(p++, G_CYC_1CYCLE);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_pipe_sync(Gfx* out) {
    Gfx* p = out;
    gDPPipeSync(p++);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_enddl(Gfx* out) {
    Gfx* p = out;
    gSPEndDisplayList(p++);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_display_list(Gfx* out, const void* list) {
    Gfx* p = out;
    gSPDisplayList(p++, list);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_set_texture_image(Gfx* out, int fmt, int siz, int width,
                                       const void* image) {
    Gfx* p = out;
    gDPSetTextureImage(p++, fmt, siz, width, (void*)image);
    return (unsigned)(p - out);
}

unsigned sssvnx_test_sprite_descriptor_bytes(void) {
    return (unsigned)sizeof(uSprite);
}

unsigned sssvnx_test_sprite_base_length(const uSprite* descriptor) {
    Gfx packet;
    Gfx* p = &packet;
    gSPSprite2DBase(p, descriptor);
    return (unsigned)(packet.words.w0 & 0xFFFFu);
}
