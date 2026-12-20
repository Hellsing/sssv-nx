/*
 * Diagnostic-only strong __appInit() observer for M04A N08.
 *
 * Portions of the service initialization sequence and failure-result mapping
 * are derived from switchbrew/libnx v4.12.0
 * (7644c9b26099aa2d2145bc72a21ee24190e92085), nx/source/runtime/init.c:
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
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR
 * IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * This translation unit is compiled ONLY when
 * SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=ON. The production executable keeps
 * libnx's upstream weak __appInit().
 */

#include "boot_diag.h"
#include "early_boot_sequence.h"
#include "platform_diag_store.h"
#include "startup_diag.h"

#include <switch.h>
#include <switch/runtime/diag.h>
#include <string.h>

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "unknown"
#endif

_Static_assert(SSSV_EARLY_ABORT_SM ==
                   (SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_SM),
               "SM abort result drift");
_Static_assert(SSSV_EARLY_ABORT_AM ==
                   (SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_AM),
               "AM abort result drift");
_Static_assert(SSSV_EARLY_ABORT_HID ==
                   (SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_HID),
               "HID abort result drift");
_Static_assert(SSSV_EARLY_ABORT_TIME ==
                   (SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_Time),
               "time abort result drift");
_Static_assert(SSSV_EARLY_ABORT_FS ==
                   (SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_FS),
               "FS abort result drift");
_Static_assert(SSSV_EARLY_ABORT_GFX ==
                   (SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_BadGfxInit),
               "GFX abort result drift");
_Static_assert((uint32_t)(int32_t)AppletType_None == SSSV_APPLET_TYPE_NONE,
               "AppletType_None value drift");
_Static_assert((uint32_t)(int32_t)AppletType_Application ==
                   SSSV_APPLET_TYPE_APPLICATION,
               "AppletType_Application value drift");

extern int __system_argc;
extern char** __system_argv;
extern uint32_t __nx_applet_type;
extern void __nx_win_init(void) __attribute__((weak));
extern void userAppInit(void) __attribute__((weak));
extern void __libnx_init_time(void);
extern void __libnx_init_cwd(void);

static const char kBootPath[] = SSSV_BOOT_DIAG_PATH;
static SssvDiagStore g_boot_store;

static int64_t boot_sink_open(void* user, const char* path, int truncate_existing) {
    if (user != &g_boot_store || path == NULL || strcmp(path, kBootPath) != 0) {
        return SSSV_BOOT_LOCAL_INVALID;
    }
    return (int64_t)sssv_diag_store_open(&g_boot_store, truncate_existing);
}

static int64_t boot_sink_write(void* user, const char* bytes, size_t length) {
    if (user != &g_boot_store) {
        return SSSV_BOOT_LOCAL_INVALID;
    }
    return (int64_t)sssv_diag_store_write(&g_boot_store, bytes, length);
}

static void boot_sink_close(void* user) {
    if (user == &g_boot_store) {
        sssv_diag_store_close(&g_boot_store);
    }
}

static const SssvBootSink g_boot_sink = {
    &g_boot_store,
    boot_sink_open,
    boot_sink_write,
    boot_sink_close,
};

static uint64_t boot_tick(void* user) {
    (void)user;
    return armGetSystemTick();
}

static void boot_emit(void* user, SssvBootEvent event, int64_t value, int64_t extra) {
    (void)user;
    (void)sssv_boot_diag_record(event, value, extra);
}

static int64_t boot_early_open(void* user) {
    (void)user;
    return sssv_boot_diag_attach(&g_boot_sink, 0);
}

static int64_t boot_late_open(void* user) {
    (void)user;
    return sssv_boot_diag_attach(&g_boot_sink, 1);
}

static int boot_sink_ready(void* user) {
    (void)user;
    return sssv_boot_diag_ready();
}

static SssvEarlyResult op_sm_initialize(void* user) {
    (void)user;
    return (SssvEarlyResult)smInitialize();
}

static SssvEarlyResult op_setsys_initialize(void* user) {
    (void)user;
    return (SssvEarlyResult)setsysInitialize();
}

static SssvEarlyResult op_setsys_get_firmware(void* user, uint32_t* out_version) {
    (void)user;
    SetSysFirmwareVersion fw;
    memset(&fw, 0, sizeof(fw));
    Result rc = setsysGetFirmwareVersion(&fw);
    if (R_SUCCEEDED(rc) && out_version != NULL) {
        *out_version = MAKEHOSVERSION(fw.major, fw.minor, fw.micro);
    }
    return (SssvEarlyResult)rc;
}

static void op_setsys_exit(void* user) {
    (void)user;
    setsysExit();
}

static uint32_t op_hosversion_get(void* user) {
    (void)user;
    return hosversionGet();
}

static void op_hosversion_set(void* user, uint32_t version) {
    (void)user;
    hosversionSet(version);
}

static SssvEarlyResult op_applet_initialize(void* user) {
    (void)user;
    return (SssvEarlyResult)appletInitialize();
}

static SssvEarlyResult op_hid_initialize(void* user) {
    (void)user;
    return (SssvEarlyResult)hidInitialize();
}

static SssvEarlyResult op_time_initialize(void* user) {
    (void)user;
    return (SssvEarlyResult)timeInitialize();
}

static void op_libnx_init_time(void* user) {
    (void)user;
    __libnx_init_time();
}

static SssvEarlyResult op_fs_initialize(void* user) {
    (void)user;
    return (SssvEarlyResult)fsInitialize();
}

static void op_fs_exit(void* user) {
    (void)user;
    fsExit();
}

static SssvEarlyResult op_fsdev_mount_sdmc(void* user) {
    (void)user;
    return (SssvEarlyResult)fsdevMountSdmc();
}

static void op_libnx_init_cwd(void* user) {
    (void)user;
    __libnx_init_cwd();
}

static int op_has_win_init(void* user) {
    (void)user;
    return (&__nx_win_init != NULL) ? 1 : 0;
}

static SssvEarlyResult op_win_init(void* user) {
    (void)user;
    if (&__nx_win_init != NULL) {
        __nx_win_init();
    }
    return 0u;
}

static int op_has_user_app_init(void* user) {
    (void)user;
    return (&userAppInit != NULL) ? 1 : 0;
}

static void op_user_app_init(void* user) {
    (void)user;
    if (&userAppInit != NULL) {
        userAppInit();
    }
}

static uint32_t op_get_applet_type(void* user) {
    (void)user;
    return __nx_applet_type;
}

static void op_abort(void* user, SssvEarlyResult result) {
    (void)user;
    /* APPINIT_ABORT was already emitted by the sequence; close flushes and
       releases the boot-log handles before preserving upstream panic. */
    sssv_boot_diag_close();
    diagAbortWithResult((Result)result);
    __builtin_unreachable();
}

void __appInit(void) {
    char run_id[SSSV_BOOT_DIAG_ID_MAX + 1u];
    run_id[0] = '\0';
    if (sssv_diag_parse_run_id(__system_argc, __system_argv, run_id,
                               sizeof(run_id)) == 0) {
        run_id[0] = '\0';
    }

    SssvBootInfo info;
    info.path = kBootPath;
    info.build_id = SSSVNX_BUILD_ID;
    info.run_id = run_id[0] != '\0' ? run_id : "unset";
    info.tick = boot_tick;
    info.tick_user = NULL;
    (void)sssv_boot_diag_init(&info);

    SssvDiagFsObserver no_observer = { NULL, NULL };
    sssv_diag_store_init(&g_boot_store, sssv_switch_diag_fs_ops(), kBootPath,
                         &no_observer);
    sssv_diag_store_set_existing_prefix(&g_boot_store, "SSSV-BOOT-DIAG v1\n");

    const SssvEarlyBootOps ops = {
        NULL,
        op_sm_initialize,
        op_setsys_initialize,
        op_setsys_get_firmware,
        op_setsys_exit,
        op_hosversion_get,
        op_hosversion_set,
        op_applet_initialize,
        op_hid_initialize,
        op_time_initialize,
        op_libnx_init_time,
        op_fs_initialize,
        op_fs_exit,
        op_fsdev_mount_sdmc,
        op_libnx_init_cwd,
        op_has_win_init,
        op_win_init,
        op_has_user_app_init,
        op_user_app_init,
        boot_early_open,
        boot_late_open,
        boot_sink_ready,
        op_get_applet_type,
        boot_emit,
        op_abort,
    };
    (void)sssv_early_boot_sequence_run(&ops);
}

void userAppExit(void) {
    (void)sssv_boot_diag_record(SSSV_BOOT_USER_APP_EXIT_ENTER, 0, 0);
    sssv_boot_diag_close();
}
