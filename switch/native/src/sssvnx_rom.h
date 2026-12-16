/* Verified US 1.0 ROM backing (M04A N04). Horizon-only. */
#pragma once

#include <stdint.h>

#include "sssvnx_paths.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t sssvnx_u8;
typedef uint32_t sssvnx_u32;

/* Single authoritative default shared by the entrypoint and the ROM loader.
   It matches tools/hil/upload_game_data.py REMOTE (/switch/sssv-game/rom.z64). */
#define SSSVNX_ROM_PATH_MAX 256
#define SSSVNX_ROM_DEFAULT_PATH SSSVNX_GAME_ROM_PATH

/* Store the exact ROM path. Returns 0 when accepted; returns -1 for NULL,
   empty or overlong input and leaves the previous path unchanged. Never
   silently truncates. */
int sssv_native_rom_set_path(const char* path);
const char* sssv_native_rom_path(void);

/* Load and verify. Returns 0 on success; failures are sticky and logged. */
int sssv_native_rom_load(void);

const sssvnx_u8* sssv_native_rom_data(void);
sssvnx_u32 sssv_native_rom_size(void);
sssvnx_u32 sssv_native_rom_failures(void);
const char* sssv_native_rom_problem(void);

/* Bounded read. Returns -1 (and counts a failure) for a null buffer or a range
   outside [0, rom_size). Never copies a partial buffer. */
int sssv_native_rom_read(sssvnx_u32 offset, void* destination, sssvnx_u32 bytes);

/* Verify the 32 bytes the game read from offset 0x20 (name + country). Returns
   0 on success; counts and logs a failure otherwise. */
int sssv_native_rom_header_check(const void* bytes);

#ifdef __cplusplus
}
#endif
