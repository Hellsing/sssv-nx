/*
 * SSSV native source route - Horizon bring-up executable.
 *
 * Scope of this image (M04A N02 checkpoint): prove that the production target
 * configures, compiles the original game C for AArch64 Horizon OS, packages as
 * an NRO, logs its pinned identities over nxlink and exits cleanly.
 *
 * The renderer/engine boot is in lus_platform.cpp and is only compiled when
 * SSSVNX_NATIVE_LUS is on. The game entrypoints are wired in N04; until then
 * this image is a platform checkpoint, not a playable build.
 */

#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "gfx_bridge.h"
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

int main(int argc, char** argv) {
    /* Live logging policy: the app owns the nxlink connection so the run
       marker and result reach the host even when the app dies early. A missing
       host is not fatal. */
    socketInitializeDefault();
    (void)nxlinkStdio();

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
    const char* run_id = "";

    for (int i = 1; i < argc; ++i) {
        if (strncmp(argv[i], "--seconds=", 10) == 0) {
            options.seconds = parse_int_arg(argv[i] + 10, options.seconds);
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
    if (run_id[0] != '\0') {
        printf("RUN_ID=%s\n", run_id);
        fflush(stdout);
    }

    sssv_native_rom_set_path(options.rom_path);
    sssv_native_gfx_job_init();

    if (sssv_native_platform_init(&options) != 0) {
        return 1;
    }

#if defined(SSSVNX_WITH_LIBULTRASHIP)
    printf("SSSV_NATIVE_ENGINE libultraship=on\n");
    fflush(stdout);
    if (sssv_native_lus_init() != 0) {
        printf("SSSV_NATIVE_RESULT FAIL reason=libultraship-init\n");
        fflush(stdout);
        sssv_native_platform_shutdown();
        return 1;
    }
#else
    printf("SSSV_NATIVE_ENGINE libultraship=off reason=build-option\n");
    fflush(stdout);
#endif

    const bool has_game = (sssv_native_game_boot != NULL);
    printf("SSSV_NATIVE_GAME linked=%s\n", has_game ? "yes" : "no");
    fflush(stdout);

    int rc = 0;
    int frames_run = 0;
    if (has_game) {
        if (sssv_native_game_boot() != 0) {
            rc = 1;
        } else {
            if (run_id[0] != '\0') {
                printf("HOLD_START=%s\n", run_id);
                fflush(stdout);
            }
            /* The guest submits at most one graphics task per 60 Hz retrace.
               Pumping at ~125 Hz halves the hand-off latency without changing
               the guest's cadence. */
            const int iterations = options.seconds * 125;
            for (int frame = 0; frame < iterations; ++frame) {
                if (sssv_native_game_run_frame == NULL) {
                    break;
                }
                ++frames_run;
                if (sssv_native_game_run_frame() != 0) {
                    break;
                }
                svcSleepThread(8000000ULL);
            }
        }
    } else {
        svcSleepThread((u64)options.seconds * 1000000000ULL);
    }

    if (rc == 0 && frames_run == 0 && !allow_platform_only) {
        printf("SSSV_NATIVE_RESULT FAIL reason=not-wired frames=0\n");
        fflush(stdout);
#if defined(SSSVNX_WITH_LIBULTRASHIP)
        sssv_native_lus_shutdown();
#endif
        sssv_native_threads_shutdown();
        sssv_native_platform_shutdown();
        return 1;
    }

    if (rc == 0 && has_game && (sssv_native_game_frames == NULL ||
                                sssv_native_game_frames() == 0)) {
        printf("SSSV_NATIVE_RESULT FAIL reason=no-game-frame frames=0\n");
        fflush(stdout);
        rc = 1;
    }
    if (rc == 0 && sssv_native_scheduler_failed()) {
        printf("SSSV_NATIVE_RESULT FAIL reason=gfx-hook-missing\n");
        fflush(stdout);
        rc = 1;
    }
    if (has_game && sssv_native_game_report != NULL) {
        sssv_native_game_report();
    }
    /* Stop the hand-off before destroying the renderer: a worker waiting for a
       pending frame must not wait forever on a destroyed window. */
    sssv_native_gfx_job_abort();

#if defined(SSSVNX_WITH_LIBULTRASHIP)
    sssv_native_lus_shutdown();
#endif

    sssv_native_threads_shutdown();

    printf("SSSV_NATIVE_RESULT %s\n", rc == 0 ? "PASS" : "FAIL");
    printf("RESULT: %s\n", rc == 0 ? "PASS" : "FAIL");
    fflush(stdout);
    sssv_native_platform_shutdown();
    return rc;
}
