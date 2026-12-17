/*
 * Real staged-macro producer for the dynamic billboard G_SETIMG pointer path.
 *
 * Mirrors the exact state of pinned src.us/overlay2_6AE5A0.c:246-258
 * (render_dynamic_texture_billboards, loaded_texture_2 == 48, D_803D2E00 == 8):
 * the build script supplies SSSVNX_TEST_BILLBOARD_TEXTURE_EXPR extracted from
 * the freshly staged overlay2_6AE5A0.c statement:
 *
 *   image base -> img_D_0103ECB0_78580_i8__png
 *   offset     -> (((loaded_texture_2 + (D_803D2E00 >> 1)) << 0xA) - 0xC000)
 *                 = 0x1000 with loaded_texture_2 = 48 and D_803D2E00 = 8
 *   format     -> G_IM_FMT_I / G_IM_SIZ_8b / width 32 (w0 = 0xFD88001F)
 *
 * A controlled legacy expression (+ 0x80000000 KSEG0 bias on the LP64 host
 * pointer) is compiled via --legacy-producer by the build script.
 */

#include "billboard_pointer_producer.h"

#include <stdint.h>

/* The staged expression uses the real symbol name as an array/pointer base.
   An 8 KiB block matches the pinned asset object size (ELF symbol spacing and
   assets.json bytes = 8192). */
unsigned char* img_D_0103ECB0_78580_i8__png = 0;
static unsigned char g_image_storage_fallback[0x2000];

unsigned short loaded_texture_2 = 48;
short D_803D2E00 = 8;

#ifndef SSSVNX_TEST_BILLBOARD_TEXTURE_EXPR
#error "SSSVNX_TEST_BILLBOARD_TEXTURE_EXPR must be generated from the staged overlay2_6AE5A0.c"
#endif

void sssvnx_test_billboard_init(void* image_storage) {
    img_D_0103ECB0_78580_i8__png =
        image_storage != 0 ? (unsigned char*)image_storage
                           : g_image_storage_fallback;
    loaded_texture_2 = 48;
    D_803D2E00 = 8;
}

unsigned int sssvnx_test_billboard_emit(SssvnxBillboardPacket* out) {
    Gfx packets[4];
    Gfx* p;
    unsigned int i;
    if (out == 0) {
        return 0;
    }
    p = packets;
    /* Exact staged gDPSetTextureImage statement (the expression is extracted
       from the staged overlay2_6AE5A0.c by the build script). */
    gDPSetTextureImage(p++, G_IM_FMT_I, G_IM_SIZ_8b, 32,
                       SSSVNX_TEST_BILLBOARD_TEXTURE_EXPR);
    for (i = 0; i < 1; ++i) {
        out[i].w0 = (uint32_t)packets[i].words.w0;
        out[i].w1 = (uint32_t)packets[i].words.w1;
    }
    return 1;
}

uint32_t sssvnx_test_billboard_tokenize_ptr(const void* ptr) {
    return (uint32_t)SSSVNX_GFX_ADDR(ptr);
}
