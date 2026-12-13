#pragma once

/*
 * Game / renderer ABI contract for the native source route.
 *
 * The pinned mkst/sssv headers target the N64's 32-bit ABI. On AArch64 LP64,
 * every `long` and every pointer widens unless the header is fixed. These
 * assertions make that contract explicit and fail the build instead of letting
 * a 16-byte packet, a 128-byte matrix or a 20-byte controller pad reach the
 * game's arrays.
 *
 * Included by the game target and by the libultra compatibility target after
 * the same headers (PR/gbi.h, PR/os.h) have been selected.
 */

#include <stddef.h>
#include <stdint.h>

#include <PR/gbi.h>
#include <PR/os.h>

#if defined(__cplusplus)
#define SSSVNX_ABI_ASSERT(condition, message) static_assert(condition, message)
#else
#define SSSVNX_ABI_ASSERT(condition, message) _Static_assert(condition, message)
#endif

/* One N64 GBI1 packet is exactly two 32-bit words. Fast3D consumes 16-byte
   F3DGfx packets; the translator is the only place that widens them. */
SSSVNX_ABI_ASSERT(sizeof(Gfx) == 8, "Gfx must be the 8-byte N64 GBI1 packet");
SSSVNX_ABI_ASSERT(sizeof(((Gfx*)0)->words) == 8, "Gfx words must be two 32-bit words");
SSSVNX_ABI_ASSERT(sizeof(Gsetcolor) == 8, "Gsetcolor must be one 8-byte packet");
SSSVNX_ABI_ASSERT(offsetof(Gsetcolor, color) == 4, "Gsetcolor.color must be a 32-bit word at +4");
SSSVNX_ABI_ASSERT(sizeof(TexRect) == 16, "TexRect must be two 8-byte packets (16 bytes)");
SSSVNX_ABI_ASSERT(sizeof(Mtx) == 64, "Mtx must be the N64 s15.16 4x4 matrix (64 bytes)");
SSSVNX_ABI_ASSERT(sizeof(Vtx) == 16, "Vtx must be the 16-byte N64 vertex");
SSSVNX_ABI_ASSERT(sizeof(Vp) == 16, "Vp must be the 16-byte N64 viewport");
SSSVNX_ABI_ASSERT(sizeof(OSContPad) == 6, "OSContPad must be the 6-byte N64 pad");

/* The renderer side: one Fast3D packet is two uintptr_t words. */
SSSVNX_ABI_ASSERT(sizeof(uintptr_t) == 8, "the native renderer target is LP64");
SSSVNX_ABI_ASSERT(2 * sizeof(uintptr_t) == 16, "one F3DGfx packet is 16 bytes");
