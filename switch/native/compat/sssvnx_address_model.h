#pragma once

#include <stdint.h>

/*
 * N04 address model.
 *
 * Sound.object in the pinned decomp is s32 and was compared against both object
 * addresses and literal sound IDs (overlay1_6384F0.c:970 passes 0x2C23). On a
 * 64-bit host a pointer no longer fits in s32, and a pointer value could in
 * principle equal a literal ID. Give the literal IDs their own namespace:
 *
 *   * host object pointers: full uintptr_t value, never truncated
 *   * literal sound IDs:    0xFFFF_0000_0000_0000 | id
 *
 * The literal range is intentionally outside the canonical ARM64 user address
 * space, so it cannot collide with any real object pointer (including the
 * 4 GiB+ Horizon mappings). The value is opaque: it is only compared for
 * equality and never dereferenced.
 */
#define SSSVNX_SOUND_LITERAL(id) (((uintptr_t)0xFFFF000000000000ULL) | (uintptr_t)(id))
