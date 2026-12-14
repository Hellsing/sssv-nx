/*
 * Portable logging-lifecycle state machine for the native route (M04A N08).
 *
 * Exactly one owner (platform_switch.c) wires the real libnx operations:
 * appletSetAutoSleepDisabled, socketInitializeDefault, nxlinkStdio,
 * close(nxlink_fd) and socketExit. All results are recorded as raw numeric
 * values in the durable startup log. Logging failure never blocks the game:
 * startup continues with diagnostics and the exact failure is reported.
 *
 * Cleanup contract:
 *   - socketExit is called only when socketInitializeDefault succeeded;
 *   - if nxlink connection fails after socket init, the socket is released
 *     immediately (partial-init cleanup) and shutdown does not call it again;
 *   - if nxlink succeeds, its fd is closed first (libnx nxlink.h contract),
 *     then socketExit is called;
 *   - applet auto-sleep is restored only if disabling it succeeded.
 */

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SssvPlatformLogOps {
    void* user;
    /* libnx Result (0 = success). */
    uint32_t (*set_auto_sleep)(void* user, int enabled);
    /* libnx Result (0 = success). */
    uint32_t (*socket_init)(void* user);
    /* Returns fd >= 0 on success, negative on failure; *out_errno receives
       the immediate errno value. */
    int32_t (*nxlink_connect)(void* user, int32_t* out_errno);
    /* close(fd) for an owned nxlink fd. */
    void (*close_fd)(void* user, int32_t fd);
    /* socketExit(). */
    void (*socket_exit)(void* user);
} SssvPlatformLogOps;

typedef struct SssvPlatformLog {
    const SssvPlatformLogOps* ops;
    void* user;
    int initialized;
    int auto_sleep_owned;
    int socket_owned;
    int nxlink_owned;
    int32_t nxlink_fd;
    uint32_t auto_sleep_rc;
    uint32_t socket_rc;
    int32_t nxlink_rc;
    int32_t nxlink_errno;
    int nxlink_attempted;
} SssvPlatformLog;

/* Returns 0 when the initialization attempt completed and startup may
   continue (even if nxlink failed); negative only for invalid arguments.
   Repeated calls while initialized return 0 without invoking callbacks. */
int sssv_platform_log_init(SssvPlatformLog* log, const SssvPlatformLogOps* ops, void* user);

/* Releases only owned resources in the documented order; idempotent. */
void sssv_platform_log_shutdown(SssvPlatformLog* log);

/* "connected", "nxlink-failed", "socket-init-failed", "uninitialized". */
const char* sssv_platform_log_status(const SssvPlatformLog* log);

#ifdef __cplusplus
}
#endif
