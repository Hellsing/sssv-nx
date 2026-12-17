/*
 * Production read-only scene observation for sssv-nx (M04A N08, session 37;
 * overlay2 menu/gameplay detail + progress telemetry session 43).
 *
 * The staged game code snapshots the original scene state on thread 7 at the
 * producer boundary, keyed by the task's framebuffer pointer. The scheduler
 * worker copies the matching snapshot into the job, and the renderer owner
 * emits edge-triggered production markers only after the presentation path
 * returned success. No game state is written; no diagnostic-only module is
 * required.
 *
 * Markers (all emitted by the renderer owner only after presentation):
 *   SSSV_NATIVE_SCENE_PRESENTED            unchanged session-37 baseline
 *   SSSV_NATIVE_SCENE_DETAIL_PRESENTED     overlay2 menu/load/player state
 *   SSSV_NATIVE_GAMEPLAY_PROGRESS          bounded gameplay/input telemetry
 *   SSSV_NATIVE_INTRO_PRESENTED            level-36 intro read-only snapshot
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

/* Gameplay progress cadence: heartbeat every 60 presented frames, faster
   while input is active, hard-capped so logs remain bounded. */
#define SSSV_GAMEPLAY_PROGRESS_INTERVAL 60u
#define SSSV_GAMEPLAY_PROGRESS_ACTIVE_INTERVAL 6u
#define SSSV_GAMEPLAY_PROGRESS_MAX_LINES 1024u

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
    uint32_t pad;                  /* overlay1: guard-time gControllerInput; overlay2: raw pad */
    uint32_t guard00c;             /* D_8029A00C_63D6AC at guard time */
    uint32_t guard020;             /* D_8029A020_63D6C0 at guard time */
    uint32_t transition_pending;   /* gIntroTransitionPending at frame tail */

    /* Session 43 overlay2 menu / level-load / player / input fields. */
    uint32_t menu_flow;            /* gOverlayMenuState.unk29 (0 menu, 1 pause) */
    int32_t menu_screen;           /* gOverlayMenuState.unk18 (3 BANK, 4 ZONE, 10 BRIEF) */
    int32_t menu_anim;             /* gOverlayMenuState.unk1A */
    uint32_t menu_sub;             /* D_803F7DA8.unk2F (0 none, 1 select menu) */
    uint32_t menu_choice;          /* D_803F7DA8.unk30 (0 SELECT, 1 COPY, 2 DELETE) */
    uint32_t bank;                 /* D_803F7DA8.bank (0..3) */
    int32_t cur_level;             /* D_803F7DA8.currentLevel */
    uint32_t level_ready;          /* D_803F2D50.ready */
    int32_t loaded_level;          /* D_80204280 (data loaded for this level) */
    uint32_t animals;              /* gNumAnimalsInLevel */
    uint32_t player_ok;            /* guarded current player animal present */
    int32_t player_id;             /* gCurrentAnimalId */
    int32_t player_x;              /* player->position.xPos.h */
    int32_t player_y;              /* player->position.yPos.h */
    int32_t player_z;              /* player->position.zPos.h */
    int32_t player_heading;        /* player->heading */
    int32_t player_health;         /* player->Info.health */
    uint32_t player_move;          /* player->movementState */
    uint32_t player_state;         /* player->state */
    uint32_t player_can_move;      /* player->unk4A == 0 */
    uint32_t game_a;               /* gAnimalState.curAButton */
    uint32_t game_b;               /* gAnimalState.curBButton */
    uint32_t game_lr;              /* gAnimalState.curLRTrigger */
    uint32_t game_dpad;            /* bits 1/2/4/8 = up/down/left/right */
    int32_t stick_x;               /* gAnimalState.stickX */
    int32_t stick_y;               /* gAnimalState.stickY */
    uint32_t gameplay_tick;        /* gGameplayTick (u16) */
    uint32_t tasks;                /* gTasksCompleted */
    uint32_t powercells;           /* gGameState.powercells */

    /* Session 47 overlay2 DMA intro observation fields. */
    uint32_t objects_used;         /* D_801E9EB8.used active spawn slots */
    uint32_t particles_active;     /* D_803D6120 active particle count */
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
    unsigned int c0426,
    unsigned int menu_flow,
    int menu_screen,
    int menu_anim,
    unsigned int menu_sub,
    unsigned int menu_choice,
    unsigned int bank,
    int cur_level,
    unsigned int level_ready,
    int loaded_level,
    unsigned int animals,
    unsigned int player_ok,
    int player_id,
    int player_x,
    int player_y,
    int player_z,
    int player_heading,
    int player_health,
    unsigned int player_move,
    unsigned int player_state,
    unsigned int player_can_move,
    unsigned int pad,
    unsigned int game_a,
    unsigned int game_b,
    unsigned int game_lr,
    unsigned int game_dpad,
    int stick_x,
    int stick_y,
    unsigned int gameplay_tick,
    unsigned int tasks,
    unsigned int powercells,
    unsigned int objects_used,
    unsigned int particles_active);

/* Worker-side read for the task's framebuffer pointer. Returns 1 on a valid
   snapshot, 0 when absent/invalid. Never reads game memory. */
int sssv_native_scene_lookup(const void* framebuffer, SssvSceneSnapshot* out);

/* Renderer-owner edge-triggered presentation markers. */
int sssv_native_scene_format_presented(const SssvSceneSnapshot* snapshot,
                                       uint32_t task_seq, uint64_t game_frame,
                                       char* out, size_t out_len);
int sssv_native_scene_should_emit(const SssvSceneSnapshot* snapshot);
int sssv_native_scene_format_detail_presented(const SssvSceneSnapshot* snapshot,
                                              uint32_t task_seq,
                                              uint64_t game_frame,
                                              char* out, size_t out_len);
int sssv_native_scene_format_intro_presented(const SssvSceneSnapshot* snapshot,
                                             uint32_t task_seq,
                                             uint64_t game_frame,
                                             char* out, size_t out_len);
int sssv_native_scene_should_emit_detail(const SssvSceneSnapshot* snapshot);
int sssv_native_scene_is_gameplay(const SssvSceneSnapshot* snapshot);
int sssv_native_scene_format_gameplay_progress(const SssvSceneSnapshot* snapshot,
                                               uint32_t task_seq,
                                               uint64_t game_frame,
                                               char* out, size_t out_len);
int sssv_native_scene_emit_presented(const SssvSceneSnapshot* snapshot,
                                     uint32_t task_seq, uint64_t game_frame);
void sssv_native_scene_reset_emitter(void);

#ifdef __cplusplus
}
#endif
