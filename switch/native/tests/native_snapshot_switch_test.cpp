/*
 * Host proof for the diagnostic-only snapshot Switch adapter and observer
 * status report.  Links the real native_snapshot.cpp, native_snapshot_switch.cpp,
 * platform_diag_store.c and platform_diag_store_switch.c against a fake kernel
 * and fake Horizon filesystem supplied in this test.
 *
 * Covers: prompt first-record visibility before join, clean completion,
 * raw store failure/open/header/first/later/final-line/flush reporting,
 * final-flush failure with core rc=0, caps and single close, startup failure
 * separation, join timeout/busy restart refusal and status formatting.
 */

#include "../src/native_snapshot.h"
#include "../src/platform_diag_store.h"

#include <switch.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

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

struct FakeFs {
    bool fs_open = false;
    bool exists = false;
    bool file_open = false;
    uint32_t fail_fs_open = 0;
    uint32_t fail_create = 0;
    uint32_t fail_open = 0;
    uint32_t fail_flush = 0;
    int fail_write_at = 0;
    uint32_t fail_write_rc = 0;
    bool fail_stopped_line = false;
    uint32_t fail_stopped_rc = 0;
    int fs_open_calls = 0;
    int create_calls = 0;
    int open_calls = 0;
    int read_calls = 0;
    int read_open_calls = 0;
    int write_calls = 0;
    int flush_calls = 0;
    int file_close_calls = 0;
    int fs_close_calls = 0;
    std::string content;
};

FakeFs g_fs;

std::mutex g_thread_mu;
std::condition_variable g_sleep_cv;
std::mutex g_sleep_mu;
bool g_sleep_abort = false;
bool g_sleep_fast = false;
std::atomic<uint64_t> g_tick_ns{1000000000ULL};
void (*g_entry)(void*) = nullptr;
void* g_entry_arg = nullptr;
std::thread g_worker;
bool g_create_fail = false;
uint32_t g_create_rc = 0x1001;
bool g_start_fail = false;
uint32_t g_start_rc = 0x1002;
bool g_wait_timeout = false;
uint32_t g_wait_timeout_rc = 0xEA01;
int g_create_calls = 0;
int g_start_calls = 0;
int g_close_calls = 0;

void ResetScenario() {
    if (g_worker.joinable()) {
        {
            std::lock_guard<std::mutex> lock(g_sleep_mu);
            g_sleep_abort = true;
        }
        g_sleep_cv.notify_all();
        g_worker.join();
    }
    g_fs = FakeFs{};
    {
        std::lock_guard<std::mutex> lock(g_sleep_mu);
        g_sleep_abort = false;
        g_sleep_fast = false;
    }
    g_tick_ns.store(1000000000ULL);
    g_entry = nullptr;
    g_entry_arg = nullptr;
    g_create_fail = false;
    g_start_fail = false;
    g_wait_timeout = false;
    g_wait_timeout_rc = 0xEA01u;
    g_create_calls = 0;
    g_start_calls = 0;
    g_close_calls = 0;
}

void WakeSleep() {
    {
        std::lock_guard<std::mutex> lock(g_sleep_mu);
        g_sleep_abort = true;
    }
    g_sleep_cv.notify_all();
}

void SetSleepFast(bool fast) {
    std::lock_guard<std::mutex> lock(g_sleep_mu);
    g_sleep_fast = fast;
}

bool WaitStatus(bool (*pred)(const SssvSnapStatus&), int timeout_ms = 3000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        SssvSnapStatus status{};
        if (sssv_snap_status_read(&status) && pred(status)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

bool HasStopped(const SssvSnapStatus& s) { return s.observer_done != 0u; }
bool HasFirstRecord(const SssvSnapStatus& s) {
    return s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK && s.records >= 1u;
}
bool HasLimit(const SssvSnapStatus& s) { return s.limit_hit == 1u; }
bool HasDoneRc3(const SssvSnapStatus& s) {
    return s.observer_done != 0u && s.core_rc == -3;
}

}  // namespace

extern "C" {

Result threadCreate(Thread* thread, void (*entry)(void*), void* arg,
                    void*, size_t, int, int) {
    ++g_create_calls;
    if (thread == nullptr) return 0xFFFF;
    if (g_create_fail) return g_create_rc;
    thread->handle = 7;
    g_entry = entry;
    g_entry_arg = arg;
    return 0;
}

Result threadStart(Thread*) {
    ++g_start_calls;
    if (g_start_fail) return g_start_rc;
    {
        void (*fn)(void*) = g_entry;
        void* arg = g_entry_arg;
        std::lock_guard<std::mutex> lock(g_thread_mu);
        g_worker = std::thread([fn, arg] {
            if (fn != nullptr) fn(arg);
        });
    }
    return 0;
}

Result threadClose(Thread*) {
    ++g_close_calls;
    return 0;
}

Result svcWaitSynchronization(s32*, const int* handles, s32 count,
                              u64 timeout) {
    Check(handles != nullptr && handles[0] == 7 && count == 1 &&
              timeout == 2000000000ULL,
          "stop waits on observer handle with bounded timeout");
    if (g_wait_timeout) return g_wait_timeout_rc;
    std::thread worker;
    {
        std::lock_guard<std::mutex> lock(g_thread_mu);
        if (g_worker.joinable()) {
            worker = std::move(g_worker);
        }
    }
    if (worker.joinable()) {
        worker.join();
    }
    return 0;
}

u64 armGetSystemTick(void) {
    return g_tick_ns.load();
}

u64 armTicksToNs(u64 ticks) {
    return ticks;
}

void svcSleepThread(u64 ns) {
    g_tick_ns.fetch_add(ns);
    std::unique_lock<std::mutex> lock(g_sleep_mu);
    if (g_sleep_fast) {
        return;
    }
    g_sleep_cv.wait_for(lock, std::chrono::seconds(5),
                        [] { return g_sleep_abort; });
}

Result fsOpenSdCardFileSystem(FsFileSystem* fs) {
    ++g_fs.fs_open_calls;
    if (g_fs.fail_fs_open != 0u) return g_fs.fail_fs_open;
    g_fs.fs_open = true;
    (void)fs;
    return 0;
}

void fsFsClose(FsFileSystem*) {
    ++g_fs.fs_close_calls;
    g_fs.fs_open = false;
}

Result fsFsDeleteFile(FsFileSystem*, const char*) {
    if (!g_fs.exists) return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    g_fs.exists = false;
    g_fs.content.clear();
    return 0;
}

Result fsFsCreateFile(FsFileSystem*, const char*, s64 size, uint32_t) {
    ++g_fs.create_calls;
    if (g_fs.fail_create != 0u) return g_fs.fail_create;
    if (g_fs.exists) return 0x402u;
    g_fs.exists = true;
    if (size > 0) {
        g_fs.content.assign(static_cast<size_t>(size), '\0');
    } else {
        g_fs.content.clear();
    }
    return 0;
}

Result fsFsOpenFile(FsFileSystem*, const char*, uint32_t mode, FsFile*) {
    ++g_fs.open_calls;
    if (mode == FsOpenMode_Read) {
        ++g_fs.read_open_calls;
        if (!g_fs.exists) return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
        g_fs.file_open = true;
        return 0;
    }
    if (mode != (SSSV_DIAG_FS_MODE_WRITE | SSSV_DIAG_FS_MODE_APPEND)) {
        return 0x2EE202u;
    }
    if (g_fs.fail_open != 0u) return g_fs.fail_open;
    if (!g_fs.exists) return SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND;
    g_fs.file_open = true;
    return 0;
}

Result fsFileRead(FsFile*, s64 offset, void* out, u64 length, uint32_t option,
                  u64* out_read) {
    ++g_fs.read_calls;
    if (out_read != nullptr) *out_read = 0;
    if (option != FsReadOption_None || !g_fs.file_open ||
        out == nullptr || out_read == nullptr) {
        return 0x2EE202u;
    }
    if (offset < 0 || static_cast<size_t>(offset) > g_fs.content.size()) {
        return 0x2EE202u;
    }
    const size_t available = g_fs.content.size() - static_cast<size_t>(offset);
    const size_t got = static_cast<size_t>(length) < available
                           ? static_cast<size_t>(length)
                           : available;
    if (got > 0) {
        std::memcpy(out, g_fs.content.data() + static_cast<size_t>(offset), got);
    }
    *out_read = static_cast<u64>(got);
    return 0;
}

Result fsFileWrite(FsFile*, s64 offset, const void* bytes, u64 length,
                   uint32_t option) {
    ++g_fs.write_calls;
    if (option != SSSV_DIAG_FS_WRITE_OPTION_FLUSH) return 0x2EE202u;
    if (!g_fs.file_open) return 0x2EE202u;
    if (offset < 0 || static_cast<size_t>(offset) > g_fs.content.size()) {
        return 0x2EE202u;
    }
    std::string part(static_cast<const char*>(bytes),
                     static_cast<size_t>(length));
    if (g_fs.fail_write_at > 0 && g_fs.write_calls == g_fs.fail_write_at) {
        return g_fs.fail_write_rc;
    }
    if (g_fs.fail_stopped_line &&
        part.find("stopped=1") != std::string::npos) {
        return g_fs.fail_stopped_rc;
    }
    g_fs.content += part;
    return 0;
}

Result fsFileFlush(FsFile*) {
    ++g_fs.flush_calls;
    if (!g_fs.file_open) return 0x2EE202u;
    if (g_fs.fail_flush != 0u) return g_fs.fail_flush;
    return 0;
}

Result fsFileGetSize(FsFile*, s64* out) {
    if (!g_fs.file_open || out == nullptr) return 0x2EE202u;
    *out = static_cast<s64>(g_fs.content.size());
    return 0;
}

void fsFileClose(FsFile*) {
    ++g_fs.file_close_calls;
    g_fs.file_open = false;
}

}  // extern "C"

namespace {

void TestSuccessAndPromptFirstRecord() {
    ResetScenario();
    Check(sssv_native_snapshot_start("FAKE-BUILD", "FAKE-RUN") == 0,
          "success start returns 0");
    Check(WaitStatus(HasFirstRecord), "first record becomes visible promptly");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.startup_state == SSSV_SNAP_STARTUP_STARTED &&
              s.startup_rc == 0 && s.observer_entered == 1 &&
              s.observer_done == 0 && s.core_rc == 0 &&
              s.open_state == SSSV_SNAP_OPEN_HEADER &&
              s.header_written == 1 &&
              s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
              s.records >= 1u && s.first_failure_rc == 0u &&
              s.store_closed == 0u && s.sink_close_calls == 0u &&
              s.join_state == SSSV_SNAP_JOIN_NONE,
          "running status separates startup from observer completion");
    WakeSleep();
    Check(sssv_native_snapshot_stop() == 0, "success stop joins");
    Check(WaitStatus(HasStopped), "observer completion published");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == 1 && s.core_rc == 0 &&
              s.records >= 2u && s.first_failure_rc == 0u &&
              s.final_flush_rc == 0u && s.store_closed == 1u &&
              s.sink_close_calls == 1u &&
              s.join_state == SSSV_SNAP_JOIN_COMPLETED,
          "clean completion and close status recorded");
    Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
          "success closes file/fs exactly once");
    Check(g_fs.content.rfind("SSSV-SNAP v1\nBUILD=FAKE-BUILD\nRUN=FAKE-RUN\n", 0) == 0,
          "success header identity written");
    Check(g_fs.content.find("stopped=1") != std::string::npos,
          "success writes stopped marker");
    char line[512];
    Check(sssv_snap_status_format(&s, line, sizeof(line)) == 1 &&
              std::strstr(line, "first=ok") != nullptr &&
              std::strstr(line, "closed=1") != nullptr &&
              std::strstr(line, "join=completed") != nullptr,
          "formatted status includes final lifecycle");
}

void TestStoreFailures() {
    /* File open failure raw code and operation. */
    ResetScenario();
    g_fs.fail_open = 0x1002u;
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "store open failure thread still starts");
    Check(WaitStatus(HasStopped), "store open failure observer completes");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.startup_state == SSSV_SNAP_STARTUP_STARTED &&
              s.observer_done == 1 && s.core_rc == -2 &&
              s.failed_operation == SSSV_SNAP_OPERATION_OPEN &&
              s.open_state == SSSV_SNAP_OPEN_FAILED_STORE &&
              s.header_written == 0 &&
              s.first_record_state == SSSV_SNAP_FIRST_RECORD_PENDING &&
              s.records == 0u && s.first_failure_rc == 0x1002u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_OPEN &&
              s.store_closed == 0u && s.sink_close_calls == 0u,
          "store open failure preserves raw rc/op and core -2");
    Check(g_fs.file_close_calls == 0 && g_fs.fs_close_calls == 1,
          "store open failure closes only opened fs handle");
    Check(sssv_native_snapshot_stop() == 0,
          "store open failure stop joins");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.join_state == SSSV_SNAP_JOIN_COMPLETED,
          "store open failure join recorded");

    /* Header write failure: raw FILE_WRITE, core -2, store closed once. */
    ResetScenario();
    g_fs.fail_write_at = 1;
    g_fs.fail_write_rc = 0x1003u;
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "header failure thread starts");
    Check(WaitStatus(HasStopped), "header failure observer completes");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == 1 && s.core_rc == -2 &&
              s.failed_operation == SSSV_SNAP_OPERATION_HEADER &&
              s.open_state == SSSV_SNAP_OPEN_FAILED_HEADER &&
              s.header_written == 0 && s.records == 0u &&
              s.first_failure_rc == 0x1003u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_WRITE &&
              s.store_closed == 1u && s.sink_close_calls == 0u,
          "header failure preserves raw rc/op and core -2");
    Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
          "header failure closes store exactly once");
    Check(sssv_native_snapshot_stop() == 0, "header failure stop joins");

    /* First record failure. */
    ResetScenario();
    g_fs.fail_write_at = 2;
    g_fs.fail_write_rc = 0x1004u;
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "first record failure thread starts");
    Check(WaitStatus(HasDoneRc3), "first record failure observer completes");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.core_rc == -3 &&
              s.failed_operation == SSSV_SNAP_OPERATION_FIRST_RECORD &&
              s.open_state == SSSV_SNAP_OPEN_HEADER &&
              s.header_written == 1 &&
              s.first_record_state == SSSV_SNAP_FIRST_RECORD_FAILED &&
              s.records == 0u && s.first_failure_rc == 0x1004u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_WRITE &&
              s.store_closed == 1u && s.sink_close_calls == 1u &&
              s.final_flush_rc == 0u,
          "first record failure status");
    Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
          "first record failure closes once");
    Check(sssv_native_snapshot_stop() == 0, "first record failure stop joins");

    /* Later record failure keeps first record count and raw operation. */
    ResetScenario();
    g_fs.fail_write_at = 3;
    g_fs.fail_write_rc = 0x1005u;
    SetSleepFast(true);
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "later record failure thread starts");
    Check(WaitStatus(HasDoneRc3), "later record failure observer completes");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.core_rc == -3 &&
              s.failed_operation == SSSV_SNAP_OPERATION_LATER_RECORD &&
              s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
              s.records == 1u && s.first_failure_rc == 0x1005u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_WRITE &&
              s.store_closed == 1u && s.sink_close_calls == 1u,
          "later record failure status");
    Check(sssv_native_snapshot_stop() == 0, "later failure stop joins");

    /* Final stopped-line failure. */
    ResetScenario();
    g_fs.fail_stopped_line = true;
    g_fs.fail_stopped_rc = 0x1006u;
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "final line failure thread starts");
    Check(WaitStatus(HasFirstRecord), "final line failure first record written");
    WakeSleep();
    Check(sssv_native_snapshot_stop() == 0, "final line failure stop joins");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.core_rc == -3 &&
              s.failed_operation == SSSV_SNAP_OPERATION_FINAL_RECORD &&
              s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
              s.records == 1u && s.first_failure_rc == 0x1006u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_WRITE &&
              s.store_closed == 1u && s.sink_close_calls == 1u,
          "final line failure status");
    Check(g_fs.content.find("stopped=1") == std::string::npos,
          "final line failure writes no stopped marker");
    Check(g_fs.file_close_calls == 1, "final line failure closes once");

    /* A later write failure followed by a close-flush failure must keep the
       original write failure as first_failure while recording the flush. */
    ResetScenario();
    g_fs.fail_write_at = 3;
    g_fs.fail_write_rc = 0x1005u;
    g_fs.fail_flush = 0x1007u;
    SetSleepFast(true);
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "combined failure thread starts");
    Check(WaitStatus(HasDoneRc3), "combined failure observer completes");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.core_rc == -3 &&
              s.failed_operation == SSSV_SNAP_OPERATION_LATER_RECORD &&
              s.records == 1u &&
              s.first_failure_rc == 0x1005u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_WRITE &&
              s.last_failure_rc == 0x1007u &&
              s.last_failure_op == SSSV_DIAG_FS_OP_FILE_FLUSH &&
              s.final_flush_rc == 0x1007u &&
              s.store_closed == 1u && s.sink_close_calls == 1u,
          "first failure preserved through close flush failure");
    Check(sssv_native_snapshot_stop() == 0,
          "combined failure stop joins");
}

void TestFinalFlushFailureWithCoreZero() {
    ResetScenario();
    g_fs.fail_flush = 0x1007u;
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "flush failure thread starts");
    Check(WaitStatus(HasFirstRecord), "flush failure first record written");
    WakeSleep();
    Check(sssv_native_snapshot_stop() == 0, "flush failure stop joins");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == 1 && s.core_rc == 0 &&
              s.records >= 2u &&
              s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
              s.failed_operation == SSSV_SNAP_OPERATION_CLOSE &&
              s.first_failure_rc == 0x1007u &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_FLUSH &&
              s.last_failure_rc == 0x1007u &&
              s.last_failure_op == SSSV_DIAG_FS_OP_FILE_FLUSH &&
              s.final_flush_rc == 0x1007u &&
              s.store_closed == 1u && s.sink_close_calls == 1u,
          "final flush failure is visible although core rc is 0");
    Check(g_fs.content.find("stopped=1") != std::string::npos,
          "flush failure still wrote stopped marker");
    Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
          "flush failure closes file/fs once");
}

void TestRecordCapAndSingleClose() {
    ResetScenario();
    SetSleepFast(true);
    Check(sssv_native_snapshot_start("B", "R") == 0, "cap thread starts");
    Check(WaitStatus(HasLimit), "record or byte cap reported in status");
    Check(sssv_native_snapshot_stop() == 0, "cap stop joins");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == 1 && s.core_rc == 0 &&
              s.limit_hit == 1u && s.records >= 1u &&
              s.records <= 4096u && s.store_closed == 1u &&
              s.sink_close_calls == 1u &&
              s.first_failure_rc == 0u,
          "cap status complete with core 0 and no failure");
    Check(g_fs.content.size() <= 3145728u,
          "cap keeps bytes within stored bound");
    Check(g_fs.content.find("stopped=1") == std::string::npos,
          "cap suppresses stopped marker");
    Check(g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
          "cap closes file/fs exactly once");
    Check(g_fs.write_calls == 1 + static_cast<int>(s.records),
          "cap performs no write after limit");
}

void TestStartupFailureSeparation() {
    ResetScenario();
    g_create_fail = true;
    g_create_rc = 0x2001u;
    Check(sssv_native_snapshot_start("B", "R") == -1,
          "threadCreate failure returns -1");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.startup_state == SSSV_SNAP_STARTUP_FAILED &&
              s.startup_rc == -1 && s.observer_entered == 0 &&
              s.observer_done == 0 && s.records == 0u &&
              s.open_state == SSSV_SNAP_OPEN_PENDING &&
              g_fs.fs_open_calls == 0 && g_fs.write_calls == 0 &&
              g_close_calls == 0,
          "threadCreate failure separated from observer completion");
    Check(sssv_native_snapshot_stop() == 0,
          "stop after threadCreate failure is a no-op");

    ResetScenario();
    g_start_fail = true;
    g_start_rc = 0x2002u;
    Check(sssv_native_snapshot_start("B", "R") == -2,
          "threadStart failure returns -2");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.startup_state == SSSV_SNAP_STARTUP_FAILED &&
              s.startup_rc == -2 && s.observer_entered == 0 &&
              s.observer_done == 0 && g_fs.fs_open_calls == 0 &&
              g_close_calls == 1,
          "threadStart failure separated and handle closed once");
}

void TestJoinTimeoutAndBusyRestart() {
    ResetScenario();
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "timeout scenario starts");
    Check(WaitStatus(HasFirstRecord), "timeout scenario first record");
    SssvSnapStatus before{};
    Check(sssv_snap_status_read(&before) == 1, "read before timeout");
    g_wait_timeout = true;
    Check(sssv_native_snapshot_stop() == -1,
          "join timeout returns -1");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == before.observer_done &&
              s.records == before.records &&
              s.join_state == SSSV_SNAP_JOIN_TIMEOUT,
          "timeout leaves observer running and reports join timeout");
    Check(sssv_native_snapshot_start("B", "R") == -3,
          "busy restart refused with -3");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == before.observer_done &&
              s.records == before.records &&
              s.startup_state == SSSV_SNAP_STARTUP_STARTED,
          "busy restart does not reset status or store");
    g_wait_timeout = false;
    WakeSleep();
    Check(sssv_native_snapshot_stop() == 0,
          "later stop joins the same observer");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.observer_done == 1 && s.core_rc == 0 &&
              s.store_closed == 1u && s.sink_close_calls == 1u &&
              s.join_state == SSSV_SNAP_JOIN_COMPLETED &&
              g_close_calls == 1 && g_fs.file_close_calls == 1,
          "joined completion recorded after timeout recovery");

    /* A non-timeout wait error is classified separately but still returns -1
       and leaves the observer handle armed until a later successful join. */
    ResetScenario();
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "wait-error scenario starts");
    Check(WaitStatus(HasFirstRecord), "wait-error scenario first record");
    g_wait_timeout = true;
    g_wait_timeout_rc = 0x1234u;
    Check(sssv_native_snapshot_stop() == -1,
          "non-timeout wait error returns -1");
    Check(sssv_snap_status_read(&s) == 1 &&
              s.join_state == SSSV_SNAP_JOIN_ERROR,
          "non-timeout wait error join state recorded");
    g_wait_timeout = false;
    WakeSleep();
    Check(sssv_native_snapshot_stop() == 0 &&
              sssv_snap_status_read(&s) == 1 &&
              s.join_state == SSSV_SNAP_JOIN_COMPLETED,
          "wait-error recovery joins observer");
}

void TestOwnershipPrefixProtection() {
    /* Foreign existing file at native-snapshot.log is preserved untouched. */
    ResetScenario();
    g_fs.exists = true;
    g_fs.content = "FOREIGN USER DATA NOT OUR LOG";
    Check(sssv_native_snapshot_start("B", "R") == 0,
          "foreign-log scenario thread starts");
    Check(WaitStatus(HasStopped), "foreign-log observer fails closed");
    SssvSnapStatus s{};
    Check(sssv_snap_status_read(&s) == 1 &&
              s.core_rc == -2 &&
              s.open_state == SSSV_SNAP_OPEN_FAILED_STORE &&
              s.first_failure_rc == SSSV_DIAG_FS_RESULT_FOREIGN_FILE &&
              s.first_failure_op == SSSV_DIAG_FS_OP_FILE_CHECK,
          "foreign existing snapshot log rejected with raw FILE_CHECK result");
    Check(g_fs.content == "FOREIGN USER DATA NOT OUR LOG" &&
              g_fs.create_calls == 0 && g_fs.write_calls == 0,
          "foreign snapshot log preserved byte-for-byte without create/write");
    Check(g_fs.read_open_calls == 1 && g_fs.read_calls == 1 &&
              g_fs.file_close_calls == 1 && g_fs.fs_close_calls == 1,
          "foreign snapshot log read/close handles balanced");
    Check(sssv_native_snapshot_stop() == 0, "foreign-log stop joins");

    /* Own existing log (matching header prefix) is replaced normally. */
    ResetScenario();
    g_fs.exists = true;
    g_fs.content = "SSSV-SNAP v1\nSTALE-BUILD\nSTALE-RUN\n";
    Check(sssv_native_snapshot_start("NEW-BUILD", "NEW-RUN") == 0,
          "owned-log scenario thread starts");
    Check(WaitStatus(HasFirstRecord), "owned-log first record written");
    WakeSleep();
    Check(sssv_native_snapshot_stop() == 0, "owned-log stop joins");
    Check(sssv_snap_status_read(&s) == 1 && s.core_rc == 0 &&
              s.failed_operation == SSSV_SNAP_OPERATION_NONE &&
              g_fs.content.rfind("SSSV-SNAP v1\nBUILD=NEW-BUILD\nRUN=NEW-RUN\n", 0) == 0 &&
              g_fs.content.find("STALE-BUILD") == std::string::npos,
          "owned existing snapshot log replaced with fresh header");
    Check(g_fs.read_open_calls == 1 && g_fs.read_calls == 1 &&
              g_fs.file_close_calls == 2 && g_fs.fs_close_calls == 1,
          "owned snapshot log read+write handles closed exactly once");
}

}  // namespace

int main() {
    TestSuccessAndPromptFirstRecord();
    TestStoreFailures();
    TestFinalFlushFailureWithCoreZero();
    TestRecordCapAndSingleClose();
    TestStartupFailureSeparation();
    TestJoinTimeoutAndBusyRestart();
    TestOwnershipPrefixProtection();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
