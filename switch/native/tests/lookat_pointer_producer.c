/*
 * Real staged-macro producer for the LookAt pointer producer-to-consumer
 * regression.
 *
 * Compiled as C against the staged 2.0I headers with the production
 * sssvnx_gbi_compat.h force-included. The two code paths are the exact
 * statements from sssv/hilites.c:
 *
 *   corrected:  gSPLookAtX/Y(..., &lookAts[used].l[0] / .l[1])
 *   legacy:     gSPLookAtX/Y(..., (s32)&lookAts[used] & 0x1FFFFFFF [+ 16])
 *
 * The legacy path is a controlled old-producer control: it must be detected
 * by the regression as a truncated host pointer, never dereferenced.
 */

#include "lookat_pointer_producer.h"

typedef struct {
    LookAt lookAts[4];
    unsigned int usedHilites;
} SssvnxLookAtContext;

static unsigned char pattern_byte(uint32_t seed, unsigned int index,
                                  unsigned int element, unsigned int byte) {
    return (unsigned char)((seed * 37u + index * 17u + element * 29u +
                            byte * 7u + 1u) & 0xFFu);
}

unsigned int sssvnx_test_lookat_context_size(void) {
    return (unsigned int)sizeof(SssvnxLookAtContext);
}

unsigned int sssvnx_test_lookat_light_size(void) {
    return (unsigned int)sizeof(Light);
}

void sssvnx_test_lookat_context_init(void* storage, uint32_t seed) {
    SssvnxLookAtContext* ctx = (SssvnxLookAtContext*)storage;
    unsigned int index;
    unsigned int element;
    unsigned int byte;
    ctx->usedHilites = 0;
    for (index = 0; index < 4; ++index) {
        for (element = 0; element < 2; ++element) {
            unsigned char* bytes =
                (unsigned char*)&ctx->lookAts[index].l[element];
            for (byte = 0; byte < sizeof(Light); ++byte) {
                bytes[byte] = pattern_byte(seed, index, element, byte);
            }
        }
    }
}

const void* sssvnx_test_lookat_light(const void* storage, unsigned int index,
                                     unsigned int element) {
    const SssvnxLookAtContext* ctx = (const SssvnxLookAtContext*)storage;
    if (index >= 4 || element >= 2) {
        return (const void*)0;
    }
    return (const void*)&ctx->lookAts[index].l[element];
}

void sssvnx_test_lookat_bytes(const void* storage, unsigned int index,
                              unsigned int element, unsigned char out[16]) {
    const SssvnxLookAtContext* ctx = (const SssvnxLookAtContext*)storage;
    const unsigned char* bytes;
    unsigned int i;
    if (index >= 4 || element >= 2) {
        for (i = 0; i < 16; ++i) {
            out[i] = 0;
        }
        return;
    }
    bytes = (const unsigned char*)&ctx->lookAts[index].l[element];
    for (i = 0; i < 16; ++i) {
        out[i] = bytes[i];
    }
}

unsigned int sssvnx_test_emit_lookat(SssvnxLookAtPacket* out, void* storage,
                                     unsigned int index, int legacy_masked) {
    SssvnxLookAtContext* ctx = (SssvnxLookAtContext*)storage;
    Gfx packets[8];
    Gfx* p;
    unsigned int i;
    if (index >= 4) {
        return 0;
    }
    ctx->usedHilites = index;
#if defined(SSSVNX_TEST_LEGACY_PRODUCER) && SSSVNX_TEST_LEGACY_PRODUCER
    /* Controlled RED control: compile the corrected path as the historical
       masked producer so the regression can be shown to fail. */
    legacy_masked = 1;
#endif
    p = packets;
    if (!legacy_masked) {
        /* Exact staged ssvv/hilites.c statements. */
        gSPLookAtX(p++, &ctx->lookAts[ctx->usedHilites].l[0]);
        gSPLookAtY(p++, &ctx->lookAts[ctx->usedHilites].l[1]);
    } else {
        /* Historical pinned ssvv/hilites.c statements, as controlled
           old-producer control. */
        gSPLookAtX(p++, (s32)&ctx->lookAts[ctx->usedHilites] & 0x1FFFFFFF);
        gSPLookAtY(p++, ((s32)&ctx->lookAts[ctx->usedHilites] & 0x1FFFFFFF) +
                            16);
    }
    for (i = 0; i < 2; ++i) {
        out[i].w0 = (uint32_t)packets[i].words.w0;
        out[i].w1 = (uint32_t)packets[i].words.w1;
    }
    return 2;
}

uint32_t sssvnx_test_tokenize_ptr(const void* ptr) {
    return (uint32_t)SSSVNX_GFX_ADDR(ptr);
}
