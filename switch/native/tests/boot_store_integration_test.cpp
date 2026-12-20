/*
 * Composition proof: the real portable direct-FS store
 * (platform_diag_store.c) driving the boot-stage trace and startup diagnostic
 * channels against a fake Horizon filesystem.
 */

#include "../src/boot_diag.h"
#include "../src/platform_diag_store.h"
#include "../src/startup_diag.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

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

struct FakeFile {
    bool exists = false;
    bool open = false;
    uint32_t mode = 0;
    std::string content;
    int64_t create_size = -1;
};

struct WriteLog {
    std::string path;
    int64_t offset = 0;
    size_t length = 0;
    uint32_t option = 0;
};

struct FakeFs {
    std::map<std::string, FakeFile> files;
    std::vector<WriteLog> writes;
    int fs_open_calls = 0;
    int fs_close_calls = 0;
    int file_open_calls = 0;
    int file_close_calls = 0;
    int flush_calls = 0;
    int delete_calls = 0;
    int create_calls = 0;
    int fail_after_fs_opens = -1;  // fail open_sd_fs when fs_open_calls == N
    uint32_t fail_fs_open_rc = 0;
    uint32_t fail_write_rc = 0;
    uint32_t fail_flush_rc = 0;
};

FakeFs g_fs;

SssvDiagFsResult FsOpen(void*, SssvDiagFsFileSystem* out) {
    const int call = g_fs.fs_open_calls++;
    if (g_fs.fail_after_fs_opens >= 0 && call == g_fs.fail_after_fs_opens) {
        return g_fs.fail_fs_open_rc;
    }
    out->opaque = 1;
    return 0;
}

void FsClose(void*, SssvDiagFsFileSystem*) {
    ++g_fs.fs_close_calls;
}

SssvDiagFsResult DeleteFile(void*, SssvDiagFsFileSystem*, const char* path) {
    ++g_fs.delete_calls;
    if (path == nullptr) return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
    auto it = g_fs.files.find(path);
    if (it == g_fs.files.end() || !it->second.exists) {
        return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    }
    g_fs.files.erase(it);
    return 0;
}

SssvDiagFsResult CreateFile(void*, SssvDiagFsFileSystem*, const char* path,
                            int64_t size, uint32_t) {
    ++g_fs.create_calls;
    if (path == nullptr) return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
    FakeFile& f = g_fs.files[path];
    if (f.exists) return 0x402u;
    f.exists = true;
    f.create_size = size;
    f.content.assign((size_t)(size > 0 ? size : 0), '\0');
    return 0;
}

SssvDiagFsResult OpenFile(void*, SssvDiagFsFileSystem*, const char* path,
                          uint32_t mode, SssvDiagFsFile* out) {
    ++g_fs.file_open_calls;
    auto it = g_fs.files.find(path ? path : "");
    if (it == g_fs.files.end() || !it->second.exists) {
        return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    }
    it->second.open = true;
    it->second.mode = mode;
    out->opaque = reinterpret_cast<uintptr_t>(&it->second);
    return 0;
}

SssvDiagFsResult WriteFile(void*, SssvDiagFsFile* file, int64_t offset,
                           const void* bytes, uint64_t length, uint32_t option) {
    FakeFile* f = reinterpret_cast<FakeFile*>(file->opaque);
    if (f == nullptr || !f->open) return SSSV_DIAG_FS_RESULT_LOCAL_STATE;
    g_fs.writes.push_back({"", offset, (size_t)length, option});
    if (g_fs.fail_write_rc) return g_fs.fail_write_rc;
    if ((f->mode & SSSV_DIAG_FS_MODE_WRITE) == 0) return 0x2EE202u;
    const uint64_t end = (uint64_t)offset + length;
    if (end > f->content.size() && (f->mode & SSSV_DIAG_FS_MODE_APPEND) == 0) {
        return SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND;
    }
    if (end > f->content.size()) f->content.resize((size_t)end, '\0');
    std::memcpy(&f->content[(size_t)offset], bytes, (size_t)length);
    return 0;
}

SssvDiagFsResult FlushFile(void*, SssvDiagFsFile* file) {
    ++g_fs.flush_calls;
    FakeFile* f = reinterpret_cast<FakeFile*>(file->opaque);
    if (f == nullptr || !f->open) return SSSV_DIAG_FS_RESULT_LOCAL_STATE;
    return g_fs.fail_flush_rc;
}

SssvDiagFsResult GetSize(void*, SssvDiagFsFile* file, int64_t* out) {
    FakeFile* f = reinterpret_cast<FakeFile*>(file->opaque);
    if (f == nullptr || !f->open || out == nullptr) return SSSV_DIAG_FS_RESULT_LOCAL_STATE;
    *out = (int64_t)f->content.size();
    return 0;
}

void CloseFile(void*, SssvDiagFsFile* file) {
    ++g_fs.file_close_calls;
    FakeFile* f = reinterpret_cast<FakeFile*>(file->opaque);
    if (f != nullptr) f->open = false;
}

static SssvDiagFsResult NoReadPrefix(void*, SssvDiagFsFileSystem*,
                                     const char*, void*, size_t, uint64_t* out) {
    if (out != nullptr) *out = 0;
    return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
}

const SssvDiagFsOps kOps = {
    nullptr, FsOpen, FsClose, DeleteFile, CreateFile, OpenFile, WriteFile,
    FlushFile, GetSize, CloseFile, NoReadPrefix,
};

SssvDiagStore g_boot_store;
SssvDiagStore g_diag_store;
uint64_t g_tick = 0;

uint64_t Tick(void*) { return ++g_tick; }

int64_t BootOpen(void* user, const char* path, int truncate_existing) {
    if (user != &g_boot_store || std::strcmp(path, SSSV_BOOT_DIAG_PATH) != 0) {
        return SSSV_BOOT_LOCAL_INVALID;
    }
    return (int64_t)sssv_diag_store_open(&g_boot_store, truncate_existing);
}

int64_t BootWrite(void* user, const char* bytes, size_t len) {
    if (user != &g_boot_store) return SSSV_BOOT_LOCAL_INVALID;
    return (int64_t)sssv_diag_store_write(&g_boot_store, bytes, len);
}

void BootClose(void* user) {
    if (user == &g_boot_store) sssv_diag_store_close(&g_boot_store);
}

const SssvBootSink kBootSink = { &g_boot_store, BootOpen, BootWrite, BootClose };

int DiagOpen(void* user, const char* path, int truncate_existing) {
    if (user != &g_diag_store ||
        std::strcmp(path, "/switch/sssv-game/native-diag.log") != 0) {
        return -1;
    }
    SssvDiagFsObserver no_observer = { nullptr, nullptr };
    sssv_diag_store_init(&g_diag_store, &kOps, path, &no_observer);
    return sssv_diag_store_open(&g_diag_store, truncate_existing) == 0u ? 0 : -1;
}

int DiagWrite(void* user, const char* bytes, size_t len) {
    if (user != &g_diag_store) return -1;
    return sssv_diag_store_write(&g_diag_store, bytes, len) == 0u ? 0 : -1;
}

void DiagClose(void* user) {
    if (user == &g_diag_store) sssv_diag_store_close(&g_diag_store);
}

const SssvDiagSink kDiagSink = { &g_diag_store, DiagOpen, DiagWrite, DiagClose, nullptr };

void Reset() {
    sssv_boot_diag_shutdown();
    sssv_diag_shutdown();
    g_fs = FakeFs{};
    g_tick = 0;
    SssvDiagFsObserver no_observer = { nullptr, nullptr };
    sssv_diag_store_init(&g_boot_store, &kOps, SSSV_BOOT_DIAG_PATH, &no_observer);
    sssv_diag_store_init(&g_diag_store, &kOps, "/switch/sssv-game/native-diag.log", &no_observer);
}

SssvBootInfo BootInfo(const char* run = "run-boot-store") {
    SssvBootInfo info;
    info.path = SSSV_BOOT_DIAG_PATH;
    info.build_id = "m04a-bootdiag-test";
    info.run_id = run;
    info.tick = Tick;
    info.tick_user = nullptr;
    return info;
}

bool Contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

int main() {
    // 1. Early boot sink created through the actual store decision logic:
    //    zero-length create, Write|Append mode 6, header + buffered events.
    {
        Reset();
        SssvBootInfo info = BootInfo();
        Check(sssv_boot_diag_init(&info) == 0, "boot diag init");
        sssv_boot_diag_record(SSSV_BOOT_APPINIT_ENTER, 0, 0);
        sssv_boot_diag_record(SSSV_BOOT_SM_INIT_ENTER, 0, 0);
        Check(sssv_boot_diag_attach(&kBootSink, 0) == 0, "boot attach via store");
        auto it = g_fs.files.find(SSSV_BOOT_DIAG_PATH);
        Check(it != g_fs.files.end() && it->second.exists, "boot file created on fake SD");
        Check(it != g_fs.files.end() && it->second.create_size == 0,
              "boot file created zero-length");
        Check(g_boot_store.open_mode == (SSSV_DIAG_FS_MODE_WRITE | SSSV_DIAG_FS_MODE_APPEND),
              "boot store opened with Write|Append");
        Check(it != g_fs.files.end() && it->second.mode == 6,
              "fake FS received open mode 6 for boot file");
        Check(it != g_fs.files.end() &&
                  Contains(it->second.content, "SSSV-BOOT-DIAG v1\nBUILD=m04a-bootdiag-test\n"),
              "boot header written through store");
        Check(it != g_fs.files.end() &&
                  Contains(it->second.content, "APPINIT_ENTER value=0 extra=0 tick=1 buffered=1\n"),
              "buffered pre-sink event written retrospectively");
        Check(it != g_fs.files.end() &&
                  Contains(it->second.content, "EARLY_TRACE_READY"),
              "early trace ready persisted");
        Check(!g_fs.writes.empty() && g_fs.writes[0].offset == 0 &&
                  g_fs.writes[0].option == SSSV_DIAG_FS_WRITE_OPTION_FLUSH,
              "first boot write extends zero-length file with Flush option");
        const size_t header_len = g_fs.writes.empty() ? 0 : g_fs.writes[0].length;
        Check(g_fs.writes.size() >= 2 && g_fs.writes[1].offset == (int64_t)header_len,
              "second boot write begins at exact header end offset");
        Check(Contains(it->second.content, "BOOT_SINK_OPEN_RETURN value=0 extra=0"),
              "sink-open return persisted live");
        const size_t boot_size = it->second.content.size();

        // 2. Later native startup diagnostic on a distinct path/store cannot
        //    truncate or disable the boot channel.
        SssvDiagInfo diag_info = {
            "/switch/sssv-game/native-diag.log", "m04a-bootdiag-test", "run-boot-store"
        };
        Check(sssv_diag_init(&kDiagSink, &diag_info) == SSSV_DIAG_OK,
              "native startup diag opens through second store");
        Check(g_diag_store.open_mode == (SSSV_DIAG_FS_MODE_WRITE | SSSV_DIAG_FS_MODE_APPEND),
              "native diag store also uses Write|Append");
        Check(g_fs.fs_open_calls == 2, "two independent FsFileSystem handles acquired");
        auto boot_after = g_fs.files.find(SSSV_BOOT_DIAG_PATH);
        Check(boot_after != g_fs.files.end() && boot_after->second.content.size() == boot_size,
              "native diag init did not truncate or alter boot log");
        auto diag_it = g_fs.files.find("/switch/sssv-game/native-diag.log");
        Check(diag_it != g_fs.files.end() &&
                  Contains(diag_it->second.content, "SSSV-DIAG v1\n"),
              "native diag header written");
        sssv_boot_diag_record(SSSV_BOOT_USER_APP_INIT_ENTER, 0, 0);
        Check(Contains(g_fs.files[SSSV_BOOT_DIAG_PATH].content,
                       "USER_APP_INIT_ENTER value=0 extra=0"),
              "boot channel still writable after native diag init");
        sssv_diag_shutdown();
        Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
              "native diag shutdown closes only its own file/fs handles");
        sssv_boot_diag_record(SSSV_BOOT_USER_APP_INIT_RETURN, 0, 0);
        Check(Contains(g_fs.files[SSSV_BOOT_DIAG_PATH].content,
                       "USER_APP_INIT_RETURN value=0 extra=0"),
              "boot channel remains open after native diag shutdown");
        sssv_boot_diag_close();
        Check(g_fs.file_close_calls == 2 && g_fs.fs_close_calls == 2,
              "boot close releases the remaining owned handles once");
        Check(g_fs.flush_calls == 2, "each channel flushed once on close");
    }

    // 3. Create-success followed by header-extension failure leaves a
    //    zero-length file; raw 0x307202 is retained in memory/status.
    {
        Reset();
        SssvBootInfo info = BootInfo("run-write-fail");
        Check(sssv_boot_diag_init(&info) == 0, "init for header failure");
        g_fs.fail_write_rc = SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND;
        Check(sssv_boot_diag_attach(&kBootSink, 0) ==
                  SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND,
              "store write failure raw 0x307202 returned from attach");
        auto it = g_fs.files.find(SSSV_BOOT_DIAG_PATH);
        Check(it != g_fs.files.end() && it->second.exists && it->second.content.empty(),
              "create succeeded then failed header write leaves zero-length file");
        Check(sssv_boot_diag_last_error() == SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND,
              "raw extension failure retained in boot diag state");
        Check(sssv_boot_diag_failed() == 1 &&
                  std::strcmp(sssv_boot_diag_status_reason(), "header-write-failed") == 0,
              "boot diag reports header-write-failed");
        Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
              "failed header path closes store handles once");
    }

    // 4. Early failure to acquire the FS handle is buffered; late retry via
    //    the same store succeeds and preserves raw failure ordering.
    {
        Reset();
        SssvBootInfo info = BootInfo("run-late-retry");
        Check(sssv_boot_diag_init(&info) == 0, "init for late retry");
        sssv_boot_diag_record(SSSV_BOOT_APPINIT_ENTER, 0, 0);
        g_fs.fail_after_fs_opens = 0;
        g_fs.fail_fs_open_rc = 0x2A1E02u;
        Check(sssv_boot_diag_attach(&kBootSink, 0) == 0x2A1E02,
              "early FS-handle failure raw Result returned");
        Check(g_fs.files.empty(), "no file created when FS handle acquisition fails");
        Check(sssv_boot_diag_failed() == 1 && sssv_boot_diag_pending_count() == 2,
              "early failure buffered with earlier event");
        g_fs.fail_after_fs_opens = -1;
        Check(sssv_boot_diag_attach(&kBootSink, 1) == 0,
              "late retry succeeds with the same store");
        auto it = g_fs.files.find(SSSV_BOOT_DIAG_PATH);
        Check(it != g_fs.files.end() &&
                  Contains(it->second.content,
                           ("BOOT_SINK_OPEN_RETURN value=" + std::to_string(0x2A1E02u) +
                            " extra=0").c_str()),
              "buffered raw early open failure persisted in boot log");
        Check(it != g_fs.files.end() &&
                  Contains(it->second.content, "BOOT_SINK_OPEN_RETURN value=0 extra=1"),
              "late success persisted with late marker");
        Check(it != g_fs.files.end() &&
                  Contains(it->second.content, "EARLY_TRACE_READY value=0 extra=1"),
              "late ready persisted with late marker");
        sssv_boot_diag_close();
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
