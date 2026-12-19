/*
 * Host regression for the native run verdict and the shared first-failure
 * record. Reproduces the reported defect: one good frame followed by an error
 * used to produce RESULT: PASS.
 */

#include "../src/run_state.h"
#include "../src/run_verdict.h"

#include <cstdio>
#include <cstring>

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

SssvRunFacts CleanFacts() {
    SssvRunFacts facts;
    std::memset(&facts, 0, sizeof(facts));
    facts.game_linked = 1;
    facts.boot_ok = 1;
    facts.frames_run = 120;
    facts.game_frames = 120;
    facts.bounded = 1;
    facts.end_reason = SSSV_RUN_END_BOUNDED_DEADLINE;
    return facts;
}

SssvRunFacts NormalFacts() {
    SssvRunFacts facts = CleanFacts();
    facts.bounded = 0;
    facts.end_reason = SSSV_RUN_END_USER_REQUEST;
    return facts;
}
}  // namespace

int main() {
    char reason[192];

    // A clean bounded game run passes.
    SssvRunFacts facts = CleanFacts();
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PASS,
          "clean run passes");
    Check(std::strcmp(reason, "ok") == 0, "clean reason is ok");

    // One good frame followed by an error must fail and keep the first reason.
    sssv_run_state_reset();
    Check(sssv_run_state_fail("rom-read failures=1") == 1, "first failure recorded");
    Check(sssv_run_state_fail("graphics refused") == 0, "second failure does not overwrite");
    Check(sssv_run_state_count() == 2, "failure count includes both reports");
    sssv_run_state_reason(reason, sizeof(reason));
    Check(std::strcmp(reason, "rom-read failures=1") == 0, "first reason is preserved");
    facts = CleanFacts();
    facts.failure_active = sssv_run_state_failed();
    facts.failure_reason = reason;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "a clean frame count cannot mask a failure");
    Check(std::strstr(reason, "rom-read") != nullptr, "the verdict names the first failure");

    // Zero frames is a failure, not a platform success.
    facts = CleanFacts();
    facts.frames_run = 0;
    facts.game_frames = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "zero run frames fail");
    Check(std::strcmp(reason, "no-run-frame") == 0, "zero-frame reason is explicit");

    // A run that executed one frame and then stalled fails.
    facts = CleanFacts();
    facts.game_frames = 1;
    facts.frames_run = 1;
    facts.stalled = 1;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "a stall after one frame fails");
    Check(std::strcmp(reason, "run-stalled") == 0, "stall reason is explicit");

    // A bounded loop that exits without the deadline is not a bounded pass.
    facts = CleanFacts();
    facts.end_reason = SSSV_RUN_END_NONE;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "bounded early exit without a deadline fails");
    Check(std::strcmp(reason, "run-ended-early") == 0,
          "bounded early exit reason preserved");
    facts = CleanFacts();
    facts.end_reason = SSSV_RUN_END_USER_REQUEST;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "bounded run ended by user request fails closed");
    Check(std::strcmp(reason, "run-ended-early") == 0,
          "bounded user exit is still an early test exit");
    facts = CleanFacts();
    facts.end_reason = SSSV_RUN_END_PLATFORM_REQUEST;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "bounded run ended by platform request fails closed");
    Check(std::strcmp(reason, "run-ended-early") == 0,
          "bounded platform early exit reason preserved");

    // Normal interactive mode has no deadline and passes only on a legitimate
    // user or platform exit request.
    facts = NormalFacts();
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PASS,
          "normal run with user exit passes");
    Check(std::strcmp(reason, "user-exit") == 0,
          "normal user exit reason is explicit");
    facts = NormalFacts();
    facts.end_reason = SSSV_RUN_END_PLATFORM_REQUEST;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PASS,
          "normal run with platform exit passes");
    Check(std::strcmp(reason, "platform-exit") == 0,
          "normal platform exit reason is explicit");
    facts = NormalFacts();
    facts.end_reason = SSSV_RUN_END_NONE;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "normal run without an exit reason fails");
    Check(std::strcmp(reason, "run-ended-without-exit") == 0,
          "normal missing exit reason is explicit");
    facts = NormalFacts();
    facts.end_reason = SSSV_RUN_END_BOUNDED_DEADLINE;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "normal run cannot pass on a bounded deadline");
    Check(std::strcmp(reason, "unexpected-deadline") == 0,
          "unexpected deadline in normal mode is explicit");
    facts = NormalFacts();
    facts.frames_run = 0;
    facts.game_frames = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "normal run with zero frames still fails");
    Check(std::strcmp(reason, "no-run-frame") == 0,
          "normal zero-frame reason is no-run-frame");
    facts = NormalFacts();
    facts.frames_run = 0;
    facts.game_frames = 5;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "normal run without a loop frame fails");
    Check(std::strcmp(reason, "no-run-frame") == 0,
          "normal loop-frame missing reason preserved");
    facts = NormalFacts();
    facts.frames_run = 120;
    facts.game_frames = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "normal run without a game frame fails");
    Check(std::strcmp(reason, "no-game-frame") == 0,
          "normal missing game frame reason explicit");
    facts = NormalFacts();
    facts.failure_active = 1;
    facts.failure_reason = "game-gfx";
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "normal run failure dominates exit request");
    Check(std::strcmp(reason, "game-gfx") == 0,
          "normal failure reason preserved");
    facts = NormalFacts();
    facts.stalled = 1;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "explicit stall flag still fails in normal mode");
    Check(std::strcmp(reason, "run-stalled") == 0,
          "normal explicit stall reason preserved");
    Check(std::strcmp(sssv_run_end_reason_name(SSSV_RUN_END_BOUNDED_DEADLINE),
                      "bounded-deadline") == 0,
          "bounded deadline name");
    Check(std::strcmp(sssv_run_end_reason_name(SSSV_RUN_END_USER_REQUEST),
                      "user-exit") == 0,
          "user exit name");
    Check(std::strcmp(sssv_run_end_reason_name(SSSV_RUN_END_PLATFORM_REQUEST),
                      "platform-exit") == 0,
          "platform exit name");
    Check(std::strcmp(sssv_run_end_reason_name(SSSV_RUN_END_NONE),
                      "none") == 0,
          "no exit reason name");
    Check(std::strcmp(sssv_run_end_reason_name((SssvRunEndReason)99),
                      "none") == 0,
          "unknown end reason name falls back");
    Check(std::strcmp(sssv_run_verdict_name((SssvRunVerdict)99),
                      "FAIL") == 0,
          "unknown verdict name falls back to FAIL");

    // Boot failure dominates.
    facts = CleanFacts();
    facts.boot_ok = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "boot failure fails");
    Check(std::strcmp(reason, "game-boot") == 0, "boot reason is explicit");

    facts = CleanFacts();
    facts.frames_run = 120;
    facts.game_frames = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "bounded run with no presented game frame fails");
    Check(std::strcmp(reason, "no-game-frame") == 0,
          "bounded missing game frame reason explicit");

    // The platform checkpoint is explicit and cannot be mistaken for a game run.
    facts = CleanFacts();
    facts.game_linked = 0;
    facts.frames_run = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "an unlinked game without --platform-checkpoint fails");
    Check(std::strcmp(reason, "game-not-linked") == 0,
          "unlinked game reason explicit");
    facts.platform_only = 1;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PLATFORM_ONLY,
          "--platform-checkpoint is reported separately");
    Check(std::strcmp(reason, "platform-cutover-only") == 0,
          "platform-only reason explicit");
    Check(std::strcmp(sssv_run_verdict_name(SSSV_RUN_PLATFORM_ONLY), "PLATFORM_ONLY") == 0,
          "platform verdict has its own name");
    facts = CleanFacts();
    facts.game_linked = 0;
    facts.platform_only = 1;
    facts.frames_run = 1;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "platform-only with loop frames is rejected");
    facts = CleanFacts();
    facts.bounded = 0;
    facts.end_reason = SSSV_RUN_END_USER_REQUEST;
    facts.game_linked = 0;
    facts.platform_only = 1;
    facts.frames_run = 0;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PLATFORM_ONLY,
          "normal unlinked platform checkpoint reports PLATFORM_ONLY");
    facts = CleanFacts();
    facts.platform_only = 1;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PASS,
          "platform flag cannot override a linked passing game");
    Check(std::strcmp(reason, "ok") == 0,
          "linked game reason remains ok");

    // Null facts, null/short reason buffers and aliasing are memory safe.
    {
        char stale[32] = "stale";
        Check(sssv_run_verdict(nullptr, stale, sizeof(stale)) == SSSV_RUN_FAIL,
              "null facts fails closed");
        Check(std::strcmp(stale, "no-facts") == 0,
              "null facts reason replaces stale output");
        Check(sssv_run_verdict(nullptr, nullptr, 0) == SSSV_RUN_FAIL,
              "null reason and zero capacity are safe");
        facts = CleanFacts();
        Check(sssv_run_verdict(&facts, nullptr, 0) == SSSV_RUN_PASS,
              "zero-capacity reason does not affect verdict");
        char tiny[4] = { 'x', 'x', 'x', 'x' };
        facts = CleanFacts();
        facts.failure_active = 1;
        facts.failure_reason = "long-failure-reason";
        Check(sssv_run_verdict(&facts, tiny, sizeof(tiny)) == SSSV_RUN_FAIL,
              "short reason buffer verdict fails closed");
        Check(tiny[3] == '\0' && std::strncmp(tiny, "lon", 3) == 0,
              "short reason buffer is null-terminated and truncated");
        char alias[192] = "alias-first-failure";
        facts = CleanFacts();
        facts.failure_active = 1;
        facts.failure_reason = alias;
        Check(sssv_run_verdict(&facts, alias, sizeof(alias)) == SSSV_RUN_FAIL,
              "aliased failure reason verdict fails");
        Check(std::strcmp(alias, "alias-first-failure") == 0,
              "aliased failure reason survives output clear");
        char zero_buf[8] = "keepme";
        Check(sssv_run_verdict(&facts, zero_buf, 0) == SSSV_RUN_FAIL,
              "zero-capacity output with facts is safe");
        Check(std::strcmp(zero_buf, "keepme") == 0,
              "zero capacity does not modify reason buffer");
    }

    // A linked game with a presented frame and the deadline reached passes even
    // when the last pump returned zero (idle pump is normal).
    facts = CleanFacts();
    facts.frames_run = 240;
    facts.game_frames = 5;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PASS,
          "a bounded run with real presented frames passes");

    // N08: a failed durable diagnostic log can never be reported as a pass,
    // even when the game produced real frames and the deadline was reached.
    facts = CleanFacts();
    facts.frames_run = 240;
    facts.game_frames = 5;
    facts.diag_failed = 1;
    facts.diag_reason = "diag-open-failed";
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "diagnostic failure rejects a clean game run");
    Check(std::strcmp(reason, "diag-open-failed") == 0,
          "diagnostic failure reason is preserved in the verdict");

    // Diagnostic failure also rejects the platform-only verdict.
    facts = CleanFacts();
    facts.game_linked = 0;
    facts.frames_run = 0;
    facts.platform_only = 1;
    facts.diag_failed = 1;
    facts.diag_reason = "diag-write-failed";
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "diagnostic failure rejects PLATFORM_ONLY");

    // An earlier sticky game/platform failure keeps its first-failure reason.
    facts = CleanFacts();
    facts.failure_active = 1;
    facts.failure_reason = "rom-open";
    facts.diag_failed = 1;
    facts.diag_reason = "diag-write-failed";
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "first failure still dominates a later diagnostic failure");
    Check(std::strcmp(reason, "rom-open") == 0,
          "the first failure reason survives a diagnostic failure");

    // A diagnostic failure with no explicit reason still fails closed.
    facts = CleanFacts();
    facts.diag_failed = 1;
    facts.diag_reason = nullptr;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "diagnostic failure without a reason fails closed");
    Check(std::strcmp(reason, "diagnostic-failure") == 0,
          "missing diagnostic reason has a stable fallback");

    // Chronology: a diagnostic failure that occurred before any runtime
    // failure is the first failure and keeps its reason even if the game fails.
    facts = CleanFacts();
    facts.failure_active = 1;
    facts.failure_reason = "game-boot";
    facts.diag_failed = 1;
    facts.diag_first = 1;
    facts.diag_reason = "diag-open-failed";
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "earlier diagnostic failure dominates a later game failure");
    Check(std::strcmp(reason, "diag-open-failed") == 0,
          "earlier diagnostic failure reason is reported");
    Check(sssv_run_state_diag_first() == 0, "initial ordering flag is clear");

    // run_state chronological ordering marker follows first failure order.
    sssv_run_state_reset();
    sssv_run_state_mark_diag_failure();
    Check(sssv_run_state_diag_first() == 1, "diagnostic failure marks first before game");
    Check(sssv_run_state_failed() == 0, "diagnostic marker does not block boot/frame");
    Check(sssv_run_state_fail("game-boot") == 1, "later game failure still records");
    Check(sssv_run_state_diag_first() == 1, "earlier diagnostic ordering is preserved");
    sssv_run_state_reset();
    Check(sssv_run_state_fail("game-boot") == 1, "game failure recorded before diagnostic");
    sssv_run_state_mark_diag_failure();
    Check(sssv_run_state_diag_first() == 0, "later diagnostic failure is not marked first");

    // Session 56: a startup-screen user exit before game boot passes only in
    // normal mode; bounded runs fail closed if startup ends early.
    facts = NormalFacts();
    facts.frames_run = 0;
    facts.game_frames = 0;
    facts.pre_boot_exit = 1;
    facts.end_reason = SSSV_RUN_END_USER_REQUEST;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_PASS,
          "normal pre-boot user exit passes");
    Check(std::strcmp(reason, "user-exit") == 0, "pre-boot exit reason is user-exit");
    facts.bounded = 1;
    facts.end_reason = SSSV_RUN_END_BOUNDED_DEADLINE;
    facts.pre_boot_exit = 1;
    Check(sssv_run_verdict(&facts, reason, sizeof(reason)) == SSSV_RUN_FAIL,
          "bounded pre-boot exit fails closed");
    Check(std::strcmp(reason, "run-ended-early") == 0, "bounded pre-boot reason");

    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
