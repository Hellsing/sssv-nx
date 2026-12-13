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

#include "controller_bridge.h"
#include "gfx_bridge.h"
#include "platform.h"
#include "run_state.h"
#include "run_verdict.h"
#include "sssvnx_rom.h"

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "m04a-native-bringup"
#endif
#ifndef SSSVNX_SSSV_PIN
#define SSSVNX_SSSV_PIN "unknown"
#endif
#ifndef SSSVNX_LUS_PIN
#define SSSVNX_LUS_PIN "unknown"
#endif

static int parse_int_arg(const char* value, int fallback) {
    if (value == NULL || *value == '\0') {
        return fallback;
    }
    char* end = NULL;
    long parsed = strtol(value, &end, 10);
    if (end == value || parsed < 0 || parsed > 3600) {
        return fallback;
    }
    return (int)parsed;
}

extern "C" int sssv_native_game_boot(void) __attribute__((weak));
extern "C" int sssv_native_game_run_frame(void) __attribute__((weak));
extern "C" int sssv_native_game_frames(void) __attribute__((weak));
extern "C" void sssv_native_game_report(void) __attribute__((weak));

namespace {

using Clock = std::chrono::steady_clock;

int64_t SecondsSince(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start).count();
}

}  // namespace

int main(int argc, char** argv) {
    sssv_run_state_reset();

    SssvNativeBootOptions options;
    memset(&options, 0, sizeof(options));
    options.route = "native-source";
    options.build_id = SSSVNX_BUILD_ID;
    options.sssv_pin = SSSVNX_SSSV_PIN;
    options.lus_pin = SSSVNX_LUS_PIN;
    options.rom_path = "sdmc:/switch/sssv/rom.z64";
    options.asset_dir = "sdmc:/switch/sssv/data";
    options.seconds = 5;
    int allow_platform_only = 0;
    int stall_seconds = 20;
    const char* run_id = "";

    for (int i = 1; i < argc; ++i) {
        if (strncmp(argv[i], "--seconds=", 10) == 0) {
            options.seconds = parse_int_arg(argv[i] + 10, options.seconds);
        } else if (strncmp(argv[i], "--stall-seconds=", 16) == 0) {
            stall_seconds = parse_int_arg(argv[i] + 16, stall_seconds);
        } else if (strncmp(argv[i], "--rom=", 6) == 0) {
            options.rom_path = argv[i] + 6;
        } else if (strncmp(argv[i], "--assets=", 9) == 0) {
            options.asset_dir = argv[i] + 9;
        } else if (strncmp(argv[i], "--run-id=", 9) == 0) {
            run_id = argv[i] + 9;
        } else if (strcmp(argv[i], "--platform-checkpoint") == 0) {
            /* Explicit opt-in: the image has no game linked, so a PASS only
               means the platform booted. Production runs must not set this. */
            allow_platform_only = 1;
        }
    }
    if (stall_seconds < 2) {
        stall_seconds = 2;
    }

    sssv_native_rom_set_path(options.rom_path);
    sssv_native_gfx_job_init();

    /* Logging (socket + nxlink) has exactly one owner: platform_init. */
    if (sssv_native_platform_init(&options) != 0) {
        sssv_run_state_fail("platform-init");
        printf("SSSV_NATIVE_RESULT FAIL\n");
        printf("RESULT: FAIL\n");
        fflush(stdout);
        return 1;
    }
    if (run_id[0] != '\0') {
        printf("RUN_ID=%s\n", run_id);
        fflush(stdout);
    }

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
        if (sssv_native_game_boot() != 0) {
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
        while (Clock::now() < deadline) {
            if (sssv_native_game_run_frame() != 0) {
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
            if (last_game_frames > 0 &&
                std::chrono::duration_cast<std::chrono::seconds>(now - last_progress).count() >=
                    stall_seconds) {
                facts.stalled = 1;
                sssv_run_state_fail("run-stalled");
                break;
            }
            if (std::chrono::duration_cast<std::chrono::seconds>(now - last_report).count() >= 10) {
                last_report = now;
                printf("SSSV_NATIVE_PROGRESS elapsed=%lld frames=%d game_frames=%d\n",
                       (long long)SecondsSince(start), facts.frames_run, last_game_frames);
                fflush(stdout);
            }
            svcSleepThread(8000000ULL);
        }
        facts.deadline_reached = Clock::now() >= deadline ? 1 : 0;
    } else if (facts.boot_ok && !has_game && !sssv_run_state_failed()) {
        svcSleepThread((u64)options.seconds * 1000000000ULL);
        facts.deadline_reached = 1;
    } else {
        /* Boot/LUS failure: do not sleep the full run window. */
        facts.deadline_reached = 1;
    }

    facts.game_frames =
        (has_game && sssv_native_game_frames != NULL) ? sssv_native_game_frames() : 0;
    char reason[192] = "none";
    sssv_run_state_reason(reason, sizeof(reason));
    facts.failure_active = sssv_run_state_failed();
    facts.failure_reason = reason;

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

    const SssvRunVerdict precheck = sssv_run_verdict(&facts, reason, sizeof(reason));
    printf("SSSV_NATIVE_PRECHECK %s reason=%s frames_run=%d game_frames=%d dma=%u rom=%u\n",
           sssv_run_verdict_name(precheck), reason, facts.frames_run, facts.game_frames,
           (unsigned)sssv_native_dma_failures(), (unsigned)sssv_native_rom_failures());
    fflush(stdout);
    /* Stop producers before destroying the renderer. The worker can only be
       waiting on the hand-off, so abort that job first. A shutdown failure is
       recorded in the same first-failure record and changes the final verdict. */
    sssv_native_gfx_job_abort();
    sssv_native_scheduler_shutdown();
    sssv_native_threads_shutdown();
#if defined(SSSVNX_WITH_LIBULTRASHIP)
    sssv_native_lus_shutdown();
#endif

    facts.failure_active = sssv_run_state_failed();
    sssv_run_state_reason(reason, sizeof(reason));
    facts.failure_reason = reason;
    const SssvRunVerdict verdict = sssv_run_verdict(&facts, reason, sizeof(reason));
    const char* verdict_name = sssv_run_verdict_name(verdict);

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
    sssv_native_platform_shutdown();

    if (verdict == SSSV_RUN_FAIL) {
        return 1;
    }
    return 0;
}
