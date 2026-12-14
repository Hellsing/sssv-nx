/*
 * Host-testable sequence for the diagnostic-only __appInit() observer.
 * Derived from switchbrew/libnx v4.12.0 __appInit() ordering/failure mapping
 * (Copyright 2017-2018 libnx Authors, ISC; full notice in early_boot_sequence.c
 * and LICENSES/ISC.txt).
 *
 * The service callbacks are bound to libnx on Switch and to an ordered fake
 * service table in host tests. The sequence preserves the pinned libnx
 * v4.12.0 __appInit failure semantics while inserting only:
 *   - an early fsInitialize() + direct boot-log open before appletInitialize;
 *   - exact balancing of the extra fs service-guard reference after the
 *     normal fsInitialize() call;
 *   - one bounded retry of the boot-log open after the normal SD mount;
 *   - event emission around every observed operation.
 */

#pragma once

#include <stdint.h>

#include "boot_diag.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t SssvEarlyResult;

#define SSSV_EARLY_OK 0u
#define SSSV_EARLY_FAILED(rc) ((rc) != 0u)

/* AppletType values from libnx v4.12.0, stored in the u32 __nx_applet_type. */
#define SSSV_APPLET_TYPE_APPLICATION 0u
#define SSSV_APPLET_TYPE_SYSTEM_APPLET 1u
#define SSSV_APPLET_TYPE_LIBRARY_APPLET 2u
#define SSSV_APPLET_TYPE_OVERLAY_APPLET 3u
#define SSSV_APPLET_TYPE_SYSTEM_APPLICATION 4u
#define SSSV_APPLET_TYPE_DEFAULT 0xFFFFFFFFu
#define SSSV_APPLET_TYPE_NONE 0xFFFFFFFEu

#ifdef __SWITCH__
#include <switch.h>
#define SSSV_EARLY_ABORT_SM \
    ((SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_SM))
#define SSSV_EARLY_ABORT_AM \
    ((SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_AM))
#define SSSV_EARLY_ABORT_HID \
    ((SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_HID))
#define SSSV_EARLY_ABORT_TIME \
    ((SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_Time))
#define SSSV_EARLY_ABORT_FS \
    ((SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_InitFail_FS))
#define SSSV_EARLY_ABORT_GFX \
    ((SssvEarlyResult)MAKERESULT(Module_Libnx, LibnxError_BadGfxInit))
#else
#define SSSV_EARLY_LIBNX_RESULT(desc) \
    ((SssvEarlyResult)(345u | (((SssvEarlyResult)(desc) & 0x1FFFu) << 9)))
#define SSSV_EARLY_ABORT_SM   SSSV_EARLY_LIBNX_RESULT(30u)
#define SSSV_EARLY_ABORT_AM   SSSV_EARLY_LIBNX_RESULT(31u)
#define SSSV_EARLY_ABORT_HID  SSSV_EARLY_LIBNX_RESULT(32u)
#define SSSV_EARLY_ABORT_TIME SSSV_EARLY_LIBNX_RESULT(38u)
#define SSSV_EARLY_ABORT_FS   SSSV_EARLY_LIBNX_RESULT(33u)
#define SSSV_EARLY_ABORT_GFX  SSSV_EARLY_LIBNX_RESULT(18u)
#endif

typedef struct SssvEarlyBootOps {
    void* user;

    SssvEarlyResult (*sm_initialize)(void* user);

    SssvEarlyResult (*setsys_initialize)(void* user);
    SssvEarlyResult (*setsys_get_firmware)(void* user, uint32_t* out_version);
    void (*setsys_exit)(void* user);
    uint32_t (*hosversion_get)(void* user);
    void (*hosversion_set)(void* user, uint32_t version);

    SssvEarlyResult (*applet_initialize)(void* user);
    SssvEarlyResult (*hid_initialize)(void* user);
    SssvEarlyResult (*time_initialize)(void* user);
    void (*libnx_init_time)(void* user);

    SssvEarlyResult (*fs_initialize)(void* user);
    void (*fs_exit)(void* user);
    SssvEarlyResult (*fsdev_mount_sdmc)(void* user);
    void (*libnx_init_cwd)(void* user);

    int (*has_win_init)(void* user);
    SssvEarlyResult (*win_init)(void* user);
    int (*has_user_app_init)(void* user);
    void (*user_app_init)(void* user);

    int64_t (*early_open_sink)(void* user);
    int64_t (*late_open_sink)(void* user);
    int (*boot_sink_ready)(void* user);

    uint32_t (*get_applet_type)(void* user);
    void (*emit)(void* user, SssvBootEvent event, int64_t value, int64_t extra);
    void (*abort)(void* user, SssvEarlyResult result);
} SssvEarlyBootOps;

typedef enum SssvEarlyBootOutcome {
    SSSV_EARLY_SEQUENCE_COMPLETE = 0,
    SSSV_EARLY_SEQUENCE_ABORTED = 1,
    SSSV_EARLY_SEQUENCE_INVALID = 2
} SssvEarlyBootOutcome;

SssvEarlyBootOutcome sssv_early_boot_sequence_run(const SssvEarlyBootOps* ops);

#ifdef __cplusplus
}
#endif
