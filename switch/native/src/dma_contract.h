/*
 * Portable PI-DMA contract, split out of the Horizon wrapper so the exact
 * completion and rejection rules can be proven on the host.
 *
 * Every call posts exactly one completion, including a rejected request. A
 * rejected read performs no destination write and increments the caller's
 * failure counter; the device wrapper also records the shared run failure.
 * The contract has no destination-capacity parameter, so writing `bytes`
 * zeros on rejection would itself be an unbounded overflow.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*SssvDmaPostCompletion)(void* context, int status);

/* Returns 0 when bytes were copied, -1 when the request was rejected.
   `post` is invoked exactly once. `failures` may be NULL. */
int sssv_dma_transfer(uint32_t dev_addr, void* destination, uint32_t bytes,
                      const uint8_t* rom, uint32_t rom_size,
                      SssvDmaPostCompletion post, void* post_context,
                      uint32_t* failures);

#ifdef __cplusplus
}
#endif
