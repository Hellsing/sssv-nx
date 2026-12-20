/*
 * Portable O2R-compatible (ZIP store) asset archive for the native SSSV route.
 *
 * The archive is built locally from the user's verified US 1.0 ROM on first
 * launch (or after an explicit rebuild request).  It stores only portable
 * canonical extracted bytes keyed by asset symbol name plus a versioned
 * manifest, never host pointers or ABI layouts.  The ZIP container uses the
 * standard STORE method and can be inspected by libzip/SDK O2R tooling.
 *
 * Ownership safety: the store never truncates, deletes, renames or overwrites
 * an existing file whose identity/ownership it cannot establish against the
 * verified ROM.  Temporary and backup siblings use unique non-existing names;
 * a previous recoverable archive is kept until its replacement is validated
 * and successfully decoded.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sssvnx_assets.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Binary manifest version 2 carries the SDK-compatible JSON manifest
 * (name/version strings) plus strict schema validation.  Session 56 version 1
 * archives are treated as foreign/legacy and left untouched.
 *
 * Ownership rule for an existing file at the canonical primary path: a file is
 * replaced only after full strict validation, or when it starts with our exact
 * owned-ZIP prefix (local header: version 20, UTF-8 flag 0x0800, STORE method,
 * first entry name assets/<first-descriptor>).  That prefix is a deliberate
 * heuristic for recovering from an interrupted/corrupted own archive; any file
 * at the primary path that fails both checks is foreign and is never
 * overwritten, truncated, renamed or deleted (store fails closed).  Unknown
 * `.tmp`/`.bak` siblings are never reused or deleted. */
#define SSSVNX_ARCHIVE_VERSION 2u
#define SSSVNX_ARCHIVE_MAGIC "SSSVNXA1"
#define SSSVNX_ARCHIVE_MANIFEST_NAME "SSSV-NX Runtime Assets"
#define SSSVNX_ARCHIVE_MANIFEST_VERSION "1.0"

typedef struct {
    uint32_t version;
    uint32_t asset_count;
    uint32_t entry_count; /* assets + manifest.bin + manifest.json */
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

/* Build a complete archive into a NEW temp_path.  The file is created
 * exclusively; an existing file at temp_path is never truncated or removed.
 * On any failure the newly created temp file is removed. */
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

/* Strict JSON manifest schema validator (required string name/version,
 * format, numeric format_version, code_version, rom_sha256, asset_count and
 * total_bytes; rejects duplicates, wrong types, extras and trailing data). */
int sssvnx_archive_manifest_json_valid(const char* json, size_t len,
                                       const char* expected_rom_sha256_hex,
                                       uint32_t expected_asset_count,
                                       uint64_t expected_total_bytes,
                                       char* reason, size_t reason_cap);

/* Startup asset store orchestration: validate/use the archive, or rebuild it
 * from ROM transactionally (unique temp -> verify -> move old to unique backup
 * -> promote -> open/validate/decode -> drop backup only after success).
 * rebuild_requested forces a rebuild without touching saves. */
typedef struct {
    int rebuilt;          /* 1 when this call rebuilt the archive */
    int recovered_backup; /* 1 when a valid backup was restored */
    int migrated_legacy;  /* 1 when a validated legacy archive was moved */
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

/* Extended entry point: if legacy_archive_path is non-NULL and the new
 * archive is absent, a legacy archive that strictly validates is migrated by
 * rename; an unrecognized/corrupt/legacy-version file is left untouched. */
int sssvnx_asset_store_boot_ex(const char* archive_path,
                               const char* legacy_archive_path,
                               const uint8_t* rom, uint32_t rom_size,
                               const char* rom_sha256_hex,
                               int rebuild_requested,
                               const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                               const SssvnxAssetRecipes* recipes,
                               void (*progress)(void* user, const SssvnxArchiveProgress* p),
                               void* user,
                               SssvnxAssetStoreResult* out_result,
                               char* reason, size_t reason_cap);

/* Host failure injection fault identifiers (implementation compiled only with
 * SSSVNX_ARCHIVE_TEST_HOOK=1). */
#define SSSVNX_ARCHIVE_FAULT_NONE 0
#define SSSVNX_ARCHIVE_FAULT_WRITE 1
#define SSSVNX_ARCHIVE_FAULT_PROMOTE_RENAME 2
#define SSSVNX_ARCHIVE_FAULT_BACKUP_RENAME 3
#define SSSVNX_ARCHIVE_FAULT_RECOVER_RENAME 4
#define SSSVNX_ARCHIVE_FAULT_APPLY 5
#if defined(SSSVNX_ARCHIVE_TEST_HOOK) && SSSVNX_ARCHIVE_TEST_HOOK
void sssvnx_archive_test_set_fault(int fault, uint64_t param);
void sssvnx_archive_test_clear_faults(void);
#endif

#ifdef __cplusplus
}
#endif
