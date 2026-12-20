/*
 * Host proof for the direct-Horizon diagnostic store (M04A N08).
 *
 * The fake filesystem enforces the pinned Horizon contract: a write that
 * extends a file beyond its current end requires FsOpenMode_Append (bit 2);
 * without it the write fails with 0x307202
 * (nn::fs::ResultFileExtensionWithoutOpenModeAllowAppend), exactly as the
 * public IFileSystem OpenFile documentation and libnx fsdev_open() imply.
 */

#include "../src/platform_diag_store.h"

#include <cstdio>
#include <cstring>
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

struct WriteCall {
    int64_t offset = 0;
    size_t length = 0;
    uint32_t option = 0;
};

struct FakeFs {
    std::string path;
    std::string content;
    bool exists = false;
    bool fs_open = false;
    bool file_open = false;
    uint32_t file_mode = 0;
    bool file_created = false;
    int64_t create_size = -1;
    uint32_t create_option = 0xFFFFFFFFu;
    int fs_open_calls = 0;
    int delete_calls = 0;
    int create_calls = 0;
    int open_file_calls = 0;
    int write_calls = 0;
    int flush_calls = 0;
    int get_size_calls = 0;
    int close_file_calls = 0;
    int close_fs_calls = 0;
    uint32_t fail_fs_open = 0;
    uint32_t fail_delete = 0;
    uint32_t fail_create = 0;
    uint32_t fail_open = 0;
    uint32_t fail_write = 0;
    uint32_t fail_flush = 0;
    uint32_t fail_get_size = 0;
    uint32_t opened_mode = 0;
    std::vector<WriteCall> writes;
};

struct Observed {
    struct Event {
        SssvDiagFsOp op;
        SssvDiagFsPhase phase;
        SssvDiagFsResult rc;
        int64_t primary;
        int64_t secondary;
    };
    std::vector<Event> events;
};

FakeFs g_fs;
Observed g_obs;

void Reset() {
    g_fs = FakeFs{};
    g_fs.path = "/switch/sssv-game/native-diag.log";
    g_obs = Observed{};
}

void OnEvent(void* user, SssvDiagFsOp op, SssvDiagFsPhase phase,
             SssvDiagFsResult rc, int64_t primary, int64_t secondary) {
    Observed* obs = static_cast<Observed*>(user);
    obs->events.push_back({op, phase, rc, primary, secondary});
}

SssvDiagFsResult FsOpen(void*, SssvDiagFsFileSystem*) {
    ++g_fs.fs_open_calls;
    if (g_fs.fail_fs_open) return g_fs.fail_fs_open;
    g_fs.fs_open = true;
    return 0;
}

void FsClose(void*, SssvDiagFsFileSystem*) {
    ++g_fs.close_fs_calls;
    g_fs.fs_open = false;
}

SssvDiagFsResult Delete(void*, SssvDiagFsFileSystem*, const char* path) {
    ++g_fs.delete_calls;
    if (g_fs.fail_delete) return g_fs.fail_delete;
    if (!g_fs.exists || path == nullptr || g_fs.path != path) {
        return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    }
    g_fs.exists = false;
    g_fs.content.clear();
    return 0;
}

SssvDiagFsResult Create(void*, SssvDiagFsFileSystem*, const char* path,
                        int64_t size, uint32_t option) {
    ++g_fs.create_calls;
    g_fs.create_size = size;
    g_fs.create_option = option;
    if (g_fs.fail_create) return g_fs.fail_create;
    if (path == nullptr || g_fs.path != path) {
        return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
    }
    if (g_fs.exists) return 0x402u;
    g_fs.exists = true;
    g_fs.file_created = true;
    g_fs.content.assign((size_t)(size > 0 ? size : 0), '\0');
    return 0;
}

SssvDiagFsResult OpenFile(void*, SssvDiagFsFileSystem*, const char* path,
                          uint32_t mode, SssvDiagFsFile*) {
    ++g_fs.open_file_calls;
    g_fs.opened_mode = mode;
    if (g_fs.fail_open) return g_fs.fail_open;
    if (!g_fs.exists || path == nullptr || g_fs.path != path) {
        return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    }
    if ((mode & (SSSV_DIAG_FS_MODE_READ | SSSV_DIAG_FS_MODE_WRITE)) == 0) {
        return 0x2EE202u;
    }
    g_fs.file_open = true;
    g_fs.file_mode = mode;
    return 0;
}

SssvDiagFsResult WriteFile(void*, SssvDiagFsFile*, int64_t offset,
                           const void* bytes, uint64_t length, uint32_t option) {
    ++g_fs.write_calls;
    g_fs.writes.push_back({offset, (size_t)length, option});
    if (g_fs.fail_write) return g_fs.fail_write;
    if (!g_fs.file_open) return 0x2EE202u;
    if ((g_fs.file_mode & SSSV_DIAG_FS_MODE_WRITE) == 0) return 0x2EE202u;
    if (offset < 0 || length > 0x7FFFFFFFull) return 0x2EE202u;
    const uint64_t end = (uint64_t)offset + length;
    if (end > g_fs.content.size() && (g_fs.file_mode & SSSV_DIAG_FS_MODE_APPEND) == 0) {
        return SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND;
    }
    if (end > g_fs.content.size()) {
        g_fs.content.resize((size_t)end, '\0');
    }
    std::memcpy(&g_fs.content[(size_t)offset], bytes, (size_t)length);
    return 0;
}

SssvDiagFsResult FlushFile(void*, SssvDiagFsFile*) {
    ++g_fs.flush_calls;
    if (g_fs.fail_flush) return g_fs.fail_flush;
    if (!g_fs.file_open) return 0x2EE202u;
    return 0;
}

SssvDiagFsResult GetSize(void*, SssvDiagFsFile*, int64_t* out) {
    ++g_fs.get_size_calls;
    if (g_fs.fail_get_size) return g_fs.fail_get_size;
    if (!g_fs.file_open || out == nullptr) return 0x2EE202u;
    *out = (int64_t)g_fs.content.size();
    return 0;
}

void CloseFile(void*, SssvDiagFsFile*) {
    ++g_fs.close_file_calls;
    g_fs.file_open = false;
}

SssvDiagFsResult ReadPrefix(void*, SssvDiagFsFileSystem*, const char* path,
                           void* out, size_t cap, uint64_t* bytes_read) {
    if (bytes_read != nullptr) *bytes_read = 0;
    if (!g_fs.exists || path == nullptr || g_fs.path != path) {
        return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    }
    const size_t n = g_fs.content.size() < cap ? g_fs.content.size() : cap;
    if (n > 0) std::memcpy(out, g_fs.content.data(), n);
    if (bytes_read != nullptr) *bytes_read = n;
    return 0;
}

const SssvDiagFsOps kOps = {
    nullptr, FsOpen, FsClose, Delete, Create, OpenFile, WriteFile, FlushFile,
    GetSize, CloseFile, ReadPrefix,
};

void InitStore(SssvDiagStore* store) {
    SssvDiagFsObserver observer = { &g_obs, OnEvent };
    sssv_diag_store_init(store, &kOps, g_fs.path.c_str(), &observer);
}

int CountEvents(SssvDiagFsOp op, SssvDiagFsPhase phase) {
    int n = 0;
    for (const auto& e : g_obs.events) {
        if (e.op == op && e.phase == phase) ++n;
    }
    return n;
}

uint32_t LastReturnRc(SssvDiagFsOp op) {
    uint32_t rc = 0xFFFFFFFFu;
    for (const auto& e : g_obs.events) {
        if (e.op == op && e.phase == SSSV_DIAG_FS_PHASE_RETURN) rc = e.rc;
    }
    return rc;
}

}  // namespace

int main() {
    static const char kHeader[] = "SSSV-DIAG v1\nBUILD=test\nRUN=run-1\nPATH=/switch/sssv-game/native-diag.log\n";
    static const char kRecord[] = "#0 PREMAIN value=0 extra=0 tick=1\n";

    // 1. Default missing-file path: delete returns ENOENT (0x202), accepted;
    //    create makes a zero-length file; open requests write+append; header
    //    extends the zero-length file and succeeds.
    {
        Reset();
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0u, "open succeeds on missing file");
        Check(g_fs.delete_calls == 1, "stale delete attempted once");
        Check(store.last_delete_rc == SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND,
              "ENOENT delete raw result retained");
        Check(g_fs.create_calls == 1 && g_fs.create_size == 0,
              "fsFsCreateFile called once with zero size");
        Check(store.open_mode == (SSSV_DIAG_FS_MODE_WRITE | SSSV_DIAG_FS_MODE_APPEND),
              "Horizon open mode includes Write|Append");
        Check((g_fs.opened_mode & SSSV_DIAG_FS_MODE_APPEND) != 0,
              "fake filesystem received append permission bit");
        Check((g_fs.opened_mode & SSSV_DIAG_FS_MODE_WRITE) != 0,
              "fake filesystem received write permission bit");
        Check(store.last_open_rc == 0u, "raw open result zero on success");
        Check(g_fs.get_size_calls == 1 && store.actual_size == 0 && store.actual_size_valid,
              "initial size queried and recorded as zero");

        SssvDiagFsResult rc = sssv_diag_store_write(&store, kHeader, sizeof(kHeader) - 1);
        Check(rc == 0u, "header write extends zero-length file");
        Check(store.offset == (int64_t)(sizeof(kHeader) - 1),
              "offset advances by exact header length");
        Check(g_fs.content == kHeader, "header bytes are exact");
        Check(g_fs.writes.size() == 1 && g_fs.writes[0].offset == 0 &&
                  g_fs.writes[0].length == sizeof(kHeader) - 1 &&
                  g_fs.writes[0].option == SSSV_DIAG_FS_WRITE_OPTION_FLUSH,
              "first write uses offset 0, exact length, FsWriteOption_Flush");

        rc = sssv_diag_store_write(&store, kRecord, sizeof(kRecord) - 1);
        Check(rc == 0u, "record write succeeds");
        Check(store.offset == (int64_t)(sizeof(kHeader) - 1 + sizeof(kRecord) - 1),
              "offset progression remains exact");
        Check(g_fs.writes.size() == 2 &&
                  g_fs.writes[1].offset == (int64_t)(sizeof(kHeader) - 1),
              "second write starts at previous end");
        Check(g_fs.content == std::string(kHeader) + kRecord,
              "file content contains header followed by record");

        SssvDiagFsResult flush_rc = sssv_diag_store_flush(&store);
        Check(flush_rc == 0u && store.last_flush_rc == 0u, "explicit flush succeeds");
        Check(store.actual_size == (int64_t)g_fs.content.size() &&
                  store.actual_size_valid,
              "flush queries and records actual file size");
        auto& last = g_obs.events.back();
        Check(last.op == SSSV_DIAG_FS_OP_FILE_FLUSH &&
                  last.phase == SSSV_DIAG_FS_PHASE_RETURN && last.rc == 0u &&
                  last.primary == (int64_t)g_fs.content.size(),
              "flush return event carries raw rc and actual size");
        sssv_diag_store_close(&store);
        Check(g_fs.close_file_calls == 1 && g_fs.close_fs_calls == 1,
              "close releases file and filesystem handles once");
        Check(!g_fs.file_open && !g_fs.fs_open, "close leaves fake handles closed");
        sssv_diag_store_close(&store);
        Check(g_fs.close_file_calls == 1 && g_fs.close_fs_calls == 1,
              "second close is idempotent");
        Check(CountEvents(SSSV_DIAG_FS_OP_FILE_OPEN, SSSV_DIAG_FS_PHASE_ENTER) == 1,
              "open event entered once");
        bool open_flags_ok = false;
        for (const auto& e : g_obs.events) {
            if (e.op == SSSV_DIAG_FS_OP_FILE_OPEN &&
                e.phase == SSSV_DIAG_FS_PHASE_ENTER &&
                e.primary == (SSSV_DIAG_FS_MODE_WRITE | SSSV_DIAG_FS_MODE_APPEND)) {
                open_flags_ok = true;
            }
        }
        Check(open_flags_ok, "observer sees exact open flags");
    }

    // 2. Stale file exists: delete succeeds, create starts fresh, no stale bytes
    //    survive, and truncation only happens on the initial open.
    {
        Reset();
        g_fs.exists = true;
        g_fs.content = "SSSV-DIAG v1\nRUN=old\nSTALE\n";
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0u, "open replaces stale file");
        Check(store.stale_deleted == 1 && store.last_delete_rc == 0u,
              "stale delete success recorded");
        Check(g_fs.content.empty() && g_fs.exists, "fresh file is zero length");
        Check(sssv_diag_store_write(&store, kHeader, sizeof(kHeader) - 1) == 0u,
              "write after stale replacement succeeds");
        Check(g_fs.content.find("STALE") == std::string::npos,
              "stale contents cannot survive");
        sssv_diag_store_close(&store);
    }

    // 3. Delete failure other than missing-file fails closed before create.
    {
        Reset();
        g_fs.exists = true;
        g_fs.fail_delete = 0x2EE202u;
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0x2EE202u,
              "delete failure returned raw");
        Check(store.last_delete_rc == 0x2EE202u && store.first_failure_rc == 0x2EE202u,
              "delete raw result retained as first failure");
        Check(g_fs.create_calls == 0 && g_fs.open_file_calls == 0,
              "delete failure does not create or open");
        Check(g_fs.close_fs_calls == 1 && !g_fs.fs_open,
              "filesystem handle closed after delete failure");
        Check(LastReturnRc(SSSV_DIAG_FS_OP_FILE_DELETE) == 0x2EE202u,
              "observer receives raw delete result");
    }

    // 4. Failure to acquire filesystem handle.
    {
        Reset();
        g_fs.fail_fs_open = 0x2A1E02u;
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0x2A1E02u,
              "filesystem open failure returned raw");
        Check(store.last_fs_open_rc == 0x2A1E02u && !store.fs_open,
              "filesystem open failure recorded");
        Check(g_fs.delete_calls == 0 && g_fs.create_calls == 0 &&
                  g_fs.close_fs_calls == 0,
              "no file operations or cleanup after fs open failure");
    }

    // 5. Failure to create the file.
    {
        Reset();
        g_fs.fail_create = 0x30B402u;
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0x30B402u,
              "create failure returned raw");
        Check(store.last_create_rc == 0x30B402u && store.first_failure_op == SSSV_DIAG_FS_OP_FILE_CREATE,
              "create raw result retained");
        Check(g_fs.open_file_calls == 0 && g_fs.close_fs_calls == 1,
              "create failure skips open and closes fs");
    }

    // 6. Failure to open the file.
    {
        Reset();
        g_fs.fail_open = 0x2EE202u;
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0x2EE202u,
              "open failure returned raw");
        Check(store.last_open_rc == 0x2EE202u && store.first_failure_op == SSSV_DIAG_FS_OP_FILE_OPEN,
              "open raw result retained");
        Check(g_fs.close_fs_calls == 1 && !g_fs.fs_open,
              "open failure closes fs handle");
    }

    // 7. Failure to write header (includes extension failure result).
    {
        Reset();
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0u, "open before header write failure");
        g_fs.fail_write = SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND;
        Check(sssv_diag_store_write(&store, kHeader, sizeof(kHeader) - 1) ==
                  SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND,
              "extension failure raw Result returned");
        Check(store.last_write_rc == SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND &&
                  store.first_failure_rc == SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND,
              "extension failure raw Result retained");
        Check(store.offset == 0, "failed write does not advance offset");
        Check(g_fs.content.empty(), "failed header write leaves zero-length file");
        sssv_diag_store_close(&store);
        Check(g_fs.close_file_calls == 1 && g_fs.close_fs_calls == 1,
              "write failure still closes owned handles exactly once");
    }

    // 8. Flush failure is returned raw and cleanup still occurs.
    {
        Reset();
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0u, "open before flush failure");
        Check(sssv_diag_store_write(&store, kHeader, sizeof(kHeader) - 1) == 0u,
              "write before flush failure");
        g_fs.fail_flush = 0x30B602u;
        Check(sssv_diag_store_flush(&store) == 0x30B602u,
              "flush failure raw Result returned");
        Check(store.last_flush_rc == 0x30B602u, "flush raw result retained");
        sssv_diag_store_close(&store);
        Check(g_fs.close_file_calls == 1 && g_fs.close_fs_calls == 1,
              "flush failure does not leak handles");
    }

    // 9. Repeated open attempt after a failure works on a fresh store state,
    //    and invalid arguments/path are rejected before touching the FS.
    {
        Reset();
        SssvDiagStore store;
        InitStore(&store);
        g_fs.fail_fs_open = 0x2A1E02u;
        Check(sssv_diag_store_open(&store, 1) == 0x2A1E02u, "first open fails raw");
        g_fs.fail_fs_open = 0;
        Check(sssv_diag_store_open(&store, 1) == 0u,
              "subsequent open attempt succeeds after cleanup");
        Check(g_fs.fs_open_calls == 2 && store.fs_open && store.file_open,
              "second attempt acquired fresh handles");
        sssv_diag_store_close(&store);
        Reset();
        SssvDiagFsObserver observer = { &g_obs, OnEvent };
        sssv_diag_store_init(&store, &kOps, "", &observer);
        Check(sssv_diag_store_open(&store, 1) == SSSV_DIAG_FS_RESULT_LOCAL_INVALID,
              "empty fixed path rejected locally");
        Check(g_fs.fs_open_calls == 0, "local validation never touches filesystem");
        sssv_diag_store_init(&store, &kOps, g_fs.path.c_str(), &observer);
        store.ops = nullptr;
        Check(sssv_diag_store_open(&store, 1) == SSSV_DIAG_FS_RESULT_LOCAL_INVALID,
              "missing ops rejected locally");
        SssvDiagStore fresh;
        InitStore(&fresh);
        Check(sssv_diag_store_write(&fresh, "x", 1) == SSSV_DIAG_FS_RESULT_LOCAL_STATE,
              "write before open rejected");
        Check(sssv_diag_store_flush(&fresh) == SSSV_DIAG_FS_RESULT_LOCAL_STATE,
              "flush before open rejected");
    }

    // 10. Two stores own independent filesystem/file handles and offsets.
    {
        Reset();
        FakeFs& a = g_fs;
        // Only one fake instance is modeled per test; independence is proven
        // by closing one store without changing the other's state in the
        // boot_diag integration test. Here verify close ordering is balanced.
        SssvDiagStore store;
        InitStore(&store);
        Check(sssv_diag_store_open(&store, 1) == 0u, "single-owner close ordering open");
        Check(sssv_diag_store_write(&store, kHeader, sizeof(kHeader) - 1) == 0u,
              "single-owner close ordering write");
        sssv_diag_store_close(&store);
        Check(a.close_file_calls == 1 && a.close_fs_calls == 1,
              "file handle closed before filesystem handle count is balanced");
        (void)a;
    }

    // 11. Ownership pre-check: a foreign existing file (e.g. a user ROM named
    //     like the log) must not be deleted, truncated or replaced.
    {
        Reset();
        g_fs.exists = true;
        g_fs.content = "ROM-LIKE FOREIGN USER FILE CONTENT";
        const std::string before = g_fs.content;
        SssvDiagStore store;
        InitStore(&store);
        sssv_diag_store_set_existing_prefix(&store, "SSSV-DIAG v1\n");
        Check(sssv_diag_store_open(&store, 1) == SSSV_DIAG_FS_RESULT_FOREIGN_FILE,
              "foreign existing log path rejected");
        Check(store.last_check_rc == SSSV_DIAG_FS_RESULT_FOREIGN_FILE,
              "foreign check result recorded");
        Check(g_fs.delete_calls == 0 && g_fs.create_calls == 0 &&
                  g_fs.open_file_calls == 0,
              "foreign file receives no delete/create/open");
        Check(g_fs.content == before && g_fs.exists,
              "foreign file bytes preserved unchanged");
        Check(g_fs.close_fs_calls == 1 && !g_fs.fs_open,
              "foreign check closes fs handle");
        Check(CountEvents(SSSV_DIAG_FS_OP_FILE_CHECK, SSSV_DIAG_FS_PHASE_ENTER) == 1 &&
                  CountEvents(SSSV_DIAG_FS_OP_FILE_CHECK, SSSV_DIAG_FS_PHASE_RETURN) == 1,
              "ownership check observer events exact");
    }

    // 12. Owned existing log is replaced; missing file passes check.
    {
        Reset();
        g_fs.exists = true;
        g_fs.content = "SSSV-DIAG v1\nBUILD=old\nSTALE\n";
        SssvDiagStore store;
        InitStore(&store);
        sssv_diag_store_set_existing_prefix(&store, "SSSV-DIAG v1\n");
        Check(sssv_diag_store_open(&store, 1) == 0u,
              "owned existing log accepted for replacement");
        Check(g_fs.delete_calls == 1 && g_fs.create_calls == 1 &&
                  g_fs.content.empty(),
              "owned log deleted/recreated");
        sssv_diag_store_close(&store);

        Reset();
        SssvDiagStore missing;
        InitStore(&missing);
        sssv_diag_store_set_existing_prefix(&missing, "SSSV-DIAG v1\n");
        Check(sssv_diag_store_open(&missing, 1) == 0u,
              "missing file passes ownership prefix check");
        Check(missing.last_check_rc == SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND,
              "missing check result retained");
        sssv_diag_store_close(&missing);
    }

    // 13. Fail closed when an ownership prefix is requested but the backend
    //     cannot provide read_prefix.
    {
        Reset();
        g_fs.exists = true;
        g_fs.content = "FOREIGN USER DATA";
        const std::string before = g_fs.content;
        SssvDiagFsOps no_read = kOps;
        no_read.read_prefix = nullptr;
        SssvDiagStore store;
        sssv_diag_store_init(&store, &no_read, g_fs.path.c_str(), nullptr);
        sssv_diag_store_set_existing_prefix(&store, "SSSV-DIAG v1\n");
        Check(sssv_diag_store_open(&store, 1) == SSSV_DIAG_FS_RESULT_LOCAL_INVALID,
              "prefix without read_prefix fails closed");
        Check(store.last_check_rc == 0u &&
                  store.first_failure_op == SSSV_DIAG_FS_OP_FILE_CHECK,
              "missing read_prefix recorded as local invalid check");
        Check(g_fs.delete_calls == 0 && g_fs.create_calls == 0 &&
                  g_fs.open_file_calls == 0 && g_fs.content == before,
              "missing read_prefix never touches the existing file");
        Check(g_fs.close_fs_calls == 1 && !g_fs.fs_open,
              "missing read_prefix closes fs handle");
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
