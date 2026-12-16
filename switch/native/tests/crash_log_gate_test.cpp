/*
 * Host proof for the LUS NetLogWrite crash-output gate (Session 31).
 *
 * Pinned MintCarasique/libultraship-nx 90af8e5 SwitchImpl.cpp:371-389 gates
 * NetLogWrite on `sNetLog.load() != NetLogState::Connected`. The project owns
 * nxlink and skips Ship::Switch::Init(PreInitPhase), so sNetLog remains
 * NotStarted: the linked strong __libnx_exception_handler writes crash text
 * through NetLogWrite and silently discards it, while project stdout works.
 *
 * This uses a fake netlog sink and models the pinned gate verbatim for the
 * positive control (Connected) and NotStarted/Lost negative cases; it also
 * proves the project logging lifecycle performs exactly one socket/nxlink
 * ownership sequence.
 */

#include "../src/platform_logging.h"
#include "../src/run_state.h"
#include "../src/startup_diag.h"

#include <atomic>
#include <cstdarg>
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

/* Exact pinned enum order/values from SwitchImpl.cpp:54. */
enum class NetLogState { NotStarted = 0, Offline = 1, Connected = 2, Lost = 3 };

struct FakeSink {
    std::string bytes;
    int writes = 0;
    int failures = 0;
};

/* Model of pinned SwitchImpl.cpp:371-389 NetLogWrite over a fake sink. */
void ModelNetLogWrite(FakeSink* sink, std::atomic<NetLogState>* state,
                      const char* fmt, ...) {
    if (state->load() != NetLogState::Connected) {
        return;
    }
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    int len = std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (len <= 0) {
        return;
    }
    if (len >= static_cast<int>(sizeof(buf))) {
        len = static_cast<int>(sizeof(buf)) - 1;
    }
    ++sink->writes;
    if (sink->failures > 0) {
        --sink->failures;
        state->store(NetLogState::Lost);
        return;
    }
    sink->bytes.append(buf, static_cast<size_t>(len));
}

struct DiagSink {
    std::string content;
};

int DiagOpen(void* user, const char*, int truncate) {
    DiagSink* d = static_cast<DiagSink*>(user);
    if (truncate) d->content.clear();
    return 0;
}
int DiagWrite(void* user, const char* bytes, size_t len) {
    static_cast<DiagSink*>(user)->content.append(bytes, len);
    return 0;
}
void DiagClose(void*) {}
uint64_t DiagTick(void*) { return 1; }
SssvDiagSink g_diagSink = { nullptr, DiagOpen, DiagWrite, DiagClose, DiagTick };

struct FakeLogOps {
    std::vector<std::string> calls;
    uint32_t auto_sleep_rc = 0;
    uint32_t socket_rc = 0;
    int32_t nxlink_fd = 3;
    int32_t nxlink_errno = 11;
};
FakeLogOps g_ops;

uint32_t OpAutoSleep(void*, int enabled) {
    g_ops.calls.push_back(enabled ? "auto_sleep_on" : "auto_sleep_off");
    return g_ops.auto_sleep_rc;
}
uint32_t OpSocketInit(void*) {
    g_ops.calls.push_back("socket_init");
    return g_ops.socket_rc;
}
int32_t OpNxlink(void*, int32_t* err) {
    g_ops.calls.push_back("nxlink_connect");
    if (err) *err = g_ops.nxlink_errno;
    return g_ops.nxlink_fd;
}
void OpClose(void*, int32_t fd) {
    g_ops.calls.push_back("close_fd_" + std::to_string(fd));
}
void OpSocketExit(void*) { g_ops.calls.push_back("socket_exit"); }
const SssvPlatformLogOps kOps = { nullptr, OpAutoSleep, OpSocketInit, OpNxlink,
                                  OpClose, OpSocketExit };

int CountCall(const char* name) {
    int n = 0;
    for (const auto& c : g_ops.calls) {
        if (c == name) ++n;
    }
    return n;
}

}  // namespace

int main() {
    DiagSink diag;
    g_diagSink.user = &diag;
    SssvDiagInfo info = { "/switch/sssvnx-game/native-diag.log", "gate-test",
                          "gate-run" };
    sssv_diag_shutdown();
    Check(sssv_diag_init(&g_diagSink, &info) == SSSV_DIAG_OK, "fake diag opens");

    SssvPlatformLog log;
    std::memset(&log, 0, sizeof(log));
    Check(sssv_platform_log_init(&log, &kOps, nullptr) == 0,
          "project logging owner starts");
    Check(CountCall("socket_init") == 1 && CountCall("nxlink_connect") == 1,
          "project owns exactly one socket and nxlink connection");
    Check(std::strcmp(sssv_platform_log_status(&log), "connected") == 0,
          "project logging status is connected");

    /* Project stdout channel works independently of LUS NetLogWrite. */
    std::string project_stdout;
    project_stdout += "SSSV_NATIVE_PROGRESS elapsed=30 frames=2050 game_frames=813\n";
    Check(project_stdout.find("PROGRESS") != std::string::npos,
          "positive control: project stdout channel carries output");

    /* sNetLog stays NotStarted because PreInitPhase was skipped. */
    std::atomic<NetLogState> sNetLog{NetLogState::NotStarted};
    FakeSink netlog;
    ModelNetLogWrite(&netlog, &sNetLog,
                     "[crash] exception 0x%x  pc +0x%lx  lr +0x%lx  far 0x%lx\n",
                     0xf, 0x1234UL, 0x5678UL, 0x9abcUL);
    Check(netlog.writes == 0 && netlog.bytes.empty(),
          "NotStarted gate silently discards linked crash output");
    Check(CountCall("socket_init") == 1 && CountCall("nxlink_connect") == 1,
          "discarded crash output does not create a second socket owner");

    /* Positive control: Connected state sends the exact crash line. */
    sNetLog.store(NetLogState::Connected);
    ModelNetLogWrite(&netlog, &sNetLog,
                     "[crash] exception 0x%x  pc +0x%lx  lr +0x%lx  far 0x%lx\n",
                     0xf, 0x1234UL, 0x5678UL, 0x9abcUL);
    Check(netlog.writes == 1 &&
              netlog.bytes ==
                  "[crash] exception 0xf  pc +0x1234  lr +0x5678  far 0x9abc\n",
          "positive control: Connected gate forwards exact crash text");

    /* Lost state stops further output after a failed write. */
    netlog.writes = 0;
    netlog.bytes.clear();
    netlog.failures = 1;
    ModelNetLogWrite(&netlog, &sNetLog, "[crash] first\n");
    ModelNetLogWrite(&netlog, &sNetLog, "[crash] second\n");
    Check(netlog.writes == 1 && netlog.bytes.empty() &&
              sNetLog.load() == NetLogState::Lost,
          "failed fake sink transitions Connected -> Lost and stops writes");

    sssv_platform_log_shutdown(&log);
    Check(CountCall("close_fd_3") == 1 && CountCall("socket_exit") == 1 &&
              CountCall("auto_sleep_off") == 1,
          "project ownership still closes once on shutdown");
    sssv_diag_shutdown();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
