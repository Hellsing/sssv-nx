/*
 * Durable, nxlink-independent startup diagnostics for the native route (M04A N08).
 *
 * Portable C17 core: no libnx, no stdio, no heap, no stdout/stderr dependency.
 * The Switch backend (platform_switch.c) injects a sink that writes each line
 * directly to an SD-card file and flushes it. All records are emitted from the
 * main thread (single-writer invariant) so the core needs no lock.
 *
 * A failed diagnostic open/write/limit is sticky and must make the final run
 * verdict FAIL; callers must not report PASS while sssv_diag_failed() is set.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SssvDiagCheckpoint {
    SSSV_DIAG_PREMAIN = 0,
    SSSV_DIAG_MAIN_ENTER,
    SSSV_DIAG_RUN_STATE_RESET_ENTER,
    SSSV_DIAG_RUN_STATE_RESET_RETURN,
    SSSV_DIAG_ROM_PATH_SET,
    SSSV_DIAG_GFX_JOB_INIT_ENTER,
    SSSV_DIAG_GFX_JOB_INIT_RETURN,
    SSSV_DIAG_PLATFORM_INIT_ENTER,
    SSSV_DIAG_AUTO_SLEEP_ENTER,
    SSSV_DIAG_AUTO_SLEEP_RETURN,
    SSSV_DIAG_SOCKET_INIT_ENTER,
    SSSV_DIAG_SOCKET_INIT_RETURN,
    SSSV_DIAG_NXLINK_CONNECT_ENTER,
    SSSV_DIAG_NXLINK_CONNECT_SKIPPED,
    SSSV_DIAG_NXLINK_CONNECT_RETURN,
    SSSV_DIAG_PLATFORM_INIT_RETURN,
    SSSV_DIAG_LUS_INIT_ENTER,
    SSSV_DIAG_LUS_CONTEXT_RETURN,
    SSSV_DIAG_LUS_LOG_ENTER,
    SSSV_DIAG_LUS_LOG_RETURN,
    SSSV_DIAG_LUS_CONFIG_ENTER,
    SSSV_DIAG_LUS_CONFIG_RETURN,
    SSSV_DIAG_LUS_CVARS_ENTER,
    SSSV_DIAG_LUS_CVARS_RETURN,
    SSSV_DIAG_LUS_CONTROLDECK_ENTER,
    SSSV_DIAG_LUS_CONTROLDECK_RETURN,
    SSSV_DIAG_LUS_RESOURCE_ENTER,
    SSSV_DIAG_LUS_RESOURCE_RETURN,
    SSSV_DIAG_LUS_CONSOLE_ENTER,
    SSSV_DIAG_LUS_CONSOLE_RETURN,
    SSSV_DIAG_LUS_WINDOW_ENTER,
    SSSV_DIAG_LUS_WINDOW_RETURN,
    SSSV_DIAG_LUS_AUDIO_ENTER,
    SSSV_DIAG_LUS_AUDIO_RETURN,
    SSSV_DIAG_LUS_EVENTS_ENTER,
    SSSV_DIAG_LUS_EVENTS_RETURN,
    SSSV_DIAG_LUS_INIT_RETURN,
    SSSV_DIAG_GAME_BOOT_ENTER,
    SSSV_DIAG_GAME_ROM_ENTER,
    SSSV_DIAG_GAME_ROM_RETURN,
    SSSV_DIAG_GAME_ENTRY_ENTER,
    SSSV_DIAG_GAME_ENTRY_RETURN,
    SSSV_DIAG_GAME_BOOT_RETURN,
    SSSV_DIAG_FIRST_GAME_FRAME_ENTER,
    SSSV_DIAG_FIRST_GFX_PUMP_ENTER,
    SSSV_DIAG_FIRST_GFX_PUMP_RETURN,
    SSSV_DIAG_FIRST_GAME_FRAME_RETURN,
    SSSV_DIAG_FIRST_GFX_JOB_DEQUEUED,
    SSSV_DIAG_FIRST_GRAPHICS_DRAW_ENTER,
    SSSV_DIAG_FIRST_GRAPHICS_STAGE,
    SSSV_DIAG_FIRST_GRAPHICS_REJECT,
    SSSV_DIAG_FIRST_GRAPHICS_DRAW_FAILED,
    SSSV_DIAG_FIRST_GRAPHICS_PRESENT,
    SSSV_DIAG_PRECHECK,
    SSSV_DIAG_SHUTDOWN_ENTER,
    SSSV_DIAG_LUS_SHUTDOWN_ENTER,
    SSSV_DIAG_LUS_SHUTDOWN_RETURN,
    SSSV_DIAG_VERDICT,
    SSSV_DIAG_SHUTDOWN_RETURN,
    SSSV_DIAG_COUNT
} SssvDiagCheckpoint;

enum {
    SSSV_DIAG_OK = 0,
    SSSV_DIAG_ERR_INVALID = -1,
    SSSV_DIAG_ERR_OPEN = -2,
    SSSV_DIAG_ERR_WRITE = -3,
    SSSV_DIAG_ERR_LIMIT = -4,
    SSSV_DIAG_ERR_STATE = -5
};

typedef struct SssvDiagSink {
    void* user;
    /* Create/truncate the diagnostic file. Return 0 on success, negative on error. */
    int (*open)(void* user, const char* path, int truncate_existing);
    /* Append one complete line and make it durable (flush) before returning.
       Return 0 on success, negative on error. */
    int (*write)(void* user, const char* bytes, size_t length);
    /* Release the file/session; called once only if open() succeeded. */
    void (*close)(void* user);
    /* Monotonic tick source (armGetSystemTick on Horizon); may be NULL. */
    uint64_t (*tick)(void* user);
} SssvDiagSink;

typedef struct SssvDiagInfo {
    const char* path;
    const char* build_id;
    const char* run_id; /* may be NULL or "unset" when the launch args lack it */
} SssvDiagInfo;

/* Initializes and writes the header. Idempotent while initialized: a second
   call returns the existing result without reopening/truncating the file. */
int sssv_diag_init(const SssvDiagSink* sink, const SssvDiagInfo* info);

/* Closes the sink if open and resets state (idempotent; allows re-init in tests). */
void sssv_diag_shutdown(void);

int sssv_diag_initialized(void);
int sssv_diag_failed(void);
/* 1 when the diagnostic channel is unusable: failed OR never initialized. */
int sssv_diag_unavailable(void);
/* "ok", "diag-uninitialized", or the sticky failure reason. */
const char* sssv_diag_status_reason(void);
const char* sssv_diag_failure_reason(void);

/* Optional callback invoked once when the diagnostic channel first fails.
   Used by the Switch platform to record chronological failure ordering. */
void sssv_diag_set_failure_hook(void (*hook)(const char* reason));

/* Records a checkpoint with a primary signed 64-bit value and an extra value
   (e.g. errno for nxlink, or a second counter). No-op after failure/shutdown. */
void sssv_diag_record(SssvDiagCheckpoint point, int64_t value, int64_t extra);

/* Free-form bounded key/value note and integer note, both with sequence/tick. */
void sssv_diag_note(const char* key, const char* value);
void sssv_diag_note_int(const char* key, int64_t value);

/* Extracts a valid --run-id=<id> from argv (inclusive of libnx __system_argv).
   Returns 1 and copies the id on success, 0 otherwise. Accepts the same
   alphabet as the HIL runner: [A-Za-z0-9_-][A-Za-z0-9._-]{0,63}. */
int sssv_diag_parse_run_id(int argc, char** argv, char* out, size_t capacity);
int sssv_diag_run_id_valid(const char* run_id);

const char* sssv_diag_checkpoint_name(SssvDiagCheckpoint point);
int sssv_diag_checkpoint_is_valid(SssvDiagCheckpoint point);

#ifdef __cplusplus
}
#endif
