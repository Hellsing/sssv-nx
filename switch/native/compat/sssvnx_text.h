#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * N64 language-segment boundary for the native source route.
 *
 * After RNC decompression, langXX.dat is still big-endian: nine s32 segment
 * offsets, then per language a s16 message count, s16 byte lengths and s16
 * message words ending in EOM (30000). The pinned decomp read those words
 * with native pointer casts, which is wrong on little-endian AArch64.
 *
 * Decode one language segment into the game's host-endian storage while
 * preserving the original layout rule: msg_offsets[i] holds the cumulative
 * byte count, data is addressed with s16 pointer arithmetic (data + copied),
 * and the target capacity is counted in s16 elements. Returns the message
 * count (>= 0) or -1 with a short reason token. On failure the message table
 * is cleared and data[0] becomes EOM so callers cannot follow stale offsets.
 */
int sssv_native_decode_language(const uint8_t* decompressed, size_t decompressed_size,
                                int language, uint8_t* scratch, size_t scratch_size,
                                uint16_t* msg_offsets, size_t msg_offsets_count,
                                int16_t* data, size_t data_capacity, char* reason,
                                size_t reason_size);

/* Implemented by game_glue.cpp for the patched game text loader. */
void sssv_native_text_fail(const char* reason);

#ifdef __cplusplus
}
#endif
