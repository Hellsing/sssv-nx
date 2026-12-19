/* SHA-256 helper: libnx hardware SHA-256 on Switch, portable C elsewhere. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sssvnx_sha256(const void* data, size_t size, uint8_t out[32]);
/* Constant-time comparison; returns 1 when equal. */
int sssvnx_sha256_equal(const uint8_t a[32], const uint8_t b[32]);

#ifdef __cplusplus
}
#endif
