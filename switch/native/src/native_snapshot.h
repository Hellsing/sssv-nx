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

/* Numeric values are part of the diagnostic-only LUS patch contract (see
   lus-native-shader-trace.patch and test_snapshot_contract.py). */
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
    /* LUS backend / SDL stages (diagnostic LUS patch hook). */
    SSSV_SNAP_STAGE_LUS_INTERP_STARTFRAME = 80,
    SSSV_SNAP_STAGE_LUS_INTERP_RUN = 81,
    SSSV_SNAP_STAGE_LUS_INTERP_ENDFRAME = 82,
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
    SSSV_SNAP_STAGE_COUNT = 124
} SssvSnapStage;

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

/* Weak diagnostic hook used by the staged libultraship trace patch; keeps the
   LUS call sites trivial and lets platform-only builds omit the snapshot core. */
void sssv_native_diag_lus_stage(unsigned int owner, unsigned int stage,
                                unsigned int phase, long long v0, long long v1);

/* Staged game-source diagnostic hook (guest overlay2/thread6). */
void sssv_native_diag_guest_state(unsigned int source, unsigned int event,
                                  unsigned int frame, int level,
                                  int overlay_state, int overlay_id, int e98,
                                  int c0426, int c042a, int init_state,
                                  int input_mode, int attract,
                                  int level_progress);

/* Switch backend lifecycle (compiled only into diagnostic builds). */
int sssv_native_snapshot_start(const char* build_id, const char* run_id);
void sssv_native_snapshot_stop(void);
const char* sssv_native_snapshot_build_id(void);
const char* sssv_native_snapshot_run_id(void);

#ifdef __cplusplus
}
#endif
