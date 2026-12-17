/*
 * Host proof for the durable startup diagnostics core (M04A N08).
 *
 * The fake sink models an SD-card file: open(truncate) clears prior stale
 * content only when truncate is requested; write appends and can be made to
 * fail; tick counts calls. Every byte the production core emits must go
 * through this sink, never stdout/stderr.
 */

#include "../src/startup_diag.h"
#include "../src/run_state.h"
#include "../src/run_verdict.h"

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
    std::string content;
    int open_calls = 0;
    int close_calls = 0;
    int write_calls = 0;
    int fail_open_after = -1;      // -1 = never
    int fail_write_call = -1;      // 0-based write call that fails, -1 = never
    std::string last_path;
    int last_truncate = -1;
    uint64_t tick_value = 0;
    size_t max_write_len = 0;
};

FakeSink g_sink_instance;

int FakeOpen(void* user, const char* path, int truncate_existing) {
    FakeSink* s = static_cast<FakeSink*>(user);
    ++s->open_calls;
    s->last_path = path != nullptr ? path : "";
    s->last_truncate = truncate_existing;
    if (s->fail_open_after >= 0 && s->open_calls > s->fail_open_after) {
        return -7;
    }
    if (truncate_existing) {
        s->content.clear();  // stale evidence from an earlier run is removed
    }
    return 0;
}

int FakeWrite(void* user, const char* bytes, size_t length) {
    FakeSink* s = static_cast<FakeSink*>(user);
    if (length > s->max_write_len) {
        s->max_write_len = length;
    }
    if (s->fail_write_call >= 0 && s->write_calls == s->fail_write_call) {
        ++s->write_calls;
        return -9;
    }
    ++s->write_calls;
    s->content.append(bytes, length);
    return 0;
}

void FakeClose(void* user) {
    FakeSink* s = static_cast<FakeSink*>(user);
    ++s->close_calls;
}

uint64_t FakeTick(void* user) {
    FakeSink* s = static_cast<FakeSink*>(user);
    return ++s->tick_value;
}

const SssvDiagSink kSink = { &g_sink_instance, FakeOpen, FakeWrite, FakeClose, FakeTick };

void ResetSink() {
    g_sink_instance = FakeSink{};
}

int CountLines(const std::string& text) {
    int n = 0;
    for (char c : text) {
        if (c == '\n') {
            ++n;
        }
    }
    return n;
}

bool Contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

int main() {
    // 1. Successful durable creation + header identity.
    ResetSink();
    SssvDiagInfo info = { "/switch/sssv-game/native-diag.log",
                          "m04a-diag-20261214", "run-20261214-a" };
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_OK, "init succeeds with valid sink");
    Check(g_sink_instance.open_calls == 1, "open called exactly once");
    Check(g_sink_instance.last_path == info.path, "exact approved path passed to sink");
    Check(g_sink_instance.last_truncate == 1, "fresh run truncates stale content");
    Check(sssv_diag_initialized() == 1, "initialized after success");
    Check(sssv_diag_failed() == 0, "not failed after success");
    Check(Contains(g_sink_instance.content, "SSSV-DIAG v1\n"), "schema header present");
    Check(Contains(g_sink_instance.content, "BUILD=m04a-diag-20261214\n"),
          "build ID associated with log");
    Check(Contains(g_sink_instance.content, "RUN=run-20261214-a\n"),
          "run ID associated with log");
    Check(Contains(g_sink_instance.content, "PATH=/switch/sssv-game/native-diag.log\n"),
          "path recorded in header");

    // 2. Checkpoint names match the exact ordered enum table.
    static const char* const kExpectedNames[] = {
        "PREMAIN", "MAIN_ENTER", "RUN_STATE_RESET_ENTER", "RUN_STATE_RESET_RETURN",
        "ROM_PATH_SET", "GFX_JOB_INIT_ENTER", "GFX_JOB_INIT_RETURN",
        "PLATFORM_INIT_ENTER", "AUTO_SLEEP_ENTER", "AUTO_SLEEP_RETURN",
        "SOCKET_INIT_ENTER", "SOCKET_INIT_RETURN", "NXLINK_CONNECT_ENTER",
        "NXLINK_CONNECT_SKIPPED", "NXLINK_CONNECT_RETURN", "PLATFORM_INIT_RETURN",
        "LUS_INIT_ENTER", "LUS_CONTEXT_RETURN", "LUS_LOG_ENTER", "LUS_LOG_RETURN",
        "LUS_CONFIG_ENTER", "LUS_CONFIG_RETURN", "LUS_CVARS_ENTER", "LUS_CVARS_RETURN",
        "LUS_CONTROLDECK_ENTER", "LUS_CONTROLDECK_RETURN", "LUS_RESOURCE_ENTER",
        "LUS_RESOURCE_RETURN", "LUS_CONSOLE_ENTER", "LUS_CONSOLE_RETURN",
        "LUS_WINDOW_ENTER", "LUS_WINDOW_RETURN", "LUS_AUDIO_ENTER", "LUS_AUDIO_RETURN",
        "LUS_EVENTS_ENTER", "LUS_EVENTS_RETURN", "LUS_INIT_RETURN",
        "GAME_BOOT_ENTER", "GAME_ROM_ENTER", "GAME_ROM_RETURN", "GAME_ENTRY_ENTER",
        "GAME_ENTRY_RETURN", "GAME_BOOT_RETURN", "FIRST_GAME_FRAME_ENTER",
        "FIRST_GFX_PUMP_ENTER", "FIRST_GFX_PUMP_RETURN", "FIRST_GAME_FRAME_RETURN",
        "FIRST_GFX_JOB_DEQUEUED", "FIRST_GRAPHICS_DRAW_ENTER", "FIRST_GRAPHICS_STAGE",
        "FIRST_GRAPHICS_REJECT", "FIRST_GRAPHICS_DRAW_FAILED", "FIRST_GRAPHICS_PRESENT",
        "PRECHECK", "SHUTDOWN_ENTER", "LUS_SHUTDOWN_ENTER", "LUS_SHUTDOWN_RETURN",
        "VERDICT", "SHUTDOWN_RETURN",
    };
    Check(static_cast<int>(SSSV_DIAG_COUNT) == 59, "checkpoint enum count is 59");
    Check(static_cast<int>(sizeof(kExpectedNames) / sizeof(kExpectedNames[0])) == 59,
          "expected checkpoint name table is complete");
    bool names_ok = true;
    for (int i = 0; i < (int)SSSV_DIAG_COUNT; ++i) {
        const char* name = sssv_diag_checkpoint_name((SssvDiagCheckpoint)i);
        if (name == nullptr || std::strcmp(name, kExpectedNames[i]) != 0 ||
            !sssv_diag_checkpoint_is_valid((SssvDiagCheckpoint)i)) {
            names_ok = false;
        }
    }
    Check(names_ok, "every checkpoint has the exact expected ordered name");
    Check(sssv_diag_checkpoint_is_valid(SSSV_DIAG_COUNT) == 0, "out-of-range checkpoint invalid");

    // 3. Monotonic sequence, exact numeric values, negative/INT64_MIN handling.
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);
    sssv_diag_record(SSSV_DIAG_MAIN_ENTER, -1, 111);
    sssv_diag_record(SSSV_DIAG_SOCKET_INIT_RETURN, 0x80000001LL, 0);
    sssv_diag_record(SSSV_DIAG_FIRST_GAME_FRAME_RETURN, INT64_MIN, 42);
    Check(Contains(g_sink_instance.content, "#0 PREMAIN value=0 extra=0 tick=1\n"),
          "first record seq 0 with tick/value/extra");
    Check(Contains(g_sink_instance.content, "#1 MAIN_ENTER value=-1 extra=111 tick=2\n"),
          "negative value and extra preserved");
    Check(Contains(g_sink_instance.content, "#2 SOCKET_INIT_RETURN value=2147483649 extra=0 tick=3\n"),
          "unsigned 32-bit Result preserved as positive int64");
    Check(Contains(g_sink_instance.content, "#3 FIRST_GAME_FRAME_RETURN value=-9223372036854775808 extra=42 tick=4\n"),
          "INT64_MIN and extra preserved");
    // 4. Notes and run-id parsing/sanitization.
    sssv_diag_note("ARGV0", "/switch/sssv-game/sssv-nx.nro");
    sssv_diag_note("HOSTILE", "bad\nvalue with spaces");
    sssv_diag_note_int("APPLET_TYPE", 0);
    Check(Contains(g_sink_instance.content, "#4 NOTE ARGV0=/switch/sssv-game/sssv-nx.nro tick=5\n"),
          "string note format");
    Check(Contains(g_sink_instance.content, "bad_value_with_spaces"),
          "note value sanitizes newlines/spaces");
    sssv_diag_note("HOSTILE2", "x tick=99");
    Check(Contains(g_sink_instance.content, "HOSTILE2=x_tick_99"),
          "note value sanitizes '=' field ambiguity");
    Check(CountLines(g_sink_instance.content) == 12, "no injected extra line from note");
    Check(Contains(g_sink_instance.content, "#6 NOTE APPLET_TYPE=0 tick=7\n"),
          "integer note format");
    Check(Contains(g_sink_instance.content, "#7 NOTE HOSTILE2=x_tick_99 tick=8\n"),
          "hostile note tick= value is sanitized");
    Check(sssv_diag_run_id_valid("m04a-diag-run_01.2") == 1, "exported run-id validator accepts");
    Check(sssv_diag_run_id_valid("bad id") == 0, "exported run-id validator rejects space");
    Check(sssv_diag_status_reason() != nullptr &&
              std::strcmp(sssv_diag_status_reason(), "ok") == 0,
          "status reason is ok when initialized");
    Check(sssv_diag_unavailable() == 0, "initialized channel is available");

    char parsed[80];
    char arg0[] = "app.nro";
    char arg1[] = "--seconds=240";
    char arg2[] = "--run-id=m04a-diag-run_01.2";
    char* argv_ok[] = { arg0, arg1, arg2, nullptr };
    std::memset(parsed, 0, sizeof(parsed));
    Check(sssv_diag_parse_run_id(3, argv_ok, parsed, sizeof(parsed)) == 1,
          "valid run id parsed");
    Check(std::strcmp(parsed, "m04a-diag-run_01.2") == 0, "parsed run id exact");
    char bad2[] = "--run-id=bad id";
    char* argv_bad[] = { arg0, bad2, nullptr };
    Check(sssv_diag_parse_run_id(2, argv_bad, parsed, sizeof(parsed)) == 0,
          "run id with space rejected");
    char dot2[] = "--run-id=..";
    char* argv_dot[] = { arg0, dot2, nullptr };
    Check(sssv_diag_parse_run_id(2, argv_dot, parsed, sizeof(parsed)) == 0,
          "dot-only run id rejected");
    std::string too_long = "--run-id=" + std::string(70, 'a');
    char* argv_long[] = { arg0, &too_long[0], nullptr };
    Check(sssv_diag_parse_run_id(2, argv_long, parsed, sizeof(parsed)) == 0,
          "overlong run id rejected");
    Check(sssv_diag_parse_run_id(0, nullptr, parsed, sizeof(parsed)) == 0,
          "null argv handled");
    char dup1[] = "--run-id=first";
    char dup2[] = "--run-id=second";
    char* argv_dup[] = { arg0, dup1, dup2, nullptr };
    std::memset(parsed, 0x5A, sizeof(parsed));
    Check(sssv_diag_parse_run_id(3, argv_dup, parsed, sizeof(parsed)) == 0,
          "duplicate run id rejected");
    Check(parsed[0] == '\0', "duplicate run id clears header id");

    // 5. Repeated init does not reopen/truncate or alter any recorded bytes.
    const int open_before = g_sink_instance.open_calls;
    const std::string content_before = g_sink_instance.content;
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_OK, "repeated init is a successful no-op");
    Check(g_sink_instance.open_calls == open_before, "repeated init does not call open again");
    Check(g_sink_instance.content == content_before,
          "repeated init leaves the header and all records byte-identical");
    Check(g_sink_instance.max_write_len <= 512, "every sink write is bounded");

    // 6. Shutdown closes exactly once and is idempotent.
    sssv_diag_shutdown();
    Check(g_sink_instance.close_calls == 1, "shutdown closes sink once");
    Check(sssv_diag_initialized() == 0, "shutdown clears initialized");
    sssv_diag_shutdown();
    Check(g_sink_instance.close_calls == 1, "second shutdown is a no-op");
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);
    Check(g_sink_instance.content.size() == content_before.size(),
          "record after shutdown writes nothing");

    // 7. Stale log rejection: re-init with a new run truncates earlier content
    //    and no stale run ID survives.
    ResetSink();
    g_sink_instance.content = "SSSV-DIAG v1\nBUILD=old\nRUN=old-run\n#0 PREMAIN\n";
    SssvDiagInfo info2 = { info.path, "m04a-diag-20261214", "new-run" };
    Check(sssv_diag_init(&kSink, &info2) == SSSV_DIAG_OK, "re-init after shutdown succeeds");
    Check(!Contains(g_sink_instance.content, "old-run"), "stale run id removed by truncate");
    Check(!Contains(g_sink_instance.content, "BUILD=old"), "stale build removed by truncate");
    Check(Contains(g_sink_instance.content, "RUN=new-run\n"), "new run id recorded");
    Check(g_sink_instance.max_write_len > 0 && g_sink_instance.max_write_len <= 512,
          "durable open/header writes are bounded");
    sssv_diag_shutdown();

    // 8. Unavailable diagnostic filesystem: sticky failure, no false success,
    //    and no write/close attempts beyond the failed open.
    ResetSink();
    g_sink_instance.fail_open_after = 0;
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_ERR_OPEN, "failed open returns error");
    Check(sssv_diag_failed() == 1, "failed open marks diagnostic failure");
    Check(std::strcmp(sssv_diag_failure_reason(), "diag-open-failed") == 0,
          "failed open reason stable");
    Check(sssv_diag_initialized() == 0, "failed open is not initialized");
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);
    Check(g_sink_instance.write_calls == 0, "no writes after failed open");
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_ERR_OPEN, "repeated init returns stored failure");
    Check(g_sink_instance.open_calls == 1, "failed open is not retried");
    sssv_diag_shutdown();
    Check(g_sink_instance.close_calls == 0, "close not called when open failed");

    // 9. Write failure is sticky, bounded, and stops further writes.
    ResetSink();
    g_sink_instance.fail_write_call = 0;  // the header is written as one line block
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_ERR_WRITE, "header write failure reported");
    sssv_diag_shutdown();
    ResetSink();
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_OK, "fresh init for write failure");
    g_sink_instance.fail_write_call = 1;  // next record fails
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);  // write call 1 fails
    g_sink_instance.fail_write_call = -1;
    const int writes_after_failure = g_sink_instance.write_calls;
    sssv_diag_record(SSSV_DIAG_MAIN_ENTER, 0, 0);
    sssv_diag_note("KEY", "value");
    Check(g_sink_instance.write_calls == writes_after_failure, "writes stop after failure");
    Check(sssv_diag_failed() == 1, "write failure sticky");
    Check(std::strcmp(sssv_diag_failure_reason(), "diag-write-failed") == 0,
          "write failure reason stable");
    sssv_diag_shutdown();
    Check(g_sink_instance.close_calls == 1, "close called after write failure shutdown");

    // 10. Invalid configuration is rejected before touching the sink and is
    //     sticky/fail-closed until shutdown.
    ResetSink();
    Check(sssv_diag_init(nullptr, &info) == SSSV_DIAG_ERR_INVALID, "null sink rejected");
    Check(sssv_diag_unavailable() == 1, "invalid config makes diagnostics unavailable");
    Check(std::strcmp(sssv_diag_status_reason(), "diag-invalid-config") == 0,
          "invalid config status reason");
    Check(sssv_diag_init(&kSink, nullptr) == SSSV_DIAG_ERR_INVALID, "null info rejected");
    SssvDiagInfo bad_info = { "", "build", "run" };
    Check(sssv_diag_init(&kSink, &bad_info) == SSSV_DIAG_ERR_INVALID, "empty path rejected");
    Check(g_sink_instance.open_calls == 0, "invalid config never opens");
    SssvDiagSink bad_sink = kSink;
    bad_sink.write = nullptr;
    Check(sssv_diag_init(&bad_sink, &info) == SSSV_DIAG_ERR_INVALID, "null write callback rejected");
    Check(g_sink_instance.close_calls == 0, "invalid config never closes a sink");
    sssv_diag_shutdown();
    Check(sssv_diag_status_reason() != nullptr &&
              std::strcmp(sssv_diag_status_reason(), "diag-uninitialized") == 0,
          "shutdown leaves diagnostics unavailable, not ok");

    // 11. Record limit fails closed without wrapping sequence/partial line.
    ResetSink();
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_OK, "init for limit test");
    for (int i = 0; i < 300; ++i) {
        sssv_diag_record(SSSV_DIAG_PREMAIN, i, 0);
    }
    Check(sssv_diag_failed() == 1, "record limit sets failure");
    Check(std::strcmp(sssv_diag_failure_reason(), "diag-limit-exceeded") == 0,
          "limit failure reason stable");
    Check(!Contains(g_sink_instance.content, "#256 "), "sequence never exceeds record bound");
    sssv_diag_shutdown();

    // 12. Diagnostic failure never becomes a false PASS through run verdict.
    sssv_run_state_reset();
    ResetSink();
    g_sink_instance.fail_open_after = 0;
    (void)sssv_diag_init(&kSink, &info);
    SssvRunFacts facts;
    std::memset(&facts, 0, sizeof(facts));
    facts.game_linked = 1;
    facts.boot_ok = 1;
    facts.frames_run = 10;
    facts.game_frames = 10;
    facts.bounded = 1;
    facts.end_reason = SSSV_RUN_END_BOUNDED_DEADLINE;
    facts.diag_failed = sssv_diag_failed();
    facts.diag_reason = sssv_diag_failure_reason();
    char reason[192];
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "unavailable diagnostics cannot yield PASS");
    Check(std::strcmp(reason, "diag-open-failed") == 0,
          "unavailable diagnostics reason propagates to verdict");

    // 13. First failure preservation when a real game failure precedes diag.
    sssv_run_state_reset();
    Check(sssv_run_state_fail("game-boot") == 1, "game failure recorded first");
    Check(sssv_run_state_fail(sssv_diag_failure_reason()) == 0,
          "diagnostic failure cannot overwrite the first failure");
    sssv_run_state_reason(reason, sizeof(reason));
    Check(std::strcmp(reason, "game-boot") == 0, "first failure remains game-boot");
    Check(sssv_run_state_diag_first() == 0, "later diagnostic failure is not marked first");
    sssv_diag_shutdown();

    // 14. Late diagnostic write failure (simulating the final VERDICT record)
    //     makes the channel unavailable and forces the verdict to FAIL.
    sssv_run_state_reset();
    ResetSink();
    Check(sssv_diag_init(&kSink, &info) == SSSV_DIAG_OK, "init before late failure");
    g_sink_instance.fail_write_call = g_sink_instance.write_calls;
    sssv_diag_record(SSSV_DIAG_VERDICT, SSSV_RUN_PASS, 0);
    Check(sssv_diag_unavailable() == 1, "late write failure makes diagnostics unavailable");
    Check(std::strcmp(sssv_diag_status_reason(), "diag-write-failed") == 0,
          "late write failure reason");
    facts.diag_failed = sssv_diag_unavailable();
    facts.diag_reason = sssv_diag_status_reason();
    facts.diag_first = sssv_run_state_diag_first();
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "late diagnostic write failure cannot yield PASS");
    Check(std::strcmp(reason, "diag-write-failed") == 0,
          "late diagnostic write failure reason reaches verdict");
    sssv_diag_shutdown();

    // 15. Never-initialized diagnostics are unavailable and cannot PASS.
    sssv_run_state_reset();
    facts.diag_failed = sssv_diag_unavailable();
    facts.diag_reason = sssv_diag_status_reason();
    facts.diag_first = 0;
    Check(sssv_diag_unavailable() == 1, "never-initialized diagnostics unavailable");
    Check(std::strcmp(sssv_diag_status_reason(), "diag-uninitialized") == 0,
          "never-initialized status reason");
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "never-initialized diagnostics cannot yield PASS");
    Check(std::strcmp(reason, "diag-uninitialized") == 0,
          "never-initialized reason reaches verdict");

    // 16. Failure hook fires once on first failure with the sticky reason.
    static char hook_reason[64];
    static int hook_calls;
    hook_reason[0] = '\0';
    hook_calls = 0;
    sssv_diag_set_failure_hook([](const char* why) {
        ++hook_calls;
        std::snprintf(hook_reason, sizeof(hook_reason), "%s", why != nullptr ? why : "");
    });
    ResetSink();
    g_sink_instance.fail_open_after = 0;
    (void)sssv_diag_init(&kSink, &info);
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);
    Check(hook_calls == 1, "failure hook invoked exactly once");
    Check(std::strcmp(hook_reason, "diag-open-failed") == 0, "failure hook receives reason");
    sssv_diag_set_failure_hook(nullptr);
    sssv_diag_shutdown();

    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
