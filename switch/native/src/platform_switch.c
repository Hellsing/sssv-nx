/*
 * Horizon lifecycle for the native source route.
 *
 * Project code. This file is C so it can be shared by the bring-up executable
 * and, later, the game entrypoint without dragging C++ into libnx calls.
 *
 * It is also the single owner of live logging (socket + nxlink) and of the
 * durable, nxlink-independent startup diagnostic channel. libultraship's
 * SwitchImpl calls its own StartNetLog only when Ship::Switch::Init(PreInitPhase)
 * is invoked; this executable deliberately does not invoke PreInitPhase, so
 * there is exactly one owner of socket/nxlink initialization.
 */

#include <switch.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "boot_diag.h"
#include "native_exit.h"
#include "platform.h"
#include "platform_diag_store.h"
#include "platform_logging.h"
#include "run_state.h"
#include "sssvnx_paths.h"
#include "startup_diag.h"

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "unknown"
#endif

/* Fixed, approved SD-card path. It is deliberately not a build-time macro so
   a build argument cannot redirect diagnostic writes elsewhere on the card. */
static const char kDiagPath[] = SSSVNX_DIAG_LOG_PATH;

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

/* Safely print argv/build-derived strings: never allow newlines or control
   bytes into the stdout/nxlink channel parsed for result markers. */
static void copy_console_safe(char* out, size_t capacity, const char* in) {
    if (out == NULL || capacity == 0) {
        return;
    }
    size_t n = 0;
    if (in != NULL) {
        for (size_t i = 0; in[i] != '\0' && n + 1 < capacity; ++i) {
            const unsigned char c = (unsigned char)in[i];
            out[n++] = (c >= 0x20 && c <= 0x7E) ? (char)c : '_';
        }
    }
    out[n] = '\0';
}

/* ------------------------------------------------------------------------- */
/* Durable SD startup diagnostics (independent of nxlink/stdout/libultraship) */
/* ------------------------------------------------------------------------- */

static SssvDiagStore g_diag_store;
#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
static int g_diag_header_write_pending;
static int g_diag_in_header_write;
#endif

static void diag_failure_hook(const char* reason) {
    (void)reason;
    sssv_run_state_mark_diag_failure();
#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
    const int64_t raw_rc = g_diag_store.first_failure_rc != 0u
                               ? (int64_t)g_diag_store.first_failure_rc
                               : -1;
    const int64_t raw_op = g_diag_store.first_failure_rc != 0u
                               ? (int64_t)g_diag_store.first_failure_op
                               : -1;
    sssv_boot_diag_record(SSSV_BOOT_DIAG_BACKEND_FAILED, raw_rc, raw_op);
#endif
}

#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
static void diag_boot_observer(void* user, SssvDiagFsOp op, SssvDiagFsPhase phase,
                               SssvDiagFsResult rc, int64_t primary,
                               int64_t secondary) {
    (void)user;
    const int is_enter = phase == SSSV_DIAG_FS_PHASE_ENTER;
    switch (op) {
        case SSSV_DIAG_FS_OP_FS_OPEN:
            sssv_boot_diag_record(is_enter ? SSSV_BOOT_DIAG_FS_OPEN_ENTER
                                           : SSSV_BOOT_DIAG_FS_OPEN_RETURN,
                                  is_enter ? 0 : (int64_t)rc, 0);
            break;
        case SSSV_DIAG_FS_OP_FILE_DELETE:
            sssv_boot_diag_record(is_enter ? SSSV_BOOT_DIAG_FILE_DELETE_ENTER
                                           : SSSV_BOOT_DIAG_FILE_DELETE_RETURN,
                                  is_enter ? 0 : (int64_t)rc, 0);
            break;
        case SSSV_DIAG_FS_OP_FILE_CREATE:
            sssv_boot_diag_record(is_enter ? SSSV_BOOT_DIAG_FILE_CREATE_ENTER
                                           : SSSV_BOOT_DIAG_FILE_CREATE_RETURN,
                                  is_enter ? primary : (int64_t)rc,
                                  is_enter ? secondary : 0);
            break;
        case SSSV_DIAG_FS_OP_FILE_OPEN:
            if (is_enter) {
                sssv_boot_diag_record(SSSV_BOOT_DIAG_FILE_OPEN_ENTER, primary,
                                      secondary);
            } else {
                g_diag_header_write_pending = (rc == 0u) ? 1 : 0;
                sssv_boot_diag_record(SSSV_BOOT_DIAG_FILE_OPEN_RETURN, (int64_t)rc, 0);
            }
            break;
        case SSSV_DIAG_FS_OP_FILE_WRITE:
            /* Record the native-diag header write in the boot trace. Per-record
               writes are already in native-diag.log; recording 2 boot events
               per native record would exhaust the boot trace's 256-record
               budget during normal startup. Later write failures are still
               reported once via DIAG_BACKEND_FAILED. */
            if (is_enter) {
                g_diag_in_header_write = g_diag_header_write_pending;
                if (g_diag_in_header_write) {
                    sssv_boot_diag_record(SSSV_BOOT_DIAG_HEADER_WRITE_ENTER,
                                          primary, secondary);
                }
            } else if (g_diag_in_header_write) {
                sssv_boot_diag_record(SSSV_BOOT_DIAG_HEADER_WRITE_RETURN,
                                      (int64_t)rc, primary);
                if (rc == 0u) {
                    g_diag_header_write_pending = 0;
                }
            }
            break;
        case SSSV_DIAG_FS_OP_FILE_FLUSH:
            sssv_boot_diag_record(is_enter ? SSSV_BOOT_DIAG_FLUSH_ENTER
                                           : SSSV_BOOT_DIAG_FLUSH_RETURN,
                                  is_enter ? 0 : (int64_t)rc,
                                  is_enter ? 0 : primary);
            break;
        default:
            break;
    }
}
#endif

static int diag_sink_open(void* user, const char* path, int truncate_existing) {
    if (user != &g_diag_store || path == NULL || strcmp(path, kDiagPath) != 0) {
        return -1;
    }
    SssvDiagFsObserver observer = { NULL, NULL };
#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
    observer.on_event = diag_boot_observer;
    g_diag_header_write_pending = 0;
    g_diag_in_header_write = 0;
#endif
    sssv_diag_store_init(&g_diag_store, sssv_switch_diag_fs_ops(), kDiagPath,
                         &observer);
    sssv_diag_store_set_existing_prefix(&g_diag_store, "SSSV-DIAG v1\n");
    SssvDiagFsResult rc = sssv_diag_store_open(&g_diag_store, truncate_existing);
    return rc == 0u ? 0 : -1;
}

static int diag_sink_write(void* user, const char* bytes, size_t length) {
    if (user != &g_diag_store || bytes == NULL) {
        return -1;
    }
    return sssv_diag_store_write(&g_diag_store, bytes, length) == 0u ? 0 : -1;
}

static void diag_sink_close(void* user) {
    if (user == &g_diag_store) {
        sssv_diag_store_close(&g_diag_store);
    }
}

static uint64_t diag_sink_tick(void* user) {
    (void)user;
    return armGetSystemTick();
}

static const SssvDiagSink g_switch_diag_sink = {
    &g_diag_store,
    diag_sink_open,
    diag_sink_write,
    diag_sink_close,
    diag_sink_tick,
};

extern int __system_argc;
extern char** __system_argv;

/*
 * libnx weak hook invoked at the end of __appInit, after fsInitialize/
 * fsdevMountSdmc and argvSetup, before __libc_init_array and main. Only direct
 * libnx FS calls and the allocation-free diagnostic core run here.
 */
void userAppInit(void) {
    char run_id[65];
    if (sssv_diag_parse_run_id(__system_argc, __system_argv, run_id, sizeof(run_id)) == 0) {
        run_id[0] = '\0';
    }
    sssv_diag_set_failure_hook(diag_failure_hook);
    SssvDiagInfo info;
    info.path = kDiagPath;
    info.build_id = SSSVNX_BUILD_ID;
    info.run_id = run_id[0] != '\0' ? run_id : "unset";
    const int diag_rc = sssv_diag_init(&g_switch_diag_sink, &info);
#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
    if (diag_rc == SSSV_DIAG_OK) {
        sssv_boot_diag_record(SSSV_BOOT_DIAG_BACKEND_READY, 0, 0);
    }
#endif
    (void)diag_rc;
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);
}

/* ------------------------------------------------------------------------- */
/* Logging lifecycle: single owner of socket + nxlink                         */
/* ------------------------------------------------------------------------- */

static SssvPlatformLog g_logging;
static int g_initialized = 0;
static PadState g_exit_pad;
static int g_exit_pad_ready;
static SssvExitCombo g_exit_combo;
static int g_exit_combo_held;
static int g_user_exit_latched;

static uint32_t logging_set_auto_sleep(void* user, int enabled) {
    (void)user;
    return (uint32_t)appletSetAutoSleepDisabled(enabled != 0);
}

static uint32_t logging_socket_init(void* user) {
    (void)user;
    return (uint32_t)socketInitializeDefault();
}

static int32_t logging_nxlink_connect(void* user, int32_t* out_errno) {
    (void)user;
    errno = 0;
    const int fd = nxlinkStdio();
    const int captured = fd >= 0 ? 0 : errno;
    if (out_errno != NULL) {
        *out_errno = (int32_t)captured;
    }
    return (int32_t)fd;
}

static void logging_close_fd(void* user, int32_t fd) {
    (void)user;
    if (fd >= 0) {
        close((int)fd);
    }
}

static void logging_socket_exit(void* user) {
    (void)user;
    socketExit();
}

static const SssvPlatformLogOps g_logging_ops = {
    NULL,
    logging_set_auto_sleep,
    logging_socket_init,
    logging_nxlink_connect,
    logging_close_fd,
    logging_socket_exit,
};

int sssv_native_platform_init(const SssvNativeBootOptions* options) {
    if (g_initialized) {
        return 0;
    }

    sssv_diag_record(SSSV_DIAG_PLATFORM_INIT_ENTER, 0, 0);
    if (sssv_platform_log_init(&g_logging, &g_logging_ops, NULL) != 0) {
        sssv_diag_record(SSSV_DIAG_PLATFORM_INIT_RETURN, -1, 0);
        return 1;
    }
    g_initialized = 1;

    /* Single HID configuration owner for the native process, matching SDL's
       Switch joystick setup (8 standard players) so the later SDL init is
       idempotent. The main-loop exit poll only reads this PadState. */
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_exit_pad);
    sssv_exit_combo_reset(&g_exit_combo);
    g_exit_combo_held = 0;
    g_exit_pad_ready = 1;

    char route[64];
    char build[80];
    char sssv_pin[64];
    char lus_pin[64];
    char rom[160];
    char assets[160];
    copy_console_safe(route, sizeof(route),
                      options != NULL && options->route != NULL ? options->route : "unknown");
    copy_console_safe(build, sizeof(build),
                      options != NULL && options->build_id != NULL ? options->build_id : "unknown");
    copy_console_safe(sssv_pin, sizeof(sssv_pin),
                      options != NULL && options->sssv_pin != NULL ? options->sssv_pin : "unknown");
    copy_console_safe(lus_pin, sizeof(lus_pin),
                      options != NULL && options->lus_pin != NULL ? options->lus_pin : "unknown");
    copy_console_safe(rom, sizeof(rom),
                      options != NULL && options->rom_path != NULL ? options->rom_path : "(unresolved)");
    copy_console_safe(assets, sizeof(assets),
                      options != NULL && options->asset_dir != NULL ? options->asset_dir : "(unresolved)");

    printf("SSSV_NATIVE_BOOT route=%s build=%s\n", route, build);
    printf("SSSV_NATIVE_PINS sssv=%s lus=%s\n", sssv_pin, lus_pin);
    printf("SSSV_NATIVE_LIMITS rom=%s assets=%s\n", rom, assets);
    printf("SSSV_NATIVE_LOGGING status=%s socket_rc=0x%08X nxlink_fd=%d errno=%d auto_sleep_rc=0x%08X\n",
           sssv_platform_log_status(&g_logging),
           (unsigned)g_logging.socket_rc,
           (int)g_logging.nxlink_fd,
           (int)g_logging.nxlink_errno,
           (unsigned)g_logging.auto_sleep_rc);
    printf("SSSV_NATIVE_DIAG status=%s path=%s\n", sssv_diag_status_reason(), kDiagPath);
    printf("SSSV_NATIVE_DIAG_BACKEND open_rc=0x%08X check_rc=0x%08X first_failure_rc=0x%08X first_failure_op=%d\n",
           (unsigned)g_diag_store.last_open_rc,
           (unsigned)g_diag_store.last_check_rc,
           (unsigned)g_diag_store.first_failure_rc,
           (int)g_diag_store.first_failure_op);
    if (g_diag_store.last_check_rc == SSSV_DIAG_FS_RESULT_FOREIGN_FILE) {
        printf("SSSV_NATIVE_DIAG_CONFLICT path=%s action=preserved-user-file\n",
               kDiagPath);
    }
    fflush(stdout);

    sssv_diag_record(SSSV_DIAG_PLATFORM_INIT_RETURN, 0, 0);
    return 0;
}

void sssv_native_platform_log(const char* message, const char* arg) {
    char safe[192];
    if (arg != NULL) {
        copy_console_safe(safe, sizeof(safe), arg);
        printf("%s: %s\n", message, safe);
    } else {
        printf("%s\n", message);
    }
    fflush(stdout);
}

void sssv_native_platform_shutdown(void) {
    if (!g_initialized) {
        return;
    }

    /* Deliberately no diagnostic writes here: the durable verdict is final
       before result output so a teardown write failure cannot contradict a
       printed PASS. */
    printf("SSSV_NATIVE_APP_EXIT status=clean\n");
    fflush(stdout);
    fflush(stderr);

    /* Closes an owned nxlink fd before socketExit, calls socketExit only when
       socketInitializeDefault succeeded, and restores auto-sleep only when it
       was acquired. Handles partial initialization without double cleanup. */
    sssv_platform_log_shutdown(&g_logging);
    g_initialized = 0;
}

int sssv_native_platform_poll_user_exit(void) {
    if (g_user_exit_latched) {
        return 1;
    }
    if (!g_exit_pad_ready) {
        return 0;
    }
    padUpdate(&g_exit_pad);
    const u64 buttons = padGetButtons(&g_exit_pad);
    const int combo_held = sssv_exit_combo_buttons_held(
        (unsigned long long)buttons,
        (unsigned long long)HidNpadButton_Minus,
        (unsigned long long)HidNpadButton_ZR);
    g_exit_combo_held = combo_held;
    if (sssv_exit_combo_step(&g_exit_combo, combo_held) != 0) {
        g_user_exit_latched = 1;
        return 1;
    }
    return 0;
}

int sssv_native_platform_exit_combo_held(void) {
    return g_exit_combo_held || g_user_exit_latched;
}

void sssv_native_request_exit(void) {
    /* Tear down through the normal path first. In libnx 4.12 appletExit() is
       the applet service-guard cleanup and returns to its caller; it does not
       terminate the process. Perform the clean teardown explicitly before
       calling it, and note this function currently has no callers. */
    sssv_diag_note("EXIT_PATH", "request-exit");
    sssv_diag_record(SSSV_DIAG_SHUTDOWN_RETURN, 0, 0);
    sssv_native_platform_shutdown();
    sssv_diag_shutdown();
#if defined(SSSVNX_EARLY_BOOT_DIAGNOSTIC) && SSSVNX_EARLY_BOOT_DIAGNOSTIC
    (void)sssv_boot_diag_record(SSSV_BOOT_USER_APP_EXIT_ENTER, 0, 0);
    sssv_boot_diag_close();
#endif
    appletExit();
}
