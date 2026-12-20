/* Portable filesystem path/ownership safety regression (Session 57). */
#define _POSIX_C_SOURCE 200809L
#include "sssvnx_fs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_checks = 0;
static int g_failures = 0;

static void check(int cond, const char* what) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static int write_bytes(const char* path, const void* data, size_t n) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) return -1;
    int ok = fwrite(data, 1, n, f) == n && fclose(f) == 0;
    return ok ? 0 : -1;
}

int main(int argc, char** argv) {
    const char* work = argc > 1 ? argv[1] : NULL;
    if (work == NULL) {
        fprintf(stderr, "usage: %s <work-dir>\n", argv[0]);
        return 2;
    }
    char cwd[1024];
    check(getcwd(cwd, sizeof(cwd)) != NULL, "capture test cwd");
    check(chdir(work) == 0, "enter disposable work dir");

    char a[SSSVNX_FS_PATH_MAX], b[SSSVNX_FS_PATH_MAX];
    check(sssvnx_path_normalize("sdmc:/switch/sssv-game/Foo.O2R", a, sizeof(a)) == 0 &&
              strcmp(a, "/switch/sssv-game/foo.o2r") == 0,
          "sdmc absolute path normalizes + folds case");
    check(sssvnx_path_normalize("/switch\\sssv-game\\FOO.O2R", b, sizeof(b)) == 0 &&
              strcmp(a, b) == 0,
          "backslashes and case fold to same FAT path");
    check(sssvnx_path_equal("sdmc:/switch/sssv-game/foo.o2r",
                            "/SWITCH/SSSV-GAME/Foo.O2R") == 1,
          "sdmc/root/upper FAT paths compare equal");

    char abs_file[1024];
    snprintf(abs_file, sizeof(abs_file), "%s/DEFAULT.SAV", work);
    check(sssvnx_path_equal("./default.sav", abs_file) == 1,
          "application-relative ./default.sav equals absolute canonical path case-insensitively");
    check(sssvnx_path_normalize("sdmc:/switch/sssv-game/../sssv-game/./x", a, sizeof(a)) == 0 &&
              strcmp(a, "/switch/sssv-game/x") == 0,
          "dot segments collapse without escaping");
    check(sssvnx_path_normalize("sdmc:/../../etc", a, sizeof(a)) == 0 &&
              strcmp(a, "/etc") == 0,
          "parent traversal clamps at filesystem root");
    check(sssvnx_path_equal("/switch/a", "/switch/a/") == 1,
          "trailing slash equivalent");
    check(sssvnx_path_equal("C:/Foo/Bar", "c:\\foo\\bar") == 1,
          "drive paths normalize case and separators identically");
    char overlong[1200];
    memset(overlong, 'a', sizeof(overlong) - 1);
    overlong[0] = '/';
    overlong[sizeof(overlong) - 1] = '\0';
    check(sssvnx_path_normalize(overlong, a, sizeof(a)) == -1,
          "overlong input is rejected rather than silently truncated");
    check(sssvnx_path_normalize("sdmc:/switch/x", a, 4) == -1,
          "undersized output buffer is rejected");
    check(sssvnx_path_normalize_with_cwd("./default.sav",
                                         "sdmc:/switch/sssv-game", a,
                                         sizeof(a)) == 0 &&
              strcmp(a, "/switch/sssv-game/default.sav") == 0,
          "relative path resolves against sdmc:/ CWD");
    check(sssvnx_path_normalize_with_cwd("./default.sav",
                                         "sdmc:/switch/sssv-game", a,
                                         sizeof(a)) == 0 &&
              sssvnx_path_equal("sdmc:/switch/sssv-game/DEFAULT.SAV",
                                "sdmc:/switch/sssv-game/default.sav") == 1,
          "sdmc CWD-relative save equals canonical absolute path");
    check(sssvnx_path_normalize_with_cwd("sub/file.sav",
                                         "C:\\Users\\Tester\\Game", a,
                                         sizeof(a)) == 0 &&
              strcmp(a, "c:/users/tester/game/sub/file.sav") == 0,
          "relative path resolves against drive-letter CWD");
    check(sssvnx_path_normalize_with_cwd("sub\\file.sav",
                                         "/mnt/c/work", a,
                                         sizeof(a)) == 0 &&
              strcmp(a, "/mnt/c/work/sub/file.sav") == 0,
          "relative path resolves against POSIX CWD with backslash input");

    /* Root/device prefix parsing: sdmc:/ and drive roots must not be treated as
     * ordinary directory components. */
    check(sssvnx_fs_root_prefix_len("sdmc:/switch/sssv-game/cache") == 6,
          "sdmc:/ device+slash prefix length is 6");
    check(sssvnx_fs_root_prefix_len("sdmc:") == 5,
          "bare sdmc: device prefix length is 5");
    check(sssvnx_fs_root_prefix_len("/switch/x") == 1,
          "absolute root prefix length is 1");
    check(sssvnx_fs_root_prefix_len("C:/x") == 3 &&
              sssvnx_fs_root_prefix_len("C:") == 2,
          "drive root prefix lengths are 3 and 2");
    check(sssvnx_fs_root_prefix_len("relative/x") == 0,
          "relative path has no root prefix");

    /* Directory creation safety: creates missing nested dir; refuses file. */
    check(sssvnx_fs_ensure_dir("cache/nested") == 0,
          "nested cache directory created");
    SssvnxFsProbe probe;
    check(sssvnx_fs_probe("cache/nested", &probe) == 0 && probe.exists &&
              probe.is_dir,
          "created dir is a directory");
    check(write_bytes("cache/occupied", "user-file-sentinel", 18) == 0,
          "directory-occupying user file written");
    check(sssvnx_fs_ensure_dir("cache/occupied") == 1,
          "file occupying expected directory reports conflict");
    unsigned char buf[64];
    size_t got = 0;
    check(sssvnx_fs_read_prefix("cache/occupied", buf, sizeof(buf), &got) == 0 &&
              got == 18 && memcmp(buf, "user-file-sentinel", 18) == 0,
          "occupied directory file preserved byte-for-byte");

    /* sdmc: prefix must never be created as an ordinary directory on host
       (old bug: ensure_dir tried mkdir("sdmc:") and succeeded/failed wrongly). */
    check(sssvnx_fs_ensure_dir("sdmc:/switch/sssv-game/cache") == -1,
          "sdmc: path fails closed when device root does not exist");
    SssvnxFsProbe ghost;
    check(sssvnx_fs_probe("sdmc:", &ghost) == 0 && !ghost.exists,
          "ensure_dir did not create a literal sdmc: directory");
    /* Simulate an existing device root on host so the remaining components are
     * created beneath it with the prefix preserved. */
    check(mkdir("sdmc:", 0777) == 0, "simulated sdmc device root created");
    check(sssvnx_fs_ensure_dir("sdmc:/switch/sssv-game/cache") == 0 &&
              sssvnx_fs_probe("sdmc:/switch/sssv-game/cache", &probe) == 0 &&
              probe.exists && probe.is_dir,
          "sdmc:/ nested cache directory created under existing device root");
    check(sssvnx_path_equal("sdmc:/switch/sssv-game/cache",
                            "/SWITCH/SSSV-GAME/CACHE") == 1,
          "normalized sdmc cache path matches equivalent host path");

    /* Unique sibling never picks/removes existing files. */
    char u[SSSVNX_FS_PATH_MAX];
    check(write_bytes("u.tmp", "one", 3) == 0 &&
              write_bytes("u.tmp.1", "two", 3) == 0,
          "existing unique-name fixtures written");
    check(sssvnx_fs_make_unique_sibling("u", ".tmp", u, sizeof(u)) == 0 &&
              strcmp(u, "u.tmp.2") == 0,
          "unique sibling skips existing .tmp and .tmp.1");
    check(sssvnx_fs_make_unique_sibling("fresh", ".bak", u, sizeof(u)) == 0 &&
              strcmp(u, "fresh.bak") == 0,
          "unique sibling picks suffix when absent");

    /* Ownership prefix and JSON-object checks. */
    check(write_bytes("owned.log", "SSSV-DIAG v1\nrest", 17) == 0,
          "owned log fixture written");
    const char* log_prefix = "SSSV-DIAG v1\n";
    const size_t log_prefix_len = strlen(log_prefix);
    check(sssvnx_fs_file_starts_with("owned.log", log_prefix, log_prefix_len) == 1,
          "owned log prefix detected");
    check(write_bytes("foreign.log", "N64 ROM HEADER BYTES", 19) == 0,
          "foreign log fixture written");
    check(sssvnx_fs_file_starts_with("foreign.log", log_prefix, log_prefix_len) == 0,
          "foreign file does not match owned prefix");
    check(sssvnx_fs_file_starts_with("missing.log", log_prefix, log_prefix_len) == 0,
          "missing file reports no owned prefix");

    check(sssvnx_fs_is_json_object_path("missing.json") == 1,
          "missing config path is safe");
    check(write_bytes("config.json", "  {\"CVars\":{}}\n", 15) == 0,
          "config fixture written");
    check(sssvnx_fs_is_json_object_path("config.json") == 1,
          "JSON object config path is safe");
    check(write_bytes("notconfig.json", "\0binary data", 12) == 0,
          "binary config-collision fixture written");
    check(sssvnx_fs_is_json_object_path("notconfig.json") == 0,
          "binary file at config path is a collision");
    check(write_bytes("broken.json", "{\"CVars\":", 9) == 0,
          "truncated JSON config fixture written");
    check(sssvnx_fs_is_json_object_path("broken.json") == 0,
          "file beginning with '{' but invalid JSON is rejected");
    check(write_bytes("trailing.json", "{\"a\":1} junk", 12) == 0,
          "trailing-junk JSON fixture written");
    check(sssvnx_fs_is_json_object_path("trailing.json") == 0,
          "JSON object with trailing junk is rejected");
    check(write_bytes("empty.json", "", 0) == 0,
          "empty config fixture written");
    check(sssvnx_fs_is_json_object_path("empty.json") == 0,
          "empty existing config file is a collision");
    const char* nested_json =
        "{\"CVars\":{\"sssv\":{\"v\":1}},\"arr\":[true,false,null,-1.5e2]}";
    check(write_bytes("nested.json", nested_json, strlen(nested_json)) == 0,
          "nested JSON config fixture written");
    check(sssvnx_fs_is_json_object_path("nested.json") == 1,
          "complete JSON object with nested values accepted");

    /* Synthetic 8 MiB N64 image detection (header/size pre-check only). */
    const size_t rom_size = 8u * 1024u * 1024u;
    unsigned char* rom_like = (unsigned char*)malloc(rom_size);
    check(rom_like != NULL, "8MiB fixture allocated");
    if (rom_like != NULL) {
        memset(rom_like, 0x11, rom_size);
        rom_like[0] = 0x80; rom_like[1] = 0x37;
        rom_like[2] = 0x12; rom_like[3] = 0x40;
        check(write_bytes("romlike.z64", rom_like, rom_size) == 0,
              "8MiB ROM-like fixture written");
        check(sssvnx_fs_is_rom_image_path("romlike.z64") == 1,
              "8MiB N64-header image detected as ROM-like");
        check(sssvnx_fs_is_json_object_path("romlike.z64") == 0,
              "ROM-like file at config path is rejected");
        rom_like[0] = 0;
        check(write_bytes("notrom.bin", rom_like, rom_size) == 0,
              "non-ROM 8MiB fixture written");
        check(sssvnx_fs_is_rom_image_path("notrom.bin") == 0,
              "8MiB random file is not flagged as ROM-like");
        free(rom_like);
    }

    check(chdir(cwd) == 0, "restore cwd");
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
