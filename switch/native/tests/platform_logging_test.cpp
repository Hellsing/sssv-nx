/*
 * Host proof for the logging-lifecycle state machine (M04A N08).
 *
 * The fake ops model libnx socketInitializeDefault/nxlinkStdio/close/
 * socketExit and appletSetAutoSleepDisabled. A fake diagnostics sink records
 * the exact numeric values the state machine emits.
 */

#include "../src/platform_logging.h"
#include "../src/startup_diag.h"
#include "../src/run_state.h"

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

struct FakeDiag {
    std::string content;
    int writes = 0;
};

FakeDiag g_diag;

int DiagOpen(void* user, const char* path, int truncate_existing) {
    FakeDiag* d = static_cast<FakeDiag*>(user);
    (void)path;
    if (truncate_existing) {
        d->content.clear();
    }
    return 0;
}

int DiagWrite(void* user, const char* bytes, size_t length) {
    FakeDiag* d = static_cast<FakeDiag*>(user);
    ++d->writes;
    d->content.append(bytes, length);
    return 0;
}

void DiagClose(void* user) {
    (void)user;
}

uint64_t DiagTick(void* user) {
    (void)user;
    return 1;
}

const SssvDiagSink kDiagSink = { &g_diag, DiagOpen, DiagWrite, DiagClose, DiagTick };

bool Contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

struct FakeLogOps {
    std::vector<std::string> calls;
    uint32_t auto_sleep_rc = 0;
    uint32_t socket_rc = 0;
    int32_t nxlink_fd = 5;
    int32_t nxlink_errno = 0;
};

FakeLogOps g_ops;

uint32_t OpAutoSleep(void* user, int enabled) {
    FakeLogOps* o = static_cast<FakeLogOps*>(user);
    o->calls.push_back(enabled ? "auto_sleep_on" : "auto_sleep_off");
    return o->auto_sleep_rc;
}

uint32_t OpSocketInit(void* user) {
    FakeLogOps* o = static_cast<FakeLogOps*>(user);
    o->calls.push_back("socket_init");
    return o->socket_rc;
}

int32_t OpNxlink(void* user, int32_t* out_errno) {
    FakeLogOps* o = static_cast<FakeLogOps*>(user);
    o->calls.push_back("nxlink_connect");
    if (out_errno != nullptr) {
        *out_errno = o->nxlink_errno;
    }
    return o->nxlink_fd;
}

void OpClose(void* user, int32_t fd) {
    FakeLogOps* o = static_cast<FakeLogOps*>(user);
    o->calls.push_back("close_fd_" + std::to_string(fd));
}

void OpSocketExit(void* user) {
    FakeLogOps* o = static_cast<FakeLogOps*>(user);
    o->calls.push_back("socket_exit");
}

const SssvPlatformLogOps kOps = { &g_ops, OpAutoSleep, OpSocketInit, OpNxlink, OpClose, OpSocketExit };

void ResetAll() {
    g_ops = FakeLogOps{};
    g_diag = FakeDiag{};
    SssvDiagInfo info = { "/switch/sssvnx-game/native-diag.log", "diag-test", "run-log-test" };
    sssv_diag_shutdown();
    (void)sssv_diag_init(&kDiagSink, &info);
}

int FindCall(const char* name) {
    for (size_t i = 0; i < g_ops.calls.size(); ++i) {
        if (g_ops.calls[i] == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int CountCall(const char* name) {
    int n = 0;
    for (const std::string& c : g_ops.calls) {
        if (c == name) {
            ++n;
        }
    }
    return n;
}

}  // namespace

int main() {
    SssvPlatformLog log;
    std::memset(&log, 0, sizeof(log));

    // 1. Success path: exact order, values recorded durably, cleanup order.
    //    libnx's nonblocking connect leaves EINPROGRESS in errno on success;
    //    that stale value must be normalized to 0.
    ResetAll();
    g_ops.nxlink_fd = 7;
    g_ops.nxlink_errno = 11;
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "successful init returns 0");
    Check(log.initialized == 1, "state initialized");
    Check(log.nxlink_errno == 0, "successful nxlink errno normalized to 0");
    Check(sssv_platform_log_status(&log) != nullptr &&
              std::strcmp(sssv_platform_log_status(&log), "connected") == 0,
          "status connected");
    Check(FindCall("auto_sleep_on") == 0, "auto sleep first");
    Check(FindCall("socket_init") == 1, "socket init second");
    Check(FindCall("nxlink_connect") == 2, "nxlink connect third");
    Check(Contains(g_diag.content, "AUTO_SLEEP_ENTER value=0 extra=0"),
          "auto sleep enter checkpoint");
    Check(Contains(g_diag.content, "AUTO_SLEEP_RETURN value=0 extra=0"),
          "auto sleep return rc 0");
    Check(Contains(g_diag.content, "SOCKET_INIT_RETURN value=0 extra=0"),
          "socket init return rc 0");
    Check(Contains(g_diag.content, "NXLINK_CONNECT_RETURN value=7 extra=0"),
          "nxlink fd recorded and stale success errno normalized");
    Check(!Contains(g_diag.content, "NXLINK_CONNECT_SKIPPED"), "not skipped on success");
    sssv_platform_log_shutdown(&log);
    Check(CountCall("close_fd_7") == 1, "nxlink fd closed once");
    Check(CountCall("socket_exit") == 1, "socketExit called once");
    Check(CountCall("auto_sleep_off") == 1, "auto sleep restored once");
    Check(FindCall("close_fd_7") < FindCall("socket_exit"), "close fd before socketExit");
    Check(FindCall("socket_exit") < FindCall("auto_sleep_off"), "socketExit before auto-sleep restore");
    sssv_platform_log_shutdown(&log);
    Check(g_ops.calls.size() == 6, "second shutdown is a no-op");

    // 2. Socket initialization failure: no nxlink call, no socketExit.
    ResetAll();
    g_ops.socket_rc = 0x80001234u;
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0,
          "socket failure still lets startup continue");
    Check(g_ops.calls.size() == 2, "only auto-sleep and socket init called");
    Check(FindCall("nxlink_connect") == -1, "nxlink not attempted after socket failure");
    Check(Contains(g_diag.content, "SOCKET_INIT_RETURN value=2147488308 extra=0"),
          "exact socket Result recorded");
    Check(Contains(g_diag.content, "NXLINK_CONNECT_SKIPPED value=2147488308 extra=0"),
          "nxlink skip checkpoint recorded");
    Check(std::strcmp(sssv_platform_log_status(&log), "socket-init-failed") == 0,
          "status reports socket failure");
    sssv_platform_log_shutdown(&log);
    Check(CountCall("socket_exit") == 0, "socketExit never called after failed socket init");
    Check(CountCall("close_fd_5") == 0, "no fd close after socket failure");
    Check(CountCall("auto_sleep_off") == 1, "auto sleep restored after socket failure");

    // 3. nxlink failure after successful socket init: socket released once,
    //    no unowned fd closed, exact fd/errno recorded.
    ResetAll();
    g_ops.nxlink_fd = -1;
    g_ops.nxlink_errno = 110;
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "nxlink failure continues startup");
    Check(Contains(g_diag.content, "NXLINK_CONNECT_RETURN value=-1 extra=110"),
          "nxlink negative fd and errno recorded");
    Check(std::strcmp(sssv_platform_log_status(&log), "nxlink-failed") == 0,
          "status reports nxlink failure");
    Check(CountCall("socket_exit") == 1, "partial socket released on nxlink failure");
    sssv_platform_log_shutdown(&log);
    Check(CountCall("socket_exit") == 1, "partial cleanup not repeated at shutdown");
    Check(CountCall("close_fd_-1") == 0, "negative fd is never closed");
    Check(CountCall("auto_sleep_off") == 1, "auto sleep restored after nxlink failure");

    // 4. Auto-sleep failure is recorded, not fatal, and not "restored".
    ResetAll();
    g_ops.auto_sleep_rc = 0x1234;
    g_ops.nxlink_fd = 9;
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "auto-sleep failure continues");
    Check(Contains(g_diag.content, "AUTO_SLEEP_RETURN value=4660 extra=0"),
          "auto-sleep Result recorded");
    sssv_platform_log_shutdown(&log);
    Check(CountCall("auto_sleep_off") == 0, "auto-sleep restore skipped when not owned");
    Check(CountCall("close_fd_9") == 1, "nxlink fd still closed");
    Check(CountCall("socket_exit") == 1, "socket still exited");

    // 5. fd 0 is a valid nxlink fd.
    ResetAll();
    g_ops.nxlink_fd = 0;
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "fd 0 init succeeds");
    Check(log.nxlink_owned == 1 && log.nxlink_fd == 0, "fd 0 tracked as owned");
    sssv_platform_log_shutdown(&log);
    Check(CountCall("close_fd_0") == 1, "fd 0 closed at shutdown");

    // 6. Repeated init while ready does not repeat callbacks; re-init after
    //    shutdown does run callbacks again.
    ResetAll();
    g_ops.nxlink_fd = 3;
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "first init succeeds");
    const size_t calls_after_first = g_ops.calls.size();
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "repeated init returns success");
    Check(g_ops.calls.size() == calls_after_first, "repeated init makes no callbacks");
    // A malformed repeat call on a live state is ignored (no callbacks, no
    // state wipe, ownership preserved).
    Check(sssv_platform_log_init(&log, nullptr, &g_ops) == 0,
          "malformed repeat init on live state returns success");
    Check(g_ops.calls.size() == calls_after_first, "malformed repeat init makes no callbacks");
    Check(log.nxlink_owned == 1 && log.socket_owned == 1 && log.auto_sleep_owned == 1,
          "malformed repeat init preserves ownership");
    sssv_platform_log_shutdown(&log);
    Check(CountCall("close_fd_3") == 1, "live fd still closed after malformed repeat init");
    Check(CountCall("socket_exit") == 1, "live socket still exited after malformed repeat init");
    Check(CountCall("auto_sleep_off") == 1,
          "live auto-sleep still restored after malformed repeat init");
    sssv_platform_log_shutdown(&log);
    const size_t calls_after_shutdown = g_ops.calls.size();
    Check(sssv_platform_log_init(&log, &kOps, &g_ops) == 0, "re-init after shutdown succeeds");
    Check(g_ops.calls.size() > calls_after_shutdown, "re-init after shutdown invokes callbacks");

    // 7. Invalid arguments on a fresh log fail closed without callbacks.
    ResetAll();
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(nullptr, &kOps, &g_ops) < 0, "null log rejected");
    Check(sssv_platform_log_init(&log, nullptr, &g_ops) < 0, "null ops rejected");
    SssvPlatformLogOps partial = kOps;
    partial.nxlink_connect = nullptr;
    Check(sssv_platform_log_init(&log, &partial, &g_ops) < 0, "missing callback rejected");
    Check(g_ops.calls.empty(), "invalid init makes no callbacks");
    sssv_platform_log_shutdown(&log);
    Check(g_ops.calls.empty(), "shutdown after invalid init makes no callbacks");

    // 8. First-failure preservation still holds when a logging failure reason
    //    is later reported after a real game failure.
    sssv_run_state_reset();
    Check(sssv_run_state_fail("game-boot") == 1, "game failure first");
    Check(sssv_run_state_fail("platform-log-nxlink") == 0, "logging failure does not overwrite");
    char reason[192];
    sssv_run_state_reason(reason, sizeof(reason));
    Check(std::strcmp(reason, "game-boot") == 0, "first failure preserved");

    sssv_diag_shutdown();
    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
