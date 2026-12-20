/*
 * Portable project-owned EEPROM store (N07/session 43).
 *
 * Mirrors the pinned libultraship-nx fork ebc73baf src/libultraship/libultra/
 * os_eeprom.cpp contract byte-for-byte for the default ./default.sav path:
 *   - read: full 512-byte file; on success copy [address*8, +length); else -1
 *   - write: zeroed 512-byte image; unless (address==0 && length==512) load
 *     existing image first (missing/short leaves zeros); copy the block;
 *     rewrite the full 512-byte image.
 * Bounds are validated before any copy so a malformed block can never read
 * or write outside the local image. In isolated mode a write failure is
 * sticky and fails the run closed.
 */

#include "sssvnx_eeprom.h"

#include <stdio.h>
#include <string.h>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#include "save_id_policy.h"
#include "sssvnx_fs.h"

#define SSSV_EEPROM_SDMC_PREFIX "sdmc:/switch/sssv-game/saves/"
#define SSSV_EEPROM_FS_PREFIX "/switch/sssv-game/saves/"
#define SSSV_EEPROM_FILE_NAME "default.sav"

static int g_isolated;
static char g_id[SSSV_EEPROM_ISOLATED_ID_MAX + 1];
static char g_path[SSSV_EEPROM_PATH_MAX];
static char g_display[SSSV_EEPROM_PATH_MAX];
static char g_protected_rom_path[SSSVNX_FS_PATH_MAX];
/* Written by guest game threads (EEPROM load/write) while the main thread
   polls io_failed and prints the report. All accesses go through these
   relaxed atomic helpers so the counters are race-free; the report takes one
   atomic snapshot of each counter. */
static uint32_t g_read_ok;
static uint32_t g_read_fail;
static uint32_t g_write_ok;
static uint32_t g_write_fail;
static uint32_t g_io_failed;
static int g_read_marker_emitted;
static int g_write_marker_emitted;

static uint32_t atomic_load_u32(const uint32_t* p) {
#if defined(_MSC_VER)
    return (uint32_t)_InterlockedCompareExchange(
        (volatile long*)(uintptr_t)p, 0, 0);
#else
    return __atomic_load_n(p, __ATOMIC_RELAXED);
#endif
}

static void atomic_add_u32(uint32_t* p, uint32_t value) {
#if defined(_MSC_VER)
    (void)_InterlockedExchangeAdd((volatile long*)(uintptr_t)p,
                                  (long)value);
#else
    (void)__atomic_add_fetch(p, value, __ATOMIC_RELAXED);
#endif
}

static void atomic_store_u32(uint32_t* p, uint32_t value) {
#if defined(_MSC_VER)
    (void)_InterlockedExchange((volatile long*)(uintptr_t)p, (long)value);
#else
    __atomic_store_n(p, value, __ATOMIC_RELAXED);
#endif
}

static void set_default_path(void) {
    (void)snprintf(g_path, sizeof(g_path), "./default.sav");
    (void)snprintf(g_display, sizeof(g_display), "./default.sav");
}

void sssv_eeprom_set_protected_rom_path(const char* path) {
    if (path == NULL || path[0] == '\0') {
        g_protected_rom_path[0] = '\0';
        return;
    }
    size_t n = strlen(path);
    if (n >= sizeof(g_protected_rom_path)) {
        n = sizeof(g_protected_rom_path) - 1;
    }
    memcpy(g_protected_rom_path, path, n);
    g_protected_rom_path[n] = '\0';
}

int sssv_eeprom_store_path_protected(void) {
    if (g_protected_rom_path[0] != '\0' &&
        sssvnx_path_equal(g_path, g_protected_rom_path)) {
        return 1;
    }
    SssvnxFsProbe probe;
    const int probe_rc = sssvnx_fs_probe(g_path, &probe);
    if (probe_rc != 0) {
        /* Unknown filesystem/probe errors fail closed: never truncate an
           existing path we could not classify. */
        return 1;
    }
    if (probe.exists) {
        /* Valid save images are exactly 512 bytes; a short nonzero file may
           be an interrupted own save (repaired like a missing image) and is
           never extended/truncated past 512.  Larger/non-regular files are
           foreign and protected. */
        if (!probe.is_regular || probe.size > SSSV_EEPROM_FILE_BYTES) {
            return 1;
        }
        if (sssvnx_fs_is_rom_image_path(g_path)) {
            return 1;
        }
    }
    return 0;
}

void sssv_eeprom_store_reset(void) {
    g_isolated = 0;
    g_id[0] = '\0';
    g_protected_rom_path[0] = '\0';
    set_default_path();
    atomic_store_u32(&g_read_ok, 0);
    atomic_store_u32(&g_read_fail, 0);
    atomic_store_u32(&g_write_ok, 0);
    atomic_store_u32(&g_write_fail, 0);
    atomic_store_u32(&g_io_failed, 0);
    g_read_marker_emitted = 0;
    g_write_marker_emitted = 0;
}

int sssv_eeprom_build_paths(const char* save_id,
                            char* file_path, size_t file_cap,
                            char* display_path, size_t display_cap) {
    int file_written;
    int display_written;
    if (!sssv_save_id_valid(save_id) || file_path == NULL || display_path == NULL ||
        file_cap == 0u || display_cap == 0u) {
        return -1;
    }
    file_written = snprintf(file_path, file_cap, "%s%s/%s",
                            SSSV_EEPROM_SDMC_PREFIX, save_id,
                            SSSV_EEPROM_FILE_NAME);
    if (file_written < 0 || (size_t)file_written >= file_cap) {
        return -1;
    }
    display_written = snprintf(display_path, display_cap, "%s%s/%s",
                               SSSV_EEPROM_FS_PREFIX, save_id,
                               SSSV_EEPROM_FILE_NAME);
    if (display_written < 0 || (size_t)display_written >= display_cap) {
        file_path[0] = '\0';
        return -1;
    }
    return 0;
}

int sssv_eeprom_store_select_isolated(const char* save_id) {
    char file_path[SSSV_EEPROM_PATH_MAX];
    char display_path[SSSV_EEPROM_PATH_MAX];
    size_t i;
    if (!sssv_save_id_valid(save_id)) {
        return -1;
    }
    if (sssv_eeprom_build_paths(save_id, file_path, sizeof(file_path),
                                display_path, sizeof(display_path)) != 0) {
        return -1;
    }
    for (i = 0; save_id[i] != '\0' && i < sizeof(g_id) - 1u; ++i) {
        g_id[i] = save_id[i];
    }
    g_id[i] = '\0';
    (void)snprintf(g_path, sizeof(g_path), "%s", file_path);
    (void)snprintf(g_display, sizeof(g_display), "%s", display_path);
    g_isolated = 1;
    return 0;
}

int sssv_eeprom_store_is_isolated(void) {
    return g_isolated;
}

const char* sssv_eeprom_store_id(void) {
    return g_id;
}

const char* sssv_eeprom_store_path(void) {
    return g_path;
}

const char* sssv_eeprom_store_display_path(void) {
    return g_display;
}

#if defined(SSSVNX_EEPROM_TEST_HOOK) && SSSVNX_EEPROM_TEST_HOOK
int sssv_eeprom_store_set_path_for_test(const char* path) {
    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    if (strlen(path) >= sizeof(g_path)) {
        return -1;
    }
    sssv_eeprom_store_reset();
    (void)snprintf(g_path, sizeof(g_path), "%s", path);
    (void)snprintf(g_display, sizeof(g_display), "%s", path);
    (void)snprintf(g_id, sizeof(g_id), "m04-host-test");
    g_isolated = 1;
    return 0;
}
#endif

static int range_valid(uint32_t address, int32_t length) {
    if (length < 0 || length > SSSV_EEPROM_FILE_BYTES) {
        return 0;
    }
    /* address is in 8-byte blocks; reject any block past the 512-byte image
       and any range that crosses the end. */
    if (address > SSSV_EEPROM_FILE_BYTES / 8u) {
        return 0;
    }
    if ((uint64_t)address * 8ull + (uint64_t)(uint32_t)length >
        (uint64_t)SSSV_EEPROM_FILE_BYTES) {
        return 0;
    }
    return 1;
}

/* Raw full-image load. Returns 0 only when exactly 512 bytes were read; a
   missing or short file copies nothing into the caller's image (the caller
   already zeroed it), matching the pinned libultraship os_eeprom contract. */
static int load_image(uint8_t* content) {
    uint8_t temp[SSSV_EEPROM_FILE_BYTES];
    FILE* fp;
    size_t got;
    if (content == NULL) {
        return -1;
    }
    fp = fopen(g_path, "rb");
    if (fp == NULL) {
        return -1;
    }
    memset(temp, 0, sizeof(temp));
    got = fread(temp, 1, SSSV_EEPROM_FILE_BYTES, fp);
    (void)fclose(fp);
    if (got != SSSV_EEPROM_FILE_BYTES) {
        return -1;
    }
    memcpy(content, temp, SSSV_EEPROM_FILE_BYTES);
    return 0;
}

int32_t sssv_eeprom_read_block(uint32_t address, uint8_t* buffer, int32_t length) {
    uint8_t content[SSSV_EEPROM_FILE_BYTES];
    if (!range_valid(address, length) ||
        (length > 0 && buffer == NULL)) {
        atomic_add_u32(&g_read_fail, 1u);
        return -1;
    }
    if (sssv_eeprom_store_path_protected()) {
        atomic_add_u32(&g_read_fail, 1u);
        return -1;
    }
    memset(content, 0, sizeof(content));
    if (load_image(content) != 0) {
        atomic_add_u32(&g_read_fail, 1u);
        return -1;
    }
    if (length > 0) {
        memcpy(buffer, content + (size_t)address * 8u, (size_t)length);
    }
    atomic_add_u32(&g_read_ok, 1u);
    if (g_isolated && !g_read_marker_emitted) {
        g_read_marker_emitted = 1;
        printf("SSSV_NATIVE_SAVE_IO mode=isolated op=read ok=1 bytes=%u\n",
               (unsigned)SSSV_EEPROM_FILE_BYTES);
        fflush(stdout);
    }
    return 0;
}

int32_t sssv_eeprom_write_block(uint32_t address, const uint8_t* buffer,
                                int32_t length) {
    uint8_t content[SSSV_EEPROM_FILE_BYTES];
    FILE* fp;
    size_t written;
    if (!range_valid(address, length) ||
        (length > 0 && buffer == NULL)) {
        return -1;
    }
    if (sssv_eeprom_store_path_protected()) {
        atomic_add_u32(&g_write_fail, 1u);
        atomic_store_u32(&g_io_failed, 1u);
        printf("SSSV_NATIVE_SAVE_IO mode=%s op=write ok=0 reason=protected\n",
               g_isolated ? "isolated" : "default");
        fflush(stdout);
        return -1;
    }
    memset(content, 0, sizeof(content));
    if (address != 0u || length != SSSV_EEPROM_FILE_BYTES) {
        /* libultraship semantics: preserve the rest of the 512-byte image.
           A missing/short file leaves the zeroed buffer in place. */
        (void)load_image(content);
    }
    if (length > 0) {
        memcpy(content + (size_t)address * 8u, buffer, (size_t)length);
    }
    fp = fopen(g_path, "wb");
    if (fp == NULL) {
        atomic_add_u32(&g_write_fail, 1u);
        if (g_isolated) {
            atomic_store_u32(&g_io_failed, 1u);
            printf("SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=0 reason=open\n");
            fflush(stdout);
        }
        return -1;
    }
    written = fwrite(content, 1, SSSV_EEPROM_FILE_BYTES, fp);
    if (fclose(fp) != 0) {
        written = 0;
    }
    if (written != SSSV_EEPROM_FILE_BYTES) {
        atomic_add_u32(&g_write_fail, 1u);
        if (g_isolated) {
            atomic_store_u32(&g_io_failed, 1u);
            printf("SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=0 reason=write\n");
            fflush(stdout);
        }
        return -1;
    }
    atomic_add_u32(&g_write_ok, 1u);
    if (g_isolated && !g_write_marker_emitted) {
        g_write_marker_emitted = 1;
        printf("SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=%u\n",
               (unsigned)SSSV_EEPROM_FILE_BYTES);
        fflush(stdout);
    }
    return 0;
}

uint32_t sssv_eeprom_store_read_ok(void) {
    return atomic_load_u32(&g_read_ok);
}

uint32_t sssv_eeprom_store_read_fail(void) {
    return atomic_load_u32(&g_read_fail);
}

uint32_t sssv_eeprom_store_write_ok(void) {
    return atomic_load_u32(&g_write_ok);
}

uint32_t sssv_eeprom_store_write_fail(void) {
    return atomic_load_u32(&g_write_fail);
}

int sssv_eeprom_io_failed(void) {
    return atomic_load_u32(&g_io_failed) != 0u;
}

void sssv_eeprom_store_report(void) {
    const uint32_t reads = atomic_load_u32(&g_read_ok);
    const uint32_t read_fail = atomic_load_u32(&g_read_fail);
    const uint32_t writes = atomic_load_u32(&g_write_ok);
    const uint32_t write_fail = atomic_load_u32(&g_write_fail);
    const uint32_t io_failed = atomic_load_u32(&g_io_failed);
    printf("SSSV_NATIVE_SAVE_REPORT mode=%s id=%s reads=%u read_fail=%u "
           "writes=%u write_fail=%u io_failed=%u path=%s\n",
           g_isolated ? "isolated" : "default",
           g_isolated ? g_id : "unset",
           (unsigned)reads, (unsigned)read_fail,
           (unsigned)writes, (unsigned)write_fail,
           (unsigned)(io_failed ? 1u : 0u),
           g_display);
    fflush(stdout);
}
