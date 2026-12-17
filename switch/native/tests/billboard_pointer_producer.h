#pragma once

/*
 * Host producer fixture for the dynamic-texture-billboard G_SETIMG pointer
 * path (pinned overlay2_6AE5A0.c render_dynamic_texture_billboards).
 *
 * Compiled as C against the staged 2.0I headers with the production
 * sssvnx_gbi_compat.h force-included. The texture-image expression itself is
 * extracted from the freshly staged overlay2_6AE5A0.c by the build script and
 * supplied as SSSVNX_TEST_BILLBOARD_TEXTURE_EXPR, so this fixture always
 * exercises the exact staged statement rather than a copy.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t w0;
    uint32_t w1;
} SssvnxBillboardPacket;

/* Point the producer's img_D_0103ECB0_78580_i8__png symbol at caller-owned
   host storage (8192 bytes, the real asset size) and select the category-48
   branch with D_803D2E00 == 8 (=> offset 0x1000). */
void sssvnx_test_billboard_init(void* image_storage);

/* Emit the staged gDPSetTextureImage statement into out[0]. */
unsigned int sssvnx_test_billboard_emit(SssvnxBillboardPacket* out);

/* Tokenize an arbitrary host pointer through the production compat macro. */
uint32_t sssvnx_test_billboard_tokenize_ptr(const void* ptr);

#ifdef __cplusplus
}
#endif
