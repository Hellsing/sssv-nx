// SSSVRecomp-NX 2026-12-12 (M04 performance recovery) - isolated save folder.
//
// `--save-folder` switches the Runtime save path before the game's first EEPROM
// read. R33: the previous implementation logged a directory-creation failure
// and still called change_save_file, which could leave the session writing to
// an invalid destination (and zero-filling the in-memory save). This helper is
// fail-closed: the caller must not enter gameplay unless it returns Ok.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace sssvnx {
    enum class SaveFolderResult {
        Ok,
        InvalidName,
        CreateFailed,
        NotDirectory,
        NotWritable,
    };

    // [A-Za-z0-9._-]{1,64}, excluding "." and "..".
    bool IsValidSaveFolderName(std::string_view name);

    // Creates <configPath>/saves/<name> and proves it is a writable directory.
    // On failure `out_path` is cleared and `out_ec` carries the OS error when
    // one exists. Never falls back to another folder.
    SaveFolderResult PrepareIsolatedSaveFolder(const std::filesystem::path &configPath,
                                               std::string_view name,
                                               std::filesystem::path &out_path,
                                               std::error_code &out_ec);

    const char *SaveFolderResultName(SaveFolderResult result);
}
