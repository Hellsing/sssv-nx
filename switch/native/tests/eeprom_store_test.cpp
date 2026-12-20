/* Host regression for the project-owned EEPROM store (N07 save isolation).
 *
 * Compiled with the real switch/native/src/sssvnx_eeprom.c portable core.
 * Verifies the exact libultraship-compatible 512-byte read-modify-write
 * semantics, isolated path construction, block-address bounds and failure
 * counters. No console, ROM or game sources are required.
 */

#include "sssvnx_eeprom.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

bool ReadWhole512(const char* path, uint8_t out[512]) {
    std::memset(out, 0, 512);
    FILE* fp = std::fopen(path, "rb");
    if (fp == nullptr) {
        return false;
    }
    const size_t got = std::fread(out, 1, 512, fp);
    const int extra = std::fgetc(fp);
    std::fclose(fp);
    return got == 512 && extra == EOF;
}

bool FileEquals(const char* path, const uint8_t* expected, size_t size) {
    FILE* fp = std::fopen(path, "rb");
    if (fp == nullptr) {
        return false;
    }
    std::fseek(fp, 0, SEEK_END);
    const long length = std::ftell(fp);
    std::rewind(fp);
    if (length < 0 || static_cast<size_t>(length) != size) {
        std::fclose(fp);
        return false;
    }
    uint8_t* actual = static_cast<uint8_t*>(std::malloc(size));
    if (actual == nullptr) {
        std::fclose(fp);
        return false;
    }
    const size_t got = std::fread(actual, 1, size, fp);
    std::fclose(fp);
    const bool equal = got == size &&
                       (size == 0 || std::memcmp(actual, expected, size) == 0);
    std::free(actual);
    return equal;
}
}  // namespace

int main() {
    const char* kTestFile = "out/native/tests/eeprom_store_test.sav";
    std::remove(kTestFile);

    char file_path[160];
    char display_path[160];
    char small[8];

    // Isolated path construction and strict id policy.
    Check(sssv_eeprom_build_paths("m04-s43-gameplay", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) == 0,
          "valid save id builds paths");
    Check(std::strcmp(file_path,
                      "sdmc:/switch/sssv-game/saves/m04-s43-gameplay/default.sav") == 0,
          "isolated fopen path exact");
    Check(std::strcmp(display_path,
                      "/switch/sssv-game/saves/m04-s43-gameplay/default.sav") == 0,
          "isolated display path exact");
    Check(sssv_eeprom_build_paths("m04-s43-gameplay", small, sizeof(small),
                                  display_path, sizeof(display_path)) != 0,
          "short file path buffer fails closed");
    Check(sssv_eeprom_build_paths("m04-", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "empty id suffix rejected");
    Check(sssv_eeprom_build_paths("s43-gameplay", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "missing m04- prefix rejected");
    Check(sssv_eeprom_build_paths("m04-.hidden", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "leading dot suffix rejected");
    Check(sssv_eeprom_build_paths("m04-a/b", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "path separator rejected");
    Check(sssv_eeprom_build_paths("m04-a\\b", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "backslash rejected");
    Check(sssv_eeprom_build_paths("m04-a..b", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "double dot rejected");
    Check(sssv_eeprom_build_paths("m04-trailing.", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "trailing dot rejected");
    Check(sssv_eeprom_build_paths("m04-a b", file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "space rejected");
    std::string max_id = "m04-" + std::string(32, 'a');
    Check(max_id.size() == 36, "max id fixture length");
    Check(sssv_eeprom_build_paths(max_id.c_str(), file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) == 0,
          "36-char save id accepted");
    std::string long_id = "m04-" + std::string(33, 'a');
    Check(sssv_eeprom_build_paths(long_id.c_str(), file_path, sizeof(file_path),
                                  display_path, sizeof(display_path)) != 0,
          "37-char save id rejected");

    // Default mode preserves the exact libultraship relative path.
    sssv_eeprom_store_reset();
    Check(sssv_eeprom_store_is_isolated() == 0, "default mode not isolated");
    Check(std::strcmp(sssv_eeprom_store_path(), "./default.sav") == 0,
          "default fopen path cwd-relative");
    Check(std::strcmp(sssv_eeprom_store_display_path(), "./default.sav") == 0,
          "default display path cwd-relative");
    Check(sssv_eeprom_store_select_isolated("bad-id") != 0,
          "invalid isolated select rejected");
    Check(sssv_eeprom_store_is_isolated() == 0,
          "rejected select leaves default mode");
    Check(sssv_eeprom_store_select_isolated("m04-s43-gameplay") == 0,
          "valid isolated select accepted");
    Check(sssv_eeprom_store_is_isolated() == 1, "selected mode isolated");
    Check(std::strcmp(sssv_eeprom_store_id(), "m04-s43-gameplay") == 0,
          "selected id stored");
    Check(std::strcmp(sssv_eeprom_store_path(),
                      "sdmc:/switch/sssv-game/saves/m04-s43-gameplay/default.sav") == 0,
          "selected fopen path exact");
    Check(std::strcmp(sssv_eeprom_store_display_path(),
                      "/switch/sssv-game/saves/m04-s43-gameplay/default.sav") == 0,
          "selected display path exact");

    // Bind the portable core to a host temp file and exercise the exact
    // libultraship eeprom block semantics the game expects.
    sssv_eeprom_store_reset();
    Check(sssv_eeprom_store_set_path_for_test(kTestFile) == 0,
          "test path bind accepted");
    Check(std::strcmp(sssv_eeprom_store_path(), kTestFile) == 0,
          "test path stored");
    Check(sssv_eeprom_store_read_ok() == 0 && sssv_eeprom_store_read_fail() == 0 &&
              sssv_eeprom_store_write_ok() == 0 &&
              sssv_eeprom_store_write_fail() == 0,
          "counters reset");

    uint8_t out[64];
    std::memset(out, 0xAA, sizeof(out));
    Check(sssv_eeprom_read_block(0, out, 64) == -1,
          "read of missing file returns -1");
    Check(sssv_eeprom_store_read_fail() == 1 && sssv_eeprom_store_read_ok() == 0,
          "missing read counted as failure");
    Check(out[0] == 0xAA, "failed read does not mutate caller buffer");

    // Global bank 4 write: address 32 blocks (256 bytes), 64-byte Eeprom.
    uint8_t global_bank[64];
    for (int i = 0; i < 64; ++i) {
        global_bank[i] = static_cast<uint8_t>(0x40 + i);
    }
    Check(sssv_eeprom_write_block(32, global_bank, 64) == 0,
          "global bank write succeeds");
    Check(sssv_eeprom_store_write_ok() == 1 && sssv_eeprom_store_write_fail() == 0,
          "global bank write counted");
    uint8_t whole[512];
    Check(ReadWhole512(kTestFile, whole), "whole file is 512 bytes after write");
    bool zeros_before = true;
    for (int i = 0; i < 256; ++i) {
        if (whole[i] != 0) {
            zeros_before = false;
        }
    }
    Check(zeros_before, "missing-file write zero-fills prior region");
    Check(std::memcmp(whole + 256, global_bank, 64) == 0,
          "global bank bytes at offset 256");
    bool zeros_after = true;
    for (int i = 320; i < 512; ++i) {
        if (whole[i] != 0) {
            zeros_after = false;
        }
    }
    Check(zeros_after, "global bank write preserves zero tail");

    // Bank 0 write: address 0 blocks, 64 bytes, must preserve bank 4.
    uint8_t bank0[64];
    for (int i = 0; i < 64; ++i) {
        bank0[i] = static_cast<uint8_t>(0x80 + i);
    }
    Check(sssv_eeprom_write_block(0, bank0, 64) == 0,
          "bank 0 write succeeds");
    Check(ReadWhole512(kTestFile, whole), "file still 512 bytes after bank 0");
    Check(std::memcmp(whole, bank0, 64) == 0, "bank 0 bytes at offset 0");
    Check(std::memcmp(whole + 256, global_bank, 64) == 0,
          "bank 0 write preserves bank 4 via read-modify-write");

    // Partial read of a bank returns the exact slice and counts success.
    std::memset(out, 0, sizeof(out));
    Check(sssv_eeprom_read_block(0, out, 64) == 0, "bank 0 read succeeds");
    Check(std::memcmp(out, bank0, 64) == 0, "bank 0 read bytes exact");
    Check(sssv_eeprom_store_read_ok() == 1,
          "successful read counted");
    std::memset(out, 0, sizeof(out));
    Check(sssv_eeprom_read_block(32, out, 64) == 0, "global bank read succeeds");
    Check(std::memcmp(out, global_bank, 64) == 0, "global bank read bytes exact");

    // Bounds validation must never read/write past the 512-byte image.
    Check(sssv_eeprom_read_block(64, out, 1) == -1,
          "read past end rejected");
    Check(sssv_eeprom_read_block(0, out, 513) == -1,
          "overlong read rejected");
    Check(sssv_eeprom_read_block(60, out, 64) == -1,
          "straddling read rejected");
    Check(sssv_eeprom_write_block(64, bank0, 1) == -1,
          "write past end rejected");
    Check(sssv_eeprom_write_block(0, bank0, 513) == -1,
          "overlong write rejected");
    Check(sssv_eeprom_write_block(63, bank0, 16) == -1,
          "straddling write rejected");
    Check(sssv_eeprom_read_block(0, nullptr, 4) == -1,
          "null read buffer rejected");
    Check(sssv_eeprom_write_block(0, nullptr, 4) == -1,
          "null write buffer rejected");
    Check(sssv_eeprom_store_write_fail() == 0,
          "range rejections do not attempt file write");

    // A short existing file (interrupted prior write) must not leak its
    // partial prefix into the read-modify-write image: it behaves like a
    // missing/short file and the rest of the image is zero-filled.
    {
        const char* kShortFile = "out/native/tests/eeprom_short.sav";
        std::remove(kShortFile);
        uint8_t partial[256];
        std::memset(partial, 0xCC, sizeof(partial));
        FILE* sf = std::fopen(kShortFile, "wb");
        Check(sf != nullptr, "short-file fixture opens");
        if (sf != nullptr) {
            Check(std::fwrite(partial, 1, sizeof(partial), sf) ==
                      sizeof(partial),
                  "short-file fixture writes 256 bytes");
            std::fclose(sf);
        }
        sssv_eeprom_store_reset();
        Check(sssv_eeprom_store_set_path_for_test(kShortFile) == 0,
              "short-file path bind accepted");
        std::memset(out, 0x55, sizeof(out));
        Check(sssv_eeprom_read_block(0, out, 64) == -1,
              "short-file read returns -1");
        Check(out[0] == 0x55, "short-file failed read leaves buffer intact");
        Check(sssv_eeprom_write_block(0, bank0, 64) == 0,
              "short-file read-modify-write write succeeds");
        Check(ReadWhole512(kShortFile, whole),
              "short-file write produces full 512-byte image");
        Check(std::memcmp(whole, bank0, 64) == 0,
              "short-file new block at offset 0");
        bool short_tail_zero = true;
        for (int i = 64; i < 512; ++i) {
            if (whole[i] != 0) {
                short_tail_zero = false;
            }
        }
        Check(short_tail_zero,
              "short-file partial prefix is not preserved (zero-filled)");
        std::remove(kShortFile);
        sssv_eeprom_store_reset();
        Check(sssv_eeprom_store_set_path_for_test(kTestFile) == 0,
              "restore primary test path after short-file case");
    }

    // Full-image overwrite semantics (address 0, length 512) skip the
    // read-modify-write and replace every byte.
    uint8_t full[512];
    for (int i = 0; i < 512; ++i) {
        full[i] = static_cast<uint8_t>(i * 7 + 3);
    }
    Check(sssv_eeprom_write_block(0, full, 512) == 0,
          "full image write succeeds");
    Check(ReadWhole512(kTestFile, whole), "file readable after full write");
    Check(std::memcmp(whole, full, 512) == 0,
          "full image overwrite exact");

    // Session 57: never treat a ROM-named or oversized user file as save
    // storage.  Synthetic 8 MiB N64-header image must remain byte-identical.
    {
        const char* kRomLike = "out/native/tests/eeprom_romlike.sav";
        std::remove(kRomLike);
        const size_t kRomSize = 8u * 1024u * 1024u;
        uint8_t* rom_like = static_cast<uint8_t*>(std::malloc(kRomSize));
        Check(rom_like != nullptr, "rom-like fixture allocated");
        if (rom_like != nullptr) {
            std::memset(rom_like, 0x5A, kRomSize);
            rom_like[0] = 0x80; rom_like[1] = 0x37;
            rom_like[2] = 0x12; rom_like[3] = 0x40;
            FILE* rf = std::fopen(kRomLike, "wb");
            Check(rf != nullptr, "rom-like fixture opens");
            if (rf != nullptr) {
                Check(std::fwrite(rom_like, 1, kRomSize, rf) == kRomSize,
                      "rom-like fixture written");
                std::fclose(rf);
            }
            const uint8_t probe_byte = rom_like[100];
            sssv_eeprom_store_reset();
            Check(sssv_eeprom_store_set_path_for_test(kRomLike) == 0,
                  "rom-like path bind accepted");
            Check(sssv_eeprom_store_path_protected() == 1,
                  "rom-like path detected as protected");
            sssv_eeprom_store_reset();
            Check(sssv_eeprom_store_set_path_for_test(kRomLike) == 0,
                  "rom-like path bind accepted after reset");
            std::memset(out, 0x66, sizeof(out));
            Check(sssv_eeprom_read_block(0, out, 64) == -1,
                  "rom-like save read fails closed");
            Check(out[0] == 0x66, "rom-like save failed read leaves buffer");
            Check(sssv_eeprom_write_block(0, bank0, 64) == -1,
                  "rom-like save write fails closed");
            Check(sssv_eeprom_io_failed() == 1,
                  "rom-like save write marks io_failed");
            uint8_t check_first = 0;
            FILE* vf = std::fopen(kRomLike, "rb");
            Check(vf != nullptr, "rom-like fixture reopens");
            if (vf != nullptr) {
                Check(std::fread(&check_first, 1, 1, vf) == 1 &&
                          check_first == 0x80,
                      "rom-like save bytes unchanged prefix");
                std::fseek(vf, 100, SEEK_SET);
                Check(std::fread(&check_first, 1, 1, vf) == 1 &&
                          check_first == probe_byte,
                      "rom-like save bytes unchanged body");
                std::fclose(vf);
            }
            std::remove(kRomLike);
            std::free(rom_like);
        }
    }

    // Session 57: a 600-byte foreign file at the save path (>512 bytes) is
    // preserved untouched without an explicit ROM-path binding.
    {
        const char* kForeign = "out/native/tests/eeprom_foreign600.sav";
        std::remove(kForeign);
        uint8_t foreign[600];
        for (int i = 0; i < 600; ++i) {
            foreign[i] = static_cast<uint8_t>(i * 3 + 1);
        }
        FILE* ff = std::fopen(kForeign, "wb");
        Check(ff != nullptr, "foreign 600-byte save fixture opens");
        if (ff != nullptr) {
            Check(std::fwrite(foreign, 1, sizeof(foreign), ff) == sizeof(foreign),
                  "foreign 600-byte save fixture written");
            std::fclose(ff);
        }
        sssv_eeprom_store_reset();
        Check(sssv_eeprom_store_set_path_for_test(kForeign) == 0,
              "foreign 600-byte path bind accepted");
        Check(sssv_eeprom_store_path_protected() == 1,
              "foreign >512-byte file detected as protected");
        Check(sssv_eeprom_write_block(0, bank0, 64) == -1,
              "foreign 600-byte save write rejected");
        Check(FileEquals(kForeign, foreign, sizeof(foreign)),
              "foreign 600-byte file preserved byte-for-byte");
        std::remove(kForeign);
        sssv_eeprom_store_reset();
        Check(sssv_eeprom_store_set_path_for_test(kTestFile) == 0,
              "restore primary test path after foreign-file case");
    }

    // Explicit protected ROM path catches even non-ROM-looking filenames.
    {
        const char* kProtected = "out/native/tests/eeprom_protected.sav";
        std::remove(kProtected);
        uint8_t sentinel[64];
        std::memset(sentinel, 0xAB, sizeof(sentinel));
        FILE* pf = std::fopen(kProtected, "wb");
        Check(pf != nullptr, "protected-path fixture opens");
        if (pf != nullptr) {
            Check(std::fwrite(sentinel, 1, sizeof(sentinel), pf) == sizeof(sentinel),
                  "protected-path fixture written");
            std::fclose(pf);
        }
        sssv_eeprom_store_reset();
        Check(sssv_eeprom_store_set_path_for_test(kProtected) == 0,
              "protected-path bind accepted");
        sssv_eeprom_set_protected_rom_path(kProtected);
        Check(sssv_eeprom_store_path_protected() == 1,
              "explicit protected path detected");
        Check(sssv_eeprom_write_block(0, bank0, 64) == -1,
              "explicit protected path write rejected");
        Check(sssv_eeprom_io_failed() == 1,
              "explicit protected path marks io_failed");
        Check(FileEquals(kProtected, sentinel, sizeof(sentinel)),
              "protected fixture bytes unchanged");
        std::remove(kProtected);
        sssv_eeprom_set_protected_rom_path(nullptr);
    }

    // An unwritable path fails closed and increments the write failure count.
    sssv_eeprom_store_reset();
    Check(sssv_eeprom_store_set_path_for_test(
              "out/native/tests/no_such_dir_eeprom/eeprom.sav") == 0,
          "unwritable path accepted by test hook");
    Check(sssv_eeprom_write_block(0, bank0, 64) == -1,
          "write to missing directory fails");
    Check(sssv_eeprom_store_write_fail() == 1,
          "write failure counted");
    Check(sssv_eeprom_io_failed() == 1,
          "isolated write failure is sticky");

    std::remove(kTestFile);
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
