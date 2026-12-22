/*
 * Production read-only scene observation for sssv-nx (M04A N08;
 * overlay2 menu/gameplay detail + progress telemetry;
 * intro fade/camera/cell/translucent-queue and particle ID/color summaries).
 *
 * The staged game code snapshots the original scene state on thread 7 at the
 * producer boundary, keyed by the task's framebuffer pointer. The scheduler
 * worker copies the matching snapshot into the job, and the renderer owner
 * emits edge-triggered production markers only after the presentation path
 * returned success. No game state is written; no diagnostic-only module is
 * required. Camera eye coordinates are integer-truncated f32 globals (finite,
 * integral values in observed frames); fade fields are non-negative s16 state
 * values. Particle ID bitmasks cover IDs 0..127 (four 32-bit words); IDs
 * 128..255 remain counted in particles_active/particles_other.
 *
 *   Read-only camera/background-mode and starfield projection
 *   counters. The new marker is emitted only for overlay2 levels 1..32 after
 *   the starfield dispatcher ran; the legacy markers and fields are unchanged.
 *
 * Markers (all emitted by the renderer owner only after presentation):
 *   SSSV_NATIVE_SCENE_PRESENTED            unchanged session-37 baseline
 *   SSSV_NATIVE_SCENE_DETAIL_PRESENTED     overlay2 menu/load/player state
 *   SSSV_NATIVE_GAMEPLAY_PROGRESS          bounded gameplay/input telemetry
 *   SSSV_NATIVE_INTRO_PRESENTED            level-36 intro read-only snapshot
 *   SSSV_NATIVE_STARFIELD_PRESENTED        bounded overlay2 camera/starfield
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

    /* overlay2 menu / level-load / player / input fields. */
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

    /* overlay2 DMA intro observation fields. */
    uint32_t objects_used;         /* D_801E9EB8.used active spawn slots */
    uint32_t particles_active;     /* D_803D6120 active particle count */

    /* Read-only intro diagnostics: fade timing, camera/cell
       visibility and particle ID/color summaries. */
    uint32_t fade_state;           /* gScreenTransition.unk0 */
    int32_t fade_id;               /* gScreenTransition.transitionId */
    uint32_t fade_step;            /* gScreenTransition.unk2 */
    uint32_t fade_timer;           /* gScreenTransition.unk6 */
    int32_t cam_id;                /* gCameraId */
    int32_t cam_mode;              /* gCameras[gCameraId].cameraMode */
    int32_t cam_area;              /* gCameras[gCameraId].useAreaVisibility */
    int32_t cam_cell;              /* gCameras[gCameraId].cellIndex */
    int32_t cam_x;                 /* gCameras[gCameraId].eyeX */
    int32_t cam_y;                 /* gCameras[gCameraId].eyeY */
    int32_t cam_z;                 /* gCameras[gCameraId].eyeZ */
    uint32_t cam_mask;             /* 24-bit cell visibility mask, bit z*4+x */
    uint32_t xlu_enabled;          /* 24-bit translucent-enabled cell mask */
    uint32_t xlu_dl;               /* 24-bit non-null translucent DL mask */
    uint32_t particles_id35;       /* active id 0x23 particles */
    uint32_t particles_other;      /* active non-id35 particles */
    uint32_t particle_ids0;        /* bitmask of active particle ids 0..31 */
    uint32_t particle_ids1;        /* bitmask of active particle ids 32..63 */
    uint32_t particle_ids2;        /* bitmask of active particle ids 64..95 */
    uint32_t particle_ids3;        /* bitmask of active particle ids 96..127 */
    uint32_t id35_red;             /* id35 primary color red-dominant */
    uint32_t id35_green;           /* id35 primary color green-dominant */
    uint32_t id35_blue;            /* id35 primary color blue-dominant */
    uint32_t id35_other_color;     /* id35 primary color other */
    uint32_t id35_env_mismatch;    /* id35 envColor != primaryColor */

    /* Read-only camera/background + starfield diagnostics.
       Existing fields above remain unchanged and compatible. The camera
       fields below are captured at the starfield dispatch boundary; the
       legacy cam_mask stays the frame-entry 24-bit cell mask. */
    uint32_t cam_mask_full0;       /* full gCameraVisibilityMask[0] (incl. 0xC0) */
    int32_t cam_bg_mode;           /* (gCameraVisibilityMask[0] & 0xC0) >> 6, 0..3 */
    int32_t cam_area_index;        /* D_803F2C6D selected visibility table index */
    int32_t cam_area_mode_id;      /* D_803F2C6C selected camera mode id */
    int32_t cam_mode_id;           /* gCameras[gCameraId].modeId */
    uint32_t cam_table_mask0;      /* D_803A7114_7B87C4[index].unk4 */
    uint32_t star_init_calls;      /* cumulative func_802B3FAC calls */
    int32_t star_bg_mode;          /* arg1 passed to func_802B3EC0 (-1 absent) */
    uint32_t star_dispatch;        /* func_802B3EC0 calls this frame */
    uint32_t star_producer;        /* func_802B4148 calls this frame */
    uint32_t star_candidates;      /* draw_star_billboard_texrect calls */
    uint32_t star_pass_depth;      /* passed temp_f0 <= -3.0 */
    uint32_t star_pass_ndc;        /* passed projected depth > 0 */
    uint32_t star_pass_phi;        /* passed phi_f2 > 0 */
    uint32_t star_pass_rect;       /* passed xl < xh && yl < yh */
    uint32_t star_pass_bounds;     /* passed screen bounds */
    uint32_t star_emitted;         /* gSPScisTextureRectangle emitted */
    uint32_t star_reject_depth;    /* failed depth gate */
    uint32_t star_reject_ndc;      /* failed projected-depth gate */
    uint32_t star_reject_phi;      /* failed positive phi gate */
    uint32_t star_reject_rect;     /* failed extent-validity gate */
    uint32_t star_reject_bounds;   /* failed screen-bounds gate */

    /* Read-only terrain/water state for the blue-ground investigation.
       Captured on thread 7 after the same-frame fog/water/lighting/animation
       updates that the renderer consumes. */
    int32_t water_tile_x;          /* D_803F2D50.waterTileX */
    int32_t water_tile_z;          /* D_803F2D50.waterTileZ */
    int32_t water_tile_w;          /* D_803F2D50.waterTileWidth */
    int32_t water_tile_d;          /* D_803F2D50.waterTileDepth */
    int32_t water_mode;            /* D_803F2D50.waterMode */
    int32_t water_frame;           /* gWaterAnimState.textureFrame */
    int32_t water_blend;           /* gWaterAnimState.textureBlend */
    int32_t water_phase;           /* gWaterAnimState.unk204 */
    int32_t water_scroll;          /* gWaterAnimState.unk20C */
    int32_t water_tick;            /* gWaterAnimState.unk20F */
    uint32_t water_visible;        /* gCameraVisibilityMask[0] & 0x20 */
    int32_t fog_min;               /* gFogState.min */
    int32_t fog_max;               /* gFogState.max */
    int32_t fog_r;                 /* gFogState.r */
    int32_t fog_g;                 /* gFogState.g */
    int32_t fog_b;                 /* gFogState.b */

    /* Presentation policy selected by the staged frame source. 0 = legacy/
       default, 1 = interactive widescreen gameplay, 2 = bounded original
       framing (scissor compressed through AdjX). */
    uint32_t widescreen_mode;
} SssvSceneSnapshot;

/* Starfield projection gates passed to sssv_native_scene_starfield_gate(). */
#define SSSV_NATIVE_STAR_GATE_DEPTH  0u
#define SSSV_NATIVE_STAR_GATE_NDC    1u
#define SSSV_NATIVE_STAR_GATE_PHI    2u
#define SSSV_NATIVE_STAR_GATE_RECT   3u
#define SSSV_NATIVE_STAR_GATE_BOUNDS 4u

/* Hard cap on SSSV_NATIVE_STARFIELD_PRESENTED lines per run. */
#define SSSV_STARFIELD_PRESENTED_MAX_LINES 512u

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
    unsigned int particles_active,
    unsigned int fade_state,
    int fade_id,
    unsigned int fade_step,
    unsigned int fade_timer,
    int cam_id,
    int cam_mode,
    int cam_area,
    int cam_cell,
    int cam_x,
    int cam_y,
    int cam_z,
    unsigned int cam_mask,
    unsigned int xlu_enabled,
    unsigned int xlu_dl,
    unsigned int particles_id35,
    unsigned int particles_other,
    unsigned int particle_ids0,
    unsigned int particle_ids1,
    unsigned int particle_ids2,
    unsigned int particle_ids3,
    unsigned int id35_red,
    unsigned int id35_green,
    unsigned int id35_blue,
    unsigned int id35_other_color,
    unsigned int id35_env_mismatch);

/* Read-only terrain/water/lighting state for the blue-ground investigation.
   Updates the current frame slot after same-frame updates; no game state is
   written. */
void sssv_native_scene_observe_water(
    const void* framebuffer,
    int water_tile_x,
    int water_tile_z,
    int water_tile_w,
    int water_tile_d,
    int water_mode,
    int water_frame,
    int water_blend,
    int water_phase,
    int water_scroll,
    int water_tick,
    unsigned int water_visible,
    int fog_min,
    int fog_max,
    int fog_r,
    int fog_g,
    int fog_b);

/* Read-only starfield/camera telemetry. Staged guest code calls
   these on thread 7; they only update host-owned observer counters/slots and
   never write game state. sssv_native_scene_observe_starfield updates the
   already-allocated slot for the current framebuffer (a missing slot is left
   untouched). */
void sssv_native_scene_starfield_init(void);
void sssv_native_scene_starfield_frame_begin(void);
void sssv_native_scene_starfield_dispatch(int bg_mode);
void sssv_native_scene_starfield_producer(void);
void sssv_native_scene_starfield_candidate(void);
void sssv_native_scene_starfield_gate(unsigned int gate, unsigned int passed);
void sssv_native_scene_starfield_emit(void);
void sssv_native_scene_observe_starfield(
    const void* framebuffer,
    unsigned int mask0_full,
    int area_index,
    int area_mode_id,
    int cam_mode_id,
    unsigned int table_mask0);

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
int sssv_native_scene_format_starfield_presented(
    const SssvSceneSnapshot* snapshot, uint32_t task_seq, uint64_t game_frame,
    char* out, size_t out_len);
int sssv_native_scene_should_emit_detail(const SssvSceneSnapshot* snapshot);
int sssv_native_scene_is_gameplay(const SssvSceneSnapshot* snapshot);
int sssv_native_scene_format_gameplay_progress(const SssvSceneSnapshot* snapshot,
                                               uint32_t task_seq,
                                               uint64_t game_frame,
                                               char* out, size_t out_len);
int sssv_native_scene_format_terrain_state(const SssvSceneSnapshot* snapshot,
                                           uint32_t task_seq,
                                           uint64_t game_frame,
                                           char* out, size_t out_len);
int sssv_native_scene_emit_presented(const SssvSceneSnapshot* snapshot,
                                     uint32_t task_seq, uint64_t game_frame);
void sssv_native_scene_reset_emitter(void);

#ifdef __cplusplus
}
#endif
