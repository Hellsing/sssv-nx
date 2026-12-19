/* Verified US 1.0 ROM backing and automatic discovery (Horizon glue). */
#pragma once

#include <stdint.h>

#include "sssvnx_paths.h"
#include "sssvnx_rom_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t sssvnx_u8;
typedef uint32_t sssvnx_u32;

/* Single authoritative default shared by the entrypoint and the ROM loader. */
#ifndef SSSVNX_ROM_PATH_MAX
#define SSSVNX_ROM_PATH_MAX 512
#endif
#define SSSVNX_ROM_DEFAULT_PATH SSSVNX_GAME_ROM_PATH

/* Store an explicit --rom path. Returns 0 when accepted; returns -1 for NULL,
   empty or overlong input and leaves the previous path unchanged. Never
   silently truncates. Setting an explicit path disables automatic discovery
   until cleared. */
int sssv_native_rom_set_path(const char* path);
/* Clear an explicit override and return to automatic discovery. */
void sssv_native_rom_clear_path_override(void);
int sssv_native_rom_has_path_override(void);
const char* sssv_native_rom_path(void);

/* Supply argv[0] so its directory can be scanned as a launch directory when
   reliably available (non-root path). */
void sssv_native_rom_set_argv0(const char* argv0);

/* Load/verify (explicit path when set, otherwise discovery). Idempotent on
   success; a failed attempt leaves the state retryable and does not poison
   the runtime run-state failure record. */
int sssv_native_rom_load(void);
/* Retry after a failed startup attempt. */
int sssv_native_rom_retry(void);

const sssvnx_u8* sssv_native_rom_data(void);
sssvnx_u32 sssv_native_rom_size(void);
sssvnx_u32 sssv_native_rom_failures(void);
const char* sssv_native_rom_problem(void);
const SssvnxRomInfo* sssv_native_rom_info(void);
const SssvnxRomSelection* sssv_native_rom_selection(void);

/* Bounded read. Returns -1 (and counts a failure) for a null buffer or a range
   outside [0, rom_size). Never copies a partial buffer. */
int sssv_native_rom_read(sssvnx_u32 offset, void* destination, sssvnx_u32 bytes);

/* Verify the 32 bytes the game read from offset 0x20 (name + country). Returns
   0 on success; counts and logs a failure otherwise. */
int sssv_native_rom_header_check(const void* bytes);

#ifdef __cplusplus
}
#endif
