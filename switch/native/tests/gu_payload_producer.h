#pragma once

/*
 * Host producer fixture for the real gu_compat.c output transported through
 * the staged 2.0I gSPLookAtX/Y macros, the production token registry and the
 * production translator. Compiled as C17 against the staged SDK headers and
 * production sssvnx_gbi_compat.h.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t w0;
    uint32_t w1;
} SssvnxGuPacket;

unsigned int sssvnx_gu_context_size(void);
unsigned int sssvnx_gu_light_size(void);
unsigned int sssvnx_gu_hilite_size(void);
unsigned int sssvnx_gu_mtx_size(void);
void sssvnx_gu_context_init(void* storage, uint32_t seed);
void sssvnx_gu_fill_hilite(void* storage, unsigned int index,
                           float ex, float ey, float ez,
                           float ax, float ay, float az,
                           float ux, float uy, float uz,
                           float l1x, float l1y, float l1z,
                           float l2x, float l2y, float l2z,
                           int tw, int th);
void sssvnx_gu_fill_reflect(void* storage, unsigned int index,
                            float ex, float ey, float ez,
                            float ax, float ay, float az,
                            float ux, float uy, float uz);
void* sssvnx_gu_lookat_light(void* storage, unsigned int index,
                             unsigned int element);
void sssvnx_gu_lookat_bytes(const void* storage, unsigned int index,
                            unsigned int element, unsigned char out[16]);
void sssvnx_gu_hilite_offsets(const void* storage, unsigned int index,
                              int out[4]);
void sssvnx_gu_mtx_bytes(const void* storage, unsigned int index,
                         unsigned char out[64]);
unsigned int sssvnx_gu_emit_lookat(SssvnxGuPacket* out, void* storage,
                                   unsigned int index);
unsigned int sssvnx_gu_emit_lookat_sdk_macro(SssvnxGuPacket* out,
                                             void* storage, unsigned int index,
                                             unsigned int* cursor_delta);
uint32_t sssvnx_gu_tokenize_ptr(const void* ptr);

#ifdef __cplusplus
}
#endif
