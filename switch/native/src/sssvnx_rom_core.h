/*
 * Portable ROM discovery, byte-order normalization and SHA-256 identity
 * verification for the native SSSV route.
 *
 * Used by the Horizon loader and by host integration tests. This module never
 * writes to candidate ROM files.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSVNX_ROM_PATH_MAX 512
#define SSSVNX_ROM_NAME_MAX 256
#define SSSVNX_ROM_MAX_DIRS 8
#define SSSVNX_ROM_MAX_CANDIDATES 32
#define SSSVNX_ROM_MAX_SCANNED 512
#define SSSVNX_ROM_REASON_MAX 64

typedef enum {
    SSSVNX_ROM_ORDER_UNKNOWN = 0,
    SSSVNX_ROM_ORDER_Z64 = 1, /* big-endian .z64 */
    SSSVNX_ROM_ORDER_V64 = 2, /* 16-bit byte-swapped .v64 */
    SSSVNX_ROM_ORDER_N64 = 3, /* little-endian 32-bit .n64 */
} SssvnxRomOrder;

typedef enum {
    SSSVNX_ROM_OK = 0,
    SSSVNX_ROM_ERR_ARGUMENT = -1,
    SSSVNX_ROM_ERR_OPEN = -2,
    SSSVNX_ROM_ERR_SIZE = -3,
    SSSVNX_ROM_ERR_ORDER = -4,
    SSSVNX_ROM_ERR_READ = -5,
    SSSVNX_ROM_ERR_ALLOC = -6,
    SSSVNX_ROM_ERR_HASH = -7,
    SSSVNX_ROM_ERR_NOT_FOUND = -8,
} SssvnxRomStatus;

typedef struct {
    char path[SSSVNX_ROM_PATH_MAX];
    SssvnxRomOrder order;
    uint32_t size;
    char sha256_hex[65];
    uint32_t crc1;
    uint32_t crc2;
    char image_name[24];
    char country;
} SssvnxRomInfo;

typedef struct {
    char path[SSSVNX_ROM_PATH_MAX];
    uint64_t size;
    char status[32];
} SssvnxRomCandidate;

typedef struct {
    SssvnxRomCandidate candidates[SSSVNX_ROM_MAX_CANDIDATES];
    int candidate_count;
    int scanned_files;
    int rejected_candidates;
    char selected_path[SSSVNX_ROM_PATH_MAX];
    char reason[SSSVNX_ROM_REASON_MAX];
    int status;
} SssvnxRomSelection;

SssvnxRomOrder sssvnx_rom_order_from_header(const uint8_t header[4]);
const char* sssvnx_rom_order_name(SssvnxRomOrder order);

/* Normalize a supported byte order into canonical big-endian z64. src and dst
 * may be the same buffer. Returns 0 on success. */
int sssvnx_rom_normalize(uint8_t* data, size_t size, SssvnxRomOrder order);

/* Probe one file: read, validate size/order, normalize and verify the full
 * SHA-256 compared with the trusted US 1.0 digest. On success *out_buffer is a
 * malloc'd normalized 8 MiB image owned by the caller. */
SssvnxRomStatus sssvnx_rom_probe_file(const char* path, uint8_t** out_buffer,
                                      SssvnxRomInfo* out_info, char* reason,
                                      size_t reason_cap);

/* Discover/select a ROM.
 *   explicit_path != NULL: probe only that exact path (no fallback).
 *   explicit_path == NULL: scan the given directories non-recursively, inspect
 *   files by size/header, verify each candidate and select the first valid
 *   supported image in deterministic path order. Duplicate paths are scanned
 *   once. Missing or unreadable directories are skipped safely.
 * On success *out_buffer owns the normalized image. out_selection is optional
 * and reports candidate diagnostics for startup UI/tests. */
SssvnxRomStatus sssvnx_rom_select(const char* explicit_path,
                                  const char* const* dirs, size_t dir_count,
                                  uint8_t** out_buffer, SssvnxRomInfo* out_info,
                                  SssvnxRomSelection* out_selection,
                                  char* reason, size_t reason_cap);

const char* sssvnx_rom_status_name(SssvnxRomStatus status);
SssvnxRomStatus sssvnx_rom_status_from_reason(const char* reason);

#ifdef __cplusplus
}
#endif
