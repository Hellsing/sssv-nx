#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * sssv-nx 32-bit address tokens.
 *
 * The game's N64 display lists and structs store 32-bit addresses. On the
 * 64-bit native host a full pointer is interned in a registry and only its
 * 32-bit token enters the game-visible word. The translator resolves tokens
 * back to the exact host pointer at the renderer boundary.
 *
 * Token ranges:
 *   0x00000000..0x0FFFFFFF  segmented/absolute N64 token (unchanged)
 *   0x20000000..0x2FFFFFFF  project dynamic token for a host pointer
 *   0x80000000..0xFFFFFFFF  absolute N64 KSEG token (unchanged)
 */

#ifdef __cplusplus
extern "C" {
#endif

void sssvnx_gfx_token_init(void);

uint32_t sssvnx_gfx_token_from_ptr(const void* ptr);

/* Always intern, even for values that look like low tokens. Used by
   osVirtualToPhysical, which is known to receive a host pointer. */
uint32_t sssvnx_gfx_token_from_ptr_exact(const void* ptr);

void* sssvnx_gfx_resolve(uint32_t token);

/* Register an original absolute N64 VRAM range backed by a native object
   (for the 0x80xxxxxx Vtx arrays in the extracted data). */
void sssvnx_gfx_register_static(uint32_t vram, const void* host, size_t size);

/* Register one exact host symbol and the N64 virtual address it occupied, so
   SEGMENT_OFFSET(symbol) recovers the original 24-bit segment offset. */
void sssvnx_gfx_register_symbol_host(uintptr_t host, uint32_t vram);

/* Replacement for the SDK's SEGMENT_OFFSET: returns the original low 24 bits
   for a registered host symbol, or masks a 32-bit N64 token. */
uint32_t sssvnx_segment_offset(uintptr_t value);

/* Register a host buffer whose bytes came from the big-endian cartridge image
   (segment buffers, animation banks). The translator reads display lists and
   structured operands in that range as big-endian. */
void sssvnx_gfx_register_be_range(const void* base, size_t bytes);
int sssvnx_gfx_is_big_endian(const void* target);

void sssvnx_gfx_token_report(void);

#ifdef __cplusplus
}
#endif
