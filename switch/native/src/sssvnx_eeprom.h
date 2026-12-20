/*
 * Project-owned EEPROM store for the native route (N07/session 43).
 *
 * Replaces libultraship's os_eeprom.cpp implementation (the SDK copy is
 * renamed to lus_osEeprom* at compile time) so the same verified 512-byte
 * read-modify-write semantics are preserved while an optional, strictly
 * validated isolated disposable save path can be selected through the
 * --save-id launch argument. The default mode remains the original
 * cwd-relative ./default.sav.
 *
 * The core is portable standard C and host-tested without libnx; the Switch
 * glue (eeprom_switch.c) exports the osEeprom* symbols and creates the
 * isolated directory via libnx fs.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "save_id_policy.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_EEPROM_FILE_BYTES 512
#define SSSV_EEPROM_PATH_MAX 128
#define SSSV_EEPROM_ISOLATED_ID_MAX SSSV_SAVE_ID_MAX

/* Reset to the default cwd-relative save path and zero all counters. */
void sssv_eeprom_store_reset(void);

/* Build the canonical isolated fopen/display paths for a validated id.
   Returns 0 on success, -1 for an invalid id or short buffer. */
int sssv_eeprom_build_paths(const char* save_id,
                            char* file_path, size_t file_cap,
                            char* display_path, size_t display_cap);

/* Select an isolated disposable save (/switch/sssv-game/saves/<id>/default.sav).
   Returns 0 on success; an invalid id fails without mutating current state. */
int sssv_eeprom_store_select_isolated(const char* save_id);

int sssv_eeprom_store_is_isolated(void);
const char* sssv_eeprom_store_id(void);
const char* sssv_eeprom_store_path(void);         /* fopen path */
const char* sssv_eeprom_store_display_path(void); /* console/log path */

/* Protect a verified ROM path from ever being treated as save storage.  The
   write path additionally refuses non-regular files, any file larger than the
   512-byte save image, N64-ROM-shaped files, and probe errors, preserving user
   files untouched (a <=512-byte regular file is treated as the save image;
   short own saves are zero-extended on write). */
void sssv_eeprom_set_protected_rom_path(const char* path);

/* Returns 1 when the currently selected save path collides with a protected
   ROM path or an existing non-save file (ROM image / oversized file). */
int sssv_eeprom_store_path_protected(void);

/* Host-test hook: bind the store to an arbitrary path in isolated mode.
   Not compiled into the production route; host tests define
   SSSVNX_EEPROM_TEST_HOOK=1. */
#if defined(SSSVNX_EEPROM_TEST_HOOK) && SSSVNX_EEPROM_TEST_HOOK
int sssv_eeprom_store_set_path_for_test(const char* path);
#endif

/* libultraship-compatible 512-byte EEPROM block operations. address is in
   8-byte blocks; buffer receives/submits length bytes at address * 8. */
int32_t sssv_eeprom_read_block(uint32_t address, uint8_t* buffer, int32_t length);
int32_t sssv_eeprom_write_block(uint32_t address, const uint8_t* buffer,
                                int32_t length);

uint32_t sssv_eeprom_store_read_ok(void);
uint32_t sssv_eeprom_store_read_fail(void);
uint32_t sssv_eeprom_store_write_ok(void);
uint32_t sssv_eeprom_store_write_fail(void);
int sssv_eeprom_io_failed(void);

/* One-line bounded evidence summary (reads/writes/failures/path). */
void sssv_eeprom_store_report(void);

/* Switch glue (eeprom_switch.c): create the isolated directory and verify
   the isolated save file can be opened for append. Returns 0 on success; a
   failure must fail the run closed as save-isolation before game boot. */
int sssv_native_save_prepare(void);

#ifdef __cplusplus
}
#endif
