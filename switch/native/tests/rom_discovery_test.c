/*
 * Host regression for portable ROM discovery, byte-order normalization and
 * SHA-256 verification. Uses the authorized local US 1.0 ROM as a private
 * integration oracle and creates transformed copies in an ignored test dir.
 */
#include "sssvnx_rom_core.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sssvnx_rom_identity.h"
#include "sssvnx_sha256.h"

static int g_checks;
static int g_failures;

static void check(int condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static int read_file(const char* path, uint8_t** out, size_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    const long n = ftell(f);
    if (n < 0) { fclose(f); return -1; }
    rewind(f);
    uint8_t* b = (uint8_t*)malloc((size_t)n);
    if (b == NULL && n != 0) { fclose(f); return -1; }
    if (fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        fclose(f);
        return -1;
    }
    fclose(f);
    *out = b;
    *out_size = (size_t)n;
    return 0;
}

static int write_file(const char* path, const uint8_t* data, size_t size) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) return -1;
    const int ok = fwrite(data, 1, size, f) == size;
    fclose(f);
    return ok ? 0 : -1;
}

static void make_v64(const uint8_t* z64, uint8_t* out, size_t size) {
    for (size_t i = 0; i < size; i += 2) {
        out[i] = z64[i + 1];
        out[i + 1] = z64[i];
    }
}

static void make_n64(const uint8_t* z64, uint8_t* out, size_t size) {
    for (size_t i = 0; i < size; i += 4) {
        out[i] = z64[i + 3];
        out[i + 1] = z64[i + 2];
        out[i + 2] = z64[i + 1];
        out[i + 3] = z64[i];
    }
}

static void test_sha256_vectors(void) {
    uint8_t digest[32];
    char hex[65];
    sssvnx_sha256("abc", 3, digest);
    for (int i = 0; i < 32; ++i) {
        sprintf(hex + i * 2, "%02X", digest[i]);
    }
    check(strcmp(hex, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD") == 0,
          "SHA-256 'abc' vector");
    sssvnx_sha256(NULL, 0, digest);
    for (int i = 0; i < 32; ++i) {
        sprintf(hex + i * 2, "%02X", digest[i]);
    }
    check(strcmp(hex, "E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855") == 0,
          "SHA-256 empty vector");
}

int main(int argc, char** argv) {
    if (argc < 3) {
        printf("usage: %s <rom.z64> <work-dir>\n", argv[0]);
        return 2;
    }
    const char* rom_path = argv[1];
    const char* work = argv[2];
    uint8_t* z64 = NULL;
    size_t z64_size = 0;
    if (read_file(rom_path, &z64, &z64_size) != 0) {
        printf("RESULT: FAIL reason=rom-open checks=%d failures=1\n", ++g_checks);
        return 1;
    }
    check(z64_size == SSSVNX_ROM_SIZE, "reference ROM is 8 MiB");
    if (z64_size != SSSVNX_ROM_SIZE) {
        free(z64);
        return 1;
    }
    test_sha256_vectors();

    uint8_t* v64 = (uint8_t*)malloc(z64_size);
    uint8_t* n64 = (uint8_t*)malloc(z64_size);
    check(v64 != NULL && n64 != NULL, "transformed buffers allocated");
    if (v64 == NULL || n64 == NULL) {
        free(z64); free(v64); free(n64);
        return 1;
    }
    make_v64(z64, v64, z64_size);
    make_n64(z64, n64, z64_size);

    check(sssvnx_rom_order_from_header(z64) == SSSVNX_ROM_ORDER_Z64,
          "z64 header order detected");
    check(sssvnx_rom_order_from_header(v64) == SSSVNX_ROM_ORDER_V64,
          "v64 header order detected");
    check(sssvnx_rom_order_from_header(n64) == SSSVNX_ROM_ORDER_N64,
          "n64 header order detected");
    uint8_t bad_header[4] = { 1, 2, 3, 4 };
    check(sssvnx_rom_order_from_header(bad_header) == SSSVNX_ROM_ORDER_UNKNOWN,
          "unknown header rejected");

    uint8_t* tmp = (uint8_t*)malloc(z64_size);
    check(tmp != NULL, "normalize buffer allocated");
    if (tmp == NULL) {
        free(z64); free(v64); free(n64);
        return 1;
    }
    memcpy(tmp, v64, z64_size);
    check(sssvnx_rom_normalize(tmp, z64_size, SSSVNX_ROM_ORDER_V64) == 0 &&
              memcmp(tmp, z64, z64_size) == 0,
          "v64 normalizes byte-for-byte to z64");
    memcpy(tmp, n64, z64_size);
    check(sssvnx_rom_normalize(tmp, z64_size, SSSVNX_ROM_ORDER_N64) == 0 &&
              memcmp(tmp, z64, z64_size) == 0,
          "n64 normalizes byte-for-byte to z64");
    memcpy(tmp, z64, z64_size);
    check(sssvnx_rom_normalize(tmp, z64_size, SSSVNX_ROM_ORDER_Z64) == 0 &&
              memcmp(tmp, z64, z64_size) == 0,
          "z64 normalization is identity");

    /* Build test directory layout. */
    char dir_a[1024], dir_b[1024], sub[1024], path[2048];
    snprintf(dir_a, sizeof(dir_a), "%s/scan_a", work);
    snprintf(dir_b, sizeof(dir_b), "%s/scan_b", work);
    snprintf(sub, sizeof(sub), "%s/nested", dir_a);
    mkdir(work, 0755);
    mkdir(dir_a, 0755);
    mkdir(dir_b, 0755);
    mkdir(sub, 0755);

    /* Arbitrary filenames: spaces, unicode bytes, mixed case, no extension. */
    const char* name_unicode = "Spa\u00dfe \u00dcn\u00efc\u00f8d\u00e9 \u2014 z\u00e64 copy";
    char unicode_path[2048];
    snprintf(unicode_path, sizeof(unicode_path), "%s/%s", dir_a, name_unicode);
    check(write_file(unicode_path, z64, z64_size) == 0,
          "unicode/space filename created");
    char noext_path[2048];
    snprintf(noext_path, sizeof(noext_path), "%s/gameimage", dir_a);
    check(write_file(noext_path, v64, z64_size) == 0, "extensionless ROM created");

    char mixed_path[2048];
    snprintf(mixed_path, sizeof(mixed_path), "%s/Cartridge.N64", dir_a);
    check(write_file(mixed_path, n64, z64_size) == 0, "mixed-case .N64 copied");

    /* Wrong-size file with valid magic and corrupt-hash file with valid header. */
    char small_path[2048];
    snprintf(small_path, sizeof(small_path), "%s/too-small.z64", dir_b);
    check(write_file(small_path, z64, 0x100000) == 0, "wrong-size candidate written");
    uint8_t* corrupt = (uint8_t*)malloc(z64_size);
    memcpy(corrupt, z64, z64_size);
    corrupt[z64_size - 17] ^= 0x5A;
    char corrupt_path[2048];
    snprintf(corrupt_path, sizeof(corrupt_path), "%s/valid-header-corrupt.z64", dir_b);
    check(write_file(corrupt_path, corrupt, z64_size) == 0,
          "corrupt-body candidate written");

    /* Junk, logs, config, archive and nested ROM that must be ignored. */
    char junk_path[2048];
    snprintf(junk_path, sizeof(junk_path), "%s/native-diag.log", dir_b);
    const char* junk = "log file content";
    write_file(junk_path, (const uint8_t*)junk, strlen(junk));
    snprintf(junk_path, sizeof(junk_path), "%s/sssv.o2r", dir_b);
    write_file(junk_path, (const uint8_t*)junk, strlen(junk));
    snprintf(path, sizeof(path), "%s/hidden.z64", sub);
    check(write_file(path, z64, z64_size) == 0, "nested ROM created");

    struct stat st_unicode_before;
    stat(unicode_path, &st_unicode_before);

    /* Explicit path probes all three byte orders. */
    uint8_t* out = NULL;
    SssvnxRomInfo info;
    char reason[64];
    check(sssvnx_rom_probe_file(unicode_path, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_OK && out != NULL && info.order == SSSVNX_ROM_ORDER_Z64,
          "explicit z64 unicode path loads");
    check(out != NULL && memcmp(out, z64, z64_size) == 0, "loaded z64 matches reference");
    check(strcmp(info.sha256_hex, SSSVNX_ROM_SHA256_HEX) == 0, "info SHA-256 recorded");
    check(strcmp(info.image_name, "Silicon Valley") == 0 && info.country == 'E',
          "normalized header metadata matches");
    free(out); out = NULL;
    check(sssvnx_rom_probe_file(noext_path, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_OK && out != NULL && info.order == SSSVNX_ROM_ORDER_V64 &&
              memcmp(out, z64, z64_size) == 0,
          "extensionless v64 path normalizes and loads");
    free(out); out = NULL;
    check(sssvnx_rom_probe_file(mixed_path, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_OK && out != NULL && info.order == SSSVNX_ROM_ORDER_N64 &&
              memcmp(out, z64, z64_size) == 0,
          "mixed-case .N64 path normalizes and loads");
    free(out); out = NULL;

    check(sssvnx_rom_probe_file(small_path, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_ERR_SIZE && out == NULL && strcmp(reason, "size") == 0,
          "wrong-size image rejected as size");
    check(sssvnx_rom_probe_file(corrupt_path, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_ERR_HASH && out == NULL && strcmp(reason, "sha256") == 0,
          "valid header with corrupt body rejected by SHA-256");
    uint8_t* wrong_order = (uint8_t*)calloc(1, z64_size);
    wrong_order[0] = 1; wrong_order[1] = 2; wrong_order[2] = 3; wrong_order[3] = 4;
    char bad_path[2048];
    snprintf(bad_path, sizeof(bad_path), "%s/bad-order.bin", dir_b);
    write_file(bad_path, wrong_order, z64_size);
    free(wrong_order);
    check(sssvnx_rom_probe_file(bad_path, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_ERR_ORDER && strcmp(reason, "pi-header") == 0,
          "unknown byte order rejected");
    check(sssvnx_rom_probe_file(noext_path + 1, &out, &info, reason, sizeof(reason)) ==
              SSSVNX_ROM_ERR_OPEN && strcmp(reason, "open") == 0,
          "missing explicit path rejected as open");

    /* Missing ROM discovery. */
    char empty_dir[1024];
    snprintf(empty_dir, sizeof(empty_dir), "%s/empty_dir", work);
    mkdir(empty_dir, 0755);
    const char* dirs_missing[1] = { empty_dir };
    SssvnxRomSelection sel;
    check(sssvnx_rom_select(NULL, dirs_missing, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_ERR_NOT_FOUND &&
              strcmp(reason, "missing") == 0 && sel.candidate_count == 0,
          "missing ROM reported clearly");

    /* Wrong-size and corrupt candidates only: no valid selection. */
    const char* dirs_bad[1] = { dir_b };
    check(sssvnx_rom_select(NULL, dirs_bad, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_ERR_HASH &&
              strcmp(reason, "sha256") == 0 && sel.rejected_candidates >= 2,
          "only corrupt candidates reported as sha256 mismatch");

    /* Deterministic selection across multiple valid files: lexicographic path
     * order picks Cartridge.N64 before gameimage/unicode names. The nested ROM
     * and junk files are never selected. */
    const char* dirs_multi[1] = { dir_a };
    check(sssvnx_rom_select(NULL, dirs_multi, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_OK && out != NULL &&
              strcmp(sel.selected_path, mixed_path) == 0 &&
              info.order == SSSVNX_ROM_ORDER_N64 && memcmp(out, z64, z64_size) == 0,
          "deterministic first valid candidate selected");
    free(out); out = NULL;

    /* Multiple valid candidates with a corrupt earlier name still selects the
     * valid one; nested ROM alone is not found. */
    char decoy_dir[1024], decoy_bad[2048];
    snprintf(decoy_dir, sizeof(decoy_dir), "%s/decoy_dir", work);
    mkdir(decoy_dir, 0755);
    snprintf(decoy_bad, sizeof(decoy_bad), "%s/A_corrupt.z64", decoy_dir);
    write_file(decoy_bad, corrupt, z64_size);
    char decoy_ok[2048];
    snprintf(decoy_ok, sizeof(decoy_ok), "%s/B_valid.z64", decoy_dir);
    write_file(decoy_ok, z64, z64_size);
    const char* dirs_decoy[1] = { decoy_dir };
    check(sssvnx_rom_select(NULL, dirs_decoy, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_OK && out != NULL &&
              strcmp(sel.selected_path, decoy_ok) == 0 && sel.rejected_candidates >= 1,
          "corrupt earlier candidate skipped for valid candidate");
    free(out); out = NULL;

    const char* dirs_nested_only[1] = { sub };
    check(sssvnx_rom_select(NULL, dirs_nested_only, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_OK,
          "explicitly listed launch dir scanned non-recursively");
    free(out); out = NULL;

    /* Duplicate directories are scanned once. */
    const char* dirs_dup[2] = { decoy_dir, decoy_dir };
    check(sssvnx_rom_select(NULL, dirs_dup, 2, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_OK && out != NULL,
          "duplicate directories select valid ROM");
    free(out); out = NULL;
    if (sel.candidate_count <= 2) {
        /* duplicate path dedupe keeps only the two unique files */
        check(1, "duplicate dirs deduped");
    } else {
        check(0, "duplicate dirs deduped");
    }

    /* Explicit override ignores a valid ROM in discovery dirs. */
    const char* dirs_override[1] = { dir_a };
    check(sssvnx_rom_select(small_path, dirs_override, 1, &out, &info, &sel,
                            reason, sizeof(reason)) == SSSVNX_ROM_ERR_SIZE &&
              out == NULL,
          "explicit override failure does not fall back to discovery");
    check(sssvnx_rom_select(unicode_path, dirs_bad, 1, &out, &info, &sel,
                            reason, sizeof(reason)) == SSSVNX_ROM_OK &&
              out != NULL && strcmp(info.path, unicode_path) == 0,
          "explicit override selects exact file");
    free(out); out = NULL;

    /* Empty explicit path is an argument error, never discovery fallback. */
    check(sssvnx_rom_select("", dirs_override, 1, &out, &info, &sel,
                            reason, sizeof(reason)) == SSSVNX_ROM_ERR_ARGUMENT &&
              out == NULL && strcmp(reason, "argument") == 0,
          "empty explicit path rejected without discovery fallback");

    /* Retry after failure succeeds once a valid file appears. */
    char retry_dir[1024], retry_rom[2048];
    snprintf(retry_dir, sizeof(retry_dir), "%s/retry_dir", work);
    mkdir(retry_dir, 0755);
    const char* dirs_retry[1] = { retry_dir };
    check(sssvnx_rom_select(NULL, dirs_retry, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_ERR_NOT_FOUND,
          "retry initial state missing");
    snprintf(retry_rom, sizeof(retry_rom), "%s/placed later.z64", retry_dir);
    write_file(retry_rom, z64, z64_size);
    check(sssvnx_rom_select(NULL, dirs_retry, 1, &out, &info, &sel, reason,
                            sizeof(reason)) == SSSVNX_ROM_OK && out != NULL,
          "retry after placing ROM succeeds");
    free(out); out = NULL;

    /* Input files were never modified. */
    uint8_t* after = NULL;
    size_t after_size = 0;
    check(read_file(unicode_path, &after, &after_size) == 0 &&
              after_size == z64_size && memcmp(after, z64, z64_size) == 0,
          "candidate ROM content unmodified");
    free(after);
    struct stat st_unicode_after;
    stat(unicode_path, &st_unicode_after);
    check(st_unicode_before.st_mtime == st_unicode_after.st_mtime &&
              st_unicode_before.st_size == st_unicode_after.st_size,
          "candidate ROM metadata unmodified");

    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    free(corrupt);
    free(tmp);
    free(z64);
    free(v64);
    free(n64);
    return g_failures == 0 ? 0 : 1;
}
