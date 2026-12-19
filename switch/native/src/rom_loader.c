/*
 * Verified ROM backing for the native SSSV source route (M04A N04).
 *
 * Startup discovery uses the portable sssvnx_rom_core module: arbitrary
 * filenames are accepted, z64/v64/n64 inputs are normalized into the canonical
 * big-endian image in memory, and the complete image is verified against the
 * trusted US 1.0 SHA-256. The user's ROM file is only ever read, never written
 * or renamed. Explicit --rom overrides remain exact and fail closed without
 * falling back to discovery.
 */

#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "native_policy.h"
#include "run_state.h"
#include "sssvnx_rom.h"
#include "sssvnx_rom_core.h"
#include "sssvnx_rom_identity.h"

static u8* g_rom;
static u32 g_rom_size;
static u32 g_rom_failures;
static char g_rom_path[SSSVNX_ROM_PATH_MAX] = SSSVNX_ROM_DEFAULT_PATH;
static char g_rom_explicit[SSSVNX_ROM_PATH_MAX];
static int g_has_explicit;
static char g_argv0_dir[SSSVNX_ROM_PATH_MAX];
static int g_has_argv0_dir;
static int g_rom_loaded;
static char g_rom_problem[160] = "not loaded";
static SssvnxRomInfo g_rom_info;
static SssvnxRomSelection g_rom_selection;

static void sanitize_path(const char* input, char* out, size_t cap) {
    if (out == NULL || cap == 0) {
        return;
    }
    size_t n = 0;
    for (size_t i = 0; input != NULL && input[i] != '\0' && n + 1 < cap; ++i) {
        const unsigned char c = (unsigned char)input[i];
        out[n++] = (c >= 0x20 && c <= 0x7e) ? (char)c : '_';
    }
    out[n] = '\0';
}

static void log_reject(const char* reason, const char* path) {
    char safe[SSSVNX_ROM_PATH_MAX];
    sanitize_path(path, safe, sizeof(safe));
    printf("SSSV_NATIVE_ROM_REJECT reason=%s path=%s\n",
           reason != NULL ? reason : "unknown", safe);
    fflush(stdout);
}

static int fail(const char* reason, const char* path) {
    ++g_rom_failures;
    const char* text = (reason != NULL && reason[0] != '\0') ? reason : "unknown";
    snprintf(g_rom_problem, sizeof(g_rom_problem), "%s", text);
    log_reject(text, path);
    return -1;
}

int sssv_native_rom_set_path(const char* path) {
    if (path == NULL || path[0] == '\0' ||
        sssv_copy_bounded_path(g_rom_path, sizeof(g_rom_path), path) != 0) {
        return -1;
    }
    if (sssv_copy_bounded_path(g_rom_explicit, sizeof(g_rom_explicit), path) != 0) {
        return -1;
    }
    g_has_explicit = 1;
    return 0;
}

void sssv_native_rom_clear_path_override(void) {
    g_has_explicit = 0;
    g_rom_explicit[0] = '\0';
    (void)snprintf(g_rom_path, sizeof(g_rom_path), "%s", SSSVNX_ROM_DEFAULT_PATH);
}

int sssv_native_rom_has_path_override(void) {
    return g_has_explicit;
}

const char* sssv_native_rom_path(void) {
    return g_rom_path;
}

static int has_parent_segment(const char* path) {
    if (path == NULL) return 1;
    for (const char* p = path; *p != '\0';) {
        while (*p == '/' || *p == '\\') ++p;
        const char* start = p;
        while (*p != '\0' && *p != '/' && *p != '\\') ++p;
        if ((size_t)(p - start) == 2 && start[0] == '.' && start[1] == '.') {
            return 1;
        }
    }
    return 0;
}

static int is_root_like_dir(const char* path) {
    if (path == NULL || path[0] == '\0' || has_parent_segment(path)) {
        return 1;
    }
    char tmp[SSSVNX_ROM_PATH_MAX];
    if (sssv_copy_bounded_path(tmp, sizeof(tmp), path) != 0) {
        return 1;
    }
    size_t len = strlen(tmp);
    while (len > 1 && (tmp[len - 1] == '/' || tmp[len - 1] == '\\')) {
        tmp[--len] = '\0';
    }
    if (len == 0 || strcmp(tmp, "/") == 0 || strcmp(tmp, "\\") == 0 ||
        strcmp(tmp, "sdmc:") == 0 || strcmp(tmp, "sdmc:/") == 0) {
        return 1;
    }
    /* Drive-letter style root without any folder (e.g. "C:"). */
    if (len == 2 && tmp[1] == ':') {
        return 1;
    }
    return 0;
}

void sssv_native_rom_set_argv0(const char* argv0) {
    g_has_argv0_dir = 0;
    g_argv0_dir[0] = '\0';
    if (argv0 == NULL || argv0[0] == '\0') {
        return;
    }
    const char* slash = NULL;
    for (const char* p = argv0; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            slash = p;
        }
    }
    if (slash == NULL) {
        return;
    }
    size_t len = (size_t)(slash - argv0);
    if (len == 0 || len + 1 >= sizeof(g_argv0_dir)) {
        return;
    }
    memcpy(g_argv0_dir, argv0, len);
    g_argv0_dir[len] = '\0';
    /* Reject filesystem roots and parent-escaping paths: never scan the
     * whole SD card. */
    if (is_root_like_dir(g_argv0_dir)) {
        g_argv0_dir[0] = '\0';
        return;
    }
    g_has_argv0_dir = 1;
}

static int same_dir(const char* a, const char* b) {
    if (a == NULL || b == NULL) return 0;
    size_t la = strlen(a);
    size_t lb = strlen(b);
    while (la > 1 && (a[la - 1] == '/' || a[la - 1] == '\\')) --la;
    while (lb > 1 && (b[lb - 1] == '/' || b[lb - 1] == '\\')) --lb;
    return la == lb && strncmp(a, b, la) == 0;
}

static int build_search_dirs(const char* dirs[SSSVNX_ROM_MAX_DIRS]) {
    int count = 0;
    static const char canonical[] = "sdmc:" SSSVNX_GAME_ROOT;
    dirs[count++] = canonical;

    static char cwd[SSSVNX_ROM_PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) != NULL && cwd[0] != '\0' &&
        !is_root_like_dir(cwd)) {
        /* Only the actual launch/current directory; never recurse upward or
         * scan the card root. */
        int duplicate = 0;
        for (int i = 0; i < count; ++i) {
            if (same_dir(dirs[i], cwd)) duplicate = 1;
        }
        if (!duplicate && count < SSSVNX_ROM_MAX_DIRS) {
            dirs[count++] = cwd;
        }
    }
    if (g_has_argv0_dir) {
        int duplicate = 0;
        for (int i = 0; i < count; ++i) {
            if (same_dir(dirs[i], g_argv0_dir)) duplicate = 1;
        }
        if (!duplicate && count < SSSVNX_ROM_MAX_DIRS) {
            dirs[count++] = g_argv0_dir;
        }
    }
    return count;
}

static int load_attempt(void) {
    /* Each attempt starts from a clean failure record so retries after a
     * missing/corrupt ROM are not permanently poisoned. */
    g_rom_failures = 0;
    g_rom_loaded = 0;
    snprintf(g_rom_problem, sizeof(g_rom_problem), "not loaded");
    memset(&g_rom_info, 0, sizeof(g_rom_info));
    memset(&g_rom_selection, 0, sizeof(g_rom_selection));

    const char* dirs[SSSVNX_ROM_MAX_DIRS];
    size_t dir_count = 0;
    const char* explicit_path = NULL;
    if (g_has_explicit) {
        explicit_path = g_rom_explicit;
    } else {
        dir_count = (size_t)build_search_dirs(dirs);
    }
    uint8_t* buffer = NULL;
    char reason[SSSVNX_ROM_REASON_MAX];
    const SssvnxRomStatus rc = sssvnx_rom_select(
        explicit_path, dirs, dir_count, &buffer, &g_rom_info,
        &g_rom_selection, reason, sizeof(reason));
    if (rc != SSSVNX_ROM_OK || buffer == NULL) {
        /* Discovery reports each rejected candidate; explicit override reports
         * the exact failure path. */
        for (int i = 0; i < g_rom_selection.candidate_count; ++i) {
            const SssvnxRomCandidate* c = &g_rom_selection.candidates[i];
            if (strcmp(c->status, "valid") != 0 &&
                strcmp(c->status, "candidate") != 0) {
                log_reject(c->status, c->path);
            }
        }
        const char* failed_path = explicit_path != NULL ? explicit_path
                                                        : g_rom_selection.selected_path;
        if (explicit_path == NULL && g_rom_selection.candidate_count == 0) {
            failed_path = "sdmc:" SSSVNX_GAME_ROOT;
        }
        return fail(reason, failed_path);
    }
    free(g_rom);
    g_rom = buffer;
    g_rom_size = SSSVNX_ROM_SIZE;
    g_rom_failures = 0;
    g_rom_loaded = 1;
    snprintf(g_rom_path, sizeof(g_rom_path), "%s", g_rom_info.path);
    snprintf(g_rom_problem, sizeof(g_rom_problem), "ok");

    char safe_path[SSSVNX_ROM_PATH_MAX];
    sanitize_path(g_rom_info.path, safe_path, sizeof(safe_path));
    printf("SSSV_NATIVE_ROM_PATH source=%s order=%s path=%s\n",
           explicit_path != NULL ? "explicit" : "discovery",
           sssvnx_rom_order_name(g_rom_info.order), safe_path);
    char safe_name[24];
    sanitize_path(g_rom_info.image_name, safe_name, sizeof(safe_name));
    printf("SSSV_NATIVE_ROM loaded bytes=%u name=%s country=%c crc=%08X/%08X sha256=%s\n",
           (unsigned)g_rom_size, safe_name, g_rom_info.country,
           (unsigned)g_rom_info.crc1, (unsigned)g_rom_info.crc2,
           g_rom_info.sha256_hex);
    fflush(stdout);
    return 0;
}

int sssv_native_rom_load(void) {
    if (g_rom_loaded && g_rom != NULL) {
        return 0;
    }
    return load_attempt();
}

int sssv_native_rom_retry(void) {
    free(g_rom);
    g_rom = NULL;
    g_rom_size = 0;
    g_rom_loaded = 0;
    return load_attempt();
}

const sssvnx_u8* sssv_native_rom_data(void) {
    return g_rom;
}

u32 sssv_native_rom_size(void) {
    return g_rom_size;
}

u32 sssv_native_rom_failures(void) {
    return g_rom_failures;
}

const char* sssv_native_rom_problem(void) {
    return g_rom_problem;
}

const SssvnxRomInfo* sssv_native_rom_info(void) {
    return &g_rom_info;
}

const SssvnxRomSelection* sssv_native_rom_selection(void) {
    return &g_rom_selection;
}

int sssv_native_rom_read(u32 offset, void* destination, u32 bytes) {
    if (g_rom == NULL || destination == NULL) {
        ++g_rom_failures;
        sssv_run_state_fail("rom-read-unavailable");
        return -1;
    }
    if (offset > g_rom_size || bytes > g_rom_size - offset) {
        ++g_rom_failures;
        sssv_run_state_fail("rom-read-range");
        return -1;
    }
    memcpy(destination, g_rom + offset, bytes);
    return 0;
}

/*
 * The game reads 32 bytes from offset 0x20 into D_80204240 and then derives the
 * region from the country code. Verify that the copy really is the cartridge
 * header and report the name/country the game will act on.
 */
int sssv_native_rom_header_check(const void* bytes) {
    if (g_rom == NULL || bytes == NULL || g_rom_size < 0x40) {
        ++g_rom_failures;
        printf("SSSV_NATIVE_ROM_HEADER_REJECT reason=no-rom\n");
        fflush(stdout);
        return -1;
    }
    const u8* copy = (const u8*)bytes;
    if (memcmp(copy, g_rom + 0x20, 0x14) != 0) {
        ++g_rom_failures;
        printf("SSSV_NATIVE_ROM_HEADER_REJECT reason=bytes offset=0x20\n");
        fflush(stdout);
        return -1;
    }
    char name[0x15];
    memcpy(name, copy, 0x14);
    name[0x14] = '\0';
    const char country = (char)copy[0x1E];
    const char expected = (char)g_rom[0x3E];
    if (country != expected) {
        ++g_rom_failures;
        printf("SSSV_NATIVE_ROM_HEADER_REJECT reason=country got=%c expected=%c\n",
               (country >= 0x20 && country <= 0x7e) ? country : '_',
               (expected >= 0x20 && expected <= 0x7e) ? expected : '_');
        fflush(stdout);
        return -1;
    }
    char safe_name[24];
    sanitize_path(name, safe_name, sizeof(safe_name));
    printf("SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32 name=%s country=%c region=%s\n",
           safe_name, (country >= 0x20 && country <= 0x7e) ? country : '_',
           country == 'E' ? "US" : (country == 'P' ? "EU" : (country == 'J' ? "JP" : "unknown")));
    fflush(stdout);
    return 0;
}
