// SSSVRecomp-NX 2026-12-12 (M04 performance recovery) - host fixture for the
// isolated save folder fail-closed path (R33).
//
// Proves name validation and that PrepareIsolatedSaveFolder refuses a path it
// cannot use instead of letting gameplay continue on an invalid destination.
// The console-side failure injection (read-only SD folder) remains a hardware
// check.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "../../switch/game/src/save_path.h"

namespace {
    int g_checks = 0;
    int g_failures = 0;

    void Check(const char* name, bool condition, const std::string& detail = {}) {
        g_checks++;
        if (condition) {
            std::printf("[PASS] %s\n", name);
        }
        else {
            g_failures++;
            std::printf("[FAIL] %s %s\n", name, detail.c_str());
        }
    }

    std::string Detail(sssvnx::SaveFolderResult result, const std::error_code& ec) {
        return std::string("result=") + sssvnx::SaveFolderResultName(result) +
               " ec=" + std::to_string(ec.value());
    }
}

int main() {
    using sssvnx::PrepareIsolatedSaveFolder;
    using sssvnx::SaveFolderResult;

    Check("name-accepted", sssvnx::IsValidSaveFolderName("m04-perf-20261212"));
    Check("name-dot-accepted", sssvnx::IsValidSaveFolderName("a.b_c-d"));
    Check("name-empty-rejected", !sssvnx::IsValidSaveFolderName(""));
    Check("name-dot-rejected", !sssvnx::IsValidSaveFolderName("."));
    Check("name-dotdot-rejected", !sssvnx::IsValidSaveFolderName(".."));
    Check("name-slash-rejected", !sssvnx::IsValidSaveFolderName("a/b"));
    Check("name-backslash-rejected", !sssvnx::IsValidSaveFolderName("a\\b"));
    Check("name-space-rejected", !sssvnx::IsValidSaveFolderName("a b"));
    Check("name-65-rejected", !sssvnx::IsValidSaveFolderName(std::string(65, 'a')));
    Check("name-64-accepted", sssvnx::IsValidSaveFolderName(std::string(64, 'a')));

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "sssvnx-save-path-test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);

    // Fresh folder is created and proven writable.
    {
        std::filesystem::path out;
        ec.clear();
        const auto result = PrepareIsolatedSaveFolder(root, "fresh", out, ec);
        Check("fresh-ok", result == SaveFolderResult::Ok, Detail(result, ec));
        Check("fresh-path", out == root / "saves" / "fresh");
        Check("fresh-exists", std::filesystem::is_directory(out));
        Check("fresh-probe-cleaned", !std::filesystem::exists(out / ".sssvnx-write-probe"));
    }

    // A file where the folder must be is refused, not accepted.
    {
        std::filesystem::create_directories(root / "saves", ec);
        std::ofstream file(root / "saves" / "occupied", std::ios::binary);
        file << "not a directory";
        file.close();

        std::filesystem::path out;
        ec.clear();
        const auto result = PrepareIsolatedSaveFolder(root, "occupied", out, ec);
        Check("occupied-refused",
              result == SaveFolderResult::CreateFailed ||
              result == SaveFolderResult::NotDirectory,
              Detail(result, ec));
        Check("occupied-path-cleared", out.empty());
    }

    // An invalid name never creates anything.
    {
        std::filesystem::path out;
        ec.clear();
        const auto result = PrepareIsolatedSaveFolder(root, "../escape", out, ec);
        Check("invalid-name-refused", result == SaveFolderResult::InvalidName,
              Detail(result, ec));
        Check("invalid-name-path-cleared", out.empty());
    }

    // A missing parent is created recursively (saves/<name>), not treated as an
    // error, and the returned path is the exact requested leaf.
    {
        std::filesystem::remove_all(root / "saves", ec);
        std::filesystem::path out;
        ec.clear();
        const auto result = PrepareIsolatedSaveFolder(root, "nested", out, ec);
        Check("nested-ok", result == SaveFolderResult::Ok, Detail(result, ec));
        Check("nested-path", out == root / "saves" / "nested");
    }

    std::filesystem::remove_all(root, ec);
    std::printf("M04-SAVE-PATH: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
