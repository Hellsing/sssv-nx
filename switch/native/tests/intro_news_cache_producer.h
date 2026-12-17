/* Host-side producer fixture for the intro news-image cache invalidation. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t w0;
    uint32_t w1;
} SssvnxInvalPacket;

/* Emits the invalidation command plus G_ENDDL and returns the packet count.
   The positive build uses the real sssvnx_gbi_compat.h range macro; the
   controlled legacy build emits the old exact-address-only 0x34 encoding. */
unsigned int sssvnx_test_news_cache_emit(SssvnxInvalPacket* out,
                                         const void* image,
                                         unsigned int length);

#ifdef __cplusplus
}
#endif
