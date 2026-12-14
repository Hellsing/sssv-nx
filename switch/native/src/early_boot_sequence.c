/*
 * Diagnostic-only __appInit() sequence (M04A N08).
 *
 * Semantic reference: switchbrew/libnx v4.12.0
 * (7644c9b26099aa2d2145bc72a21ee24190e92085), nx/source/runtime/init.c
 * __appInit(), plus the conditional __nx_win_init/userAppInit weak hooks.
 *
 *   Copyright 2017-2018 libnx Authors
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
 * SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION
 * OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
 * CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "early_boot_sequence.h"

static void emit_event(const SssvEarlyBootOps* ops, SssvBootEvent event,
                       int64_t value, int64_t extra) {
    if (ops->emit != NULL) {
        ops->emit(ops->user, event, value, extra);
    }
}

static SssvEarlyBootOutcome abort_sequence(const SssvEarlyBootOps* ops,
                                           SssvEarlyResult result) {
    emit_event(ops, SSSV_BOOT_APPINIT_ABORT, (int64_t)result, 0);
    ops->abort(ops->user, result);
    return SSSV_EARLY_SEQUENCE_ABORTED;
}

SssvEarlyBootOutcome sssv_early_boot_sequence_run(const SssvEarlyBootOps* ops) {
    if (ops == NULL || ops->sm_initialize == NULL ||
        ops->setsys_initialize == NULL || ops->setsys_get_firmware == NULL ||
        ops->setsys_exit == NULL || ops->hosversion_get == NULL ||
        ops->hosversion_set == NULL || ops->applet_initialize == NULL ||
        ops->hid_initialize == NULL || ops->time_initialize == NULL ||
        ops->libnx_init_time == NULL || ops->fs_initialize == NULL ||
        ops->fs_exit == NULL || ops->fsdev_mount_sdmc == NULL ||
        ops->libnx_init_cwd == NULL || ops->get_applet_type == NULL ||
        ops->abort == NULL) {
        return SSSV_EARLY_SEQUENCE_INVALID;
    }

    void* u = ops->user;
    emit_event(ops, SSSV_BOOT_APPINIT_ENTER, 0, 0);

    /* 1. smInitialize (upstream first operation, failure is fatal). */
    emit_event(ops, SSSV_BOOT_SM_INIT_ENTER, 0, 0);
    SssvEarlyResult rc = ops->sm_initialize(u);
    emit_event(ops, SSSV_BOOT_SM_INIT_RETURN, (int64_t)rc, 0);
    if (SSSV_EARLY_FAILED(rc)) {
        return abort_sequence(ops, SSSV_EARLY_ABORT_SM);
    }

    /* 2. Firmware discovery only when the loader did not provide a version.
       Failure is non-fatal in upstream __appInit. */
    uint32_t hosversion = ops->hosversion_get(u);
    if (hosversion == 0u) {
        emit_event(ops, SSSV_BOOT_HOSVERSION_DISCOVERY_ENTER, 0, 0);
        uint32_t discovered = 0;
        rc = ops->setsys_initialize(u);
        if (!SSSV_EARLY_FAILED(rc)) {
            rc = ops->setsys_get_firmware(u, &discovered);
            if (!SSSV_EARLY_FAILED(rc)) {
                ops->hosversion_set(u, discovered);
            }
            ops->setsys_exit(u);
        }
        emit_event(ops, SSSV_BOOT_HOSVERSION_DISCOVERY_RETURN,
                   (int64_t)rc, (int64_t)discovered);
    } else {
        emit_event(ops, SSSV_BOOT_HOSVERSION_DISCOVERY_SKIPPED,
                   (int64_t)hosversion, 0);
    }

    /* 3. EARLY OBSERVER ONLY: acquire the libnx fs service guard before
       appletInitialize so a direct SD handle can write an early marker.
       Failure here is diagnostic failure only and never aborts startup: the
       normal fsInitialize below still runs at its original position. */
    emit_event(ops, SSSV_BOOT_EARLY_FS_INIT_ENTER, 0, 0);
    SssvEarlyResult early_fs_rc = ops->fs_initialize(u);
    emit_event(ops, SSSV_BOOT_EARLY_FS_INIT_RETURN, (int64_t)early_fs_rc, 0);
    int early_fs_owned = SSSV_EARLY_FAILED(early_fs_rc) ? 0 : 1;
    if (early_fs_owned && ops->early_open_sink != NULL) {
        (void)ops->early_open_sink(u);
    }

    /* 4. appletInitialize (upstream fatal failure semantics). */
    emit_event(ops, SSSV_BOOT_APPLET_INIT_ENTER, 0, 0);
    rc = ops->applet_initialize(u);
    emit_event(ops, SSSV_BOOT_APPLET_INIT_RETURN, (int64_t)rc, 0);
    if (SSSV_EARLY_FAILED(rc)) {
        return abort_sequence(ops, SSSV_EARLY_ABORT_AM);
    }

    /* 5. Conditional hidInitialize. */
    if (ops->get_applet_type(u) != SSSV_APPLET_TYPE_NONE) {
        emit_event(ops, SSSV_BOOT_HID_INIT_ENTER, 0, 0);
        rc = ops->hid_initialize(u);
        emit_event(ops, SSSV_BOOT_HID_INIT_RETURN, (int64_t)rc, 0);
        if (SSSV_EARLY_FAILED(rc)) {
            return abort_sequence(ops, SSSV_EARLY_ABORT_HID);
        }
    } else {
        emit_event(ops, SSSV_BOOT_HID_INIT_SKIPPED, 0, 0);
    }

    /* 6. timeInitialize + __libnx_init_time. */
    emit_event(ops, SSSV_BOOT_TIME_INIT_ENTER, 0, 0);
    rc = ops->time_initialize(u);
    emit_event(ops, SSSV_BOOT_TIME_INIT_RETURN, (int64_t)rc, 0);
    if (SSSV_EARLY_FAILED(rc)) {
        return abort_sequence(ops, SSSV_EARLY_ABORT_TIME);
    }
    emit_event(ops, SSSV_BOOT_LIBNX_TIME_INIT_ENTER, 0, 0);
    ops->libnx_init_time(u);
    emit_event(ops, SSSV_BOOT_LIBNX_TIME_INIT_RETURN, 0, 0);

    /* 7. Normal fsInitialize at its original position. If the early observer
       already holds one fs service-guard reference, this call increments the
       reference count without re-initializing. Release our extra reference
       immediately, leaving exactly the upstream reference for __appExit. */
    emit_event(ops, SSSV_BOOT_NORMAL_FS_INIT_ENTER, 0, 0);
    SssvEarlyResult fs_rc = ops->fs_initialize(u);
    if (early_fs_owned) {
        if (SSSV_EARLY_FAILED(fs_rc)) {
            emit_event(ops, SSSV_BOOT_NORMAL_FS_INIT_RETURN, (int64_t)fs_rc, 0);
            return abort_sequence(ops, SSSV_EARLY_ABORT_FS);
        }
        emit_event(ops, SSSV_BOOT_NORMAL_FS_INIT_RETURN, (int64_t)fs_rc, 0);
        emit_event(ops, SSSV_BOOT_NORMAL_FS_INIT_ALREADY_OWNED, 1, 0);
        emit_event(ops, SSSV_BOOT_EARLY_FS_REF_RELEASE_ENTER, 0, 0);
        ops->fs_exit(u);
        emit_event(ops, SSSV_BOOT_EARLY_FS_REF_RELEASE_RETURN, 0, 0);
    } else {
        emit_event(ops, SSSV_BOOT_NORMAL_FS_INIT_RETURN, (int64_t)fs_rc, 0);
        if (SSSV_EARLY_FAILED(fs_rc)) {
            return abort_sequence(ops, SSSV_EARLY_ABORT_FS);
        }
    }

    /* 8. SD mount. Upstream ignores the returned Result; record it but do not
       abort on failure. */
    emit_event(ops, SSSV_BOOT_SD_MOUNT_ENTER, 0, 0);
    SssvEarlyResult mount_rc = ops->fsdev_mount_sdmc(u);
    emit_event(ops, SSSV_BOOT_SD_MOUNT_RETURN, (int64_t)mount_rc, 0);

    /* 9. One bounded late boot-sink attempt after normal filesystem setup if
       the early attempt failed or was never made. No re-truncation occurs if
       the sink is already ready. */
    int ready = 0;
    if (ops->boot_sink_ready != NULL) {
        ready = ops->boot_sink_ready(u);
    } else if (ops->early_open_sink == NULL) {
        ready = 0;
    }
    if (!ready && ops->late_open_sink != NULL) {
        (void)ops->late_open_sink(u);
    }

    /* 10. Working directory initialization. */
    emit_event(ops, SSSV_BOOT_CWD_INIT_ENTER, 0, 0);
    ops->libnx_init_cwd(u);
    emit_event(ops, SSSV_BOOT_CWD_INIT_RETURN, 0, 0);

    /* 11. Conditional default-window hook. The real default_window.c aborts
       internally on failure; the wrapper returns nonzero only if a host fake
       models that failure path, in which case abort with BadGfxInit. */
    if (ops->has_win_init != NULL && ops->has_win_init(u)) {
        emit_event(ops, SSSV_BOOT_DEFAULT_WINDOW_ENTER, 0, 0);
        SssvEarlyResult wrc = ops->win_init != NULL ? ops->win_init(u) : 0;
        if (SSSV_EARLY_FAILED(wrc)) {
            return abort_sequence(ops, SSSV_EARLY_ABORT_GFX);
        }
        emit_event(ops, SSSV_BOOT_DEFAULT_WINDOW_RETURN, 0, 0);
    } else {
        emit_event(ops, SSSV_BOOT_DEFAULT_WINDOW_SKIPPED, 0, 0);
    }

    /* 12. Conditional userAppInit hook (existing startup diagnostic backend). */
    if (ops->has_user_app_init != NULL && ops->has_user_app_init(u)) {
        emit_event(ops, SSSV_BOOT_USER_APP_INIT_ENTER, 0, 0);
        if (ops->user_app_init != NULL) {
            ops->user_app_init(u);
        }
        emit_event(ops, SSSV_BOOT_USER_APP_INIT_RETURN, 0, 0);
    } else {
        emit_event(ops, SSSV_BOOT_USER_APP_INIT_SKIPPED, 0, 0);
    }

    emit_event(ops, SSSV_BOOT_APPINIT_RETURN, 0, 0);
    return SSSV_EARLY_SEQUENCE_COMPLETE;
}
