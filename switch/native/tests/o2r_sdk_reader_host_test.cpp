/*
 * Validates a locally generated SSSV O2R archive with the actual pinned SDK
 * archive reader (Ship::O2rArchive + Ship::Archive::Load + libzip).
 */
#include "ship/resource/archive/O2rArchive.h"
#include "ship/Context.h"
#include "ship/resource/File.h"
#include "ship/resource/ResourceManager.h"
#include "ship/resource/archive/ArchiveManager.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

/* The SDK archive reader references Context/ResourceManager helpers in
 * unrelated code paths (version file, hash lookups).  The test archive has
 * no game_version entry and resolves files by literal path, so minimal link
 * stubs suffice while Archive::Load / O2rArchive::LoadFile run for real. */
namespace Ship {
Context* Context::GetRawInstance() { return nullptr; }
std::shared_ptr<ResourceManager> Context::GetResourceManager() const { return nullptr; }
std::shared_ptr<ArchiveManager> ResourceManager::GetArchiveManager() { return nullptr; }
bool ArchiveManager::IsGameVersionValid(uint32_t) { return true; }
const std::string* ArchiveManager::HashToString(uint64_t) const { return nullptr; }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <archive.o2r> [expected_count]\n", argv[0]);
        return 2;
    }
    const int expected_count = argc >= 3 ? std::atoi(argv[2]) : 0;
    auto archive = std::make_shared<Ship::O2rArchive>(argv[1]);
    archive->Load();
    int checks = 0, failures = 0;
    auto check = [&](bool cond, const char* what) {
        ++checks;
        if (!cond) {
            ++failures;
            std::printf("FAIL: %s\n", what);
        }
    };
    check(archive->IsLoaded(), "pinned SDK O2rArchive::Load succeeds");
    check(archive->GetManifest().Name == "SSSV-NX Runtime Assets",
          "pinned SDK parses manifest name as string");
    check(archive->GetManifest().Version == "1.0",
          "pinned SDK parses manifest version string");
    auto manifest = archive->LoadFile(std::string("manifest.json"));
    check(manifest != nullptr && manifest->IsLoaded && manifest->Buffer &&
              manifest->Buffer->size() > 0,
          "pinned SDK loads manifest.json through libzip");
    auto listing = archive->ListFiles();
    check(listing != nullptr && listing->size() > 3000,
          "pinned SDK indexes all archive entries");
    if (expected_count > 0) {
        check(listing != nullptr &&
                  listing->size() == static_cast<size_t>(expected_count),
              "pinned SDK indexed expected entry count");
    }
    /* Read-only open of a missing archive must fail without creating a file. */
    {
        const std::string missing = std::string(argv[1]) + ".missing-readonly.o2r";
        std::error_code ec;
        std::filesystem::remove(missing, ec);
        auto missingArchive = std::make_shared<Ship::O2rArchive>(missing);
        missingArchive->Load();
        check(!missingArchive->IsLoaded(),
              "missing archive does not load");
        check(!std::filesystem::exists(missing),
              "read-only open of missing archive creates no file");
    }
    /* Bulk WriteFiles single transaction readback on a disposable copy. */
    {
        const std::string copyPath = std::string(argv[1]) + ".write-copy.o2r";
        std::error_code ec;
        std::filesystem::remove(copyPath, ec);
        std::filesystem::copy_file(argv[1], copyPath, ec);
        check(!ec, "test archive copied for write check");
        if (!ec) {
            auto writable = std::make_shared<Ship::O2rArchive>(copyPath);
            writable->Load();
            const std::vector<uint8_t> payload = { 1, 2, 3, 4, 5 };
            std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
            files.emplace_back("probe/write_test.bin", payload);
            files.emplace_back("probe/write_test2.bin", payload);
            check(writable->WriteFiles(files),
                  "O2rArchive WriteFiles bulk transaction succeeds");
            auto readBack = writable->LoadFile(std::string("probe/write_test.bin"));
            check(readBack != nullptr && readBack->IsLoaded && readBack->Buffer &&
                      readBack->Buffer->size() == payload.size(),
                  "written entry readable after reopen");
            writable->Close();
            std::filesystem::remove(copyPath, ec);
        }
    }
    std::printf("RESULT: %s checks=%d failures=%d entries=%zu name=%s version=%s\n",
                failures == 0 ? "PASS" : "FAIL", checks, failures,
                listing ? listing->size() : 0, archive->GetManifest().Name.c_str(),
                archive->GetManifest().Version.c_str());
    return failures == 0 ? 0 : 1;
}
