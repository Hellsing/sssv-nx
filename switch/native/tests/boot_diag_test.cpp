/*
 * Host proof for the portable early boot-stage diagnostic channel
 * (/switch/sssvnx-game/native-boot.log, schema SSSV-BOOT-DIAG v1).
 */

#include "../src/boot_diag.h"
#include "../src/startup_diag.h"

#include <cstdio>
#include <cstring>
#include <string>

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

struct FakeSink {
    std::string path;
    std::string content;
    int open_calls = 0;
    int close_calls = 0;
    int write_calls = 0;
    uint32_t fail_open_rc = 0;
    uint32_t fail_write_rc = 0;
    int fail_write_on_call = -1;  // 0-based; -1 never
    uint64_t ticks = 100;
};

FakeSink g_sink;
FakeSink g_other_sink;
uint64_t g_tick_base = 0;

int64_t SinkOpen(void* user, const char* path, int truncate_existing) {
    FakeSink* s = static_cast<FakeSink*>(user);
    ++s->open_calls;
    s->path = path ? path : "";
    if (s->fail_open_rc) return (int64_t)(int32_t)s->fail_open_rc;
    if (truncate_existing) s->content.clear();
    return 0;
}

int64_t SinkWrite(void* user, const char* bytes, size_t length) {
    FakeSink* s = static_cast<FakeSink*>(user);
    if (s->fail_write_on_call >= 0 && s->write_calls == s->fail_write_on_call) {
        ++s->write_calls;
        return (int64_t)(int32_t)(s->fail_write_rc ? s->fail_write_rc : 0x307202u);
    }
    ++s->write_calls;
    s->content.append(bytes, length);
    return 0;
}

void SinkClose(void* user) {
    FakeSink* s = static_cast<FakeSink*>(user);
    ++s->close_calls;
}

uint64_t FakeTick(void*) {
    return ++g_tick_base;
}

const SssvBootSink kSink = { &g_sink, SinkOpen, SinkWrite, SinkClose };
const SssvBootSink kOtherSink = { &g_other_sink, SinkOpen, SinkWrite, SinkClose };

void Reset() {
    sssv_boot_diag_shutdown();
    g_sink = FakeSink{};
    g_other_sink = FakeSink{};
    g_tick_base = 0;
}

bool Contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

int CountLines(const std::string& text) {
    int n = 0;
    for (char c : text) if (c == '\n') ++n;
    return n;
}

int CountOccurrences(const std::string& text, const char* needle) {
    int n = 0;
    size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++n;
        pos += std::strlen(needle);
    }
    return n;
}

SssvBootInfo Info(const char* build = "m04a-bootdiag-test",
                  const char* run = "run-boot-01") {
    SssvBootInfo info;
    info.path = SSSV_BOOT_DIAG_PATH;
    info.build_id = build;
    info.run_id = run;
    info.tick = FakeTick;
    info.tick_user = nullptr;
    return info;
}

int LineIndex(const std::string& text, const char* needle) {
    int line = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        std::string row = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        if (row.find(needle) != std::string::npos) return line;
        if (end == std::string::npos) break;
        pos = end + 1;
        ++line;
    }
    return -1;
}

}  // namespace

int main() {
    // 1. Header, buffered pre-sink events, retrospective marking, then live
    //    sink-open and ready events with monotonically increasing sequence.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init accepts fixed path/build/run");
        Check(sssv_boot_diag_ready() == 0 && sssv_boot_diag_attached() == 0,
              "not ready before sink attach");
        sssv_boot_diag_record(SSSV_BOOT_APPINIT_ENTER, 0, 0);
        sssv_boot_diag_record(SSSV_BOOT_SM_INIT_ENTER, 0, 0);
        sssv_boot_diag_record(SSSV_BOOT_SM_INIT_RETURN, 0x2A1E02LL, 0);
        Check(sssv_boot_diag_pending_count() == 3, "three pre-sink events buffered");
        Check(g_sink.open_calls == 0 && g_sink.content.empty(),
              "buffered events are not durable before sink attach");
        Check(sssv_boot_diag_bytes_written() == 0 && sssv_boot_diag_failed() == 0,
              "pre-sink state reports no durable bytes and no failure");

        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "early sink attach succeeds");
        Check(g_sink.open_calls == 1 && g_sink.path == SSSV_BOOT_DIAG_PATH,
              "sink open called once with exact fixed path");
        Check(Contains(g_sink.content, "SSSV-BOOT-DIAG v1\nBUILD=m04a-bootdiag-test\n"
                                       "RUN=run-boot-01\n"
                                       "PATH=/switch/sssvnx-game/native-boot.log\n"),
              "header schema/build/run/path exact");
        Check(Contains(g_sink.content,
                       "#0 APPINIT_ENTER value=0 extra=0 tick=1 buffered=1\n"),
              "first buffered record exact");
        Check(Contains(g_sink.content,
                       "#1 SM_INIT_ENTER value=0 extra=0 tick=2 buffered=1\n"),
              "second buffered record exact");
        Check(Contains(g_sink.content,
                       ("#2 SM_INIT_RETURN value=" + std::to_string(0x2A1E02LL) +
                        " extra=0 tick=3 buffered=1\n").c_str()),
              "raw numeric Result preserved in buffered record");
        Check(Contains(g_sink.content,
                       "#3 BOOT_SINK_OPEN_RETURN value=0 extra=0 tick=4\n"),
              "sink-open success record live after buffered flush");
        Check(Contains(g_sink.content,
                       "#4 EARLY_TRACE_READY value=0 extra=0 tick=5\n"),
              "early trace ready record live");
        Check(sssv_boot_diag_ready() == 1 && sssv_boot_diag_attached() == 1,
              "ready and attached after successful attach");
        Check(sssv_boot_diag_pending_count() == 0, "pending queue drained");
        Check(sssv_boot_diag_bytes_written() == g_sink.content.size(),
              "byte counter equals actual bytes written");
        Check(sssv_boot_diag_records_written() == 5,
              "records-written count includes flushed buffered + live events");

        // Live records, including negative/INT64_MIN formatting.
        sssv_boot_diag_record(SSSV_BOOT_APPLET_INIT_ENTER, -1, INT64_MIN);
        sssv_boot_diag_record(SSSV_BOOT_APPLET_INIT_RETURN, 0x80000001LL, 0);
        Check(Contains(g_sink.content,
                       "#5 APPLET_INIT_ENTER value=-1 extra=-9223372036854775808 tick=6\n"),
              "live record preserves negative and INT64_MIN");
        Check(Contains(g_sink.content,
                       "#6 APPLET_INIT_RETURN value=2147483649 extra=0 tick=7\n"),
              "live record preserves unsigned 32-bit Result as positive int64");
        Check(CountOccurrences(g_sink.content, " buffered=1") == 3,
              "only pre-sink records are marked buffered=1");
        Check(sssv_boot_diag_bytes_written() == g_sink.content.size(),
              "byte counter tracks live writes exactly");

        // Repeated attach must not reopen or truncate later evidence.
        const std::string before = g_sink.content;
        Check(sssv_boot_diag_attach(&kSink, 1) == 0,
              "repeat attach is successful no-op");
        Check(g_sink.open_calls == 1 && g_sink.content == before,
              "repeat attach never reopens or truncates");
        Check(sssv_boot_diag_attempts() == 1, "repeat attach does not consume attempt");
    }

    // 2. Stale-run rejection: truncating open removes old run/build content.
    {
        Reset();
        g_sink.content = "SSSV-BOOT-DIAG v1\nBUILD=old\nRUN=old-run\n#0 OLD\n";
        SssvBootInfo info = Info("new-build", "new-run");
        Check(sssv_boot_diag_init(&info) == 0, "re-init for stale run");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "attach truncates stale boot log");
        Check(!Contains(g_sink.content, "old-run") &&
                  !Contains(g_sink.content, "BUILD=old") &&
                  !Contains(g_sink.content, "OLD"),
              "stale run/build/records cannot survive truncation");
        Check(Contains(g_sink.content, "BUILD=new-build\n") &&
                  Contains(g_sink.content, "RUN=new-run\n"),
              "new run identity recorded");
    }

    // 3. Invalid configuration fails closed before any sink access.
    {
        Reset();
        SssvBootInfo bad_path = Info();
        bad_path.path = "/switch/sssvnx-game/other.log";
        Check(sssv_boot_diag_init(&bad_path) == -1, "unapproved path rejected");
        Check(sssv_boot_diag_failed() == 1, "invalid path marks failure");
        Check(std::strcmp(sssv_boot_diag_status_reason(), "invalid-config") == 0,
              "invalid path reason stable");
        Check(sssv_boot_diag_attach(&kSink, 0) != 0 && g_sink.open_calls == 0,
              "invalid config never opens sink");
        SssvBootInfo bad_build = Info("bad build!", "run");
        Check(sssv_boot_diag_init(&bad_build) == -1, "invalid build ID rejected");
        SssvBootInfo null_info = Info();
        null_info.path = nullptr;
        Check(sssv_boot_diag_init(&null_info) == -1, "null path rejected");
        Reset();
        SssvBootInfo unset_run = Info("build-ok", "bad run id");
        Check(sssv_boot_diag_init(&unset_run) == 0, "invalid run id falls back");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "attach after invalid run");
        Check(Contains(g_sink.content, "RUN=unset\n"),
              "unset run id explicit in header");
    }

    // 4. Bounded sink-open retry: early failure is recorded; late success
    //    flushes all earlier evidence in sequence order and marks late.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init for retry test");
        sssv_boot_diag_record(SSSV_BOOT_APPINIT_ENTER, 0, 0);
        g_sink.fail_open_rc = 0x307202u;
        Check(sssv_boot_diag_attach(&kSink, 0) == 0x307202,
              "early sink-open failure returns raw Result");
        Check(sssv_boot_diag_failed() == 1 && sssv_boot_diag_ready() == 0,
              "failed early open leaves channel failed/not ready");
        Check(sssv_boot_diag_attempts() == 1, "first open attempt counted");
        Check(sssv_boot_diag_pending_count() == 2,
              "sink-open failure event buffered with earlier event");
        sssv_boot_diag_record(SSSV_BOOT_SM_INIT_ENTER, 0, 0);
        sssv_boot_diag_record(SSSV_BOOT_SM_INIT_RETURN, 0, 0);
        g_sink.fail_open_rc = 0;
        Check(sssv_boot_diag_attach(&kSink, 1) == 0,
              "late bounded retry succeeds");
        Check(g_sink.open_calls == 2 && sssv_boot_diag_attempts() == 2,
              "late retry was second open attempt");
        Check(Contains(g_sink.content,
                       "#0 APPINIT_ENTER value=0 extra=0 tick=1 buffered=1\n"),
              "early event before failed open preserved");
        Check(Contains(g_sink.content,
                       ("#1 BOOT_SINK_OPEN_RETURN value=" + std::to_string(0x307202LL) +
                        " extra=0 tick=2 buffered=1\n").c_str()),
              "failed open raw result recorded as buffered event");
        Check(Contains(g_sink.content,
                       "#4 BOOT_SINK_OPEN_RETURN value=0 extra=1 tick=5\n"),
              "late open success marked extra=1 live");
        Check(Contains(g_sink.content,
                       "#5 EARLY_TRACE_READY value=0 extra=1 tick=6\n"),
              "late trace-ready marked extra=1");
        Check(LineIndex(g_sink.content, "#0 ") < LineIndex(g_sink.content, "#1 ") &&
                  LineIndex(g_sink.content, "#1 ") < LineIndex(g_sink.content, "#4 "),
              "late flush preserves monotonic sequence order");
        Check(sssv_boot_diag_ready() == 1 && sssv_boot_diag_failed() == 0,
              "successful retry clears failed state but keeps sticky error");
        Check(sssv_boot_diag_last_error() == 0x307202,
              "sticky last error preserved after retry");
        Check(std::strcmp(sssv_boot_diag_status_reason(), "ok-after-retry") == 0,
              "status exposes retry history");
        sssv_boot_diag_record(SSSV_BOOT_APPLET_INIT_ENTER, 0, 0);
        Check(Contains(g_sink.content, "#6 APPLET_INIT_ENTER value=0 extra=0 tick=7\n"),
              "post-retry live sequence continues after buffered records");
    }

    // 5. Exactly two bounded open attempts; third call does not touch sink.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init for max-attempt test");
        g_sink.fail_open_rc = 0x2A1E02u;
        Check(sssv_boot_diag_attach(&kSink, 0) == 0x2A1E02, "first open fails raw");
        g_sink.fail_open_rc = 0x30B402u;
        Check(sssv_boot_diag_attach(&kSink, 1) == 0x30B402, "second open fails raw");
        Check(g_sink.open_calls == 2, "two open calls made");
        g_sink.fail_open_rc = 0;
        Check(sssv_boot_diag_attach(&kSink, 1) == 0x30B402,
              "third attach returns last error without retry");
        Check(g_sink.open_calls == 2, "no unlimited open retry loop");
        Check(sssv_boot_diag_failed() == 1 && sssv_boot_diag_ready() == 0,
              "channel remains failed after attempts exhausted");
    }

    // 6. Write failure is fatal/sticky, preserves counters, stops writes.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init for write failure");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "attach before write failure");
        const size_t bytes_before = sssv_boot_diag_bytes_written();
        const uint32_t records_before = sssv_boot_diag_records_written();
        g_sink.fail_write_on_call = g_sink.write_calls;
        g_sink.fail_write_rc = 0x30B602u;
        sssv_boot_diag_record(SSSV_BOOT_APPLET_INIT_ENTER, 0, 0);
        Check(sssv_boot_diag_failed() == 1, "write failure sticky/fatal");
        Check(std::strcmp(sssv_boot_diag_status_reason(), "write-failed") == 0,
              "write failure reason");
        Check(sssv_boot_diag_last_error() == 0x30B602, "raw write Result retained");
        Check(sssv_boot_diag_bytes_written() == bytes_before &&
                  sssv_boot_diag_records_written() == records_before,
              "failed record not counted as written");
        const int writes_after = g_sink.write_calls;
        g_sink.fail_write_on_call = -1;
        sssv_boot_diag_record(static_cast<SssvBootEvent>(9999), 0, 0);  // invalid event
        sssv_boot_diag_record(SSSV_BOOT_MAIN_ENTER, 0, 0);
        Check(g_sink.write_calls == writes_after, "no writes after fatal failure");
    }

    // 7. Record limit fails closed at 256 without wrapping sequence.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init for record-bound test");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "attach before record-bound test");
        for (int i = 0; i < 300; ++i) {
            sssv_boot_diag_record(SSSV_BOOT_MAIN_ENTER, i, 0);
        }
        Check(sssv_boot_diag_failed() == 1, "record limit sets fatal");
        Check(std::strcmp(sssv_boot_diag_status_reason(), "limit-exceeded") == 0,
              "record limit reason");
        Check(sssv_boot_diag_records_written() <= SSSV_BOOT_DIAG_MAX_RECORDS,
              "records never exceed bound");
        Check(!Contains(g_sink.content, "#300 "), "sequence never reaches 300");
        const size_t size_before = g_sink.content.size();
        sssv_boot_diag_record(SSSV_BOOT_MAIN_ENTER, 999, 999);
        Check(g_sink.content.size() == size_before, "no partial write after limit");
    }

    // 8. Invalid event and close/shutdown idempotence.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init for close test");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "attach for close test");
        const size_t size_before = g_sink.content.size();
        sssv_boot_diag_record(static_cast<SssvBootEvent>(9999), 1, 2);
        Check(g_sink.content.size() == size_before, "invalid event is a no-op");
        sssv_boot_diag_close();
        Check(g_sink.close_calls == 1, "close calls sink close once");
        Check(sssv_boot_diag_ready() == 0 && sssv_boot_diag_attached() == 0,
              "close clears ready/attached");
        sssv_boot_diag_close();
        Check(g_sink.close_calls == 1, "second close is idempotent");
        sssv_boot_diag_record(SSSV_BOOT_MAIN_ENTER, 0, 0);
        Check(g_sink.content.size() == size_before, "no writes after close");
        sssv_boot_diag_shutdown();
        Check(g_sink.close_calls == 1, "shutdown after close does not double-close");
    }

    // 9. Two diagnostic-channel ownership: later native startup diag open
    //    (/native-diag.log) cannot truncate or disable the boot channel.
    {
        Reset();
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "boot channel init");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0, "boot channel attach");
        sssv_boot_diag_record(SSSV_BOOT_APPLET_INIT_ENTER, 0, 0);
        const std::string boot_before = g_sink.content;

        SssvDiagSink startup_sink = {
            &g_other_sink,
            [](void* user, const char* path, int truncate_existing) -> int {
                return (int)SinkOpen(user, path, truncate_existing);
            },
            [](void* user, const char* bytes, size_t len) -> int {
                return (int)SinkWrite(user, bytes, len);
            },
            [](void* user) { SinkClose(user); },
            nullptr,
        };
        SssvDiagInfo diag_info = {
            "/switch/sssvnx-game/native-diag.log", "m04a-bootdiag-test", "run-boot-01"
        };
        Check(sssv_diag_init(&startup_sink, &diag_info) == SSSV_DIAG_OK,
              "later startup diagnostic opens independent path");
        Check(g_other_sink.path == "/switch/sssvnx-game/native-diag.log",
              "startup diagnostic path remains native-diag.log");
        Check(g_sink.content == boot_before && g_sink.open_calls == 1,
              "startup diag init does not touch/truncate boot log");
        sssv_boot_diag_record(SSSV_BOOT_USER_APP_INIT_ENTER, 0, 0);
        Check(Contains(g_sink.content, "USER_APP_INIT_ENTER"),
              "boot log continues accepting events after startup diag init");
        sssv_diag_shutdown();
        Check(g_other_sink.close_calls == 1, "startup diag closes its own sink");
        sssv_boot_diag_record(SSSV_BOOT_USER_APP_INIT_RETURN, 0, 0);
        Check(Contains(g_sink.content, "USER_APP_INIT_RETURN"),
              "boot log remains independent after startup diag shutdown");
        Check(sssv_boot_diag_ready() == 1, "boot channel remains ready");
        sssv_boot_diag_close();
        Check(g_sink.close_calls == 1 && g_other_sink.close_calls == 1,
              "each channel closes exactly its own sink");
    }

    // 10. Pre-init record is ignored; pending-queue overflow is sticky even
    //     after a later attach succeeds and flushes the retained prefix.
    {
        Reset();
        sssv_boot_diag_record(SSSV_BOOT_APPINIT_ENTER, 0, 0);
        Check(sssv_boot_diag_pending_count() == 0 &&
                  std::strcmp(sssv_boot_diag_status_reason(), "uninitialized") == 0,
              "record before init ignored");
        SssvBootInfo info = Info();
        Check(sssv_boot_diag_init(&info) == 0, "init after pre-init record");
        for (uint32_t i = 0; i < SSSV_BOOT_DIAG_MAX_PENDING + 4u; ++i) {
            sssv_boot_diag_record(SSSV_BOOT_MAIN_ENTER, (int64_t)i, 0);
        }
        Check(sssv_boot_diag_pending_count() == (int)SSSV_BOOT_DIAG_MAX_PENDING,
              "pending queue bounded at 32");
        Check(sssv_boot_diag_failed() == 1 &&
                  std::strcmp(sssv_boot_diag_status_reason(),
                              "pending-limit-exceeded") == 0,
              "pending overflow is sticky failure");
        Check(sssv_boot_diag_attach(&kSink, 0) == 0,
              "attach still opens after pending overflow");
        Check(Contains(g_sink.content, "DIAG_STICKY_FAILURE"),
              "sticky failure recorded once sink exists");
        Check(sssv_boot_diag_failed() == 1 &&
                  std::strcmp(sssv_boot_diag_status_reason(),
                              "pending-limit-exceeded") == 0,
              "pending data loss remains distinguishable after attach");
        Check(sssv_boot_diag_records_written() == SSSV_BOOT_DIAG_MAX_PENDING + 3u,
              "only retained pending records plus sticky/ready events written");
    }

    // 11. Event-name table completeness/order.
    {
        static const char* const kNames[] = {
            "APPINIT_ENTER", "SM_INIT_ENTER", "SM_INIT_RETURN",
            "HOSVERSION_DISCOVERY_ENTER", "HOSVERSION_DISCOVERY_RETURN",
            "HOSVERSION_DISCOVERY_SKIPPED", "EARLY_FS_INIT_ENTER",
            "EARLY_FS_INIT_RETURN", "EARLY_FS_REF_RELEASE_ENTER",
            "EARLY_FS_REF_RELEASE_RETURN", "BOOT_SINK_OPEN_RETURN",
            "EARLY_TRACE_READY", "APPLET_INIT_ENTER", "APPLET_INIT_RETURN",
            "HID_INIT_ENTER", "HID_INIT_RETURN", "HID_INIT_SKIPPED",
            "TIME_INIT_ENTER", "TIME_INIT_RETURN", "LIBNX_TIME_INIT_ENTER",
            "LIBNX_TIME_INIT_RETURN", "NORMAL_FS_INIT_ENTER",
            "NORMAL_FS_INIT_RETURN", "NORMAL_FS_INIT_ALREADY_OWNED",
            "SD_MOUNT_ENTER", "SD_MOUNT_RETURN", "CWD_INIT_ENTER",
            "CWD_INIT_RETURN", "DEFAULT_WINDOW_ENTER", "DEFAULT_WINDOW_RETURN",
            "DEFAULT_WINDOW_SKIPPED", "USER_APP_INIT_ENTER",
            "USER_APP_INIT_RETURN", "USER_APP_INIT_SKIPPED", "APPINIT_RETURN",
            "APPINIT_ABORT", "MAIN_ENTER", "USER_APP_EXIT_ENTER",
            "DIAG_FS_OPEN_ENTER", "DIAG_FS_OPEN_RETURN",
            "DIAG_FILE_DELETE_ENTER", "DIAG_FILE_DELETE_RETURN",
            "DIAG_FILE_CREATE_ENTER", "DIAG_FILE_CREATE_RETURN",
            "DIAG_FILE_OPEN_ENTER", "DIAG_FILE_OPEN_RETURN",
            "DIAG_HEADER_WRITE_ENTER", "DIAG_HEADER_WRITE_RETURN",
            "DIAG_RECORD_WRITE_ENTER", "DIAG_RECORD_WRITE_RETURN",
            "DIAG_FLUSH_ENTER", "DIAG_FLUSH_RETURN", "DIAG_BACKEND_READY",
            "DIAG_BACKEND_FAILED", "DIAG_STICKY_FAILURE",
        };
        Check((int)SSSV_BOOT_EVENT_COUNT == 55, "event enum count is 55");
        Check(sizeof(kNames) / sizeof(kNames[0]) == 55, "expected names complete");
        bool names_ok = true;
        for (int i = 0; i < (int)SSSV_BOOT_EVENT_COUNT; ++i) {
            const char* n = sssv_boot_diag_event_name((SssvBootEvent)i);
            if (n == nullptr || std::strcmp(n, kNames[i]) != 0 ||
                !sssv_boot_diag_event_valid((SssvBootEvent)i)) {
                names_ok = false;
            }
        }
        Check(names_ok, "all event names exact and ordered");
        Check(!sssv_boot_diag_event_valid(SSSV_BOOT_EVENT_COUNT),
              "out-of-range event invalid");
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
