/*
 * Horizon lifecycle for the native source route.
 *
 * Project code. This file is C so it can be shared by the bring-up executable
 * and, later, the game entrypoint without dragging C++ into libnx calls.
 */

#include <switch.h>
#include <stdio.h>
#include <string.h>

#include "platform.h"

/*
 * Newlib platform entropy hook.
 *
 * newlib's arc4random()/arc4random_buf() call getentropy(), which calls the
 * platform-supplied _getentropy_r(). devkitA64's libc ships the getentropy
 * wrapper but no _getentropy_r for Horizon, so any consumer of arc4random (here
 * libzip's zip_random_unix.c, reached from libultraship's archive support)
 * fails at link time with "undefined reference to _getentropy_r".
 *
 * Horizon has a kernel CSPRNG; randomGet() fills the buffer without any clock,
 * file or device dependency. getentropy()'s contract caps the request at 256
 * bytes; reject anything larger instead of silently returning weak data.
 */
struct _reent;

int _getentropy_r(struct _reent* reent, void* buf, size_t size) {
    (void)reent;
    if (buf == NULL || size == 0 || size > 256) {
        return -1;
    }
    randomGet(buf, size);
    return 0;
}

static int g_initialized = 0;

int sssv_native_platform_init(const SssvNativeBootOptions* options) {
    if (g_initialized) {
        return 0;
    }

    /* The port is a foreground application; keep the panel awake while it runs. */
    appletSetAutoSleepDisabled(true);

    /* nxlink logging: the production evidence channel (AGENTS.md, D-27). */
    socketInitializeDefault();
    nxlinkStdio();

    printf("SSSV_NATIVE_BOOT route=%s build=%s\n",
           options != NULL && options->route != NULL ? options->route : "unknown",
           options != NULL && options->build_id != NULL ? options->build_id : "unknown");
    printf("SSSV_NATIVE_PINS sssv=%s lus=%s\n",
           options != NULL && options->sssv_pin != NULL ? options->sssv_pin : "unknown",
           options != NULL && options->lus_pin != NULL ? options->lus_pin : "unknown");
    printf("SSSV_NATIVE_LIMITS rom=%s assets=%s\n",
           options != NULL && options->rom_path != NULL ? options->rom_path : "(unresolved)",
           options != NULL && options->asset_dir != NULL ? options->asset_dir : "(unresolved)");
    fflush(stdout);

    g_initialized = 1;
    return 0;
}

void sssv_native_platform_log(const char* message, const char* arg) {
    if (arg != NULL) {
        printf("%s: %s\n", message, arg);
    } else {
        printf("%s\n", message);
    }
    fflush(stdout);
}

void sssv_native_platform_shutdown(void) {
    if (!g_initialized) {
        return;
    }

    printf("SSSV_NATIVE_APP_EXIT status=clean\n");
    fflush(stdout);

    socketExit();
    appletSetAutoSleepDisabled(false);
    g_initialized = 0;
}

void sssv_native_request_exit(void) {
    /* Tear down through the normal path first: appletExit() never returns, so
       skipping these would lose the clean APP_EXIT marker, the stdio flush and
       the netloader restore performed by the shutdown. */
    sssv_native_platform_shutdown();
    appletExit();
}
