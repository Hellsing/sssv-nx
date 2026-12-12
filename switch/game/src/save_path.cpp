// SSSVRecomp-NX 2026-12-12 (M04 performance recovery) - isolated save folder.

#include "save_path.h"

#include <fstream>

namespace sssvnx {
    bool IsValidSaveFolderName(std::string_view name) {
        if (name.empty() || name.size() > 64) {
            return false;
        }
        if (name == "." || name == "..") {
            return false;
        }
        for (char c : name) {
            const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || (c == '.') || (c == '_') || (c == '-');
            if (!ok) {
                return false;
            }
        }
        return true;
    }

    SaveFolderResult PrepareIsolatedSaveFolder(const std::filesystem::path &configPath,
                                               std::string_view name,
                                               std::filesystem::path &out_path,
                                               std::error_code &out_ec) {
        out_path.clear();
        out_ec.clear();

        if (!IsValidSaveFolderName(name)) {
            return SaveFolderResult::InvalidName;
        }

        const std::u8string name_u8(name.begin(), name.end());
        const std::filesystem::path folder =
            configPath / "saves" / std::filesystem::path(name_u8);

        std::filesystem::create_directories(folder, out_ec);
        if (out_ec) {
            return SaveFolderResult::CreateFailed;
        }

        std::error_code dir_ec;
        if (!std::filesystem::is_directory(folder, dir_ec) || dir_ec) {
            out_ec = dir_ec;
            return SaveFolderResult::NotDirectory;
        }

        // Accepted residual (security review F3, 2026-12-12): is_directory
        // follows symlinks. Horizon's fs service exposes no symlink creation
        // and FAT stores none, the configured root is fixed, and the folder
        // name rejects separators/`.`/`..`; there is no attacker-controlled
        // writer on target. A host fixture with symlinks is out of scope.

        // A directory that exists is not necessarily writable (read-only mount,
        // full card, path replaced by a file). Prove it with a probe before the
        // Runtime is allowed to point at it. Check close() as well: a delayed
        // ENOSPC can surface only when the stream is closed.
        const std::filesystem::path probe = folder / ".sssvnx-write-probe";
        {
            std::ofstream file(probe, std::ios::binary | std::ios::trunc);
            if (!file.good()) {
                return SaveFolderResult::NotWritable;
            }
            file.put('x');
            file.flush();
            file.close();
            if (!file.good()) {
                std::error_code ignored;
                std::filesystem::remove(probe, ignored);
                out_ec = std::make_error_code(std::errc::io_error);
                return SaveFolderResult::NotWritable;
            }
        }

        std::error_code remove_ec;
        std::filesystem::remove(probe, remove_ec);
        if (remove_ec) {
            out_ec = remove_ec;
            return SaveFolderResult::NotWritable;
        }

        out_path = folder;
        return SaveFolderResult::Ok;
    }

    const char *SaveFolderResultName(SaveFolderResult result) {
        switch (result) {
            case SaveFolderResult::Ok: return "ok";
            case SaveFolderResult::InvalidName: return "invalid-name";
            case SaveFolderResult::CreateFailed: return "create-failed";
            case SaveFolderResult::NotDirectory: return "not-a-directory";
            case SaveFolderResult::NotWritable: return "not-writable";
        }
        return "unknown";
    }
}
