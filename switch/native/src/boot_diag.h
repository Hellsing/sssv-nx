/*
 * Early boot-stage diagnostic trace (M04A N08).
 *
 * Portable, allocation-free C17 core for /switch/sssv-game/native-boot.log.
 * Events before a safe filesystem sink exists are retained in a small bounded
 * in-memory queue and flushed retrospectively with buffered=1 when a sink is
 * attached. If no sink is ever attached, those buffered events are not
 * durable and cannot be retrieved through HIL.
 *
 * This channel is independent of startup_diag/native-diag.log and has its own
 * monotonic sequence, path, limits and failure state. It is compiled only into
 * the diagnostic-only early boot observer build.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sssvnx_paths.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_BOOT_DIAG_PATH SSSVNX_BOOT_LOG_PATH
#define SSSV_BOOT_DIAG_MAX_BYTES 65536u
#define SSSV_BOOT_DIAG_MAX_RECORDS 256u
#define SSSV_BOOT_DIAG_MAX_PENDING 32u
#define SSSV_BOOT_DIAG_LINE_MAX 256u
#define SSSV_BOOT_DIAG_HEADER_MAX 512u
#define SSSV_BOOT_DIAG_ID_MAX 64u
#define SSSV_BOOT_DIAG_MAX_ATTEMPTS 2
#define SSSV_BOOT_LOCAL_INVALID 0xE0000011u
#define SSSV_BOOT_LOCAL_STATE   0xE0000012u

typedef enum SssvBootEvent {
    SSSV_BOOT_APPINIT_ENTER = 0,
    SSSV_BOOT_SM_INIT_ENTER,
    SSSV_BOOT_SM_INIT_RETURN,
    SSSV_BOOT_HOSVERSION_DISCOVERY_ENTER,
    SSSV_BOOT_HOSVERSION_DISCOVERY_RETURN,
    SSSV_BOOT_HOSVERSION_DISCOVERY_SKIPPED,
    SSSV_BOOT_EARLY_FS_INIT_ENTER,
    SSSV_BOOT_EARLY_FS_INIT_RETURN,
    SSSV_BOOT_EARLY_FS_REF_RELEASE_ENTER,
    SSSV_BOOT_EARLY_FS_REF_RELEASE_RETURN,
    SSSV_BOOT_SINK_OPEN_RETURN,
    SSSV_BOOT_EARLY_TRACE_READY,
    SSSV_BOOT_APPLET_INIT_ENTER,
    SSSV_BOOT_APPLET_INIT_RETURN,
    SSSV_BOOT_HID_INIT_ENTER,
    SSSV_BOOT_HID_INIT_RETURN,
    SSSV_BOOT_HID_INIT_SKIPPED,
    SSSV_BOOT_TIME_INIT_ENTER,
    SSSV_BOOT_TIME_INIT_RETURN,
    SSSV_BOOT_LIBNX_TIME_INIT_ENTER,
    SSSV_BOOT_LIBNX_TIME_INIT_RETURN,
    SSSV_BOOT_NORMAL_FS_INIT_ENTER,
    SSSV_BOOT_NORMAL_FS_INIT_RETURN,
    SSSV_BOOT_NORMAL_FS_INIT_ALREADY_OWNED,
    SSSV_BOOT_SD_MOUNT_ENTER,
    SSSV_BOOT_SD_MOUNT_RETURN,
    SSSV_BOOT_CWD_INIT_ENTER,
    SSSV_BOOT_CWD_INIT_RETURN,
    SSSV_BOOT_DEFAULT_WINDOW_ENTER,
    SSSV_BOOT_DEFAULT_WINDOW_RETURN,
    SSSV_BOOT_DEFAULT_WINDOW_SKIPPED,
    SSSV_BOOT_USER_APP_INIT_ENTER,
    SSSV_BOOT_USER_APP_INIT_RETURN,
    SSSV_BOOT_USER_APP_INIT_SKIPPED,
    SSSV_BOOT_APPINIT_RETURN,
    SSSV_BOOT_APPINIT_ABORT,
    SSSV_BOOT_MAIN_ENTER,
    SSSV_BOOT_USER_APP_EXIT_ENTER,
    SSSV_BOOT_DIAG_FS_OPEN_ENTER,
    SSSV_BOOT_DIAG_FS_OPEN_RETURN,
    SSSV_BOOT_DIAG_FILE_DELETE_ENTER,
    SSSV_BOOT_DIAG_FILE_DELETE_RETURN,
    SSSV_BOOT_DIAG_FILE_CREATE_ENTER,
    SSSV_BOOT_DIAG_FILE_CREATE_RETURN,
    SSSV_BOOT_DIAG_FILE_OPEN_ENTER,
    SSSV_BOOT_DIAG_FILE_OPEN_RETURN,
    SSSV_BOOT_DIAG_HEADER_WRITE_ENTER,
    SSSV_BOOT_DIAG_HEADER_WRITE_RETURN,
    SSSV_BOOT_DIAG_RECORD_WRITE_ENTER,
    SSSV_BOOT_DIAG_RECORD_WRITE_RETURN,
    SSSV_BOOT_DIAG_FLUSH_ENTER,
    SSSV_BOOT_DIAG_FLUSH_RETURN,
    SSSV_BOOT_DIAG_BACKEND_READY,
    SSSV_BOOT_DIAG_BACKEND_FAILED,
    SSSV_BOOT_DIAG_STICKY_FAILURE,
    SSSV_BOOT_EVENT_COUNT
} SssvBootEvent;

/* Sink callbacks return raw Horizon Result values (0 success). The open
 * callback must create/truncate the fixed path only when requested. */
typedef struct SssvBootSink {
    void* user;
    int64_t (*open)(void* user, const char* path, int truncate_existing);
    int64_t (*write)(void* user, const char* bytes, size_t length);
    void (*close)(void* user);
} SssvBootSink;

typedef struct SssvBootInfo {
    const char* path;
    const char* build_id;
    const char* run_id;
    uint64_t (*tick)(void* user);
    void* tick_user;
} SssvBootInfo;

/* Validates the fixed path/build and resets state for a new run. Returns 0 on
 * success, -1 on invalid configuration (fail-closed, no writes). */
int sssv_boot_diag_init(const SssvBootInfo* info);

/* Attach a durable sink. The first attempt is early; late=1 marks the single
 * retry after the normal filesystem/mount sequence. On success the header is
 * written, buffered events are flushed with buffered=1, then
 * BOOT_SINK_OPEN_RETURN and EARLY_TRACE_READY are recorded live.
 * Returns 0 or the raw open Result. An already-ready channel returns 0 without
 * reopening/truncating. Bounded to SSSV_BOOT_DIAG_MAX_ATTEMPTS actual opens. */
int64_t sssv_boot_diag_attach(const SssvBootSink* sink, int late);

/* Record one bounded event. While no sink is attached the event is queued in
 * memory (not durable); after attach it is written and flushed by the sink. */
void sssv_boot_diag_record(SssvBootEvent event, int64_t value, int64_t extra);

int sssv_boot_diag_ready(void);
int sssv_boot_diag_attached(void);
int sssv_boot_diag_failed(void);
int sssv_boot_diag_attempts(void);
int sssv_boot_diag_pending_count(void);
uint32_t sssv_boot_diag_records_written(void);
size_t sssv_boot_diag_bytes_written(void);
int64_t sssv_boot_diag_last_error(void);
const char* sssv_boot_diag_status_reason(void);

/* Close the sink (idempotent; no writes after close). */
void sssv_boot_diag_close(void);
/* Close and reset all state for tests. */
void sssv_boot_diag_shutdown(void);

const char* sssv_boot_diag_event_name(SssvBootEvent event);
int sssv_boot_diag_event_valid(SssvBootEvent event);

#ifdef __cplusplus
}
#endif
