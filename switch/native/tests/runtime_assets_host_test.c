/* Host regression for portable runtime asset decoding and O2R archive store. */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "sssvnx_archive.h"
#include "sssvnx_assets.h"
#include "sssvnx_fs.h"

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

static const SssvnxAssetDescriptor* find_asset(const char* name) {
    for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
        if (strcmp(g_sssvnx_assets[i].name, name) == 0) {
            return &g_sssvnx_assets[i];
        }
    }
    return NULL;
}

static int check_image_bank_layout(void) {
    /* Wreck/Evo metal slots are addressed as base + slot * 0x800.  Host link
       addresses must match that original contiguous layout even with generated
       BSS sections; both dest pointers and bytes are validated independently
       by the ROM digest above. */
    static const char* const symbols[8] = {
        "img_D_0102F010_688E0_rgba16__png",
        "img_gold_rgba16__png",
        "img_bronze_rgba16__png",
        "img_silver_rgba16__png",
        "img_D_01031010_6A8E0_rgba16__png",
        "img_6B0E0_rgba16__png",
        "img_6B8E0_rgba16__png",
        "img_6C0E0_rgba16__png",
    };
    const SssvnxAssetDescriptor* base = find_asset(symbols[0]);
    if (base == NULL || base->dest == NULL) return 0;
    const uintptr_t start = (uintptr_t)base->dest;
    for (int i = 1; i < 8; ++i) {
        const SssvnxAssetDescriptor* slot = find_asset(symbols[i]);
        if (slot == NULL || slot->dest == NULL) return 0;
        if ((uintptr_t)slot->dest != start + (uintptr_t)i * 0x800u) {
            return 0;
        }
    }
    return 1;
}

static int g_progress_calls = 0;
static void progress_cb(void* user, const SssvnxArchiveProgress* p) {
    (void)user;
    if (p != NULL && p->phase != NULL && p->total > 0) ++g_progress_calls;
}

typedef struct {
    const char* path;
    int injected;
} InjectDuringBuild;

static void inject_primary_progress_cb(void* user,
                                       const SssvnxArchiveProgress* p) {
    InjectDuringBuild* ctx = (InjectDuringBuild*)user;
    if (ctx != NULL && !ctx->injected && p != NULL && p->phase != NULL &&
        strcmp(p->phase, "verify") == 0) {
        write_file(ctx->path, (const uint8_t*)"FOREIGN DURING REBUILD", 22u);
        ctx->injected = 1;
    }
}

static int file_equals_bytes(const char* path, const uint8_t* data, size_t size) {
    size_t got_size = 0;
    uint8_t* got = read_file(path, &got_size);
    int equal = got != NULL && got_size == size &&
                (size == 0 || memcmp(got, data, size) == 0);
    free(got);
    return equal;
}

static int count_dir_entries_with_prefix(const char* dir, const char* prefix) {
    DIR* d = opendir(dir);
    if (d == NULL) return -1;
    int count = 0;
    size_t plen = strlen(prefix);
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, prefix, plen) == 0) ++count;
    }
    closedir(d);
    return count;
}

static void expect_json_reject(const char* json, const char* sha,
                               uint32_t count, uint64_t total,
                               const char* label) {
    char reason[128] = "";
    check(sssvnx_archive_manifest_json_valid(json, strlen(json), sha, count,
                                             total, reason, sizeof(reason)) == 0,
          label);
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
    check(check_image_bank_layout(), "image-bank-slot-addresses");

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
    check(info.entry_count == g_sssvnx_asset_count + 2u, "archive-entry-count");
    check(info.file_size > 0u, "archive-file-size-positive");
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
    check(info.file_size == (uint64_t)archive_size, "archive-file-size");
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

    /* ---- Session 57: strict SDK-compatible manifest JSON schema ---- */
    {
        char good[512];
        const uint64_t total = 1234567u;
        snprintf(good, sizeof(good),
                 "{\"name\":\"SSSV-NX Runtime Assets\",\"version\":\"1.0\","
                 "\"format\":\"sssvnx-o2r\",\"format_version\":2,"
                 "\"code_version\":1,\"rom_sha256\":\"%s\","
                 "\"asset_count\":%u,\"total_bytes\":%llu}\n",
                 sha, (unsigned)g_sssvnx_asset_count,
                 (unsigned long long)total);
        char reason[128] = "";
        check(sssvnx_archive_manifest_json_valid(good, strlen(good), sha,
                                                 g_sssvnx_asset_count, total,
                                                 reason, sizeof(reason)) == 1,
              "manifest-json-valid");
        expect_json_reject("{\"format\":\"sssvnx-o2r\",\"version\":1,"
                           "\"rom_sha256\":\"00000000000000000000000000000000"
                           "00000000000000000000000000000000\",\"asset_count\":0}",
                           sha, g_sssvnx_asset_count, total,
                           "manifest-json-reject-old-substring-shape");
        {
            char bad[512];
            snprintf(bad, sizeof(bad),
                     "{\"version\":\"1.0\",\"format\":\"sssvnx-o2r\","
                     "\"format_version\":2,\"code_version\":1,"
                     "\"rom_sha256\":\"%s\",\"asset_count\":%u,"
                     "\"total_bytes\":%llu}",
                     sha, (unsigned)g_sssvnx_asset_count,
                     (unsigned long long)total);
            expect_json_reject(bad, sha, g_sssvnx_asset_count, total,
                               "manifest-json-reject-missing-name");
        }
        {
            char bad[512];
            snprintf(bad, sizeof(bad),
                     "{\"name\":\"SSSV-NX Runtime Assets\",\"version\":1,"
                     "\"format\":\"sssvnx-o2r\",\"format_version\":2,"
                     "\"code_version\":1,\"rom_sha256\":\"%s\","
                     "\"asset_count\":%u,\"total_bytes\":%llu}",
                     sha, (unsigned)g_sssvnx_asset_count,
                     (unsigned long long)total);
            expect_json_reject(bad, sha, g_sssvnx_asset_count, total,
                               "manifest-json-reject-numeric-version");
        }
        {
            char bad[512];
            snprintf(bad, sizeof(bad),
                     "{\"name\":\"SSSV-NX Runtime Assets\",\"version\":\"1.0\","
                     "\"format\":\"sssvnx-o2r\",\"format_version\":2,"
                     "\"code_version\":1,\"rom_sha256\":\"%s\","
                     "\"asset_count\":%u,\"total_bytes\":%llu,"
                     "\"extra\":\"x\"}",
                     sha, (unsigned)g_sssvnx_asset_count,
                     (unsigned long long)total);
            expect_json_reject(bad, sha, g_sssvnx_asset_count, total,
                               "manifest-json-reject-extra-field");
        }
        {
            char bad[512];
            snprintf(bad, sizeof(bad),
                     "{\"name\":\"SSSV-NX Runtime Assets\",\"version\":\"1.0\","
                     "\"format\":\"sssvnx-o2r\",\"format_version\":2,"
                     "\"code_version\":1,\"rom_sha256\":\"%s\","
                     "\"asset_count\":%u,\"total_bytes\":%llu} trailing",
                     sha, (unsigned)g_sssvnx_asset_count,
                     (unsigned long long)total);
            expect_json_reject(bad, sha, g_sssvnx_asset_count, total,
                               "manifest-json-reject-trailing-data");
        }
        {
            char bad[512];
            snprintf(bad, sizeof(bad),
                     "{\"name\":\"SSSV-NX Runtime Assets\",\"name\":\"dup\","
                     "\"version\":\"1.0\",\"format\":\"sssvnx-o2r\","
                     "\"format_version\":2,\"code_version\":1,"
                     "\"rom_sha256\":\"%s\",\"asset_count\":%u,"
                     "\"total_bytes\":%llu}",
                     sha, (unsigned)g_sssvnx_asset_count,
                     (unsigned long long)total);
            expect_json_reject(bad, sha, g_sssvnx_asset_count, total,
                               "manifest-json-reject-duplicate-key");
        }
        {
            char bad[512];
            snprintf(bad, sizeof(bad),
                     "{\"name\":\"SSSV-NX Runtime Assets\",\"version\":\"1.0\","
                     "\"format\":\"sssvnx-o2r\",\"format_version\":2,"
                     "\"code_version\":1,\"rom_sha256\":\"%s\","
                     "\"asset_count\":%u,\"total_bytes\":%llu}",
                     sha, (unsigned)g_sssvnx_asset_count,
                     (unsigned long long)(total + 1u));
            expect_json_reject(bad, sha, g_sssvnx_asset_count, total,
                               "manifest-json-reject-wrong-total");
        }
    }

    /* ---- Session 57: user-file protection / ownership / collision cases ---- */
    {
        char base[512], dir[592], path[640], tmp_user[640], bak_user[640];
        snprintf(base, sizeof(base), "%s/s57", work);
        mkdir(base, 0755);
        snprintf(dir, sizeof(dir), "%s/conflict_primary", base);
        mkdir(dir, 0755);
        snprintf(path, sizeof(path), "%s/sssv-assets.o2r", dir);
        check(write_file(path, rom, rom_size) == 0,
              "user-rom-at-primary-written");
        SssvnxAssetStoreResult sres;
        char sreason[128] = "";
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0,
              "store-refuses-rom-filled-primary-path");
        check(strcmp(sreason, "archive-path-conflict") == 0,
              "store-primary-conflict-reason");
        check(file_equals_bytes(path, rom, (size_t)rom_size),
              "store-primary-conflict-preserved-bytes");
        check(count_dir_entries_with_prefix(dir, "sssv-assets.o2r.tmp") == 0,
              "store-primary-conflict-no-temp");

        /* User files with recognized temp/backup names must survive a
           successful build untouched. */
        snprintf(dir, sizeof(dir), "%s/tmp_bak_user_files", base);
        mkdir(dir, 0755);
        snprintf(path, sizeof(path), "%s/sssv-assets.o2r", dir);
        snprintf(tmp_user, sizeof(tmp_user), "%s.tmp", path);
        snprintf(bak_user, sizeof(bak_user), "%s.bak", path);
        check(write_file(tmp_user, rom, rom_size) == 0,
              "user-tmp-named-file-written");
        check(write_file(bak_user, rom, rom_size) == 0,
              "user-bak-named-file-written");
        memset(&sres, 0, sizeof(sres));
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) == 0,
              "store-build-with-user-tmp-bak-succeeds");
        check(file_equals_bytes(tmp_user, rom, (size_t)rom_size),
              "user-tmp-named-file-preserved");
        check(file_equals_bytes(bak_user, rom, (size_t)rom_size),
              "user-bak-named-file-preserved");
        check(file_has(path), "store-build-created-own-archive");

        /* Direct archive_build contract: an existing temp_path is never
           truncated or reused (open_new_exclusive), even with valid content. */
        {
            SssvnxAssetStoreResult ignored;
            (void)ignored;
            sreason[0] = '\0';
            check(sssvnx_archive_build(tmp_user, rom, (uint32_t)rom_size, sha,
                                       g_sssvnx_assets, g_sssvnx_asset_count,
                                       &g_sssvnx_asset_recipes, NULL, NULL,
                                       sreason, sizeof(sreason)) != 0 &&
                      strcmp(sreason, "archive-temp-exists") == 0,
                  "direct-build-refuses-existing-temp-path");
            check(file_equals_bytes(tmp_user, rom, (size_t)rom_size),
                  "direct-build-existing-temp-preserved");
        }

        /* A user file occupying the cache directory path is not replaced. */
        snprintf(dir, sizeof(dir), "%s/dir_conflict", base);
        mkdir(dir, 0755);
        char cache_occ[592];
        snprintf(cache_occ, sizeof(cache_occ), "%s/cache", dir);
        check(write_file(cache_occ, rom, 4096u) == 0,
              "user-file-occupying-cache-dir-written");
        char blocked_archive[640];
        snprintf(blocked_archive, sizeof(blocked_archive),
                 "%s/sssv-assets.o2r", cache_occ);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(blocked_archive, rom,
                                      (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0 &&
                  strcmp(sreason, "archive-dir-conflict") == 0,
              "store-refuses-file-occupying-cache-dir");
        check(file_equals_bytes(cache_occ, rom, 4096u),
              "cache-dir-conflict-file-preserved");

        /* Legacy migration only moves a strictly validated owned archive;
           unknown legacy files stay untouched. */
        char legacy_dir[592], legacy_ok[640], new_path[640], legacy_bad[640];
        snprintf(legacy_dir, sizeof(legacy_dir), "%s/legacy_ok", base);
        mkdir(legacy_dir, 0755);
        snprintf(legacy_ok, sizeof(legacy_ok), "%s/sssv-assets.o2r",
                 legacy_dir);
        check(sssvnx_archive_build(legacy_ok, rom, (uint32_t)rom_size, sha,
                                   g_sssvnx_assets, g_sssvnx_asset_count,
                                   &g_sssvnx_asset_recipes, NULL, NULL,
                                   sreason, sizeof(sreason)) == 0,
              "legacy-valid-archive-built");
        snprintf(new_path, sizeof(new_path), "%s/cache/sssv-assets.o2r",
                 legacy_dir);
        memset(&sres, 0, sizeof(sres));
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot_ex(new_path, legacy_ok, rom,
                                         (uint32_t)rom_size, sha, 0,
                                         g_sssvnx_assets, g_sssvnx_asset_count,
                                         &g_sssvnx_asset_recipes, NULL, NULL,
                                         &sres, sreason, sizeof(sreason)) == 0,
              "legacy-valid-archive-migrated");
        check(sres.migrated_legacy == 1 && sres.rebuilt == 0 &&
                  file_has(new_path) && !file_has(legacy_ok),
              "legacy-migration-result-and-paths");

        snprintf(legacy_dir, sizeof(legacy_dir), "%s/legacy_unknown", base);
        mkdir(legacy_dir, 0755);
        snprintf(legacy_bad, sizeof(legacy_bad), "%s/sssv-assets.o2r",
                 legacy_dir);
        check(write_file(legacy_bad, rom, rom_size) == 0,
              "legacy-unknown-rom-written");
        snprintf(new_path, sizeof(new_path), "%s/cache/sssv-assets.o2r",
                 legacy_dir);
        memset(&sres, 0, sizeof(sres));
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot_ex(new_path, legacy_bad, rom,
                                         (uint32_t)rom_size, sha, 0,
                                         g_sssvnx_assets, g_sssvnx_asset_count,
                                         &g_sssvnx_asset_recipes, NULL, NULL,
                                         &sres, sreason, sizeof(sreason)) == 0,
              "legacy-unknown-file-ignored-build-new");
        check(file_equals_bytes(legacy_bad, rom, (size_t)rom_size),
              "legacy-unknown-file-left-untouched");
        check(sres.migrated_legacy == 0 && sres.rebuilt == 1,
              "legacy-unknown-result-flags");

        /* Session 56 v1-format archive at the legacy path is not a valid v2
           archive: it is preserved untouched (not renamed/migrated) and a new
           v2 archive is built at the cache path; the following warm boot then
           reuses the v2 cache archive. */
        {
            char v1_dir[592], v1_legacy[640], v1_new[640];
            snprintf(v1_dir, sizeof(v1_dir), "%s/legacy_v1_format", base);
            mkdir(v1_dir, 0755);
            snprintf(v1_legacy, sizeof(v1_legacy), "%s/sssv-assets.o2r", v1_dir);
            check(sssvnx_archive_build(v1_legacy, rom, (uint32_t)rom_size, sha,
                                       g_sssvnx_assets, g_sssvnx_asset_count,
                                       &g_sssvnx_asset_recipes, NULL, NULL,
                                       sreason, sizeof(sreason)) == 0,
                  "legacy-v1-shaped-built");
            size_t v1_size = 0;
            uint8_t* v1_bytes = read_file(v1_legacy, &v1_size);
            check(v1_bytes != NULL && v1_size > 128u, "legacy-v1-shaped-read");
            int patched_bin = 0, patched_json = 0;
            if (v1_bytes != NULL) {
                const char magic[8] = {'S','S','S','V','N','X','A','1'};
                for (size_t i = 0; i + 12u <= v1_size; ++i) {
                    if (memcmp(v1_bytes + i, magic, 8u) == 0 &&
                        v1_bytes[i + 8] == 2u && v1_bytes[i + 9] == 0u) {
                        v1_bytes[i + 8] = 1u;
                        patched_bin = 1;
                        break;
                    }
                }
                const char jtag[] = "\"format_version\":2";
                for (size_t i = 0; i + sizeof(jtag) <= v1_size; ++i) {
                    if (memcmp(v1_bytes + i, jtag, sizeof(jtag) - 1u) == 0) {
                        v1_bytes[i + sizeof(jtag) - 2u] = '1';
                        patched_json = 1;
                        break;
                    }
                }
                check(write_file(v1_legacy, v1_bytes, v1_size) == 0,
                      "legacy-v1-shaped-written");
            }
            check(patched_bin == 1 && patched_json == 1,
                  "legacy-v1-shaped-version-patched");
            snprintf(v1_new, sizeof(v1_new), "%s/cache/sssv-assets.o2r", v1_dir);
            memset(&sres, 0, sizeof(sres));
            sreason[0] = '\0';
            check(sssvnx_asset_store_boot_ex(v1_new, v1_legacy, rom,
                                             (uint32_t)rom_size, sha, 0,
                                             g_sssvnx_assets, g_sssvnx_asset_count,
                                             &g_sssvnx_asset_recipes, NULL, NULL,
                                             &sres, sreason, sizeof(sreason)) == 0,
                  "legacy-v1-shaped-boot-succeeds-by-rebuild");
            check(sres.migrated_legacy == 0 && sres.rebuilt == 1 &&
                      file_has(v1_new) && file_has(v1_legacy) &&
                      (v1_bytes != NULL ?
                           file_equals_bytes(v1_legacy, v1_bytes, v1_size) : 0),
                  "legacy-v1-shaped-preserved-rebuilt-not-migrated");
            memset(&sres, 0, sizeof(sres));
            sreason[0] = '\0';
            check(sssvnx_asset_store_boot_ex(v1_new, v1_legacy, rom,
                                             (uint32_t)rom_size, sha, 0,
                                             g_sssvnx_assets, g_sssvnx_asset_count,
                                             &g_sssvnx_asset_recipes, NULL, NULL,
                                             &sres, sreason, sizeof(sreason)) == 0,
                  "legacy-v1-shaped-second-boot-succeeds");
            check(sres.migrated_legacy == 0 && sres.rebuilt == 0 &&
                      file_has(v1_new) && file_has(v1_legacy) &&
                      (v1_bytes != NULL ?
                           file_equals_bytes(v1_legacy, v1_bytes, v1_size) : 0),
                  "legacy-v1-shaped-next-launch-reuses-v2-cache");
            free(v1_bytes);
        }

        /* Invalid backup is never restored or deleted; fresh archive builds. */
        char badbak_dir[592], badbak_archive[640], badbak_file[640];
        snprintf(badbak_dir, sizeof(badbak_dir), "%s/bad_backup", base);
        mkdir(badbak_dir, 0755);
        snprintf(badbak_archive, sizeof(badbak_archive), "%s/sssv-assets.o2r",
                 badbak_dir);
        snprintf(badbak_file, sizeof(badbak_file),
                 "%s/sssv-assets.o2r.bak", badbak_dir);
        check(write_file(badbak_file, rom, rom_size) == 0,
              "invalid-backup-file-written");
        memset(&sres, 0, sizeof(sres));
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(badbak_archive, rom,
                                      (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) == 0,
              "invalid-backup-not-used-build-succeeds");
        check(sres.recovered_backup == 0 &&
                  file_equals_bytes(badbak_file, rom, (size_t)rom_size),
              "invalid-backup-preserved");
    }

    /* ---- Session 57: promotion-time ownership re-check (TOCTOU) ---- */
    {
        char base[512], dir[592], path[640];
        snprintf(base, sizeof(base), "%s/s57_promote_recheck", work);
        mkdir(base, 0755);
        snprintf(dir, sizeof(dir), "%s/cache", base);
        mkdir(dir, 0755);
        snprintf(path, sizeof(path), "%s/sssv-assets.o2r", dir);
        InjectDuringBuild ctx;
        ctx.path = path;
        ctx.injected = 0;
        SssvnxAssetStoreResult sres;
        char sreason[128] = "";
        const char* foreign = "FOREIGN DURING REBUILD";
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes,
                                      inject_primary_progress_cb, &ctx,
                                      &sres, sreason, sizeof(sreason)) != 0 &&
                  ctx.injected == 1 &&
                  strcmp(sreason, "archive-path-conflict") == 0,
              "promotion-recheck-rejects-foreign-file-appearing-mid-build");
        check(file_equals_bytes(path, (const uint8_t*)foreign, 22u),
              "promotion-recheck-foreign-file-preserved");
        check(count_dir_entries_with_prefix(dir, "sssv-assets.o2r.tmp") == 0,
              "promotion-recheck-no-temp-left");
    }

    /* ---- Session 57: transactional failure injection / recovery ---- */
    {
        char base[512], dir[592], path[640];
        snprintf(base, sizeof(base), "%s/s57_faults", work);
        mkdir(base, 0755);
        snprintf(dir, sizeof(dir), "%s/primary", base);
        mkdir(dir, 0755);
        snprintf(path, sizeof(path), "%s/sssv-assets.o2r", dir);
        SssvnxAssetStoreResult sres;
        char sreason[128] = "";
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) == 0,
              "fault-baseline-archive-built");
        size_t before_size = 0;
        uint8_t* before_bytes = read_file(path, &before_size);
        check(before_bytes != NULL && before_size > 1024u,
              "fault-baseline-snapshot");

        /* Interrupted write / simulated ENOSPC. */
        sssvnx_archive_test_set_fault(SSSVNX_ARCHIVE_FAULT_WRITE, 12);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 1,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0,
              "fault-write-fails");
        sssvnx_archive_test_clear_faults();
        check(file_equals_bytes(path, before_bytes, before_size),
              "fault-write-preserves-old-archive");
        check(count_dir_entries_with_prefix(dir, "sssv-assets.o2r.tmp") == 0,
              "fault-write-no-temp-left");

        /* Failed backup rename leaves primary intact and no temp. */
        sssvnx_archive_test_set_fault(SSSVNX_ARCHIVE_FAULT_BACKUP_RENAME, 0);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 1,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0 &&
                  strcmp(sreason, "promote-backup") == 0,
              "fault-backup-rename-fails");
        sssvnx_archive_test_clear_faults();
        check(file_equals_bytes(path, before_bytes, before_size),
              "fault-backup-rename-preserves-old");
        check(count_dir_entries_with_prefix(dir, "sssv-assets.o2r.tmp") == 0,
              "fault-backup-rename-no-temp");

        /* Failed promotion rename restores previous archive. */
        sssvnx_archive_test_set_fault(SSSVNX_ARCHIVE_FAULT_PROMOTE_RENAME, 0);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 1,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0 &&
                  strcmp(sreason, "promote-rename") == 0,
              "fault-promote-rename-fails");
        sssvnx_archive_test_clear_faults();
        check(file_equals_bytes(path, before_bytes, before_size),
              "fault-promote-rename-restores-old");
        check(count_dir_entries_with_prefix(dir, "sssv-assets.o2r.tmp") == 0,
              "fault-promote-rename-no-temp");

        /* Decode failure after promotion restores previous archive. */
        sssvnx_archive_test_set_fault(SSSVNX_ARCHIVE_FAULT_APPLY, 0);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 1,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0 &&
                  strcmp(sreason, "apply-injected") == 0,
              "fault-apply-fails");
        sssvnx_archive_test_clear_faults();
        check(file_equals_bytes(path, before_bytes, before_size),
              "fault-apply-restores-old");
        check(count_dir_entries_with_prefix(dir, "sssv-assets.o2r.tmp") == 0,
              "fault-apply-no-temp");

        /* Failed backup recovery rename preserves backup and errors. */
        char bak_name[640];
        snprintf(bak_name, sizeof(bak_name), "%s.bak", path);
        check(rename(path, bak_name) == 0, "fault-recover-move-primary-to-bak");
        sssvnx_archive_test_set_fault(SSSVNX_ARCHIVE_FAULT_RECOVER_RENAME, 0);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0 &&
                  strcmp(sreason, "recover-rename") == 0,
              "fault-recover-rename-fails");
        sssvnx_archive_test_clear_faults();
        check(!file_has(path) &&
                  file_equals_bytes(bak_name, before_bytes, before_size),
              "fault-recover-rename-preserves-backup");
        /* Real recovery then succeeds. */
        memset(&sres, 0, sizeof(sres));
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) == 0 &&
                  sres.recovered_backup == 1 &&
                  file_has(path) && !file_has(bak_name),
              "fault-recover-real-succeeds");

        /* Incomplete owned archive at primary is preserved if rebuild fails,
           and rebuilt transactionally when possible. */
        size_t half = before_size / 2u;
        check(write_file(path, before_bytes, half) == 0,
              "fault-incomplete-archive-written");
        sssvnx_archive_test_set_fault(SSSVNX_ARCHIVE_FAULT_WRITE, 4);
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) != 0,
              "incomplete-archive-failed-rebuild-keeps-file");
        sssvnx_archive_test_clear_faults();
        check(file_equals_bytes(path, before_bytes, half),
              "incomplete-archive-preserved-on-failed-rebuild");
        memset(&sres, 0, sizeof(sres));
        sreason[0] = '\0';
        check(sssvnx_asset_store_boot(path, rom, (uint32_t)rom_size, sha, 0,
                                      g_sssvnx_assets, g_sssvnx_asset_count,
                                      &g_sssvnx_asset_recipes, NULL, NULL,
                                      &sres, sreason, sizeof(sreason)) == 0 &&
                  sres.rebuilt == 1,
              "incomplete-owned-archive-rebuilt");
        check(sssvnx_archive_validate_path(path, rom, (uint32_t)rom_size, sha,
                                           g_sssvnx_assets,
                                           g_sssvnx_asset_count, &info,
                                           sreason, sizeof(sreason)) == 0,
              "incomplete-owned-rebuilt-valid");
        free(before_bytes);
    }

    free(rom);
    printf("RESULT: %s checks=%d failures=%d digest=%016llX\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures,
           (unsigned long long)digest_assets());
    return g_failures == 0 ? 0 : 1;
}
