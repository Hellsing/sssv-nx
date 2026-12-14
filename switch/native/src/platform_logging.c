/*
 * Portable logging-lifecycle state machine for the native route (M04A N08).
 * See platform_logging.h for the ownership and cleanup contract.
 */

#include "platform_logging.h"

#include "startup_diag.h"

#include <stddef.h>
#include <string.h>

static void clear_state(SssvPlatformLog* log) {
    if (log == NULL) {
        return;
    }
    memset(log, 0, sizeof(*log));
    log->nxlink_fd = -1;
    log->nxlink_rc = -1;
}

int sssv_platform_log_init(SssvPlatformLog* log, const SssvPlatformLogOps* ops, void* user) {
    if (log == NULL) {
        return -1;
    }
    /* A live state must never be wiped by a malformed repeat call. */
    if (log->initialized) {
        return 0;
    }
    if (ops == NULL || ops->set_auto_sleep == NULL || ops->socket_init == NULL ||
        ops->nxlink_connect == NULL || ops->close_fd == NULL || ops->socket_exit == NULL) {
        return -1;
    }

    clear_state(log);
    log->ops = ops;
    log->user = user;

    sssv_diag_record(SSSV_DIAG_AUTO_SLEEP_ENTER, 0, 0);
    log->auto_sleep_rc = ops->set_auto_sleep(user, 1);
    sssv_diag_record(SSSV_DIAG_AUTO_SLEEP_RETURN, (int64_t)log->auto_sleep_rc, 0);
    if (log->auto_sleep_rc == 0u) {
        log->auto_sleep_owned = 1;
    }

    sssv_diag_record(SSSV_DIAG_SOCKET_INIT_ENTER, 0, 0);
    log->socket_rc = ops->socket_init(user);
    sssv_diag_record(SSSV_DIAG_SOCKET_INIT_RETURN, (int64_t)log->socket_rc, 0);
    if (log->socket_rc == 0u) {
        log->socket_owned = 1;
    }

    if (log->socket_owned) {
        int32_t err = 0;
        sssv_diag_record(SSSV_DIAG_NXLINK_CONNECT_ENTER, 0, 0);
        const int32_t fd = ops->nxlink_connect(user, &err);
        /* libnx's nonblocking connect normally leaves EINPROGRESS in errno on
           success; only a negative return carries a meaningful error value. */
        const int32_t recorded_err = fd >= 0 ? 0 : err;
        log->nxlink_attempted = 1;
        log->nxlink_rc = fd;
        log->nxlink_errno = recorded_err;
        sssv_diag_record(SSSV_DIAG_NXLINK_CONNECT_RETURN, (int64_t)fd, (int64_t)recorded_err);
        if (fd >= 0) {
            log->nxlink_owned = 1;
            log->nxlink_fd = fd;
        } else {
            /* Partial initialization: socket succeeded, nxlink failed. Release
               the socket immediately and do not retain an unowned fd. */
            ops->socket_exit(user);
            log->socket_owned = 0;
        }
    } else {
        log->nxlink_attempted = 0;
        log->nxlink_rc = -1;
        log->nxlink_errno = 0;
        sssv_diag_record(SSSV_DIAG_NXLINK_CONNECT_SKIPPED, (int64_t)log->socket_rc, 0);
    }

    log->initialized = 1;
    return 0;
}

void sssv_platform_log_shutdown(SssvPlatformLog* log) {
    if (log == NULL || log->ops == NULL) {
        return;
    }
    const SssvPlatformLogOps* ops = log->ops;
    if (log->nxlink_owned) {
        const int32_t fd = log->nxlink_fd;
        log->nxlink_owned = 0;
        log->nxlink_fd = -1;
        ops->close_fd(log->user, fd);
    }
    if (log->socket_owned) {
        log->socket_owned = 0;
        ops->socket_exit(log->user);
    }
    if (log->auto_sleep_owned) {
        log->auto_sleep_owned = 0;
        (void)ops->set_auto_sleep(log->user, 0);
    }
    log->initialized = 0;
}

const char* sssv_platform_log_status(const SssvPlatformLog* log) {
    if (log == NULL || !log->initialized) {
        return "uninitialized";
    }
    if (!log->nxlink_attempted) {
        return "socket-init-failed";
    }
    if (log->nxlink_owned || log->nxlink_rc >= 0) {
        return "connected";
    }
    return "nxlink-failed";
}
