/*
 * Host proof of the ROM identity gate used by the native route.
 *
 * The console loader (src/rom_loader.c) is Horizon-only because it uses libnx
 * for logging/abort. This test repeats its identity predicates against the
 * verified local image with the host C runtime, so the trim comparison that
 * previously rejected the real cartridge name is exercised for real.
 *
 * Build (MSVC):
 *   cl /nologo /W4 /I out/native/staged/sssv/rom tests/rom_identity_test.c
 * Run:
 *   rom_identity_test.exe "rom/SpaceStation Silicon Valley (USA).z64"
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sssvnx_rom_expected.h"

static int checks;
static int failures;

static void check(int condition, const char* what) {
    ++checks;
    if (!condition) {
        ++failures;
        printf("FAIL %s\n", what);
    }
}

static size_t trimmed_length(const char* text, size_t max) {
    size_t length = 0;
    while (length < max && text[length] != '\0') {
        ++length;
    }
    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\0')) {
        --length;
    }
    return length;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: %s <rom.z64>\n", argv[0]);
        return 2;
    }
    FILE* file = fopen(argv[1], "rb");
    check(file != NULL, "rom opens");
    if (file == NULL) {
        printf("RESULT: FAIL checks=%d failures=%d\n", checks, failures);
        return 1;
    }
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    check(size == (long)SSSVNX_ROM_EXPECTED_SIZE, "size is the verified 8 MiB image");

    unsigned char* rom = (unsigned char*)malloc((size_t)size);
    check(rom != NULL, "rom buffer allocated");
    if (rom == NULL) {
        fclose(file);
        return 1;
    }
    check(fread(rom, 1, (size_t)size, file) == (size_t)size, "rom read");
    fclose(file);

    check(rom[0] == 0x80 && rom[1] == 0x37 && rom[2] == 0x12 && rom[3] == 0x40,
          "big-endian .z64 PI header");
    const unsigned int crc1 = ((unsigned)rom[0x10] << 24) | ((unsigned)rom[0x11] << 16) |
                               ((unsigned)rom[0x12] << 8) | rom[0x13];
    const unsigned int crc2 = ((unsigned)rom[0x14] << 24) | ((unsigned)rom[0x15] << 16) |
                               ((unsigned)rom[0x16] << 8) | rom[0x17];
    check(crc1 == SSSVNX_ROM_EXPECTED_CRC1, "header CRC1 matches the verified image");
    check(crc2 == SSSVNX_ROM_EXPECTED_CRC2, "header CRC2 matches the verified image");

    char name[0x15];
    memcpy(name, rom + 0x20, 0x14);
    name[0x14] = '\0';
    const size_t actual = trimmed_length(name, 0x14);
    const size_t expected = trimmed_length(SSSVNX_ROM_IMAGE_NAME,
                                           sizeof(SSSVNX_ROM_IMAGE_NAME) - 1);
    check(expected > 0, "generated image name is not empty");
    check(actual == expected, "trimmed cartridge name length matches");
    check(memcmp(name, SSSVNX_ROM_IMAGE_NAME, expected) == 0, "cartridge name matches");
    check(rom[0x3E] == (unsigned char)SSSVNX_ROM_COUNTRY_CODE, "country code matches");

    printf("ROM name: '%.*s' (%u bytes trimmed, expected %u)\n",
           (int)actual, name, (unsigned)actual, (unsigned)expected);
    printf("RESULT: %s checks=%d failures=%d\n",
           failures == 0 ? "PASS" : "FAIL", checks, failures);
    free(rom);
    return failures == 0 ? 0 : 1;
}
