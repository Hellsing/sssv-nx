#pragma once

/*
 * Host producer fixture for the S47-V04 sheep wool morph producer-to-translator
 * regression.
 *
 * Compiled as C against the staged 2.0I headers with the production
 * sssvnx_gbi_compat.h force-included. It mirrors the two gsSPVertex commands
 * of staged data/sheep_body.c that consume the 52 mutable target vertices
 * (0x040029D0u count 32 and 0x04002BD0u count 20) and emits the segment-4
 * bind used by switch_to_current_segment. The synthetic vertex bytes live in
 * the caller-owned buffer, never in this fixture; no ROM-derived geometry is
 * embedded here.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t w0;
    uint32_t w1;
} SssvnxSheepPacket;

/* Emit G_MOVEWORD(segment 4 = segment_base), the two target gsSPVertex
   commands and G_ENDDL as host-order 8-byte F3DEX packets. Returns the packet
   count (4) or 0 for a null output. */
unsigned int sssvnx_test_emit_sheep_body_list(SssvnxSheepPacket* out,
                                              void* segment_base);

/* Compile-time host Vtx/Gfx layout probes using the actual staged headers. */
unsigned int sssvnx_test_sheep_sizeof_vtx(void);
unsigned int sssvnx_test_sheep_sizeof_gfx(void);
unsigned int sssvnx_test_sheep_vtx_layout(void);

/* Tokenize an arbitrary host pointer through the production compat macro. */
uint32_t sssvnx_test_sheep_tokenize_ptr(const void* ptr);

#ifdef __cplusplus
}
#endif
