#pragma once

/*
 * Host producer fixture for the staged F3DEX LookAt path.
 *
 * The fixture is compiled as C with the staged 2.0I GBI headers and the
 * production sssvnx_gbi_compat.h force-included, so gSPLookAtX/gSPLookAtY
 * expand through the real staged macros and SSSVNX_GFX_ADDR -> token registry.
 * Contexts are real caller-owned host allocations supplied by the test.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t w0;
    uint32_t w1;
} SssvnxLookAtPacket;

unsigned int sssvnx_test_lookat_context_size(void);
unsigned int sssvnx_test_lookat_light_size(void);
void sssvnx_test_lookat_context_init(void* storage, uint32_t seed);
const void* sssvnx_test_lookat_light(const void* storage, unsigned int index,
                                     unsigned int element);
void sssvnx_test_lookat_bytes(const void* storage, unsigned int index,
                              unsigned int element, unsigned char out[16]);
unsigned int sssvnx_test_emit_lookat(SssvnxLookAtPacket* out, void* storage,
                                     unsigned int index, int legacy_masked);
uint32_t sssvnx_test_tokenize_ptr(const void* ptr);

#ifdef __cplusplus
}
#endif
