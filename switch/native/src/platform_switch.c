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

#include "platform.h"
#include "platform_logging.h"
#include "run_state.h"
#include "startup_diag.h"

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "unknown"
#endif

/* Fixed, approved SD-card path. It is deliberately not a build-time macro so
   a build argument cannot redirect diagnostic writes elsewhere on the card. */
static const char kDiagPath[] = "/switch/sssvnx-game/native-diag.log";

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

typedef struct {
    FsFileSystem fs;
    FsFile file;
    int fs_open;
    int file_open;
    s64 offset;
} SssvSwitchDiagFile;

static SssvSwitchDiagFile g_diag_file;

static void diag_failure_hook(const char* reason) {
    (void)reason;
    sssv_run_state_mark_diag_failure();
}

static int diag_sink_open(void* user, const char* path, int truncate_existing) {
    SssvSwitchDiagFile* f = (SssvSwitchDiagFile*)user;
    if (f == NULL || path == NULL || strcmp(path, kDiagPath) != 0) {
        return -1;
    }
    Result rc = fsOpenSdCardFileSystem(&f->fs);
    if (R_FAILED(rc)) {
        return -1;
    }
    f->fs_open = 1;
    if (truncate_existing) {
        /* A fresh run must not leave stale checkpoints from an earlier run. */
        (void)fsFsDeleteFile(&f->fs, path);
        rc = fsFsCreateFile(&f->fs, path, 0, 0);
        if (R_FAILED(rc)) {
            fsFsClose(&f->fs);
            f->fs_open = 0;
            return -1;
        }
    }
    rc = fsFsOpenFile(&f->fs, path, FsOpenMode_Write, &f->file);
    if (R_FAILED(rc)) {
        fsFsClose(&f->fs);
        f->fs_open = 0;
        return -1;
    }
    f->file_open = 1;
    f->offset = 0;
    return 0;
}

static int diag_sink_write(void* user, const char* bytes, size_t length) {
    SssvSwitchDiagFile* f = (SssvSwitchDiagFile*)user;
    if (f == NULL || bytes == NULL || !f->file_open) {
        return -1;
    }
    Result rc = fsFileWrite(&f->file, f->offset, bytes, (u64)length, FsWriteOption_Flush);
    if (R_FAILED(rc)) {
        return -1;
    }
    f->offset += (s64)length;
    return 0;
}

static void diag_sink_close(void* user) {
    SssvSwitchDiagFile* f = (SssvSwitchDiagFile*)user;
    if (f == NULL) {
        return;
    }
    if (f->file_open) {
        (void)fsFileFlush(&f->file);
        fsFileClose(&f->file);
        f->file_open = 0;
    }
    if (f->fs_open) {
        fsFsClose(&f->fs);
        f->fs_open = 0;
    }
}

static uint64_t diag_sink_tick(void* user) {
    (void)user;
    return armGetSystemTick();
}

static const SssvDiagSink g_switch_diag_sink = {
    &g_diag_file,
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
    (void)sssv_diag_init(&g_switch_diag_sink, &info);
    sssv_diag_record(SSSV_DIAG_PREMAIN, 0, 0);
}

/* ------------------------------------------------------------------------- */
/* Logging lifecycle: single owner of socket + nxlink                         */
/* ------------------------------------------------------------------------- */

static SssvPlatformLog g_logging;
static int g_initialized = 0;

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

void sssv_native_request_exit(void) {
    /* Tear down through the normal path first: appletExit() never returns, so
       skipping these would lose the clean APP_EXIT marker, the stdio flush and
       the netloader restore performed by the shutdown. */
    sssv_diag_note("EXIT_PATH", "request-exit");
    sssv_diag_record(SSSV_DIAG_SHUTDOWN_RETURN, 0, 0);
    sssv_native_platform_shutdown();
    sssv_diag_shutdown();
    appletExit();
}
