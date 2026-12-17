/*
 * Real staged-macro producer for the intro mutable-image invalidation.
 *
 * Compiled against the staged 2.0I GBI headers with the production
 * sssvnx_gbi_compat.h force-included. The positive build uses
 * sssvnx_gfx_invalidate_tex_cache_range(), the exact macro the staging
 * transform inserts after each of the five UnpackRNC calls into
 * D_80302E88 + 0x3A000. The --legacy-producer control emits the old exact
 * address delete (w0 low bits zero) to prove offset keys remain stale.
 */

#include "intro_news_cache_producer.h"

#ifndef SSSVNX_GFX_INVALTEXCACHE_OPCODE
#error "sssvnx_gbi_compat.h must be force-included"
#endif

unsigned int sssvnx_test_news_cache_emit(SssvnxInvalPacket* out,
                                         const void* image,
                                         unsigned int length) {
    Gfx packets[4];
    Gfx* p = packets;
#ifdef SSSVNX_TEST_LEGACY_PRODUCER
    (void)length;
    {
        Gfx* _g = (Gfx*)p;
        _g->words.w0 = _SHIFTL(0x34u, 24, 8);
        _g->words.w1 = (unsigned int)SSSVNX_GFX_ADDR(image);
        p++;
    }
#else
    sssvnx_gfx_invalidate_tex_cache_range(p++, image, length);
#endif
    gSPEndDisplayList(p++);
    if (out != 0) {
        unsigned int count = (unsigned int)(p - packets);
        unsigned int i;
        for (i = 0; i < count; ++i) {
            out[i].w0 = (uint32_t)packets[i].words.w0;
            out[i].w1 = (uint32_t)packets[i].words.w1;
        }
    }
    return (unsigned int)(p - packets);
}
