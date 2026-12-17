/*
 * Verified ROM backing for the native SSSV source route (M04A N04).
 *
 * The game addresses cartridge data by byte offset. The offsets themselves are
 * absolute linker symbols generated from the pinned Splat metadata
 * (sssvnx_rom_segments.s); this module owns the bytes those offsets index.
 *
 * The image is accepted only when:
 *   * the file is exactly 8 MiB and starts with the big-endian .z64 PI header,
 *   * the header CRC1/CRC2 equal the values recorded from the verified local
 *     ROM at build time (the build-time XXH3-64 check is the stronger hash; the
 *     header CRC is what the console's IPL itself validates),
 *   * the image name and country code match the US 1.0 cartridge.
 *
 * Any failure is sticky and reported; it never silently produces zero bytes
 * that the game would go on to interpret.
 */

#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "native_policy.h"
#include "run_state.h"
#include "sssvnx_rom.h"

#if defined(SSSVNX_HAVE_ROM_EXPECTED)
#include "sssvnx_rom_expected.h"
#endif

#define SSSVNX_ROM_SIZE 0x800000u

static u8* g_rom;
static u32 g_rom_size;
static u32 g_rom_failures;
static char g_rom_path[SSSVNX_ROM_PATH_MAX] = SSSVNX_ROM_DEFAULT_PATH;
static int g_rom_loaded;
static char g_rom_problem[160] = "not loaded";

static int fail(const char* reason) {
    ++g_rom_failures;
    snprintf(g_rom_problem, sizeof(g_rom_problem), "%s", reason);
    char safe_path[SSSVNX_ROM_PATH_MAX];
    size_t n = 0;
    for (size_t i = 0; g_rom_path[i] != '\0' && n + 1 < sizeof(safe_path); ++i) {
        const unsigned char c = (unsigned char)g_rom_path[i];
        safe_path[n++] = (c >= 0x20 && c <= 0x7E) ? (char)c : '_';
    }
    safe_path[n] = '\0';
    printf("SSSV_NATIVE_ROM_REJECT reason=%s path=%s\n", reason, safe_path);
    fflush(stdout);
    char sticky[160];
    snprintf(sticky, sizeof(sticky), "rom-%s", reason);
    sssv_run_state_fail(sticky);
    return -1;
}

static void rom_sanitize_text(const char* input, size_t max, char* out,
                              size_t capacity) {
    if (out == NULL || capacity == 0u) {
        return;
    }
    size_t n = 0;
    for (size_t i = 0; input != NULL && i < max && input[i] != '\0' &&
                       n + 1u < capacity;
         ++i) {
        const unsigned char c = (unsigned char)input[i];
        out[n++] = (c >= 0x20u && c <= 0x7Eu) ? (char)c : '_';
    }
    out[n] = '\0';
}

static char rom_sanitize_char(char value) {
    const unsigned char c = (unsigned char)value;
    return (c >= 0x20u && c <= 0x7Eu) ? (char)c : '_';
}

static size_t rom_trimmed_length(const char* text, size_t max) {
    size_t length = 0;
    while (length < max && text[length] != '\0') {
        ++length;
    }
    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\0')) {
        --length;
    }
    return length;
}

int sssv_native_rom_set_path(const char* path) {
    return sssv_copy_bounded_path(g_rom_path, sizeof(g_rom_path), path) == 0 ? 0 : -1;
}

const char* sssv_native_rom_path(void) {
    return g_rom_path;
}

int sssv_native_rom_load(void) {
    if (g_rom_loaded) {
        return g_rom != NULL ? 0 : -1;
    }
    g_rom_loaded = 1;

    FILE* file = fopen(g_rom_path, "rb");
    if (file == NULL) {
        return fail("open");
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return fail("seek");
    }
    const long size = ftell(file);
    if (size != (long)SSSVNX_ROM_SIZE) {
        fclose(file);
        return fail("size");
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return fail("rewind");
    }
    u8* buffer = (u8*)malloc(SSSVNX_ROM_SIZE);
    if (buffer == NULL) {
        fclose(file);
        return fail("alloc");
    }
    const size_t got = fread(buffer, 1, SSSVNX_ROM_SIZE, file);
    const int read_error = ferror(file);
    fclose(file);
    if (read_error || got != SSSVNX_ROM_SIZE) {
        free(buffer);
        return fail("read");
    }
    if (buffer[0] != 0x80 || buffer[1] != 0x37 || buffer[2] != 0x12 || buffer[3] != 0x40) {
        free(buffer);
        return fail("pi-header");
    }

    const u32 crc1 = ((u32)buffer[0x10] << 24) | ((u32)buffer[0x11] << 16) |
                     ((u32)buffer[0x12] << 8) | buffer[0x13];
    const u32 crc2 = ((u32)buffer[0x14] << 24) | ((u32)buffer[0x15] << 16) |
                     ((u32)buffer[0x16] << 8) | buffer[0x17];

    char name[0x15];
    memcpy(name, buffer + 0x20, 0x14);
    name[0x14] = '\0';
    for (int i = 0x13; i >= 0; --i) {
        if (name[i] == ' ' || name[i] == '\0') {
            name[i] = '\0';
        } else {
            break;
        }
    }
    const char country = (char)buffer[0x3E];

#if defined(SSSVNX_HAVE_ROM_EXPECTED)
    if (crc1 != SSSVNX_ROM_EXPECTED_CRC1 || crc2 != SSSVNX_ROM_EXPECTED_CRC2) {
        printf("SSSV_NATIVE_ROM_HEADER crc1=%08X crc2=%08X expected=%08X/%08X\n",
               crc1, crc2, SSSVNX_ROM_EXPECTED_CRC1, SSSVNX_ROM_EXPECTED_CRC2);
        free(buffer);
        return fail("crc");
    }
    if (name[0] != '\0') {
        /* The cartridge name is space-padded to 20 bytes. Compare the trimmed
           form on both sides: a length-limited strncmp against the padded
           literal would reject the real ROM. */
        const size_t actual = rom_trimmed_length(name, 0x14);
        const size_t expected = rom_trimmed_length(SSSVNX_ROM_IMAGE_NAME,
                                                   sizeof(SSSVNX_ROM_IMAGE_NAME) - 1);
        if (actual != expected || memcmp(name, SSSVNX_ROM_IMAGE_NAME, expected) != 0) {
            char safe_name[24];
            rom_sanitize_text(name, 0x14, safe_name, sizeof(safe_name));
            printf("SSSV_NATIVE_ROM_HEADER_REJECT reason=image-name got=%s expected=%s\n",
                   safe_name, SSSVNX_ROM_IMAGE_NAME);
            free(buffer);
            return fail("image-name");
        }
    }
    if (country != SSSVNX_ROM_COUNTRY_CODE) {
        printf("SSSV_NATIVE_ROM_HEADER country=%c expected=%c\n",
               rom_sanitize_char(country),
               rom_sanitize_char(SSSVNX_ROM_COUNTRY_CODE));
        free(buffer);
        return fail("country");
    }
#endif

    g_rom = buffer;
    g_rom_size = SSSVNX_ROM_SIZE;
    snprintf(g_rom_problem, sizeof(g_rom_problem), "ok");
    char safe_name[24];
    rom_sanitize_text(name, 0x14, safe_name, sizeof(safe_name));
    printf("SSSV_NATIVE_ROM loaded bytes=%u name=%s country=%c crc=%08X/%08X\n",
           g_rom_size, safe_name, rom_sanitize_char(country), crc1, crc2);
    fflush(stdout);
    return 0;
}

const u8* sssv_native_rom_data(void) {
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
               rom_sanitize_char(country), rom_sanitize_char(expected));
        fflush(stdout);
        return -1;
    }
    char safe_name[24];
    rom_sanitize_text(name, 0x14, safe_name, sizeof(safe_name));
    printf("SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32 name=%s country=%c region=%s\n",
           safe_name, rom_sanitize_char(country),
           country == 'E' ? "US" : (country == 'P' ? "EU" : (country == 'J' ? "JP" : "unknown")));
    fflush(stdout);
    return 0;
}
