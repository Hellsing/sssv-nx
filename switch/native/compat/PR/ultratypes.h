#ifndef _ULTRATYPES_H_
#define _ULTRATYPES_H_

/*
 * Fixed-width replacement for PR/ultratypes.h in the pinned mkst/sssv
 * checkout.
 *
 * The original SGI header types u32/s32 as `unsigned long`/`long`, which are
 * 64-bit on AArch64. The game's fixed-width structs, display-list words and
 * 512-byte Eep4k save format all assume 32 bits. This header keeps the same
 * names and signedness with fixed-width types, so the original SDK and game
 * headers compile unchanged for ARM64.
 *
 * Project code. Not derived from the SGI header text.
 */

#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef volatile uint8_t vu8;
typedef volatile uint16_t vu16;
typedef volatile uint32_t vu32;
typedef volatile uint64_t vu64;

typedef volatile int8_t vs8;
typedef volatile int16_t vs16;
typedef volatile int32_t vs32;
typedef volatile int64_t vs64;

typedef float f32;
typedef double f64;

typedef uintptr_t uintptr;
typedef intptr_t intptr;

#endif /* _ULTRATYPES_H_ */
