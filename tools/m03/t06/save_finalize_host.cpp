// SSSVRecomp-NX 2026-12-12 (M03-T06 persistence consolidation).
//
// Deterministic host-side fixture for the __SWITCH__ branch of
// recomp::finalize_output_file_with_backup(). It compiles the actual patched
// N64ModernRuntime files.cpp, not a copy, and exercises the normal rotation,
// short-temp rejection and the "primary absent, backup is the last known good
// generation" case. This proves the helper logic only; Horizon rename/remove
// behaviour is verified on hardware by --save-diag.
//
// Build (MSVC x64; any C++20 host compiler with std::filesystem works):
//   cl /nologo /EHsc /std:c++20 /D__SWITCH__ /I<runtime>/librecomp/include \
//      /I<runtime>/librecomp/include/librecomp /I<runtime>/librecomp/src \
//      tools/m03/t06/save_finalize_host.cpp \
//      <runtime>/librecomp/src/files.cpp
// The exact local build command is out/m03-t06/save-fixture/build.cmd.
//
// Exit code 0 = all checks PASS.

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "librecomp/files.hpp"

namespace {
    constexpr std::size_t kSize = 0x200;
    int g_checks = 0;
    int g_failures = 0;

    void check(const char* name, bool ok) {
        g_checks++;
        if (!ok) {
            g_failures++;
        }
        std::cout << (ok ? "PASS " : "FAIL ") << name << "\n";
    }

    std::vector<uint8_t> payload(uint8_t tag) {
        std::vector<uint8_t> data(kSize, 0);
        const char magic[] = "SSSVNX-HOST-SAVE-";
        std::copy(magic, magic + sizeof(magic) - 1, data.begin());
        data[sizeof(magic) - 1] = tag;
        for (std::size_t i = sizeof(magic); i < data.size(); i++) {
            data[i] = static_cast<uint8_t>((i * 29u + tag * 13u) & 0xFFu);
        }
        return data;
    }

    bool read_file(const std::filesystem::path& path, std::vector<uint8_t>& out) {
        std::ifstream file{path, std::ios::binary};
        if (!file.good()) {
            return false;
        }
        out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return !file.bad();
    }

    bool file_equals(const std::filesystem::path& path, const std::vector<uint8_t>& expected) {
        std::vector<uint8_t> actual;
        return read_file(path, actual) && actual == expected;
    }

    std::uintmax_t host_file_size(const std::filesystem::path& path) {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        return ec ? std::uintmax_t(-1) : size;
    }

    bool write_temp(const std::filesystem::path& path, const std::vector<uint8_t>& data,
                    std::size_t count) {
        std::ofstream file = recomp::open_output_file_with_backup(path, std::ios::binary);
        if (!file.good()) {
            return false;
        }
        file.write(reinterpret_cast<const char*>(data.data()),
                   static_cast<std::streamsize>(std::min(count, data.size())));
        file.close();
        return !file.fail();
    }
}

int main() {
    const auto dir = std::filesystem::temp_directory_path() /
        ("sssvnx-save-finalize-host-" + std::to_string(std::int64_t(std::time(nullptr))));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        std::cout << "FAIL setup " << ec.message() << "\n";
        return 1;
    }

    const auto primary = dir / "save.bin";
    const auto backup = dir / "save.bin.bak";
    const auto temp = dir / "save.bin.temp";
    const auto a = payload('A');
    const auto b = payload('B');
    const auto c = payload('C');

    // A: first save.
    check("first-temp-written", write_temp(primary, a, a.size()));
    check("first-finalize", recomp::finalize_output_file_with_backup(primary, kSize));
    check("first-primary-contents", file_equals(primary, a));
    check("first-no-backup", !std::filesystem::exists(backup));

    // B: replacement rotates A to the backup.
    check("replacement-temp-written", write_temp(primary, b, b.size()));
    check("replacement-finalize", recomp::finalize_output_file_with_backup(primary, kSize));
    check("replacement-primary-contents", file_equals(primary, b));
    check("replacement-backup-contents", file_equals(backup, a));
    check("replacement-no-temp", !std::filesystem::exists(temp));

    // C: a further replacement must remove the existing backup before the
    // primary -> backup rename (the Horizon path cannot replace a destination).
    check("rotation-temp-written", write_temp(primary, c, c.size()));
    check("rotation-finalize", recomp::finalize_output_file_with_backup(primary, kSize));
    check("rotation-primary-contents", file_equals(primary, c));
    check("rotation-backup-contents", file_equals(backup, b));
    check("rotation-no-temp", !std::filesystem::exists(temp));

    // D: a short temporary file is rejected before the primary is touched.
    check("short-temp-written", write_temp(primary, c, 100));
    check("short-finalize-rejected", !recomp::finalize_output_file_with_backup(primary, kSize));
    check("short-primary-preserved", file_equals(primary, c));
    check("short-temp-preserved", host_file_size(temp) == 100);

    // E: a truncated primary must not replace the valid backup. The invalid
    // primary is removed, the backup stays, and the complete temp is promoted.
    {
        std::ofstream truncate_primary{primary, std::ios::binary | std::ios::trunc};
    }
    check("invalid-primary-setup", host_file_size(primary) == 0);
    check("invalid-primary-temp-written", write_temp(primary, payload('D'), kSize));
    check("invalid-primary-finalize", recomp::finalize_output_file_with_backup(primary, kSize));
    check("invalid-primary-primary-contents", file_equals(primary, payload('D')));
    check("invalid-primary-backup-preserved", file_equals(backup, b));

    // F: primary absent while the backup is the last known good generation.
    // The finalize must not delete that backup before promoting the new temp.
    std::filesystem::remove(primary, ec);
    check("absent-primary-setup", !std::filesystem::exists(primary));
    check("absent-primary-backup-present", file_equals(backup, b));
    check("absent-primary-temp-written", write_temp(primary, payload('E'), kSize));
    check("absent-primary-finalize", recomp::finalize_output_file_with_backup(primary, kSize));
    check("absent-primary-primary-contents", file_equals(primary, payload('E')));
    check("absent-primary-backup-preserved", file_equals(backup, b));

    // G: a missing temporary file fails without changing either generation.
    check("missing-temp-rejected", !recomp::finalize_output_file_with_backup(primary, kSize));
    check("missing-temp-primary-preserved", file_equals(primary, payload('E')));
    check("missing-temp-backup-preserved", file_equals(backup, b));

    std::cout << "HOST_SAVE_FIXTURE: " << (g_failures == 0 ? "PASS" : "FAIL")
              << " checks=" << g_checks << " failures=" << g_failures << "\n";
    return g_failures == 0 ? 0 : 1;
}
