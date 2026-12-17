/*
 * Production read-only scene observation for sssv-nx (M04A N08, session 37).
 *
 * The staged game code snapshots the original scene state on thread 7 at the
 * producer boundary, keyed by the task's framebuffer pointer. The scheduler
 * worker copies the matching snapshot into the job, and the renderer owner
 * emits an edge-triggered production marker only after the presentation path
 * returned success. No game state is written; no diagnostic-only module is
 * required.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_SCENE_SOURCE_NONE 0u
#define SSSV_SCENE_SOURCE_OVERLAY1 1u
#define SSSV_SCENE_SOURCE_OVERLAY2 2u

typedef struct {
    uint32_t valid;
    uint32_t source;
    uint32_t scene_state;          /* overlay1 gIntroSceneState (pre-switch) */
    uint32_t overlay_state;        /* gOverlayState */
    uint32_t controller_connected; /* gControllerConnected != 0 */
    uint32_t title_counter;        /* D_80299E1C before case 3 increment */
    uint32_t press_window;         /* state==3 && title_counter < 1800 */
    uint32_t press_drawn;          /* exact PRESS START draw branch taken */
    uint32_t logo_spin;            /* D_8029A020 tail logo spin block ran */
    uint32_t newscaster_index;     /* D_80299FF0 metadata */
    uint32_t scene_timer;          /* D_80299E08 metadata */
    uint32_t level;                /* gGameState.level (overlay2) */
    uint32_t overlay_id;           /* D_80152E90 (overlay2) */
    uint32_t level_progress;       /* gLevelProgress metadata */
    uint32_t input_mode;           /* gInputMode metadata */
    uint32_t attract_state;        /* gAttractModeState metadata */
    uint32_t camera_ui_state;      /* gCameraUiState metadata */
    uint32_t overlay_menu0;        /* gOverlayMenuState.unk0 metadata */
    uint32_t initialisation_state; /* gInitialisationState metadata */
    uint32_t c0426;                /* D_803C0426 metadata */
    uint32_t start_ready;          /* state3 && guard00c==0 && guard020==0 */
    uint32_t pad;                  /* gControllerInput->button at guard time */
    uint32_t guard00c;             /* D_8029A00C_63D6AC at guard time */
    uint32_t guard020;             /* D_8029A020_63D6C0 at guard time */
    uint32_t transition_pending;   /* gIntroTransitionPending at frame tail */
} SssvSceneSnapshot;

/* Staged producer calls, thread 7 only. The key is the FrameContext
   framebuffer pointer (task->framebuffer), which stays owned until the task
   is presented and retired. The functions only write host-owned snapshot
   storage. */
void sssv_native_scene_begin_frame(const void* framebuffer);
void sssv_native_scene_observe_overlay1(
    const void* framebuffer,
    unsigned int scene_state,
    unsigned int overlay_state,
    unsigned int controller_connected,
    unsigned int title_counter,
    unsigned int press_window,
    unsigned int press_drawn,
    unsigned int logo_spin,
    unsigned int newscaster_index,
    unsigned int scene_timer,
    unsigned int start_ready,
    unsigned int pad,
    unsigned int guard00c,
    unsigned int guard020,
    unsigned int transition_pending);
void sssv_native_scene_observe_overlay2(
    const void* framebuffer,
    unsigned int level,
    unsigned int overlay_state,
    unsigned int overlay_id,
    unsigned int level_progress,
    unsigned int input_mode,
    unsigned int attract_state,
    unsigned int camera_ui_state,
    unsigned int overlay_menu0,
    unsigned int initialisation_state,
    unsigned int c0426);

/* Worker-side read for the task's framebuffer pointer. Returns 1 on a valid
   snapshot, 0 when absent/invalid. Never reads game memory. */
int sssv_native_scene_lookup(const void* framebuffer, SssvSceneSnapshot* out);

/* Renderer-owner edge-triggered presentation marker. */
int sssv_native_scene_format_presented(const SssvSceneSnapshot* snapshot,
                                       uint32_t task_seq, uint64_t game_frame,
                                       char* out, size_t out_len);
int sssv_native_scene_should_emit(const SssvSceneSnapshot* snapshot);
int sssv_native_scene_emit_presented(const SssvSceneSnapshot* snapshot,
                                     uint32_t task_seq, uint64_t game_frame);
void sssv_native_scene_reset_emitter(void);

#ifdef __cplusplus
}
#endif
