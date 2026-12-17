/*
 * SSSV native source route - Horizon bring-up executable.
 *
 * This file owns the process lifecycle and the run verdict. It is the only
 * place that prints PASS/FAIL, and it keeps the first failure reason across
 * shutdown so a late teardown error cannot turn a failed run into a pass.
 */

#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>

#include "boot_diag.h"
#include "controller_bridge.h"
#include "gfx_bridge.h"
#include "native_args.h"
#include "platform.h"
#include "run_state.h"
#include "run_verdict.h"
#include "sssvnx_rom.h"
#include "startup_diag.h"
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "native_snapshot.h"
#endif

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "m04a-native-bringup"
#endif
#ifndef SSSVNX_SSSV_PIN
#define SSSVNX_SSSV_PIN "unknown"
#endif
#ifndef SSSVNX_LUS_PIN
#define SSSVNX_LUS_PIN "unknown"
#endif

extern "C" int sssv_native_game_boot(void) __attribute__((weak));
extern "C" int sssv_native_game_run_frame(void) __attribute__((weak));
extern "C" int sssv_native_game_frames(void) __attribute__((weak));
extern "C" void sssv_native_game_report(void) __attribute__((weak));
extern "C" void sssv_native_framebuffer_sync_abort(void);

namespace {

using Clock = std::chrono::steady_clock;

int64_t SecondsSince(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start).count();
}

void UpdateDiagFacts(SssvRunFacts& facts) {
    facts.diag_failed = sssv_diag_unavailable() ? 1 : 0;
    facts.diag_reason = sssv_diag_status_reason();
    facts.diag_first = sssv_run_state_diag_first();
}

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
void ReportSnapshotStatus(const char* label, bool force) {
    SssvSnapStatus status;
    if (sssv_snap_status_read(&status) == 0) {
        return;
    }
    char line[384];
    if (sssv_snap_status_format(&status, line, sizeof(line)) == 0) {
        return;
    }
    static char last_line[384] = "";
    if (!force && strcmp(last_line, line) == 0) {
        return;
    }
    snprintf(last_line, sizeof(last_line), "%s", line);
    printf("SSSV_NATIVE_SNAPSHOT_STATUS at=%s %s\n", label, line);
    fflush(stdout);
}

void ObserveSnapshotStartupStatus() {
    const auto deadline = Clock::now() + std::chrono::milliseconds(500);
    for (;;) {
        SssvSnapStatus status;
        if (sssv_snap_status_read(&status) != 0) {
            const bool resolved =
                status.startup_state == SSSV_SNAP_STARTUP_FAILED ||
                status.observer_done != 0u ||
                status.limit_hit != 0u ||
                (status.open_state == SSSV_SNAP_OPEN_HEADER &&
                 status.first_record_state == SSSV_SNAP_FIRST_RECORD_OK);
            if (resolved) {
                ReportSnapshotStatus("startup", true);
                return;
            }
        }
        if (Clock::now() >= deadline) {
            ReportSnapshotStatus("startup-timeout", true);
            return;
        }
        svcSleepThread(1000000ULL);
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
    sssv_boot_diag_record(SSSV_BOOT_MAIN_ENTER, 0, 0);
#endif
    sssv_diag_record(SSSV_DIAG_MAIN_ENTER, 0, 0);
    if (argc > 0 && argv != NULL && argv[0] != NULL) {
        sssv_diag_note("ARGV0", argv[0]);
    }

    sssv_diag_record(SSSV_DIAG_RUN_STATE_RESET_ENTER, 0, 0);
    sssv_run_state_reset();
    /* Any diagnostic failure up to and including the pre-reset records was
       chronologically before any runtime failure; run_state_reset cleared the
       marker, so restore it here. Later diagnostic failures are marked by the
       failure hook while g_failed is still clear. */
    if (sssv_diag_unavailable()) {
        sssv_run_state_mark_diag_failure();
    }
    sssv_diag_record(SSSV_DIAG_RUN_STATE_RESET_RETURN, 0, 0);

    SssvNativeBootOptions options;
    memset(&options, 0, sizeof(options));
    options.route = "native-source";
    options.build_id = SSSVNX_BUILD_ID;
    options.sssv_pin = SSSVNX_SSSV_PIN;
    options.lus_pin = SSSVNX_LUS_PIN;
    options.rom_path = SSSVNX_ROM_DEFAULT_PATH;
    options.asset_dir = SSSVNX_GAME_ASSET_DIR;
    options.seconds = 5;
    int allow_platform_only = 0;
    int stall_seconds = 20;
    const char* run_id = "";

    for (int i = 1; i < argc; ++i) {
        if (strncmp(argv[i], "--seconds=", 10) == 0) {
            options.seconds = sssv_parse_bounded_seconds(argv[i] + 10, options.seconds);
        } else if (strncmp(argv[i], "--stall-seconds=", 16) == 0) {
            stall_seconds = sssv_parse_bounded_seconds(argv[i] + 16, stall_seconds);
        } else if (strncmp(argv[i], "--rom=", 6) == 0) {
            options.rom_path = argv[i] + 6;
        } else if (strncmp(argv[i], "--assets=", 9) == 0) {
            options.asset_dir = argv[i] + 9;
        } else if (strcmp(argv[i], "--platform-checkpoint") == 0) {
            /* Explicit opt-in: the image has no game linked, so a PASS only
               means the platform booted. Production runs must not set this. */
            allow_platform_only = 1;
        }
    }
    if (stall_seconds < 2) {
        stall_seconds = 2;
    }
    /* Parse and validate the run ID exactly as userAppInit does, so the header,
       durable note, RUN_ID marker and HOLD_START always agree. */
    char parsed_run_id[65];
    if (sssv_diag_parse_run_id(argc, argv, parsed_run_id, sizeof(parsed_run_id)) != 0) {
        run_id = parsed_run_id;
    }
    sssv_diag_note("RUN_ID", run_id[0] != '\0' ? run_id : "unset");

    const int rom_path_rc = sssv_native_rom_set_path(options.rom_path);
    if (rom_path_rc == 0) {
        options.rom_path = sssv_native_rom_path();
    } else {
        sssv_run_state_fail("rom-path-invalid");
    }
    sssv_diag_note("ROM_PATH", options.rom_path);
    sssv_diag_record(SSSV_DIAG_ROM_PATH_SET, (int64_t)rom_path_rc, 0);
    sssv_diag_record(SSSV_DIAG_GFX_JOB_INIT_ENTER, 0, 0);
    sssv_native_gfx_job_init();
    sssv_diag_record(SSSV_DIAG_GFX_JOB_INIT_RETURN, 0, 0);

    /* Logging (socket + nxlink) has exactly one owner: platform_init. */
    if (sssv_native_platform_init(&options) != 0) {
        sssv_run_state_fail("platform-init");
        sssv_diag_record(SSSV_DIAG_SHUTDOWN_ENTER, 0, 0);
        sssv_diag_record(SSSV_DIAG_SHUTDOWN_RETURN, 0, 0);
        sssv_diag_record(SSSV_DIAG_VERDICT, SSSV_RUN_FAIL, 0);
        sssv_diag_note("VERDICT_NAME", "FAIL");
        sssv_diag_note("FIRST_FAILURE", "platform-init");
        printf("SSSV_NATIVE_RESULT FAIL\n");
        printf("RESULT: FAIL\n");
        printf("SSSV_NATIVE_FIRST_FAILURE platform-init\n");
        fflush(stdout);
        sssv_diag_shutdown();
        return 1;
    }
    sssv_diag_note_int("APPLET_TYPE", (int64_t)appletGetAppletType());
    sssv_diag_note_int("OP_MODE", (int64_t)appletGetOperationMode());
    if (run_id[0] != '\0') {
        printf("RUN_ID=%s\n", run_id);
        fflush(stdout);
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    {
        const int snap_rc = sssv_native_snapshot_start(
            SSSVNX_BUILD_ID, run_id[0] != '\0' ? run_id : "unset");
        printf("SSSV_NATIVE_SNAPSHOT status=%s path=" SSSVNX_SNAPSHOT_LOG_PATH "\n",
               snap_rc == 0 ? "started" : "failed");
        fflush(stdout);
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                          SSSV_SNAP_PHASE_POINT, nullptr);
        if (snap_rc == 0) {
            ObserveSnapshotStartupStatus();
        } else {
            ReportSnapshotStatus("startup", true);
        }
    }
#endif

#if defined(SSSVNX_WITH_LIBULTRASHIP)
    printf("SSSV_NATIVE_ENGINE libultraship=on\n");
    fflush(stdout);
    if (sssv_native_lus_init() != 0) {
        sssv_run_state_fail("libultraship-init");
    }
#else
    printf("SSSV_NATIVE_ENGINE libultraship=off reason=build-option\n");
    fflush(stdout);
    sssv_run_state_fail("libultraship-missing");
#endif

    const bool has_game = (sssv_native_game_boot != NULL);
    printf("SSSV_NATIVE_GAME linked=%s\n", has_game ? "yes" : "no");
    fflush(stdout);

    SssvRunFacts facts;
    memset(&facts, 0, sizeof(facts));
    facts.game_linked = has_game ? 1 : 0;
    facts.platform_only = allow_platform_only;
    facts.boot_ok = 1;

    if (!sssv_run_state_failed() && has_game) {
        sssv_diag_record(SSSV_DIAG_GAME_BOOT_ENTER, 0, 0);
        const int boot_rc = sssv_native_game_boot();
        sssv_diag_record(SSSV_DIAG_GAME_BOOT_RETURN, boot_rc, 0);
        if (boot_rc != 0) {
            facts.boot_ok = 0;
            sssv_run_state_fail("game-boot");
        } else if (run_id[0] != '\0') {
            printf("HOLD_START=%s\n", run_id);
            fflush(stdout);
        }
    }

    const auto start = Clock::now();
    const auto deadline = start + std::chrono::seconds(options.seconds);
    auto last_progress = start;
    auto last_report = start;
    int last_game_frames = 0;
    int run_frame_failure = 0;

    if (facts.boot_ok && has_game && !sssv_run_state_failed() &&
        sssv_native_game_run_frame != NULL) {
        bool first_frame_entered = false;
        bool first_frame_returned = false;
        while (Clock::now() < deadline) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            SssvSnapValues snap_values;
            memset(&snap_values, 0, sizeof(snap_values));
            snap_values.loop_count = (uint64_t)facts.frames_run;
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                              SSSV_SNAP_PHASE_POINT, &snap_values);
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME,
                              SSSV_SNAP_PHASE_ENTER, &snap_values);
#endif
            if (!first_frame_entered) {
                first_frame_entered = true;
                sssv_diag_record(SSSV_DIAG_FIRST_GAME_FRAME_ENTER, 0, 0);
            }
            const int frame_rc = sssv_native_game_run_frame();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
            if (!first_frame_returned) {
                first_frame_returned = true;
                sssv_diag_record(SSSV_DIAG_FIRST_GAME_FRAME_RETURN, frame_rc, 0);
            }
            if (frame_rc != 0) {
                run_frame_failure = 1;
                sssv_run_state_fail("game-run-frame");
                break;
            }
            ++facts.frames_run;

            const int game_frames =
                (sssv_native_game_frames != NULL) ? sssv_native_game_frames() : 0;
            if (game_frames > last_game_frames) {
                last_game_frames = game_frames;
                last_progress = Clock::now();
            }

            const auto now = Clock::now();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_STALL_CHECK,
                              SSSV_SNAP_PHASE_POINT, nullptr);
#endif
            if (last_game_frames > 0 &&
                std::chrono::duration_cast<std::chrono::seconds>(now - last_progress).count() >=
                    stall_seconds) {
                facts.stalled = 1;
                sssv_run_state_fail("run-stalled");
                break;
            }
            if (std::chrono::duration_cast<std::chrono::seconds>(now - last_report).count() >= 10) {
                last_report = now;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                                  SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                printf("SSSV_NATIVE_PROGRESS elapsed=%lld frames=%d game_frames=%d\n",
                       (long long)SecondsSince(start), facts.frames_run, last_game_frames);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                                  SSSV_SNAP_PHASE_RETURN, nullptr);
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                                  SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                fflush(stdout);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                                  SSSV_SNAP_PHASE_RETURN, nullptr);
                ReportSnapshotStatus("progress", false);
#endif
            }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_SLEEP,
                              SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
            svcSleepThread(8000000ULL);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_SLEEP,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        }
        facts.deadline_reached = Clock::now() >= deadline ? 1 : 0;
    } else if (facts.boot_ok && !has_game && !sssv_run_state_failed()) {
        svcSleepThread((u64)options.seconds * 1000000000ULL);
        facts.deadline_reached = 1;
    } else {
        /* Boot/LUS failure: do not sleep the full run window. */
        facts.deadline_reached = 1;
    }

    /* Wake any guest thread blocked on a renderer-owner framebuffer readback
       before shutdown; abort is not reported as a run failure. */
    sssv_native_framebuffer_sync_abort();
    facts.game_frames =
        (has_game && sssv_native_game_frames != NULL) ? sssv_native_game_frames() : 0;
    char reason[192] = "none";
    sssv_run_state_reason(reason, sizeof(reason));
    facts.failure_active = sssv_run_state_failed();
    facts.failure_reason = reason;
    UpdateDiagFacts(facts);

    if (has_game && sssv_native_game_report != NULL) {
        sssv_native_game_report();
    }
    if (run_frame_failure == 0 && facts.boot_ok && has_game && facts.frames_run == 0) {
        sssv_run_state_fail("no-run-frame");
        facts.failure_active = 1;
        sssv_run_state_reason(reason, sizeof(reason));
    } else if (run_frame_failure == 0 && facts.boot_ok && has_game &&
               facts.game_frames == 0) {
        sssv_run_state_fail("no-game-frame");
        facts.failure_active = 1;
        sssv_run_state_reason(reason, sizeof(reason));
    }
    UpdateDiagFacts(facts);

    const SssvRunVerdict precheck = sssv_run_verdict(&facts, reason, sizeof(reason));
    sssv_diag_record(SSSV_DIAG_PRECHECK, (int64_t)precheck, 0);
    sssv_diag_note("PRECHECK_REASON", reason);
    printf("SSSV_NATIVE_PRECHECK %s reason=%s frames_run=%d game_frames=%d dma=%u rom=%u\n",
           sssv_run_verdict_name(precheck), reason, facts.frames_run, facts.game_frames,
           (unsigned)sssv_native_dma_failures(), (unsigned)sssv_native_rom_failures());
    fflush(stdout);
    /* Stop producers before destroying the renderer. The worker can only be
       waiting on the hand-off, so abort that job first. A shutdown failure is
       recorded in the same first-failure record and changes the final verdict. */
    sssv_diag_record(SSSV_DIAG_SHUTDOWN_ENTER, 0, 0);
    sssv_native_gfx_job_abort();
    sssv_native_scheduler_shutdown();
    sssv_native_threads_shutdown();
#if defined(SSSVNX_WITH_LIBULTRASHIP)
    sssv_native_lus_shutdown();
#endif

    facts.failure_active = sssv_run_state_failed();
    sssv_run_state_reason(reason, sizeof(reason));
    facts.failure_reason = reason;
    UpdateDiagFacts(facts);
    SssvRunVerdict verdict = sssv_run_verdict(&facts, reason, sizeof(reason));
    const char* verdict_name = sssv_run_verdict_name(verdict);

    /* All fallible diagnostic writes happen here, before any RESULT line is
       printed. Re-sample the diagnostic state after each group so a write/limit
       failure can only turn the result into FAIL, never a false PASS. No
       diagnostic write is performed after the final verdict record below. */
    sssv_diag_record(SSSV_DIAG_SHUTDOWN_RETURN, 0, 0);
    sssv_diag_note("VERDICT_NAME", verdict_name);
    sssv_diag_note("FIRST_FAILURE", reason);
    UpdateDiagFacts(facts);
    verdict = sssv_run_verdict(&facts, reason, sizeof(reason));
    verdict_name = sssv_run_verdict_name(verdict);

    sssv_diag_record(SSSV_DIAG_VERDICT, (int64_t)verdict, 0);
    UpdateDiagFacts(facts);
    verdict = sssv_run_verdict(&facts, reason, sizeof(reason));
    verdict_name = sssv_run_verdict_name(verdict);

    printf("SSSV_NATIVE_VERDICT %s reason=%s frames_run=%d game_frames=%d dma=%u rom=%u\n",
           verdict_name, reason, facts.frames_run, facts.game_frames,
           (unsigned)sssv_native_dma_failures(), (unsigned)sssv_native_rom_failures());
    printf("SSSV_NATIVE_RESULT %s\n", verdict_name);
    printf("RESULT: %s\n", verdict_name);
    if (verdict == SSSV_RUN_FAIL) {
        printf("SSSV_NATIVE_FIRST_FAILURE %s\n", reason);
    } else {
        /* The native route reached the end of its own bounded exit path. The
           nxlink runner treats this line as the clean-exit marker; a crash or a
           watchdog kill cannot print it. */
        printf("APP_EXIT=clean\n");
    }
    fflush(stdout);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    {
        const int snapshot_stop_rc = sssv_native_snapshot_stop();
        ReportSnapshotStatus(snapshot_stop_rc == 0 ? "shutdown"
                                                    : "shutdown-timeout",
                             true);
    }
#endif
    /* Platform teardown performs no diagnostic writes, so it cannot invalidate
       the already-final verdict. */
    sssv_native_platform_shutdown();
    sssv_diag_shutdown();

    if (verdict == SSSV_RUN_FAIL) {
        return 1;
    }
    return 0;
}
