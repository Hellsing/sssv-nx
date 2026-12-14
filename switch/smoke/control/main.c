/*
 * SSSV-NX M04A N08 C0 minimal libnx-only startup control artifact.
 *
 * Purpose: answer whether an ordinary minimal libnx NRO built with the same
 * installed devkitA64/libnx toolchain launches through the intended nxlink
 * path, reaches main(), emits a run-correlated marker and returns normally.
 *
 * Deliberately links only libnx (no libultraship, SDL, deko3d, Fast3D, Mesa/NIR,
 * uam, original game code, compat runtime, ROM-derived assets, Recompile/RT64,
 * diagnostic filesystem store, or custom __appInit override).
 */
#include <switch.h>
#include <switch/runtime/nxlink.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "control_core.h"

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "unknown"
#endif

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    char run_id[SSSV_CONTROL_RUN_ID_MAX + 1u];
    unsigned hold_ms = SSSV_CONTROL_HOLD_MS_DEFAULT;
    const int args_code = sssv_control_parse_args(
        argc, argv, run_id, sizeof(run_id), &hold_ms);
    const char* reason = sssv_control_args_reason(args_code);

    SssvControlResources resources;
    sssv_control_resources_init(&resources);

    const Result auto_sleep_rc = appletSetAutoSleepDisabled(true);
    (void)sssv_control_resource_note_auto_sleep(
        &resources, R_SUCCEEDED(auto_sleep_rc) ? 0 : 1);

    const Result socket_rc = socketInitializeDefault();
    const int socket_ok = sssv_control_resource_note_socket(
        &resources, R_SUCCEEDED(socket_rc) ? 0 : 1);

    /* One bounded retry window covers the short host-listener startup race
       after nxlink reports upload completion. Never unbounded. */
    if (socket_ok) {
        for (unsigned attempt = 1;
             attempt <= SSSV_CONTROL_NXLINK_MAX_ATTEMPTS &&
             !resources.nxlink_owned;
             ++attempt) {
            errno = 0;
            const int fd = nxlinkConnectToHost(true, true);
            const int err = fd >= 0 ? 0 : errno;
            (void)sssv_control_resource_note_nxlink(&resources, fd, err);
            if (fd >= 0) {
                break;
            }
            if (attempt < SSSV_CONTROL_NXLINK_MAX_ATTEMPTS) {
                svcSleepThread(150000000ULL);
            }
        }
    }

    const int applet_type = (int)appletGetAppletType();
    const int selftest = sssv_control_selftest_ok(args_code, applet_type);

    printf("SSSV_CONTROL_BOOT build=%s\n", SSSVNX_BUILD_ID);
    if (args_code == SSSV_CONTROL_ARGS_OK) {
        printf("RUN_ID=%s\n", run_id);
    } else {
        printf("RUN_ID=invalid\n");
    }
    printf("SSSV_CONTROL_APPLET_TYPE value=%d\n", applet_type);
    printf("SSSV_CONTROL_SOCKET result=%s rc=0x%08X\n",
           socket_ok ? "ok" : "fail", (unsigned)socket_rc);
    printf("SSSV_CONTROL_NXLINK fd=%d errno=%d attempts=%d\n",
           resources.nxlink_owned ? resources.nxlink_fd : -1,
           resources.nxlink_errno, resources.nxlink_attempts);
    printf("SSSV_CONTROL_MAIN_REACHED\n");
    printf("SSSV_CONTROL_SELFTEST status=%s reason=%s\n",
           selftest ? "PASS" : "FAIL", reason);
    fflush(stdout);

    if (hold_ms > 0) {
        svcSleepThread((u64)hold_ms * 1000000ULL);
    }

    printf("RESULT: %s\n", selftest ? "PASS" : "FAIL");
    printf("APP_EXIT=clean\n");
    fflush(stdout);
    fflush(stderr);

    const int close_fd = sssv_control_resource_take_close_fd(&resources);
    if (close_fd >= 0) {
        close(close_fd);
    }
    if (sssv_control_resource_take_socket_exit(&resources)) {
        socketExit();
    }
    if (sssv_control_resource_take_auto_sleep_restore(&resources)) {
        (void)appletSetAutoSleepDisabled(false);
    }
    return selftest ? 0 : 1;
}
