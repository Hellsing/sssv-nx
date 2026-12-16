#include "gu_payload_producer.h"

#include <string.h>
#include <ultra64.h>

typedef struct {
    Mtx matrices[4];
    LookAt lookAts[4];
    Hilite hilites[4];
    unsigned int usedHilites;
} SssvnxGuContext;

static unsigned char pattern_byte(uint32_t seed, unsigned int index,
                                  unsigned int element, unsigned int byte) {
    return (unsigned char)((seed * 41u + index * 19u + element * 31u +
                            byte * 11u + 3u) & 0xFFu);
}

unsigned int sssvnx_gu_context_size(void) {
    return (unsigned int)sizeof(SssvnxGuContext);
}

unsigned int sssvnx_gu_light_size(void) {
    return (unsigned int)sizeof(Light);
}

unsigned int sssvnx_gu_hilite_size(void) {
    return (unsigned int)sizeof(Hilite);
}

unsigned int sssvnx_gu_mtx_size(void) {
    return (unsigned int)sizeof(Mtx);
}

void sssvnx_gu_context_init(void* storage, uint32_t seed) {
    SssvnxGuContext* ctx = (SssvnxGuContext*)storage;
    unsigned char* bytes = (unsigned char*)ctx;
    unsigned int i;
    ctx->usedHilites = 0;
    for (i = 0; i < sizeof(*ctx); ++i) {
        bytes[i] = pattern_byte(seed, 0, 0, i & 0xFFu);
    }
    for (i = 0; i < 4; ++i) {
        memset(&ctx->matrices[i], 0x5A, sizeof(Mtx));
        memset(&ctx->lookAts[i], 0x55, sizeof(LookAt));
        memset(&ctx->hilites[i], 0x66, sizeof(Hilite));
    }
}

void sssvnx_gu_fill_hilite(void* storage, unsigned int index,
                           float ex, float ey, float ez,
                           float ax, float ay, float az,
                           float ux, float uy, float uz,
                           float l1x, float l1y, float l1z,
                           float l2x, float l2y, float l2z,
                           int tw, int th) {
    SssvnxGuContext* ctx = (SssvnxGuContext*)storage;
    if (index >= 4) {
        return;
    }
    guLookAtHilite(&ctx->matrices[index],
                   &ctx->lookAts[index],
                   &ctx->hilites[index],
                   ex, ey, ez, ax, ay, az, ux, uy, uz,
                   l1x, l1y, l1z, l2x, l2y, l2z,
                   tw, th);
}

void sssvnx_gu_fill_reflect(void* storage, unsigned int index,
                            float ex, float ey, float ez,
                            float ax, float ay, float az,
                            float ux, float uy, float uz) {
    SssvnxGuContext* ctx = (SssvnxGuContext*)storage;
    if (index >= 4) {
        return;
    }
    guLookAtReflect(&ctx->matrices[index],
                    &ctx->lookAts[index],
                    ex, ey, ez, ax, ay, az, ux, uy, uz);
}

void* sssvnx_gu_lookat_light(void* storage, unsigned int index,
                             unsigned int element) {
    SssvnxGuContext* ctx = (SssvnxGuContext*)storage;
    if (index >= 4 || element >= 2) {
        return (void*)0;
    }
    return (void*)&ctx->lookAts[index].l[element];
}

void sssvnx_gu_lookat_bytes(const void* storage, unsigned int index,
                            unsigned int element, unsigned char out[16]) {
    const SssvnxGuContext* ctx = (const SssvnxGuContext*)storage;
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

void sssvnx_gu_hilite_offsets(const void* storage, unsigned int index,
                              int out[4]) {
    const SssvnxGuContext* ctx = (const SssvnxGuContext*)storage;
    if (index >= 4) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    out[0] = ctx->hilites[index].h.x1;
    out[1] = ctx->hilites[index].h.y1;
    out[2] = ctx->hilites[index].h.x2;
    out[3] = ctx->hilites[index].h.y2;
}

void sssvnx_gu_mtx_bytes(const void* storage, unsigned int index,
                         unsigned char out[64]) {
    const SssvnxGuContext* ctx = (const SssvnxGuContext*)storage;
    unsigned int i;
    if (index >= 4) {
        for (i = 0; i < 64; ++i) {
            out[i] = 0;
        }
        return;
    }
    memcpy(out, &ctx->matrices[index], 64);
}

unsigned int sssvnx_gu_emit_lookat(SssvnxGuPacket* out, void* storage,
                                   unsigned int index) {
    SssvnxGuContext* ctx = (SssvnxGuContext*)storage;
    Gfx packets[8];
    Gfx* p = packets;
    unsigned int i;
    if (index >= 4 || out == (SssvnxGuPacket*)0) {
        return 0;
    }
    ctx->usedHilites = index;
    gSPLookAtX(p++, &ctx->lookAts[ctx->usedHilites].l[0]);
    gSPLookAtY(p++, &ctx->lookAts[ctx->usedHilites].l[1]);
    for (i = 0; i < 2; ++i) {
        out[i].w0 = (uint32_t)packets[i].words.w0;
        out[i].w1 = (uint32_t)packets[i].words.w1;
    }
    return 2;
}

unsigned int sssvnx_gu_emit_lookat_sdk_macro(SssvnxGuPacket* out,
                                             void* storage,
                                             unsigned int index,
                                             unsigned int* cursor_delta) {
    SssvnxGuContext* ctx = (SssvnxGuContext*)storage;
    Gfx packets[2];
    Gfx* p = packets;
    unsigned int i;
    if (index >= 4 || out == (SssvnxGuPacket*)0) {
        return 0;
    }
    packets[0].words.w0 = 0;
    packets[0].words.w1 = 0;
    packets[1].words.w0 = 0;
    packets[1].words.w1 = 0;
    gSPLookAt(p, &ctx->lookAts[index]);
    if (cursor_delta != (unsigned int*)0) {
        *cursor_delta = (unsigned int)(p - packets);
    }
    for (i = 0; i < 2; ++i) {
        out[i].w0 = (uint32_t)packets[i].words.w0;
        out[i].w1 = (uint32_t)packets[i].words.w1;
    }
    return 2;
}

uint32_t sssvnx_gu_tokenize_ptr(const void* ptr) {
    return (uint32_t)SSSVNX_GFX_ADDR(ptr);
}
