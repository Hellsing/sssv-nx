/*
 * Diagnostic-only lock-free progress snapshots for the native route (M04A N08).
 *
 * Every owning thread publishes into its own seqlock-protected slot using
 * atomics only.  A separate observer thread samples the slots and writes
 * sparse, bounded snapshot lines to its own SssvDiagStore file; it never uses
 * startup_diag, stdout or the nxlink socket.  The observer therefore keeps
 * working when the main thread or stdout blocks.
 *
 * This translation unit is compiled only when SSSVNX_NATIVE_DIAGNOSTIC=1.
 * Production builds contain no calls and no snapshot artifact.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SssvSnapOwner {
    SSSV_SNAP_OWNER_MAIN = 0,
    SSSV_SNAP_OWNER_GFX_WORKER = 1,
    SSSV_SNAP_OWNER_SCHED_RETRACE = 2,
    SSSV_SNAP_OWNER_SCHED_WORKER = 3,
    SSSV_SNAP_OWNER_GUEST_FRAME = 4,
    SSSV_SNAP_OWNER_GUEST_CTRL = 5,
    SSSV_SNAP_OWNER_LUS_SHADER = 6,
    SSSV_SNAP_OWNER_COUNT = 7
} SssvSnapOwner;

typedef enum SssvSnapPhase {
    SSSV_SNAP_PHASE_POINT = 0,
    SSSV_SNAP_PHASE_ENTER = 1,
    SSSV_SNAP_PHASE_RETURN = 2
} SssvSnapPhase;

/* Numeric values are part of the diagnostic snapshot contract consumed by the
   consumer SDK render-diagnostics bridge (see lus_diag_bridge.cpp and
   test_sdk_consumer.py). */
typedef enum SssvSnapStage {
    SSSV_SNAP_STAGE_NONE = 0,
    SSSV_SNAP_STAGE_MAIN_LOOP_TOP = 1,
    SSSV_SNAP_STAGE_GAME_RUN_FRAME = 2,
    SSSV_SNAP_STAGE_GAME_RUN_FRAME_BODY = 3,
    SSSV_SNAP_STAGE_PROGRESS_PRINT = 4,
    SSSV_SNAP_STAGE_PROGRESS_FLUSH = 5,
    SSSV_SNAP_STAGE_MAIN_SLEEP = 6,
    SSSV_SNAP_STAGE_MAIN_STALL_CHECK = 7,
    SSSV_SNAP_STAGE_GFX_PUMP_WAIT = 8,
    SSSV_SNAP_STAGE_GFX_PUMP_IDLE_EVENTS = 9,
    SSSV_SNAP_STAGE_GFX_PUMP_IDLE_INPUT = 10,
    SSSV_SNAP_STAGE_GFX_DEQUEUED = 11,
    SSSV_SNAP_STAGE_GFX_RENDER = 12,
    SSSV_SNAP_STAGE_GFX_RENDER_EVENTS = 13,
    SSSV_SNAP_STAGE_GFX_RENDER_INPUT = 14,
    SSSV_SNAP_STAGE_GFX_JOB_FINISH = 15,
    SSSV_SNAP_STAGE_GFX_PRESENT = 16,
    SSSV_SNAP_STAGE_GFX_TASK = 17,
    SSSV_SNAP_STAGE_GFX_IDLE_WAIT = 18,
    SSSV_SNAP_STAGE_GFX_TRANSLATE = 19,
    SSSV_SNAP_STAGE_GFX_JOB_RUN = 20,
    SSSV_SNAP_STAGE_GFX_WORKER_RETURN = 21,
    SSSV_SNAP_STAGE_DRAW_MOUSE_START = 22,
    SSSV_SNAP_STAGE_DRAW_GUI_START = 23,
    SSSV_SNAP_STAGE_DRAW_INTERP_START = 24,
    SSSV_SNAP_STAGE_DRAW_INTERP_RUN = 25,
    SSSV_SNAP_STAGE_DRAW_GUI_END = 26,
    SSSV_SNAP_STAGE_DRAW_INTERP_END = 27,
    SSSV_SNAP_STAGE_JOB_WAIT_IDLE = 28,
    SSSV_SNAP_STAGE_JOB_WAIT_RESULT = 29,
    SSSV_SNAP_STAGE_JOB_WAIT_OWNER = 30,
    SSSV_SNAP_STAGE_SCHED_RETRACE_SLEEP = 31,
    SSSV_SNAP_STAGE_SCHED_RETRACE_LOOP = 32,
    SSSV_SNAP_STAGE_SCHED_WORKER_WAIT = 33,
    SSSV_SNAP_STAGE_SCHED_WORKER_SUBMIT = 34,
    SSSV_SNAP_STAGE_SCHED_WORKER_POST = 35,
    SSSV_SNAP_STAGE_GUEST_OVERLAY_FRAME = 36,
    SSSV_SNAP_STAGE_GUEST_INTRO_EXIT = 37,
    SSSV_SNAP_STAGE_GUEST_CTRL_LOOP = 38,
    SSSV_SNAP_STAGE_GUEST_OVERLAY_LOAD = 39,
    SSSV_SNAP_STAGE_GFX_FB_SYNC = 40,
    /* LUS backend / SDL stages (diagnostic LUS patch hook). */
    SSSV_SNAP_STAGE_LUS_INTERP_STARTFRAME = 80,
    SSSV_SNAP_STAGE_LUS_INTERP_RUN = 81,
    SSSV_SNAP_STAGE_LUS_INTERP_ENDFRAME = 82,
    SSSV_SNAP_STAGE_LUS_INTERP_COMMAND = 83,
    SSSV_SNAP_STAGE_LUS_INTERP_TEXTURE_IMPORT = 84,
    SSSV_SNAP_STAGE_LUS_DEKO_STARTFRAME = 90,
    SSSV_SNAP_STAGE_LUS_DEKO_FENCE_WAIT = 91,
    SSSV_SNAP_STAGE_LUS_DEKO_ACQUIRE = 92,
    SSSV_SNAP_STAGE_LUS_DEKO_ENDFRAME = 93,
    SSSV_SNAP_STAGE_LUS_DEKO_SUBMIT = 94,
    SSSV_SNAP_STAGE_LUS_DEKO_PRESENT = 95,
    SSSV_SNAP_STAGE_LUS_DEKO_SIGNAL = 96,
    SSSV_SNAP_STAGE_LUS_DEKO_FLUSH = 97,
    SSSV_SNAP_STAGE_LUS_DEKO_FLUSH_WAIT = 98,
    SSSV_SNAP_STAGE_LUS_DEKO_DRAW = 99,
    SSSV_SNAP_STAGE_LUS_DEKO_CHECK_QUEUE = 100,
    SSSV_SNAP_STAGE_LUS_DEKO_READBACK_WAIT = 101,
    SSSV_SNAP_STAGE_LUS_DEKO_TEX_WRITE_WAIT = 102,
    SSSV_SNAP_STAGE_LUS_DEKO_SCREENSHOT_WAIT = 103,
    SSSV_SNAP_STAGE_LUS_DEKO_TEXTURE_UPLOAD = 104,
    SSSV_SNAP_STAGE_LUS_DEKO_DEFERRED = 105,
    SSSV_SNAP_STAGE_LUS_DEKO_SWAPCHAIN = 106,
    SSSV_SNAP_STAGE_LUS_DEKO_WAIT_IDLE = 107,
    SSSV_SNAP_STAGE_LUS_SHADER_WAIT = 110,
    SSSV_SNAP_STAGE_LUS_SHADER_IDLE_WAIT = 111,
    SSSV_SNAP_STAGE_LUS_SHADER_COMPILE = 112,
    SSSV_SNAP_STAGE_LUS_SHADER_PUBLISH = 113,
    SSSV_SNAP_STAGE_LUS_SHADER_PROGRAM_CREATE = 114,
    SSSV_SNAP_STAGE_LUS_SHADER_GET = 115,
    SSSV_SNAP_STAGE_LUS_SHADER_BUILD = 116,
    SSSV_SNAP_STAGE_LUS_SDL_HANDLE_EVENTS = 120,
    SSSV_SNAP_STAGE_LUS_SDL_SWAP_BEGIN = 121,
    SSSV_SNAP_STAGE_LUS_SDL_PACING = 122,
    SSSV_SNAP_STAGE_LUS_SDL_PACING_SLEEP = 123,
    /* Staged guest checkpoint stages (diagnostic-only game source hooks). */
    SSSV_SNAP_STAGE_GUEST_FRAME_STAGE = 130,
    SSSV_SNAP_STAGE_GUEST_SCRIPT = 131,
    SSSV_SNAP_STAGE_GUEST_ENTITY = 132,
    SSSV_SNAP_STAGE_GUEST_COLLISION = 133,
    SSSV_SNAP_STAGE_GUEST_PARTICLE = 134,
    SSSV_SNAP_STAGE_GUEST_PROGRESS = 135,
    SSSV_SNAP_STAGE_GUEST_SYNC = 136,
    SSSV_SNAP_STAGE_GUEST_THREAD7_SYNC = 137,
    SSSV_SNAP_STAGE_GUEST_WORLD = 138,
    SSSV_SNAP_STAGE_GUEST_GAMEPLAY = 139,
    SSSV_SNAP_STAGE_COUNT = 140
} SssvSnapStage;

/* Lock-free cumulative metrics printed in every snapshot line. Values wrap
   modulo 2^64; writers may run on any owner thread. */
typedef enum SssvSnapMetric {
    SSSV_SNAP_METRIC_GFX_ACCEPTED = 0,
    SSSV_SNAP_METRIC_GFX_TRANSLATED,
    SSSV_SNAP_METRIC_GFX_EXECUTED,
    SSSV_SNAP_METRIC_GFX_REJECTED,
    SSSV_SNAP_METRIC_GFX_DROPPED,
    SSSV_SNAP_METRIC_XFER_PACKETS,
    SSSV_SNAP_METRIC_XFER_WORDS,
    SSSV_SNAP_METRIC_XFER_DLS,
    SSSV_SNAP_METRIC_XFER_VTX,
    SSSV_SNAP_METRIC_XFER_TRI,
    SSSV_SNAP_METRIC_XFER_CULL,
    SSSV_SNAP_METRIC_XFER_TEXLOADS,
    SSSV_SNAP_METRIC_INTERP_COMMANDS,
    SSSV_SNAP_METRIC_INTERP_TRIS,
    SSSV_SNAP_METRIC_INTERP_CULLED,
    SSSV_SNAP_METRIC_INTERP_CLIP,
    SSSV_SNAP_METRIC_INTERP_FLUSHES,
    SSSV_SNAP_METRIC_INTERP_IMPORTS,
    SSSV_SNAP_METRIC_INTERP_SHADER_PROGRAMS,
    SSSV_SNAP_METRIC_SHADER_WAITS,
    SSSV_SNAP_METRIC_SHADER_COMPILES,
    SSSV_SNAP_METRIC_SHADER_COMPILE_FAIL,
    SSSV_SNAP_METRIC_DEKO_DRAWS,
    SSSV_SNAP_METRIC_DEKO_DRAW_SKIPPED,
    SSSV_SNAP_METRIC_DEKO_TRIS,
    SSSV_SNAP_METRIC_DEKO_TEXTURE_UPLOADS,
    SSSV_SNAP_METRIC_DEKO_FLUSH_WAITS,
    SSSV_SNAP_METRIC_DEKO_DEFERRED_FREES,
    SSSV_SNAP_METRIC_DEKO_QUEUE_ERRORS,
    SSSV_SNAP_METRIC_TRACE_DROP_SHADER,
    SSSV_SNAP_METRIC_TRACE_DROP_INTERP,
    SSSV_SNAP_METRIC_TRACE_DROP_BACKEND,
    SSSV_SNAP_METRIC_WORLD_OPAQUE_WORDS,
    SSSV_SNAP_METRIC_WORLD_OPAQUE_CAP,
    SSSV_SNAP_METRIC_WORLD_XLU_WORDS,
    SSSV_SNAP_METRIC_WORLD_XLU_CAP,
    SSSV_SNAP_METRIC_WORLD_QUEUE,
    SSSV_SNAP_METRIC_WORLD_OPAQUE_EMITTED,
    SSSV_SNAP_METRIC_WORLD_XLU_EMITTED,
    SSSV_SNAP_METRIC_WORLD_MASKS,
    SSSV_SNAP_METRIC_WORLD_CAMERA,
    SSSV_SNAP_METRIC_WORLD_EYE_X,
    SSSV_SNAP_METRIC_WORLD_EYE_Z,
    SSSV_SNAP_METRIC_WORLD_EYE_Y,
    SSSV_SNAP_METRIC_COUNT
} SssvSnapMetric;

void sssv_snap_metric_add(unsigned int metric, uint64_t delta);
void sssv_snap_metric_set(unsigned int metric, uint64_t value);
uint64_t sssv_snap_metric_get(unsigned int metric);

typedef struct SssvSnapValues {
    uint64_t loop_count;
    uint64_t job_sequence;
    int64_t v[16];
} SssvSnapValues;

typedef struct SssvSnapSink {
    void* user;
    /* open() receives the complete bounded header (already NUL-terminated).
       Return 0 on success, nonzero on failure. */
    int (*open)(void* user, const char* path, const char* header, size_t header_len);
    /* Append one complete line (NUL-terminated, len excludes NUL). Return 0
       on success, nonzero on failure. */
    int (*write_line)(void* user, const char* line, size_t len);
    /* Close the file/session once. */
    void (*close)(void* user);
} SssvSnapSink;

typedef struct SssvSnapConfig {
    uint32_t sample_interval_ms;
    uint32_t min_write_interval_ms;
    uint32_t heartbeat_ms;
    uint32_t stall_threshold_ms;
    uint32_t stall_repeat_ms;
    uint32_t max_records;
    uint32_t max_bytes;
} SssvSnapConfig;

/* Owning-thread publishers.  Lock-free; no I/O, no allocation.
   Exactly one owning thread may publish to a given owner slot; concurrent
   publishers must be serialized by the caller. */
void sssv_snap_publish(SssvSnapOwner owner, uint32_t stage, uint32_t phase,
                       const SssvSnapValues* values);
/* Preserve the owner's current loop count while publishing a job sequence and
   two scalar values (used by gfx_submit without racing another counter). */
void sssv_snap_publish_job(SssvSnapOwner owner, uint32_t stage, uint32_t phase,
                           uint64_t job_sequence, int64_t v0, int64_t v1);
void sssv_snap_note_presented(void);
void sssv_snap_note_sched_done(int success);

/* Reads (diagnostics/tests). */
uint64_t sssv_snap_generation(void);
uint64_t sssv_snap_presented_count(void);
uint64_t sssv_snap_sched_done_count(void);
const char* sssv_snap_owner_name(uint32_t owner);
const char* sssv_snap_stage_name(uint32_t stage);
uint32_t sssv_snap_stage_count(void);

/* Observer lifecycle.  Platform code supplies monotonic nanoseconds and sleep.
   sssv_snap_observer_run returns 0 on clean stop, -1 for invalid arguments
   (including a header larger than the byte budget), -2 when open fails and
   -3 when any line write fails (including the final stopped line).  Once the
   record or byte limit is reached no further lines, including the stopped
   marker, are written; the sink is still closed exactly once and 0 returned. */
void sssv_snap_reset(void);
void sssv_snap_observer_request_stop(void);
int sssv_snap_observer_run(const SssvSnapSink* sink, const SssvSnapConfig* config,
                           const char* build_id, const char* run_id,
                           const char* path);
void sssv_snap_default_config(SssvSnapConfig* out);

/* Diagnostic hook called by the consumer SDK render-diagnostics bridge
   (lus_diag_bridge.cpp); keeps the snapshot core independent of the SDK. */
void sssv_native_diag_lus_stage(unsigned int owner, unsigned int stage,
                                unsigned int phase, long long v0, long long v1);

/* Staged game-source diagnostic hook (guest overlay2/thread6). */
void sssv_native_diag_guest_state(unsigned int source, unsigned int event,
                                  unsigned int frame, int level,
                                  int overlay_state, int overlay_id, int e98,
                                  int c0426, int c042a, int init_state,
                                  int input_mode, int attract,
                                  int level_progress);

/* Staged guest checkpoint (diagnostic-only game source hooks). Stage 136
   (GUEST_SYNC) publishes to the guest control slot; every other stage
   publishes to the guest frame slot. Values v0..v7 are emitted in order. */
void sssv_native_diag_guest_checkpoint(unsigned int stage, unsigned int phase,
                                       unsigned long long loop,
                                       long long v0, long long v1, long long v2,
                                       long long v3, long long v4, long long v5,
                                       long long v6, long long v7);

/* Switch backend lifecycle (compiled only into diagnostic builds). */
int sssv_native_snapshot_start(const char* build_id, const char* run_id);
/* Returns 0 when the observer joined (or was not started), -1 on join timeout.
   A timeout keeps the backend armed and refuses a conflicting restart. */
int sssv_native_snapshot_stop(void);
const char* sssv_native_snapshot_build_id(void);
const char* sssv_native_snapshot_run_id(void);

/* Diagnostic-only lock-free observer status.  The observer/store path is the
   single writer; the main thread only reads snapshots and reports changes
   through its own logging. */
typedef enum SssvSnapStatusStartup {
    SSSV_SNAP_STARTUP_IDLE = 0,
    SSSV_SNAP_STARTUP_STARTING = 1,
    SSSV_SNAP_STARTUP_STARTED = 2,
    SSSV_SNAP_STARTUP_FAILED = 3
} SssvSnapStatusStartup;

typedef enum SssvSnapStatusOperation {
    SSSV_SNAP_OPERATION_NONE = 0,
    SSSV_SNAP_OPERATION_CONFIG = 1,
    SSSV_SNAP_OPERATION_OPEN = 2,
    SSSV_SNAP_OPERATION_HEADER = 3,
    SSSV_SNAP_OPERATION_FIRST_RECORD = 4,
    SSSV_SNAP_OPERATION_LATER_RECORD = 5,
    SSSV_SNAP_OPERATION_FINAL_RECORD = 6,
    SSSV_SNAP_OPERATION_CLOSE = 7,
    SSSV_SNAP_OPERATION_DONE = 8
} SssvSnapStatusOperation;

typedef enum SssvSnapStatusOpen {
    SSSV_SNAP_OPEN_PENDING = 0,
    SSSV_SNAP_OPEN_STORE = 1,
    SSSV_SNAP_OPEN_HEADER = 2,
    SSSV_SNAP_OPEN_FAILED_STORE = 3,
    SSSV_SNAP_OPEN_FAILED_HEADER = 4
} SssvSnapStatusOpen;

typedef enum SssvSnapStatusFirstRecord {
    SSSV_SNAP_FIRST_RECORD_PENDING = 0,
    SSSV_SNAP_FIRST_RECORD_OK = 1,
    SSSV_SNAP_FIRST_RECORD_FAILED = 2
} SssvSnapStatusFirstRecord;

typedef enum SssvSnapStatusJoin {
    SSSV_SNAP_JOIN_NONE = 0,
    SSSV_SNAP_JOIN_COMPLETED = 1,
    SSSV_SNAP_JOIN_TIMEOUT = 2,
    SSSV_SNAP_JOIN_ERROR = 3
} SssvSnapStatusJoin;

typedef struct SssvSnapStatus {
    uint32_t version;
    uint32_t startup_state;
    int32_t startup_rc;
    uint32_t observer_entered;
    uint32_t observer_done;
    int32_t core_rc;
    uint32_t operation;
    uint32_t failed_operation;
    uint32_t open_state;
    uint32_t header_written;
    uint32_t first_record_state;
    uint32_t records;
    uint32_t limit_hit;
    uint32_t first_failure_rc;
    uint32_t first_failure_op;
    uint32_t last_failure_rc;
    uint32_t last_failure_op;
    uint32_t final_flush_rc;
    uint32_t store_closed;
    uint32_t sink_close_calls;
    uint32_t join_state;
} SssvSnapStatus;

/* Status writers.  Called only before the observer starts, by the observer
   thread itself, or (for note_join, a separate lock-free atomic) by the main
   thread after a wait result: completed, timed out, or wait error. */
void sssv_snap_status_reset(void);
void sssv_snap_status_note_startup(uint32_t state, int rc);
void sssv_snap_status_note_entered(void);
void sssv_snap_status_note_operation(uint32_t operation);
void sssv_snap_status_note_open(uint32_t open_state, uint32_t header_written);
void sssv_snap_status_note_store_failure(uint32_t first_rc, uint32_t first_op,
                                         uint32_t last_rc, uint32_t last_op);
void sssv_snap_status_note_store_close(uint32_t final_flush_rc,
                                       uint32_t first_rc, uint32_t first_op,
                                       uint32_t store_closed,
                                       uint32_t sink_close_calls);
void sssv_snap_status_note_record_success(uint32_t records);
void sssv_snap_status_note_record_failure(uint32_t records,
                                          uint32_t final_record);
void sssv_snap_status_note_limit(void);
void sssv_snap_status_note_done(int core_rc);
void sssv_snap_status_note_join(uint32_t join_state);

/* Coherent lock-free read of the current status.  Returns 1 on success. */
int sssv_snap_status_read(SssvSnapStatus* out);
/* Formats one status line (without a prefix or newline).  Returns 1 on
   success.  Uses no I/O; the caller owns all logging. */
int sssv_snap_status_format(const SssvSnapStatus* status, char* out,
                            size_t capacity);

#ifdef __cplusplus
}
#endif
