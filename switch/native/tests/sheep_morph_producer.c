/*
 * Real staged-header producer fixture for the sheep wool target-vtx list.
 *
 * The two gsSPVertex commands are the exact target commands of
 * src.us/data/sheep_body.c (tokens 0x040029D0u count 32 and 0x04002BD0u
 * count 20). They compile to host-order 8-byte GBI1 packets, matching the
 * runtime data symbol treatment; the segment-4 base is emitted with the
 * production compat gSPSegment/gMoveWd tokenization.
 */

#include "sheep_morph_producer.h"

#include <ultra64.h>

#if !defined(SSSVNX_GFX_ADDR)
#error "sssvnx_gbi_compat.h must be force-included"
#endif

unsigned int sssvnx_test_emit_sheep_body_list(SssvnxSheepPacket* out,
                                              void* segment_base) {
    Gfx packets[8];
    Gfx* p;
    static const Gfx target_gvt_vtx[] = {
        gsSPVertex(0x040029D0u, 32, 0),
        gsSPVertex(0x04002BD0u, 20, 0),
        gsSPEndDisplayList(),
    };
    unsigned int i;
    unsigned int count;
    if (out == 0) {
        return 0;
    }
    p = packets;
    gSPSegment(p++, 4, segment_base);
    count = (unsigned int)(sizeof(target_gvt_vtx) / sizeof(target_gvt_vtx[0]));
    for (i = 0; i < count; ++i) {
        packets[(unsigned int)(p - packets) + i] = target_gvt_vtx[i];
    }
    p += count;
    count = (unsigned int)(p - packets);
    for (i = 0; i < count; ++i) {
        out[i].w0 = (uint32_t)packets[i].words.w0;
        out[i].w1 = (uint32_t)packets[i].words.w1;
    }
    return count;
}

unsigned int sssvnx_test_sheep_sizeof_vtx(void) {
    return (unsigned int)sizeof(Vtx);
}

unsigned int sssvnx_test_sheep_sizeof_gfx(void) {
    return (unsigned int)sizeof(Gfx);
}

unsigned int sssvnx_test_sheep_vtx_layout(void) {
    Vtx v;
    const unsigned char* b = (const unsigned char*)&v;
    unsigned int i;
    for (i = 0; i < (unsigned int)sizeof(v); ++i) {
        ((unsigned char*)&v)[i] = 0;
    }
    v.n.ob[0] = (s16)0x1234;
    v.n.ob[1] = (s16)0x5678;
    v.n.ob[2] = (s16)0x9ABC;
    v.n.flag = (u16)0xDEF0;
    v.n.tc[0] = (s16)0x1357;
    v.n.tc[1] = (s16)0x2468;
    v.n.n[0] = (signed char)0x11;
    v.n.n[1] = (signed char)0x22;
    v.n.n[2] = (signed char)0x33;
    v.n.a = 0x44;
    return (sizeof(Vtx) == 16u &&
            b[0] == 0x34 && b[1] == 0x12 &&
            b[2] == 0x78 && b[3] == 0x56 &&
            b[4] == 0xBC && b[5] == 0x9A &&
            b[6] == 0xF0 && b[7] == 0xDE &&
            b[8] == 0x57 && b[9] == 0x13 &&
            b[10] == 0x68 && b[11] == 0x24 &&
            b[12] == 0x11 && b[13] == 0x22 &&
            b[14] == 0x33 && b[15] == 0x44) ? 1u : 0u;
}

uint32_t sssvnx_test_sheep_tokenize_ptr(const void* ptr) {
    return (uint32_t)SSSVNX_GFX_ADDR(ptr);
}
