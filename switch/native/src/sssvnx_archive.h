/*
 * Portable O2R-compatible (ZIP store) asset archive for the native SSSV route.
 *
 * The archive is built locally from the user's verified US 1.0 ROM on first
 * launch (or after an explicit rebuild request).  It stores only portable
 * canonical extracted bytes keyed by asset symbol name plus a versioned
 * manifest, never host pointers or ABI layouts.  The ZIP container uses the
 * standard STORE method and can be inspected by libzip/O2R tooling.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sssvnx_assets.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSSVNX_ARCHIVE_VERSION 1u
#define SSSVNX_ARCHIVE_MAGIC "SSSVNXA1"

typedef struct {
    uint32_t version;
    uint32_t asset_count;
    uint64_t total_bytes;
    uint64_t file_size;
    char rom_sha256[65];
    char path[512];
} SssvnxArchiveInfo;

typedef struct SssvnxArchive SssvnxArchive;

typedef struct {
    uint32_t completed;
    uint32_t total;
    const char* phase;
} SssvnxArchiveProgress;

/* Build a complete archive from the verified ROM into temp_path.
 * temp_path is truncated/replaced.  The archive is self-contained. */
int sssvnx_archive_build(const char* temp_path,
                         const uint8_t* rom, uint32_t rom_size,
                         const char* rom_sha256_hex,
                         const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                         const SssvnxAssetRecipes* recipes,
                         void (*progress)(void* user, const SssvnxArchiveProgress* p),
                         void* user, char* reason, size_t reason_cap);

/* Strictly validate a ZIP/O2R archive and its versioned manifest against the
 * current descriptor table and expected ROM identity, and authenticate every
 * entry byte-for-byte against the supplied verified ROM buffer.  If
 * out_archive is not NULL, returns an opened archive that must be closed with
 * sssvnx_archive_close(). */
int sssvnx_archive_open_validate(const char* path,
                                 const uint8_t* rom, uint32_t rom_size,
                                 const char* expected_rom_sha256_hex,
                                 const SssvnxAssetDescriptor* assets,
                                 uint32_t asset_count,
                                 SssvnxArchive** out_archive,
                                 SssvnxArchiveInfo* out_info,
                                 char* reason, size_t reason_cap);

int sssvnx_archive_validate_path(const char* path,
                                 const uint8_t* rom, uint32_t rom_size,
                                 const char* expected_rom_sha256_hex,
                                 const SssvnxAssetDescriptor* assets,
                                 uint32_t asset_count,
                                 SssvnxArchiveInfo* out_info,
                                 char* reason, size_t reason_cap);

/* Decode every archived entry into its BSS descriptor destination. */
int sssvnx_archive_apply(SssvnxArchive* archive,
                         const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                         const SssvnxAssetRecipes* recipes,
                         void (*progress)(void* user, const SssvnxArchiveProgress* p),
                         void* user, char* reason, size_t reason_cap);

void sssvnx_archive_close(SssvnxArchive* archive);

/* Startup asset store orchestration: validate/use the archive, or rebuild it
 * from ROM transactionally (temp -> verify -> backup/promote), then apply all
 * assets.  rebuild_requested forces a rebuild without touching saves. */
typedef struct {
    int rebuilt;          /* 1 when this call rebuilt the archive */
    int recovered_backup; /* 1 when a valid .bak was restored */
    int applied_from_archive;
    SssvnxArchiveInfo info;
} SssvnxAssetStoreResult;

int sssvnx_asset_store_boot(const char* archive_path,
                            const uint8_t* rom, uint32_t rom_size,
                            const char* rom_sha256_hex,
                            int rebuild_requested,
                            const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                            const SssvnxAssetRecipes* recipes,
                            void (*progress)(void* user, const SssvnxArchiveProgress* p),
                            void* user,
                            SssvnxAssetStoreResult* out_result,
                            char* reason, size_t reason_cap);

#ifdef __cplusplus
}
#endif
