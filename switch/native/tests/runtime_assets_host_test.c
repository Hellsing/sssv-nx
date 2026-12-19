/* Host regression for portable runtime asset decoding and O2R archive store. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sssvnx_archive.h"
#include "sssvnx_assets.h"

static int g_checks = 0;
static int g_failures = 0;

static void check(int cond, const char* label) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL %s\n", label);
    }
}

static uint8_t* read_file(const char* path, size_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) {
        fclose(f);
        return NULL;
    }
    uint8_t* d = (uint8_t*)malloc((size_t)n);
    if (d == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(d, 1, (size_t)n, f) != (size_t)n) {
        free(d);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_size = (size_t)n;
    return d;
}

static int write_file(const char* path, const uint8_t* data, size_t size) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) return -1;
    int ok = fwrite(data, 1, size, f) == size && fclose(f) == 0;
    return ok ? 0 : -1;
}

static int file_has(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return 0;
    fclose(f);
    return 1;
}

static void zero_all_assets(void) {
    for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
        const SssvnxAssetDescriptor* a = &g_sssvnx_assets[i];
        memset(a->dest, 0, a->capacity);
    }
}

static int skip_byte(const SssvnxAssetDescriptor* a, uint32_t off) {
    if (a->kind == SSSVNX_AK_OBJECTDATA) {
        const uint32_t row = off / 0xB8u;
        const uint32_t fo = off % 0xB8u;
        if (row < 4096u &&
            ((fo >= 0x08u && fo < 0x20u) || (fo >= 0x28u && fo < 0x30u) ||
             (fo >= 0x98u && fo < 0xA0u))) {
            return 1;
        }
    } else if (a->kind == SSSVNX_AK_RIGANIM) {
        if (off >= 8u && ((off - 8u) % 16u) < 8u) return 1;
    }
    return 0;
}

static uint64_t digest_assets(void) {
    uint64_t h = 1469598103934665603ULL;
    for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
        const SssvnxAssetDescriptor* a = &g_sssvnx_assets[i];
        for (const unsigned char* p = (const unsigned char*)a->name; *p; ++p) {
            h ^= (uint64_t)*p;
            h *= 1099511628211ULL;
        }
        const uint32_t cap = a->capacity;
        const uint8_t cap_le[4] = {
            (uint8_t)(cap & 0xFFu), (uint8_t)((cap >> 8) & 0xFFu),
            (uint8_t)((cap >> 16) & 0xFFu), (uint8_t)((cap >> 24) & 0xFFu)};
        for (int k = 0; k < 4; ++k) {
            h ^= (uint64_t)cap_le[k];
            h *= 1099511628211ULL;
        }
        const uint8_t* d = (const uint8_t*)a->dest;
        for (uint32_t j = 0; j < cap; ++j) {
            const uint8_t v = skip_byte(a, j) ? 0u : d[j];
            h ^= (uint64_t)v;
            h *= 1099511628211ULL;
        }
    }
    return h;
}

static int check_bindings(void) {
    const SssvnxAssetRecipes* r = &g_sssvnx_asset_recipes;
    for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
        const SssvnxAssetDescriptor* a = &g_sssvnx_assets[i];
        if (a->kind != SSSVNX_AK_OBJECTDATA) continue;
        if (a->aux >= r->object_data_count) return 0;
        const SssvnxObjectDataRecipe* rec = &r->object_data[a->aux];
        const uint8_t* base = (const uint8_t*)a->dest;
        const uint32_t offsets[5] = {0x08u, 0x10u, 0x18u, 0x28u, 0x98u};
        for (uint32_t row = 0; row < rec->count; ++row) {
            for (int f = 0; f < 5; ++f) {
                const uint8_t* slot = base + (size_t)row * 0xB8u + offsets[f];
                uintptr_t got = 0;
                memcpy(&got, slot, sizeof(got));
                uintptr_t want = 0;
                for (uint32_t b = 0; b < rec->binding_count; ++b) {
                    const SssvnxObjectBinding* bind = &rec->bindings[b];
                    if (bind->row == row && bind->field == f) {
                        want = (uintptr_t)bind->host_ptr;
                        break;
                    }
                }
                if (got != want) return 0;
            }
        }
    }
    return 1;
}

static int g_progress_calls = 0;
static void progress_cb(void* user, const SssvnxArchiveProgress* p) {
    (void)user;
    if (p != NULL && p->phase != NULL && p->total > 0) ++g_progress_calls;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s rom workdir expected_digest\n", argv[0]);
        return 2;
    }
    size_t rom_size = 0;
    uint8_t* rom = read_file(argv[1], &rom_size);
    check(rom != NULL && rom_size == 0x800000u, "rom-read");
    if (rom == NULL) return 1;
    const char* work = argv[2];
    const char* expected = argv[3];
    check(g_sssvnx_asset_count > 3000u, "asset-count");
    check(g_sssvnx_asset_recipes.typed_count > 0u, "typed-recipes");
    check(g_sssvnx_asset_recipes.rig_anim_count == 33u, "rig-recipes");

    char reason[128] = "";
    zero_all_assets();
    check(sssvnx_assets_apply_from_rom(rom, (uint32_t)rom_size,
                                       g_sssvnx_assets, g_sssvnx_asset_count,
                                       &g_sssvnx_asset_recipes, NULL, NULL,
                                       reason, sizeof(reason)) == 0,
          "apply-from-rom");
    char digest[32];
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "rom-digest");
    if (strcmp(digest, expected) != 0) {
        printf("DIGEST got=%s expected=%s reason=%s\n", digest, expected, reason);
    }
    check(check_bindings(), "objectdata-bindings-rom");

    char archive_path[512], corrupt_path[512], bad_path[512];
    char tmp_path[512], bak_path[512];
    snprintf(archive_path, sizeof(archive_path), "%s/roundtrip.o2r", work);
    snprintf(corrupt_path, sizeof(corrupt_path), "%s/corrupt.o2r", work);
    snprintf(bad_path, sizeof(bad_path), "%s/truncated.o2r", work);
    snprintf(tmp_path, sizeof(tmp_path), "%s/roundtrip.o2r.tmp", work);
    snprintf(bak_path, sizeof(bak_path), "%s/roundtrip.o2r.bak", work);
    remove(archive_path);
    remove(corrupt_path);
    remove(bad_path);
    const char* sha = "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473";
    g_progress_calls = 0;
    check(sssvnx_archive_build(archive_path, rom, (uint32_t)rom_size, sha,
                               g_sssvnx_assets, g_sssvnx_asset_count,
                               &g_sssvnx_asset_recipes, progress_cb, NULL,
                               reason, sizeof(reason)) == 0,
          "archive-build");
    check(g_progress_calls >= (int)g_sssvnx_asset_count, "archive-build-progress");
    check(!file_has(tmp_path), "archive-build-no-tmp");

    SssvnxArchiveInfo info;
    memset(&info, 0, sizeof(info));
    check(sssvnx_archive_validate_path(archive_path, rom, (uint32_t)rom_size, sha, g_sssvnx_assets,
                                       g_sssvnx_asset_count, &info,
                                       reason, sizeof(reason)) == 0,
          "archive-validate");
    check(info.version == SSSVNX_ARCHIVE_VERSION, "archive-version");
    check(info.asset_count == g_sssvnx_asset_count, "archive-count");
    check(info.total_bytes > 1500000u, "archive-total-bytes");
    check(sssvnx_archive_validate_path(archive_path, rom, (uint32_t)rom_size, "0000000000000000000000000000000000000000000000000000000000000000",
                                       g_sssvnx_assets, g_sssvnx_asset_count,
                                       &info, reason, sizeof(reason)) != 0,
          "archive-reject-wrong-rom");

    SssvnxArchive* opened = NULL;
    check(sssvnx_archive_open_validate(archive_path, rom, (uint32_t)rom_size, sha, g_sssvnx_assets,
                                       g_sssvnx_asset_count, &opened, &info,
                                       reason, sizeof(reason)) == 0 && opened != NULL,
          "archive-open");
    zero_all_assets();
    check(sssvnx_archive_apply(opened, g_sssvnx_assets, g_sssvnx_asset_count,
                               &g_sssvnx_asset_recipes, progress_cb, NULL,
                               reason, sizeof(reason)) == 0,
          "archive-apply");
    sssvnx_archive_close(opened);
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "archive-digest");
    check(check_bindings(), "objectdata-bindings-archive");

    size_t archive_size = 0;
    uint8_t* archive_bytes = read_file(archive_path, &archive_size);
    check(archive_bytes != NULL && archive_size > 1024u, "archive-read");
    if (archive_bytes != NULL) {
        uint8_t* bad = (uint8_t*)malloc(archive_size);
        memcpy(bad, archive_bytes, archive_size);
        bad[archive_size / 2u] ^= 0x5Au;
        check(write_file(corrupt_path, bad, archive_size) == 0, "corrupt-write");
        check(sssvnx_archive_validate_path(corrupt_path, rom, (uint32_t)rom_size, sha, g_sssvnx_assets,
                                           g_sssvnx_asset_count, &info,
                                           reason, sizeof(reason)) != 0,
              "archive-reject-corrupt");
        check(write_file(bad_path, bad, archive_size / 2u) == 0, "trunc-write");
        check(sssvnx_archive_validate_path(bad_path, rom, (uint32_t)rom_size, sha, g_sssvnx_assets,
                                           g_sssvnx_asset_count, &info,
                                           reason, sizeof(reason)) != 0,
              "archive-reject-truncated");
        free(bad);
        free(archive_bytes);
    }
    /* Archive payload authentication: a ZIP/manifest-valid archive built from
       a mutated ROM (labeled with the original SHA) must fail byte comparison
       against the verified ROM and be rebuilt by the store. */
    {
        SssvnxAssetStoreResult auth_result;
        uint8_t* mutated = (uint8_t*)malloc((size_t)rom_size);
        memcpy(mutated, rom, (size_t)rom_size);
        int mutated_off = -1;
        for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
            const SssvnxAssetDescriptor* a = &g_sssvnx_assets[i];
            if ((a->kind == SSSVNX_AK_RAW8 || a->kind == SSSVNX_AK_BE16 ||
                 a->kind == SSSVNX_AK_VTX || a->kind == SSSVNX_AK_GFX ||
                 a->kind == SSSVNX_AK_IMAGE_RAW) &&
                a->size > 0 && a->rom_offset < rom_size) {
                mutated_off = (int)a->rom_offset;
                break;
            }
        }
        check(mutated_off >= 0, "found-auth-mutation-asset");
        if (mutated_off >= 0) {
            mutated[mutated_off] ^= 0x01u;
            char auth_path[512];
            snprintf(auth_path, sizeof(auth_path), "%s/auth.o2r", work);
            remove(auth_path);
            check(sssvnx_archive_build(auth_path, mutated, (uint32_t)rom_size,
                                       sha, g_sssvnx_assets,
                                       g_sssvnx_asset_count,
                                       &g_sssvnx_asset_recipes, NULL, NULL,
                                       reason, sizeof(reason)) == 0,
                  "auth-archive-build-from-mutated-rom");
            reason[0] = '\0';
            check(sssvnx_archive_validate_path(auth_path, rom,
                                               (uint32_t)rom_size, sha,
                                               g_sssvnx_assets,
                                               g_sssvnx_asset_count, &info,
                                               reason, sizeof(reason)) != 0,
                  "auth-rejects-zip-valid-mutated-archive");
            check(strcmp(reason, "archive-rom-mismatch") == 0,
                  "auth-reject-reason-rom-mismatch");
            zero_all_assets();
            check(sssvnx_asset_store_boot(auth_path, rom,
                                          (uint32_t)rom_size, sha, 0,
                                          g_sssvnx_assets,
                                          g_sssvnx_asset_count,
                                          &g_sssvnx_asset_recipes, NULL, NULL,
                                          &auth_result, reason,
                                          sizeof(reason)) == 0 &&
                  auth_result.rebuilt == 1,
                  "auth-store-rebuilds-mutated-archive");
            snprintf(digest, sizeof(digest), "%016llX",
                     (unsigned long long)digest_assets());
            check(strcmp(digest, expected) == 0,
                  "auth-store-rebuilt-digest");
            remove(auth_path);
        }
        free(mutated);
    }
    remove(archive_path);

    /* Transactional store boot/rebuild/recovery. */
    SssvnxAssetStoreResult result;
    char store[512], store_tmp[512], store_bak[512];
    snprintf(store, sizeof(store), "%s/store.o2r", work);
    snprintf(store_tmp, sizeof(store_tmp), "%s/store.o2r.tmp", work);
    snprintf(store_bak, sizeof(store_bak), "%s/store.o2r.bak", work);
    remove(store);
    remove(store_tmp);
    remove(store_bak);
    g_progress_calls = 0;
    zero_all_assets();
    check(sssvnx_asset_store_boot(store, rom, (uint32_t)rom_size, sha, 0,
                                  g_sssvnx_assets, g_sssvnx_asset_count,
                                  &g_sssvnx_asset_recipes, progress_cb, NULL,
                                  &result, reason, sizeof(reason)) == 0,
          "store-first-boot");
    check(result.rebuilt == 1 && result.applied_from_archive == 1 &&
          result.recovered_backup == 0, "store-first-result");
    check(g_progress_calls >= (int)g_sssvnx_asset_count, "store-progress");
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "store-first-digest");
    check(!file_has(store_tmp), "store-no-tmp-after-build");

    zero_all_assets();
    check(sssvnx_asset_store_boot(store, rom, (uint32_t)rom_size, sha, 0,
                                  g_sssvnx_assets, g_sssvnx_asset_count,
                                  &g_sssvnx_asset_recipes, NULL, NULL,
                                  &result, reason, sizeof(reason)) == 0,
          "store-second-boot");
    check(result.rebuilt == 0 && result.applied_from_archive == 1,
          "store-second-result");
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "store-second-digest");

    zero_all_assets();
    check(sssvnx_asset_store_boot(store, rom, (uint32_t)rom_size, sha, 1,
                                  g_sssvnx_assets, g_sssvnx_asset_count,
                                  &g_sssvnx_asset_recipes, NULL, NULL,
                                  &result, reason, sizeof(reason)) == 0,
          "store-rebuild");
    check(result.rebuilt == 1, "store-rebuild-result");
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "store-rebuild-digest");

    /* Corrupt store is detected and rebuilt from ROM. */
    archive_bytes = read_file(store, &archive_size);
    if (archive_bytes != NULL) {
        archive_bytes[archive_size / 2u] ^= 0xA5u;
        check(write_file(store, archive_bytes, archive_size) == 0, "store-corrupt");
        free(archive_bytes);
    }
    zero_all_assets();
    check(sssvnx_asset_store_boot(store, rom, (uint32_t)rom_size, sha, 0,
                                  g_sssvnx_assets, g_sssvnx_asset_count,
                                  &g_sssvnx_asset_recipes, NULL, NULL,
                                  &result, reason, sizeof(reason)) == 0,
          "store-corrupt-rebuild");
    check(result.rebuilt == 1 && result.applied_from_archive == 1,
          "store-corrupt-result");
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "store-corrupt-digest");
    check(sssvnx_archive_validate_path(store, rom, (uint32_t)rom_size, sha, g_sssvnx_assets,
                                       g_sssvnx_asset_count, &info,
                                       reason, sizeof(reason)) == 0,
          "store-corrupt-rebuilt-valid");

    /* Backup recovery when the primary archive is missing. */
    remove(store_bak);
    check(rename(store, store_bak) == 0, "store-move-to-bak");
    zero_all_assets();
    check(sssvnx_asset_store_boot(store, rom, (uint32_t)rom_size, sha, 0,
                                  g_sssvnx_assets, g_sssvnx_asset_count,
                                  &g_sssvnx_asset_recipes, NULL, NULL,
                                  &result, reason, sizeof(reason)) == 0,
          "store-backup-recover");
    check(result.recovered_backup == 1 && result.rebuilt == 0 &&
          result.applied_from_archive == 1, "store-backup-result");
    check(file_has(store), "store-restored-from-bak");
    snprintf(digest, sizeof(digest), "%016llX",
             (unsigned long long)digest_assets());
    check(strcmp(digest, expected) == 0, "store-backup-digest");

    /* Failed rebuild preserves the previous archive. */
    uint8_t* bad_rom = (uint8_t*)malloc((size_t)rom_size);
    memcpy(bad_rom, rom, (size_t)rom_size);
    uint32_t rnc_off = 0;
    int found_rnc = 0;
    for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
        if (g_sssvnx_assets[i].kind == SSSVNX_AK_IMAGE_RNC) {
            rnc_off = g_sssvnx_assets[i].rom_offset;
            found_rnc = 1;
            break;
        }
    }
    check(found_rnc == 1, "found-rnc-asset");
    if (found_rnc) {
        bad_rom[rnc_off] = 'X';
        check(sssvnx_asset_store_boot(store, bad_rom, (uint32_t)rom_size, sha, 1,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &result, reason, sizeof(reason)) != 0,
              "store-bad-rom-rejected");
        check(!file_has(store_tmp), "store-bad-rom-no-tmp");
        check(sssvnx_archive_validate_path(store, rom, (uint32_t)rom_size, sha, g_sssvnx_assets,
                                           g_sssvnx_asset_count, &info,
                                           reason, sizeof(reason)) == 0,
              "store-bad-rom-preserved-old");
    }
    free(bad_rom);
    free(rom);
    printf("RESULT: %s checks=%d failures=%d digest=%016llX\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures,
           (unsigned long long)digest_assets());
    return g_failures == 0 ? 0 : 1;
}
