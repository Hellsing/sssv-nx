/*
 * Host proof for the diagnostic-only __appInit() sequence and service
 * ownership/failure semantics (M04A N08), using an ordered fake service table.
 */

#include "../src/boot_diag.h"
#include "../src/early_boot_sequence.h"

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

struct Fake {
    std::vector<std::string> calls;
    std::vector<std::string> events;
    std::vector<uint32_t> aborts;

    // Sink storage.
    std::string sink_content;
    int sink_open_calls = 0;
    int sink_close_calls = 0;
    int fail_open_on_call = -1;
    uint32_t fail_open_rc = 0;

    // Service results/state.
    uint32_t rc_sm = 0;
    uint32_t rc_setsys_init = 0;
    uint32_t rc_setsys_fw = 0;
    uint32_t rc_applet = 0;
    uint32_t rc_hid = 0;
    uint32_t rc_time = 0;
    uint32_t rc_early_fs = 0;
    uint32_t rc_normal_fs = 0;
    uint32_t rc_mount = 0;
    uint32_t rc_win = 0;
    uint32_t hosversion = 0;
    uint32_t applet_type = SSSV_APPLET_TYPE_APPLICATION;
    int set_applet_type_after_init = 0;
    uint32_t applet_type_after_init = SSSV_APPLET_TYPE_APPLICATION;
    int has_win = 1;
    int has_user = 1;
    int win_calls = 0;
    int user_app_calls = 0;
    int libnx_time_calls = 0;
    int cwd_calls = 0;
    int early_open_calls = 0;
    int late_open_calls = 0;
    int setsys_get_calls = 0;
    uint32_t discovered_version = 0x160500u;  // 22.5.0
    int user_app_backend_failure = 0;

    // Fake fs service-guard reference model.
    int fs_calls = 0;
    int fs_guard_ref = 0;
    int fs_real_init_calls = 0;
    int fs_cleanup_calls = 0;
};

Fake g_f;
uint64_t g_tick = 0;

int64_t SinkOpen(void*, const char* path, int truncate_existing) {
    (void)path;
    const int call = g_f.sink_open_calls++;
    if (g_f.fail_open_on_call >= 0 && call == g_f.fail_open_on_call) {
        return (int64_t)(int32_t)g_f.fail_open_rc;
    }
    if (truncate_existing) g_f.sink_content.clear();
    return 0;
}

int64_t SinkWrite(void*, const char* bytes, size_t length) {
    g_f.sink_content.append(bytes, length);
    return 0;
}

void SinkClose(void*) {
    ++g_f.sink_close_calls;
}

const SssvBootSink kSink = { nullptr, SinkOpen, SinkWrite, SinkClose };

uint64_t Tick(void*) {
    return ++g_tick;
}

void Log(const char* name) {
    g_f.calls.push_back(name);
}

SssvEarlyResult OpSm(void*) { Log("smInitialize"); return g_f.rc_sm; }

SssvEarlyResult OpSetSysInit(void*) { Log("setsysInitialize"); return g_f.rc_setsys_init; }

SssvEarlyResult OpSetSysFw(void*, uint32_t* out) {
    Log("setsysGetFirmwareVersion");
    ++g_f.setsys_get_calls;
    if (g_f.rc_setsys_fw == 0 && out != nullptr) *out = g_f.discovered_version;
    return g_f.rc_setsys_fw;
}

void OpSetSysExit(void*) { Log("setsysExit"); }

uint32_t OpHosGet(void*) { return g_f.hosversion; }
void OpHosSet(void*, uint32_t version) { g_f.hosversion = version; }

SssvEarlyResult OpApplet(void*) {
    Log("appletInitialize");
    if (g_f.set_applet_type_after_init) {
        g_f.applet_type = g_f.applet_type_after_init;
    }
    return g_f.rc_applet;
}
SssvEarlyResult OpHid(void*) { Log("hidInitialize"); return g_f.rc_hid; }
SssvEarlyResult OpTime(void*) { Log("timeInitialize"); return g_f.rc_time; }
void OpInitTime(void*) { Log("__libnx_init_time"); ++g_f.libnx_time_calls; }

SssvEarlyResult OpFsInit(void*) {
    Log("fsInitialize");
    ++g_f.fs_calls;
    ++g_f.fs_guard_ref;
    if (g_f.fs_guard_ref == 1) {
        ++g_f.fs_real_init_calls;
        const uint32_t rc = (g_f.fs_calls == 1) ? g_f.rc_early_fs : g_f.rc_normal_fs;
        if (rc != 0) {
            ++g_f.fs_cleanup_calls;
            --g_f.fs_guard_ref;
            return rc;
        }
    }
    return 0;
}

void OpFsExit(void*) {
    Log("fsExit");
    if (g_f.fs_guard_ref > 0) {
        --g_f.fs_guard_ref;
        if (g_f.fs_guard_ref == 0) ++g_f.fs_cleanup_calls;
    }
}

SssvEarlyResult OpMount(void*) { Log("fsdevMountSdmc"); return g_f.rc_mount; }
void OpCwd(void*) { Log("__libnx_init_cwd"); ++g_f.cwd_calls; }
int OpHasWin(void*) { return g_f.has_win; }
SssvEarlyResult OpWin(void*) { Log("__nx_win_init"); ++g_f.win_calls; return g_f.rc_win; }
int OpHasUser(void*) { return g_f.has_user; }

void OpUser(void*) {
    Log("userAppInit");
    ++g_f.user_app_calls;
    if (g_f.user_app_backend_failure) {
        g_f.events.push_back("DIAG_BACKEND_FAILED");
        sssv_boot_diag_record(SSSV_BOOT_DIAG_BACKEND_FAILED, 0x1234, 1);
    }
}

int64_t OpEarlyOpen(void*) {
    Log("early_open_sink");
    ++g_f.early_open_calls;
    return sssv_boot_diag_attach(&kSink, 0);
}

int64_t OpLateOpen(void*) {
    Log("late_open_sink");
    ++g_f.late_open_calls;
    return sssv_boot_diag_attach(&kSink, 1);
}

int OpSinkReady(void*) { return sssv_boot_diag_ready(); }
uint32_t OpAppletType(void*) { return g_f.applet_type; }

void OpEmit(void*, SssvBootEvent event, int64_t value, int64_t extra) {
    g_f.events.push_back(sssv_boot_diag_event_name(event));
    sssv_boot_diag_record(event, value, extra);
}

void OpAbort(void*, SssvEarlyResult result) {
    g_f.aborts.push_back(result);
    sssv_boot_diag_close();
}

SssvEarlyBootOps MakeOps() {
    SssvEarlyBootOps ops{};
    ops.sm_initialize = OpSm;
    ops.setsys_initialize = OpSetSysInit;
    ops.setsys_get_firmware = OpSetSysFw;
    ops.setsys_exit = OpSetSysExit;
    ops.hosversion_get = OpHosGet;
    ops.hosversion_set = OpHosSet;
    ops.applet_initialize = OpApplet;
    ops.hid_initialize = OpHid;
    ops.time_initialize = OpTime;
    ops.libnx_init_time = OpInitTime;
    ops.fs_initialize = OpFsInit;
    ops.fs_exit = OpFsExit;
    ops.fsdev_mount_sdmc = OpMount;
    ops.libnx_init_cwd = OpCwd;
    ops.has_win_init = OpHasWin;
    ops.win_init = OpWin;
    ops.has_user_app_init = OpHasUser;
    ops.user_app_init = OpUser;
    ops.early_open_sink = OpEarlyOpen;
    ops.late_open_sink = OpLateOpen;
    ops.boot_sink_ready = OpSinkReady;
    ops.get_applet_type = OpAppletType;
    ops.emit = OpEmit;
    ops.abort = OpAbort;
    return ops;
}

void Reset() {
    sssv_boot_diag_shutdown();
    g_f = Fake{};
    g_tick = 0;
    SssvBootInfo info;
    info.path = SSSV_BOOT_DIAG_PATH;
    info.build_id = "m04a-bootdiag-test";
    info.run_id = "run-seq-01";
    info.tick = Tick;
    info.tick_user = nullptr;
    (void)sssv_boot_diag_init(&info);
}

int FindCall(const char* name) {
    for (size_t i = 0; i < g_f.calls.size(); ++i) {
        if (g_f.calls[i] == name) return (int)i;
    }
    return -1;
}

int FindEvent(const char* name, int start = 0) {
    for (size_t i = (size_t)start; i < g_f.events.size(); ++i) {
        if (g_f.events[i] == name) return (int)i;
    }
    return -1;
}

int CountCall(const char* name) {
    int n = 0;
    for (const auto& c : g_f.calls) if (c == name) ++n;
    return n;
}

int CountEvent(const char* name) {
    int n = 0;
    for (const auto& e : g_f.events) if (e == name) ++n;
    return n;
}

bool Contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

}  // namespace

int main() {
    // 1. Happy path: exact upstream order with early FS probe and balanced ref.
    {
        Reset();
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "happy path completes");
        const std::vector<std::string> expected_calls = {
            "smInitialize", "setsysInitialize", "setsysGetFirmwareVersion",
            "setsysExit", "fsInitialize", "early_open_sink", "appletInitialize",
            "hidInitialize", "timeInitialize", "__libnx_init_time", "fsInitialize",
            "fsExit", "fsdevMountSdmc", "__libnx_init_cwd", "__nx_win_init",
            "userAppInit",
        };
        Check(g_f.calls == expected_calls, "exact service call order and counts");
        Check(g_f.aborts.empty(), "happy path does not abort");
        Check(g_f.hosversion == g_f.discovered_version,
              "firmware version discovered and stored");
        Check(g_f.fs_calls == 2 && g_f.fs_real_init_calls == 1 &&
                  g_f.fs_guard_ref == 1 && g_f.fs_cleanup_calls == 0,
              "extra fs guard reference balanced; one real init, one ownership ref");
        Check(CountCall("fsExit") == 1, "one balancing fsExit");
        g_f.calls.clear();
        // Simulate upstream __appExit's final fsExit().
        OpFsExit(nullptr);
        Check(g_f.fs_guard_ref == 0 && g_f.fs_cleanup_calls == 1,
              "upstream __appExit fsExit cleans up exactly once");

        const std::vector<std::string> expected_events = {
            "APPINIT_ENTER", "SM_INIT_ENTER", "SM_INIT_RETURN",
            "HOSVERSION_DISCOVERY_ENTER", "HOSVERSION_DISCOVERY_RETURN",
            "EARLY_FS_INIT_ENTER", "EARLY_FS_INIT_RETURN",
            "APPLET_INIT_ENTER", "APPLET_INIT_RETURN",
            "HID_INIT_ENTER", "HID_INIT_RETURN",
            "TIME_INIT_ENTER", "TIME_INIT_RETURN",
            "LIBNX_TIME_INIT_ENTER", "LIBNX_TIME_INIT_RETURN",
            "NORMAL_FS_INIT_ENTER", "NORMAL_FS_INIT_RETURN",
            "NORMAL_FS_INIT_ALREADY_OWNED", "EARLY_FS_REF_RELEASE_ENTER",
            "EARLY_FS_REF_RELEASE_RETURN", "SD_MOUNT_ENTER", "SD_MOUNT_RETURN",
            "CWD_INIT_ENTER", "CWD_INIT_RETURN", "DEFAULT_WINDOW_ENTER",
            "DEFAULT_WINDOW_RETURN", "USER_APP_INIT_ENTER",
            "USER_APP_INIT_RETURN", "APPINIT_RETURN",
        };
        Check(g_f.events == expected_events, "exact boot event sequence");
        Check(Contains(g_f.sink_content, "SSSV-BOOT-DIAG v1\nBUILD=m04a-bootdiag-test\n"
                                         "RUN=run-seq-01\n"
                                         "PATH=/switch/sssvnx-game/native-boot.log\n"),
              "boot log header exact");
        Check(Contains(g_f.sink_content, "buffered=1\n"),
              "pre-sink events flushed retrospectively");
        Check(Contains(g_f.sink_content, "NORMAL_FS_INIT_ALREADY_OWNED value=1"),
              "already-owned fs state persisted");
        Check(Contains(g_f.sink_content, "APPINIT_RETURN"),
              "final appInit return persisted");
        Check(g_f.early_open_calls == 1 && g_f.late_open_calls == 0,
              "early sink used; late retry not needed");
        Check(g_f.user_app_calls == 1 && g_f.win_calls == 1,
              "userAppInit and default window called exactly once");
    }

    // 2. Loader-provided HOS version skips setsys discovery entirely.
    {
        Reset();
        g_f.hosversion = 0x160500u;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "pre-known version path completes");
        Check(CountCall("setsysInitialize") == 0 && CountCall("setsysExit") == 0,
              "setsys not touched when HOS version known");
        Check(CountEvent("HOSVERSION_DISCOVERY_SKIPPED") == 1,
              "version-discovery skip recorded");
    }

    // 3. setsys failure is nonfatal and does not call setsysExit paradoxically.
    {
        Reset();
        g_f.rc_setsys_init = 0x1234;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "setsys init failure does not abort startup");
        Check(CountCall("setsysGetFirmwareVersion") == 0 &&
                  CountCall("setsysExit") == 0,
              "failed setsys init not queried or exited");
        Check(g_f.hosversion == 0, "hosversion unchanged after failure");
        Check(g_f.events[4] == "HOSVERSION_DISCOVERY_RETURN",
              "discovery return still recorded");
    }

    // 4. Failure matrix: upstream-fatal services abort with exact result codes.
    struct Case {
        const char* label;
        uint32_t Fake::* field;
        uint32_t rc;
        SssvEarlyResult abort_code;
        const char* forbidden_call;
    };
    const Case cases[] = {
        { "sm", &Fake::rc_sm, 0x1111, SSSV_EARLY_ABORT_SM, "fsInitialize" },
        { "applet", &Fake::rc_applet, 0x2222, SSSV_EARLY_ABORT_AM, "hidInitialize" },
        { "hid", &Fake::rc_hid, 0x3333, SSSV_EARLY_ABORT_HID, "timeInitialize" },
        { "time", &Fake::rc_time, 0x4444, SSSV_EARLY_ABORT_TIME, "__libnx_init_time" },
    };
    for (const Case& c : cases) {
        Reset();
        g_f.*(c.field) = c.rc;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_ABORTED,
              c.label);
        Check(g_f.aborts.size() == 1 && g_f.aborts[0] == c.abort_code,
              c.label);
        Check(FindCall(c.forbidden_call) < 0,
              c.label);
        const int abort_ev = FindEvent("APPINIT_ABORT");
        Check(abort_ev >= 0 && abort_ev == (int)g_f.events.size() - 1,
              c.label);
    }

    // 5. Early fsInitialize failure is observer-only and nonfatal: normal
    //    fsInitialize retries at the upstream position, with no extra fsExit,
    //    and the late sink attempt runs after SD mount with late markers.
    {
        Reset();
        g_f.rc_early_fs = 0x7777;
        g_f.rc_normal_fs = 0;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "early fs failure does not abort startup");
        Check(g_f.fs_calls == 2 && g_f.fs_real_init_calls == 2 &&
                  g_f.fs_guard_ref == 1 && g_f.fs_cleanup_calls == 1,
              "failed early fs init cleaned up; normal init owns one ref");
        Check(CountCall("fsExit") == 0,
              "no balancing fsExit when early fsInitialize failed");
        Check(g_f.early_open_calls == 0 && g_f.late_open_calls == 1,
              "early open skipped; one late open attempted");
        Check(FindCall("fsdevMountSdmc") < FindCall("late_open_sink") &&
                  FindCall("late_open_sink") < FindCall("__libnx_init_cwd"),
              "late open occurs after SD mount and before cwd init");
        Check(Contains(g_f.sink_content,
                       "EARLY_FS_INIT_RETURN value=30583 extra=0"),
              "early fs failure raw Result persisted");
        Check(Contains(g_f.sink_content,
                       "BOOT_SINK_OPEN_RETURN value=0 extra=1"),
              "late sink open marked extra=1");
        Check(Contains(g_f.sink_content,
                       "EARLY_TRACE_READY value=0 extra=1"),
              "late trace ready marked extra=1");
        Check(!Contains(g_f.sink_content, "NORMAL_FS_INIT_ALREADY_OWNED"),
              "no already-owned marker when early init failed");
        Check(Contains(g_f.sink_content, "APPINIT_RETURN"),
              "startup continues through appInit return");
    }

    // 6. Early fs success + early sink-open failure still balances fs ref and
    //    retries the sink once after mount.
    {
        Reset();
        g_f.fail_open_on_call = 0;
        g_f.fail_open_rc = 0x307202u;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "sink open failure does not abort startup");
        Check(g_f.sink_open_calls == 2 && g_f.early_open_calls == 1 &&
                  g_f.late_open_calls == 1,
              "two bounded sink open attempts");
        Check(g_f.fs_guard_ref == 1 && g_f.fs_cleanup_calls == 0 &&
                  CountCall("fsExit") == 1,
              "extra fs ref balanced even when early sink failed");
        Check(Contains(g_f.sink_content, "BOOT_SINK_OPEN_RETURN value=3174914 extra=0 tick="),
              "first raw open failure recorded (buffered)");
        Check(Contains(g_f.sink_content, "BOOT_SINK_OPEN_RETURN value=0 extra=1"),
              "late success recorded after retry");
    }

    // 7. Normal fsInitialize failure (with early observer failed) aborts with
    //    upstream InitFail_FS and skips mount/late open.
    {
        Reset();
        g_f.rc_early_fs = 0x100;
        g_f.rc_normal_fs = 0x101;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_ABORTED,
              "normal fs failure aborts");
        Check(g_f.aborts.size() == 1 && g_f.aborts[0] == SSSV_EARLY_ABORT_FS,
              "normal fs failure uses InitFail_FS");
        Check(g_f.fs_guard_ref == 0 && g_f.fs_cleanup_calls == 2,
              "failed normal fs init cleaned up its guard ref");
        Check(FindCall("fsdevMountSdmc") < 0 && g_f.late_open_calls == 0,
              "no mount or late sink after fatal normal fs init");
    }

    // 8. fsdevMountSdmc failure is recorded but ignored (upstream behavior).
    {
        Reset();
        g_f.rc_mount = 0x8888;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "SD mount failure does not abort startup");
        Check(g_f.aborts.empty(), "no abort on mount failure");
        Check(Contains(g_f.sink_content, "SD_MOUNT_RETURN value=34952"),
              "mount raw Result persisted");
    }

    // 9. HID skipped when applet type is None; evaluated after applet init.
    {
        Reset();
        g_f.applet_type = SSSV_APPLET_TYPE_NONE;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "None applet path completes");
        Check(CountCall("hidInitialize") == 0, "hidInitialize skipped for None");
        Check(CountEvent("HID_INIT_SKIPPED") == 1, "HID skip event recorded");

        Reset();
        g_f.applet_type = SSSV_APPLET_TYPE_APPLICATION;
        g_f.set_applet_type_after_init = 1;
        g_f.applet_type_after_init = SSSV_APPLET_TYPE_NONE;
        ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "post-applet type change path completes");
        Check(CountCall("hidInitialize") == 0 &&
                  CountEvent("HID_INIT_SKIPPED") == 1,
              "HID skip decision uses post-applet type as upstream");
    }

    // 10. Default-window skipped/called and failure abort semantics.
    {
        Reset();
        g_f.has_win = 0;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "win init absent path completes");
        Check(g_f.win_calls == 0 && CountEvent("DEFAULT_WINDOW_SKIPPED") == 1,
              "default window absent recorded as skipped");

        Reset();
        g_f.rc_win = 0x9999;
        ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_ABORTED,
              "default window failure aborts");
        Check(g_f.aborts.size() == 1 && g_f.aborts[0] == SSSV_EARLY_ABORT_GFX,
              "default window failure uses BadGfxInit");
        Check(g_f.user_app_calls == 0 && CountEvent("USER_APP_INIT_ENTER") == 0,
              "userAppInit not reached after default-window abort");
    }

    // 11. userAppInit skipped; backend diagnostic failure inside userAppInit
    //     is recorded but does not prevent APPINIT_RETURN.
    {
        Reset();
        g_f.has_user = 0;
        SssvEarlyBootOps ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "userAppInit absent path completes");
        Check(g_f.user_app_calls == 0 && CountEvent("USER_APP_INIT_SKIPPED") == 1,
              "userAppInit absence recorded");

        Reset();
        g_f.user_app_backend_failure = 1;
        ops = MakeOps();
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_COMPLETE,
              "user diagnostic failure does not abort appInit");
        Check(Contains(g_f.sink_content, "DIAG_BACKEND_FAILED"),
              "user backend failure recorded in boot trace");
        Check(Contains(g_f.sink_content, "APPINIT_RETURN"),
              "appInit return still recorded after diagnostic failure");
    }

    // 12. Invalid ops table fails closed before any service call.
    {
        Reset();
        SssvEarlyBootOps ops = MakeOps();
        ops.abort = nullptr;
        Check(sssv_early_boot_sequence_run(&ops) == SSSV_EARLY_SEQUENCE_INVALID,
              "missing abort callback rejected");
        Check(g_f.calls.empty() && g_f.events.empty(),
              "invalid ops table performs no calls or events");
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
