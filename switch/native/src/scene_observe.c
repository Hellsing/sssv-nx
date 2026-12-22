/*
 * Production read-only scene observation (M04A N08;
 * overlay2 menu/gameplay detail + bounded progress telemetry).
 *
 * Owns only host-side snapshot slots keyed by FrameContext framebuffer
 * pointers and edge-triggered presentation markers. Staged guest code reads
 * original game state on thread 7 and calls the publish functions; the
 * scheduler worker reads the matching slot and carries it in the job; the
 * renderer owner calls emit_presented only after a successful presentation.
 * No game memory is written here.
 */

#include "sssvnx_scene_observe.h"
#include "sssvnx_widescreen.h"

#include <stdio.h>
#include <string.h>

#define SSSV_SCENE_SLOTS 4u

typedef struct {
    uint32_t seq;
    const void* framebuffer;
    SssvSceneSnapshot value;
} SssvSceneSlot;

static SssvSceneSlot g_slots[SSSV_SCENE_SLOTS];
static unsigned int g_next_victim;
static SssvSceneSnapshot g_last_emitted;
static int g_have_last;
static SssvSceneSnapshot g_last_detail;
static int g_have_detail;
static SssvSceneSnapshot g_last_intro;
static uint64_t g_last_intro_frame;
static int g_have_intro;
static SssvSceneSnapshot g_last_progress;
static uint64_t g_last_progress_frame;
static uint32_t g_progress_count;
static int g_have_progress;
static SssvSceneSnapshot g_last_starfield;
static uint64_t g_last_starfield_frame;
static uint32_t g_starfield_count;
static int g_have_starfield;
/* Host-owned per-frame starfield counters. Only the staged guest thread
   updates them before presentation; snapshots copy them to worker-visible
   slots through the existing seqlock. */
static uint32_t g_star_init_calls;
static uint32_t g_star_dispatch_count;
static int32_t g_star_bg_mode = -1;
static uint32_t g_star_producer_count;
static uint32_t g_star_candidate_count;
static uint32_t g_star_pass_depth_count;
static uint32_t g_star_pass_ndc_count;
static uint32_t g_star_pass_phi_count;
static uint32_t g_star_pass_rect_count;
static uint32_t g_star_pass_bounds_count;
static uint32_t g_star_emit_count;
static uint32_t g_star_reject_depth_count;
static uint32_t g_star_reject_ndc_count;
static uint32_t g_star_reject_phi_count;
static uint32_t g_star_reject_rect_count;
static uint32_t g_star_reject_bounds_count;

static SssvSceneSnapshot empty_snapshot(void) {
    SssvSceneSnapshot s;
    memset(&s, 0, sizeof(s));
    return s;
}

static SssvSceneSlot* find_slot(const void* framebuffer) {
    unsigned int i;
    if (framebuffer == NULL) {
        return NULL;
    }
    for (i = 0; i < SSSV_SCENE_SLOTS; ++i) {
        if (__atomic_load_n(&g_slots[i].seq, __ATOMIC_ACQUIRE) == 0u) {
            continue;
        }
        if (__atomic_load_n(&g_slots[i].framebuffer, __ATOMIC_RELAXED) ==
            framebuffer) {
            return &g_slots[i];
        }
    }
    return NULL;
}

static SssvSceneSlot* find_or_allocate_slot(const void* framebuffer) {
    unsigned int i;
    SssvSceneSlot* existing = find_slot(framebuffer);
    if (existing != NULL) {
        return existing;
    }
    if (framebuffer == NULL) {
        return NULL;
    }
    for (i = 0; i < SSSV_SCENE_SLOTS; ++i) {
        if (__atomic_load_n(&g_slots[i].seq, __ATOMIC_ACQUIRE) == 0u) {
            return &g_slots[i];
        }
    }
    /* More than four distinct live framebuffers cannot occur on the two
       FrameContexts; still replace round-robin instead of failing silently. */
    {
        SssvSceneSlot* victim = &g_slots[g_next_victim % SSSV_SCENE_SLOTS];
        g_next_victim++;
        return victim;
    }
}

static void write_slot(SssvSceneSlot* slot, const void* framebuffer,
                       const SssvSceneSnapshot* snapshot) {
    uint32_t seq;
    if (slot == NULL) {
        return;
    }
    seq = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if ((seq & 1u) != 0u) {
        seq += 1u;
    }
    __atomic_store_n(&slot->seq, seq + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    /* The seqlock guards the payload; every shared field access is atomic so
       the stable-phase copy is also free of C11 data races / TSan reports. */
    __atomic_store_n(&slot->framebuffer, framebuffer, __ATOMIC_RELAXED);
#define SSSV_SCENE_STORE_FIELD(name) \
    __atomic_store_n(&slot->value.name, snapshot->name, __ATOMIC_RELAXED)
    SSSV_SCENE_STORE_FIELD(valid);
    SSSV_SCENE_STORE_FIELD(source);
    SSSV_SCENE_STORE_FIELD(scene_state);
    SSSV_SCENE_STORE_FIELD(overlay_state);
    SSSV_SCENE_STORE_FIELD(controller_connected);
    SSSV_SCENE_STORE_FIELD(title_counter);
    SSSV_SCENE_STORE_FIELD(press_window);
    SSSV_SCENE_STORE_FIELD(press_drawn);
    SSSV_SCENE_STORE_FIELD(logo_spin);
    SSSV_SCENE_STORE_FIELD(newscaster_index);
    SSSV_SCENE_STORE_FIELD(scene_timer);
    SSSV_SCENE_STORE_FIELD(level);
    SSSV_SCENE_STORE_FIELD(overlay_id);
    SSSV_SCENE_STORE_FIELD(level_progress);
    SSSV_SCENE_STORE_FIELD(input_mode);
    SSSV_SCENE_STORE_FIELD(attract_state);
    SSSV_SCENE_STORE_FIELD(camera_ui_state);
    SSSV_SCENE_STORE_FIELD(overlay_menu0);
    SSSV_SCENE_STORE_FIELD(initialisation_state);
    SSSV_SCENE_STORE_FIELD(c0426);
    SSSV_SCENE_STORE_FIELD(start_ready);
    SSSV_SCENE_STORE_FIELD(pad);
    SSSV_SCENE_STORE_FIELD(guard00c);
    SSSV_SCENE_STORE_FIELD(guard020);
    SSSV_SCENE_STORE_FIELD(transition_pending);
    SSSV_SCENE_STORE_FIELD(menu_flow);
    SSSV_SCENE_STORE_FIELD(menu_screen);
    SSSV_SCENE_STORE_FIELD(menu_anim);
    SSSV_SCENE_STORE_FIELD(menu_sub);
    SSSV_SCENE_STORE_FIELD(menu_choice);
    SSSV_SCENE_STORE_FIELD(bank);
    SSSV_SCENE_STORE_FIELD(cur_level);
    SSSV_SCENE_STORE_FIELD(level_ready);
    SSSV_SCENE_STORE_FIELD(loaded_level);
    SSSV_SCENE_STORE_FIELD(animals);
    SSSV_SCENE_STORE_FIELD(player_ok);
    SSSV_SCENE_STORE_FIELD(player_id);
    SSSV_SCENE_STORE_FIELD(player_x);
    SSSV_SCENE_STORE_FIELD(player_y);
    SSSV_SCENE_STORE_FIELD(player_z);
    SSSV_SCENE_STORE_FIELD(player_heading);
    SSSV_SCENE_STORE_FIELD(player_health);
    SSSV_SCENE_STORE_FIELD(player_move);
    SSSV_SCENE_STORE_FIELD(player_state);
    SSSV_SCENE_STORE_FIELD(player_can_move);
    SSSV_SCENE_STORE_FIELD(game_a);
    SSSV_SCENE_STORE_FIELD(game_b);
    SSSV_SCENE_STORE_FIELD(game_lr);
    SSSV_SCENE_STORE_FIELD(game_dpad);
    SSSV_SCENE_STORE_FIELD(stick_x);
    SSSV_SCENE_STORE_FIELD(stick_y);
    SSSV_SCENE_STORE_FIELD(gameplay_tick);
    SSSV_SCENE_STORE_FIELD(tasks);
    SSSV_SCENE_STORE_FIELD(powercells);
    SSSV_SCENE_STORE_FIELD(objects_used);
    SSSV_SCENE_STORE_FIELD(particles_active);
    SSSV_SCENE_STORE_FIELD(fade_state);
    SSSV_SCENE_STORE_FIELD(fade_id);
    SSSV_SCENE_STORE_FIELD(fade_step);
    SSSV_SCENE_STORE_FIELD(fade_timer);
    SSSV_SCENE_STORE_FIELD(cam_id);
    SSSV_SCENE_STORE_FIELD(cam_mode);
    SSSV_SCENE_STORE_FIELD(cam_area);
    SSSV_SCENE_STORE_FIELD(cam_cell);
    SSSV_SCENE_STORE_FIELD(cam_x);
    SSSV_SCENE_STORE_FIELD(cam_y);
    SSSV_SCENE_STORE_FIELD(cam_z);
    SSSV_SCENE_STORE_FIELD(cam_mask);
    SSSV_SCENE_STORE_FIELD(xlu_enabled);
    SSSV_SCENE_STORE_FIELD(xlu_dl);
    SSSV_SCENE_STORE_FIELD(particles_id35);
    SSSV_SCENE_STORE_FIELD(particles_other);
    SSSV_SCENE_STORE_FIELD(particle_ids0);
    SSSV_SCENE_STORE_FIELD(particle_ids1);
    SSSV_SCENE_STORE_FIELD(particle_ids2);
    SSSV_SCENE_STORE_FIELD(particle_ids3);
    SSSV_SCENE_STORE_FIELD(id35_red);
    SSSV_SCENE_STORE_FIELD(id35_green);
    SSSV_SCENE_STORE_FIELD(id35_blue);
    SSSV_SCENE_STORE_FIELD(id35_other_color);
    SSSV_SCENE_STORE_FIELD(id35_env_mismatch);
    SSSV_SCENE_STORE_FIELD(cam_mask_full0);
    SSSV_SCENE_STORE_FIELD(cam_bg_mode);
    SSSV_SCENE_STORE_FIELD(cam_area_index);
    SSSV_SCENE_STORE_FIELD(cam_area_mode_id);
    SSSV_SCENE_STORE_FIELD(cam_mode_id);
    SSSV_SCENE_STORE_FIELD(cam_table_mask0);
    SSSV_SCENE_STORE_FIELD(star_init_calls);
    SSSV_SCENE_STORE_FIELD(star_bg_mode);
    SSSV_SCENE_STORE_FIELD(star_dispatch);
    SSSV_SCENE_STORE_FIELD(star_producer);
    SSSV_SCENE_STORE_FIELD(star_candidates);
    SSSV_SCENE_STORE_FIELD(star_pass_depth);
    SSSV_SCENE_STORE_FIELD(star_pass_ndc);
    SSSV_SCENE_STORE_FIELD(star_pass_phi);
    SSSV_SCENE_STORE_FIELD(star_pass_rect);
    SSSV_SCENE_STORE_FIELD(star_pass_bounds);
    SSSV_SCENE_STORE_FIELD(star_emitted);
    SSSV_SCENE_STORE_FIELD(star_reject_depth);
    SSSV_SCENE_STORE_FIELD(star_reject_ndc);
    SSSV_SCENE_STORE_FIELD(star_reject_phi);
    SSSV_SCENE_STORE_FIELD(star_reject_rect);
    SSSV_SCENE_STORE_FIELD(star_reject_bounds);
    SSSV_SCENE_STORE_FIELD(water_tile_x);
    SSSV_SCENE_STORE_FIELD(water_tile_z);
    SSSV_SCENE_STORE_FIELD(water_tile_w);
    SSSV_SCENE_STORE_FIELD(water_tile_d);
    SSSV_SCENE_STORE_FIELD(water_mode);
    SSSV_SCENE_STORE_FIELD(water_frame);
    SSSV_SCENE_STORE_FIELD(water_blend);
    SSSV_SCENE_STORE_FIELD(water_phase);
    SSSV_SCENE_STORE_FIELD(water_scroll);
    SSSV_SCENE_STORE_FIELD(water_tick);
    SSSV_SCENE_STORE_FIELD(water_visible);
    SSSV_SCENE_STORE_FIELD(fog_min);
    SSSV_SCENE_STORE_FIELD(fog_max);
    SSSV_SCENE_STORE_FIELD(fog_r);
    SSSV_SCENE_STORE_FIELD(fog_g);
    SSSV_SCENE_STORE_FIELD(fog_b);
    SSSV_SCENE_STORE_FIELD(widescreen_mode);
#undef SSSV_SCENE_STORE_FIELD
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&slot->seq, seq + 2u, __ATOMIC_RELEASE);
}

void sssv_native_scene_begin_frame(const void* framebuffer) {
    SssvSceneSnapshot empty;
    SssvSceneSlot* slot;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_or_allocate_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    empty = empty_snapshot();
    write_slot(slot, framebuffer, &empty);
}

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
    unsigned int transition_pending) {
    SssvSceneSlot* slot;
    SssvSceneSnapshot snapshot;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_or_allocate_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    snapshot = empty_snapshot();
    snapshot.valid = 1u;
    snapshot.source = SSSV_SCENE_SOURCE_OVERLAY1;
    snapshot.scene_state = scene_state;
    snapshot.overlay_state = overlay_state;
    snapshot.controller_connected = controller_connected;
    snapshot.title_counter = title_counter;
    snapshot.press_window = press_window;
    snapshot.press_drawn = press_drawn;
    snapshot.logo_spin = logo_spin;
    snapshot.newscaster_index = newscaster_index;
    snapshot.scene_timer = scene_timer;
    snapshot.start_ready = start_ready;
    snapshot.pad = pad;
    snapshot.guard00c = guard00c;
    snapshot.guard020 = guard020;
    snapshot.transition_pending = transition_pending;
    write_slot(slot, framebuffer, &snapshot);
}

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
    unsigned int id35_env_mismatch) {
    SssvSceneSlot* slot;
    SssvSceneSnapshot snapshot;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_or_allocate_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    snapshot = empty_snapshot();
    snapshot.valid = 1u;
    snapshot.source = SSSV_SCENE_SOURCE_OVERLAY2;
    snapshot.level = level;
    snapshot.overlay_state = overlay_state;
    snapshot.overlay_id = overlay_id;
    snapshot.level_progress = level_progress;
    snapshot.input_mode = input_mode;
    snapshot.attract_state = attract_state;
    snapshot.camera_ui_state = camera_ui_state;
    snapshot.overlay_menu0 = overlay_menu0;
    snapshot.initialisation_state = initialisation_state;
    snapshot.c0426 = c0426;
    snapshot.menu_flow = menu_flow;
    snapshot.menu_screen = menu_screen;
    snapshot.menu_anim = menu_anim;
    snapshot.menu_sub = menu_sub;
    snapshot.menu_choice = menu_choice;
    snapshot.bank = bank;
    snapshot.cur_level = cur_level;
    snapshot.level_ready = level_ready;
    snapshot.loaded_level = loaded_level;
    snapshot.animals = animals;
    snapshot.player_ok = player_ok;
    snapshot.player_id = player_id;
    snapshot.player_x = player_x;
    snapshot.player_y = player_y;
    snapshot.player_z = player_z;
    snapshot.player_heading = player_heading;
    snapshot.player_health = player_health;
    snapshot.player_move = player_move;
    snapshot.player_state = player_state;
    snapshot.player_can_move = player_can_move;
    snapshot.pad = pad;
    snapshot.game_a = game_a;
    snapshot.game_b = game_b;
    snapshot.game_lr = game_lr;
    snapshot.game_dpad = game_dpad;
    snapshot.stick_x = stick_x;
    snapshot.stick_y = stick_y;
    snapshot.gameplay_tick = gameplay_tick;
    snapshot.tasks = tasks;
    snapshot.powercells = powercells;
    snapshot.objects_used = objects_used;
    snapshot.particles_active = particles_active;
    snapshot.fade_state = fade_state;
    snapshot.fade_id = fade_id;
    snapshot.fade_step = fade_step;
    snapshot.fade_timer = fade_timer;
    snapshot.cam_id = cam_id;
    snapshot.cam_mode = cam_mode;
    snapshot.cam_area = cam_area;
    snapshot.cam_cell = cam_cell;
    snapshot.cam_x = cam_x;
    snapshot.cam_y = cam_y;
    snapshot.cam_z = cam_z;
    snapshot.cam_mask = cam_mask;
    snapshot.xlu_enabled = xlu_enabled;
    snapshot.xlu_dl = xlu_dl;
    snapshot.particles_id35 = particles_id35;
    snapshot.particles_other = particles_other;
    snapshot.particle_ids0 = particle_ids0;
    snapshot.particle_ids1 = particle_ids1;
    snapshot.particle_ids2 = particle_ids2;
    snapshot.particle_ids3 = particle_ids3;
    snapshot.id35_red = id35_red;
    snapshot.id35_green = id35_green;
    snapshot.id35_blue = id35_blue;
    snapshot.id35_other_color = id35_other_color;
    snapshot.id35_env_mismatch = id35_env_mismatch;
    if (overlay_menu0 == 0u) {
        snapshot.widescreen_mode = sssv_widescreen_bounded_original_level((int)level)
            ? SSSV_WIDESCREEN_MODE_BOUNDED_ORIGINAL
            : SSSV_WIDESCREEN_MODE_GAMEPLAY;
    } else {
        snapshot.widescreen_mode = SSSV_WIDESCREEN_MODE_DEFAULT;
    }
    write_slot(slot, framebuffer, &snapshot);
}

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
    int fog_b) {
    SssvSceneSlot* slot;
    uint32_t seq;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    seq = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if (seq == 0u) {
        return;
    }
    if ((seq & 1u) != 0u) {
        seq += 1u;
    }
    __atomic_store_n(&slot->seq, seq + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&slot->value.water_tile_x, (int32_t)water_tile_x,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_tile_z, (int32_t)water_tile_z,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_tile_w, (int32_t)water_tile_w,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_tile_d, (int32_t)water_tile_d,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_mode, (int32_t)water_mode,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_frame, (int32_t)water_frame,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_blend, (int32_t)water_blend,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_phase, (int32_t)water_phase,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_scroll, (int32_t)water_scroll,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_tick, (int32_t)water_tick,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.water_visible, water_visible & 1u,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.fog_min, (int32_t)fog_min,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.fog_max, (int32_t)fog_max,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.fog_r, (int32_t)fog_r, __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.fog_g, (int32_t)fog_g, __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.fog_b, (int32_t)fog_b, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&slot->seq, seq + 2u, __ATOMIC_RELEASE);
}

void sssv_native_scene_starfield_init(void) {
    g_star_init_calls++;
}

void sssv_native_scene_starfield_frame_begin(void) {
    g_star_dispatch_count = 0u;
    g_star_bg_mode = -1;
    g_star_producer_count = 0u;
    g_star_candidate_count = 0u;
    g_star_pass_depth_count = 0u;
    g_star_pass_ndc_count = 0u;
    g_star_pass_phi_count = 0u;
    g_star_pass_rect_count = 0u;
    g_star_pass_bounds_count = 0u;
    g_star_emit_count = 0u;
    g_star_reject_depth_count = 0u;
    g_star_reject_ndc_count = 0u;
    g_star_reject_phi_count = 0u;
    g_star_reject_rect_count = 0u;
    g_star_reject_bounds_count = 0u;
}

void sssv_native_scene_starfield_dispatch(int bg_mode) {
    g_star_dispatch_count++;
    g_star_bg_mode = (int32_t)bg_mode;
}

void sssv_native_scene_starfield_producer(void) {
    g_star_producer_count++;
}

void sssv_native_scene_starfield_candidate(void) {
    g_star_candidate_count++;
}

void sssv_native_scene_starfield_gate(unsigned int gate, unsigned int passed) {
    switch (gate) {
    case SSSV_NATIVE_STAR_GATE_DEPTH:
        if (passed != 0u) g_star_pass_depth_count++;
        else g_star_reject_depth_count++;
        break;
    case SSSV_NATIVE_STAR_GATE_NDC:
        if (passed != 0u) g_star_pass_ndc_count++;
        else g_star_reject_ndc_count++;
        break;
    case SSSV_NATIVE_STAR_GATE_PHI:
        if (passed != 0u) g_star_pass_phi_count++;
        else g_star_reject_phi_count++;
        break;
    case SSSV_NATIVE_STAR_GATE_RECT:
        if (passed != 0u) g_star_pass_rect_count++;
        else g_star_reject_rect_count++;
        break;
    case SSSV_NATIVE_STAR_GATE_BOUNDS:
        if (passed != 0u) g_star_pass_bounds_count++;
        else g_star_reject_bounds_count++;
        break;
    default:
        break;
    }
}

void sssv_native_scene_starfield_emit(void) {
    g_star_emit_count++;
}

void sssv_native_scene_observe_starfield(
    const void* framebuffer,
    unsigned int mask0_full,
    int area_index,
    int area_mode_id,
    int cam_mode_id,
    unsigned int table_mask0) {
    SssvSceneSlot* slot;
    uint32_t seq;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    seq = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if (seq == 0u) {
        return;
    }
    if ((seq & 1u) != 0u) {
        seq += 1u;
    }
    __atomic_store_n(&slot->seq, seq + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    mask0_full &= 0xFFFFu;
    __atomic_store_n(&slot->value.cam_mask_full0, mask0_full, __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.cam_bg_mode,
                     (int32_t)((mask0_full & 0xC0u) >> 6), __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.cam_area_index, (int32_t)area_index,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.cam_area_mode_id, (int32_t)area_mode_id,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.cam_mode_id, (int32_t)cam_mode_id,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.cam_table_mask0, table_mask0 & 0xFFFFu,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_init_calls, g_star_init_calls,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_bg_mode, g_star_bg_mode,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_dispatch, g_star_dispatch_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_producer, g_star_producer_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_candidates, g_star_candidate_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_pass_depth, g_star_pass_depth_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_pass_ndc, g_star_pass_ndc_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_pass_phi, g_star_pass_phi_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_pass_rect, g_star_pass_rect_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_pass_bounds, g_star_pass_bounds_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_emitted, g_star_emit_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_reject_depth, g_star_reject_depth_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_reject_ndc, g_star_reject_ndc_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_reject_phi, g_star_reject_phi_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_reject_rect, g_star_reject_rect_count,
                     __ATOMIC_RELAXED);
    __atomic_store_n(&slot->value.star_reject_bounds, g_star_reject_bounds_count,
                     __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&slot->seq, seq + 2u, __ATOMIC_RELEASE);
}

int sssv_native_scene_lookup(const void* framebuffer, SssvSceneSnapshot* out) {
    unsigned int i;
    int attempts;
    if (framebuffer == NULL || out == NULL) {
        return 0;
    }
    for (i = 0; i < SSSV_SCENE_SLOTS; ++i) {
        SssvSceneSlot* slot = &g_slots[i];
        for (attempts = 0; attempts < 16; ++attempts) {
            uint32_t s1 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
            const void* key;
            SssvSceneSnapshot value;
            uint32_t s2;
            if ((s1 & 1u) != 0u) {
                continue;
            }
            if (s1 == 0u) {
                break;
            }
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            memset(&value, 0, sizeof(value));
            key = __atomic_load_n(&slot->framebuffer, __ATOMIC_RELAXED);
#define SSSV_SCENE_LOAD_FIELD(name) \
    value.name = __atomic_load_n(&slot->value.name, __ATOMIC_RELAXED)
            SSSV_SCENE_LOAD_FIELD(valid);
            SSSV_SCENE_LOAD_FIELD(source);
            SSSV_SCENE_LOAD_FIELD(scene_state);
            SSSV_SCENE_LOAD_FIELD(overlay_state);
            SSSV_SCENE_LOAD_FIELD(controller_connected);
            SSSV_SCENE_LOAD_FIELD(title_counter);
            SSSV_SCENE_LOAD_FIELD(press_window);
            SSSV_SCENE_LOAD_FIELD(press_drawn);
            SSSV_SCENE_LOAD_FIELD(logo_spin);
            SSSV_SCENE_LOAD_FIELD(newscaster_index);
            SSSV_SCENE_LOAD_FIELD(scene_timer);
            SSSV_SCENE_LOAD_FIELD(level);
            SSSV_SCENE_LOAD_FIELD(overlay_id);
            SSSV_SCENE_LOAD_FIELD(level_progress);
            SSSV_SCENE_LOAD_FIELD(input_mode);
            SSSV_SCENE_LOAD_FIELD(attract_state);
            SSSV_SCENE_LOAD_FIELD(camera_ui_state);
            SSSV_SCENE_LOAD_FIELD(overlay_menu0);
            SSSV_SCENE_LOAD_FIELD(initialisation_state);
            SSSV_SCENE_LOAD_FIELD(c0426);
            SSSV_SCENE_LOAD_FIELD(start_ready);
            SSSV_SCENE_LOAD_FIELD(pad);
            SSSV_SCENE_LOAD_FIELD(guard00c);
            SSSV_SCENE_LOAD_FIELD(guard020);
            SSSV_SCENE_LOAD_FIELD(transition_pending);
            SSSV_SCENE_LOAD_FIELD(menu_flow);
            SSSV_SCENE_LOAD_FIELD(menu_screen);
            SSSV_SCENE_LOAD_FIELD(menu_anim);
            SSSV_SCENE_LOAD_FIELD(menu_sub);
            SSSV_SCENE_LOAD_FIELD(menu_choice);
            SSSV_SCENE_LOAD_FIELD(bank);
            SSSV_SCENE_LOAD_FIELD(cur_level);
            SSSV_SCENE_LOAD_FIELD(level_ready);
            SSSV_SCENE_LOAD_FIELD(loaded_level);
            SSSV_SCENE_LOAD_FIELD(animals);
            SSSV_SCENE_LOAD_FIELD(player_ok);
            SSSV_SCENE_LOAD_FIELD(player_id);
            SSSV_SCENE_LOAD_FIELD(player_x);
            SSSV_SCENE_LOAD_FIELD(player_y);
            SSSV_SCENE_LOAD_FIELD(player_z);
            SSSV_SCENE_LOAD_FIELD(player_heading);
            SSSV_SCENE_LOAD_FIELD(player_health);
            SSSV_SCENE_LOAD_FIELD(player_move);
            SSSV_SCENE_LOAD_FIELD(player_state);
            SSSV_SCENE_LOAD_FIELD(player_can_move);
            SSSV_SCENE_LOAD_FIELD(game_a);
            SSSV_SCENE_LOAD_FIELD(game_b);
            SSSV_SCENE_LOAD_FIELD(game_lr);
            SSSV_SCENE_LOAD_FIELD(game_dpad);
            SSSV_SCENE_LOAD_FIELD(stick_x);
            SSSV_SCENE_LOAD_FIELD(stick_y);
            SSSV_SCENE_LOAD_FIELD(gameplay_tick);
            SSSV_SCENE_LOAD_FIELD(tasks);
            SSSV_SCENE_LOAD_FIELD(powercells);
            SSSV_SCENE_LOAD_FIELD(objects_used);
            SSSV_SCENE_LOAD_FIELD(particles_active);
            SSSV_SCENE_LOAD_FIELD(fade_state);
            SSSV_SCENE_LOAD_FIELD(fade_id);
            SSSV_SCENE_LOAD_FIELD(fade_step);
            SSSV_SCENE_LOAD_FIELD(fade_timer);
            SSSV_SCENE_LOAD_FIELD(cam_id);
            SSSV_SCENE_LOAD_FIELD(cam_mode);
            SSSV_SCENE_LOAD_FIELD(cam_area);
            SSSV_SCENE_LOAD_FIELD(cam_cell);
            SSSV_SCENE_LOAD_FIELD(cam_x);
            SSSV_SCENE_LOAD_FIELD(cam_y);
            SSSV_SCENE_LOAD_FIELD(cam_z);
            SSSV_SCENE_LOAD_FIELD(cam_mask);
            SSSV_SCENE_LOAD_FIELD(xlu_enabled);
            SSSV_SCENE_LOAD_FIELD(xlu_dl);
            SSSV_SCENE_LOAD_FIELD(particles_id35);
            SSSV_SCENE_LOAD_FIELD(particles_other);
            SSSV_SCENE_LOAD_FIELD(particle_ids0);
            SSSV_SCENE_LOAD_FIELD(particle_ids1);
            SSSV_SCENE_LOAD_FIELD(particle_ids2);
            SSSV_SCENE_LOAD_FIELD(particle_ids3);
            SSSV_SCENE_LOAD_FIELD(id35_red);
            SSSV_SCENE_LOAD_FIELD(id35_green);
            SSSV_SCENE_LOAD_FIELD(id35_blue);
            SSSV_SCENE_LOAD_FIELD(id35_other_color);
            SSSV_SCENE_LOAD_FIELD(id35_env_mismatch);
            SSSV_SCENE_LOAD_FIELD(cam_mask_full0);
            SSSV_SCENE_LOAD_FIELD(cam_bg_mode);
            SSSV_SCENE_LOAD_FIELD(cam_area_index);
            SSSV_SCENE_LOAD_FIELD(cam_area_mode_id);
            SSSV_SCENE_LOAD_FIELD(cam_mode_id);
            SSSV_SCENE_LOAD_FIELD(cam_table_mask0);
            SSSV_SCENE_LOAD_FIELD(star_init_calls);
            SSSV_SCENE_LOAD_FIELD(star_bg_mode);
            SSSV_SCENE_LOAD_FIELD(star_dispatch);
            SSSV_SCENE_LOAD_FIELD(star_producer);
            SSSV_SCENE_LOAD_FIELD(star_candidates);
            SSSV_SCENE_LOAD_FIELD(star_pass_depth);
            SSSV_SCENE_LOAD_FIELD(star_pass_ndc);
            SSSV_SCENE_LOAD_FIELD(star_pass_phi);
            SSSV_SCENE_LOAD_FIELD(star_pass_rect);
            SSSV_SCENE_LOAD_FIELD(star_pass_bounds);
            SSSV_SCENE_LOAD_FIELD(star_emitted);
            SSSV_SCENE_LOAD_FIELD(star_reject_depth);
            SSSV_SCENE_LOAD_FIELD(star_reject_ndc);
            SSSV_SCENE_LOAD_FIELD(star_reject_phi);
            SSSV_SCENE_LOAD_FIELD(star_reject_rect);
            SSSV_SCENE_LOAD_FIELD(star_reject_bounds);
            SSSV_SCENE_LOAD_FIELD(water_tile_x);
            SSSV_SCENE_LOAD_FIELD(water_tile_z);
            SSSV_SCENE_LOAD_FIELD(water_tile_w);
            SSSV_SCENE_LOAD_FIELD(water_tile_d);
            SSSV_SCENE_LOAD_FIELD(water_mode);
            SSSV_SCENE_LOAD_FIELD(water_frame);
            SSSV_SCENE_LOAD_FIELD(water_blend);
            SSSV_SCENE_LOAD_FIELD(water_phase);
            SSSV_SCENE_LOAD_FIELD(water_scroll);
            SSSV_SCENE_LOAD_FIELD(water_tick);
            SSSV_SCENE_LOAD_FIELD(water_visible);
            SSSV_SCENE_LOAD_FIELD(fog_min);
            SSSV_SCENE_LOAD_FIELD(fog_max);
            SSSV_SCENE_LOAD_FIELD(fog_r);
            SSSV_SCENE_LOAD_FIELD(fog_g);
            SSSV_SCENE_LOAD_FIELD(fog_b);
            SSSV_SCENE_LOAD_FIELD(widescreen_mode);
#undef SSSV_SCENE_LOAD_FIELD
            /* Full sequential-consistency fence between the payload loads
               and the closing seq load so the closing check observes every
               payload load before sampling s2. */
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            s2 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
            if (s1 != s2 || (s2 & 1u) != 0u) {
                continue;
            }
            if (key != framebuffer) {
                break;
            }
            if (value.valid == 0u) {
                return 0;
            }
            *out = value;
            return 1;
        }
    }
    return 0;
}

static int same_emission_key(const SssvSceneSnapshot* a,
                             const SssvSceneSnapshot* b) {
    if (a->valid != b->valid) {
        return 0;
    }
    if (a->valid == 0u) {
        return 1;
    }
    if (a->source != b->source) {
        return 0;
    }
    if (a->source == SSSV_SCENE_SOURCE_OVERLAY1) {
        /* Overlay-1 scene identity includes the news message index: each
           message selects a different intro image/state in the broadcast
           sequence. scene_timer changes every frame and is metadata only. */
        return a->scene_state == b->scene_state &&
               a->overlay_state == b->overlay_state &&
               a->logo_spin == b->logo_spin &&
               a->newscaster_index == b->newscaster_index &&
               a->press_window == b->press_window &&
               a->press_drawn == b->press_drawn &&
               a->controller_connected == b->controller_connected &&
               a->start_ready == b->start_ready &&
               a->pad == b->pad &&
               a->transition_pending == b->transition_pending;
    }
    if (a->source == SSSV_SCENE_SOURCE_OVERLAY2) {
        return a->level == b->level &&
               a->overlay_id == b->overlay_id &&
               a->overlay_state == b->overlay_state;
    }
    return 0;
}

static int snapshot_matches_last(const SssvSceneSnapshot* snapshot) {
    return g_have_last && same_emission_key(&g_last_emitted, snapshot);
}

static void commit_emitted(const SssvSceneSnapshot* snapshot) {
    g_last_emitted = *snapshot;
    g_have_last = 1;
}

int sssv_native_scene_should_emit(const SssvSceneSnapshot* snapshot) {
    if (snapshot == NULL) {
        return 0;
    }
    if (snapshot_matches_last(snapshot)) {
        return 0;
    }
    commit_emitted(snapshot);
    return 1;
}

static int same_detail_key(const SssvSceneSnapshot* a,
                           const SssvSceneSnapshot* b) {
    if (a->valid != b->valid || a->source != b->source) {
        return 0;
    }
    if (a->valid == 0u) {
        return 1;
    }
    return a->level == b->level &&
           a->overlay_id == b->overlay_id &&
           a->overlay_state == b->overlay_state &&
           a->overlay_menu0 == b->overlay_menu0 &&
           a->menu_flow == b->menu_flow &&
           a->menu_screen == b->menu_screen &&
           a->menu_sub == b->menu_sub &&
           a->menu_choice == b->menu_choice &&
           a->bank == b->bank &&
           a->cur_level == b->cur_level &&
           a->level_ready == b->level_ready &&
           a->loaded_level == b->loaded_level &&
           a->input_mode == b->input_mode &&
           a->initialisation_state == b->initialisation_state &&
           a->c0426 == b->c0426 &&
           a->player_ok == b->player_ok &&
           a->player_id == b->player_id &&
           a->player_can_move == b->player_can_move;
}

static int detail_matches_last(const SssvSceneSnapshot* snapshot) {
    return g_have_detail && same_detail_key(&g_last_detail, snapshot);
}

static void commit_detail(const SssvSceneSnapshot* snapshot) {
    g_last_detail = *snapshot;
    g_have_detail = 1;
}

int sssv_native_scene_should_emit_detail(const SssvSceneSnapshot* snapshot) {
    if (snapshot == NULL || snapshot->valid == 0u ||
        snapshot->source != SSSV_SCENE_SOURCE_OVERLAY2) {
        return 0;
    }
    if (detail_matches_last(snapshot)) {
        return 0;
    }
    commit_detail(snapshot);
    return 1;
}

/* Intro marker dedup key: discrete camera/fade/cell/particle/state identity.
   Volatile fade_timer, camera eye XYZ and ID35 color counters are emitted on
   the 30-frame heartbeat instead of triggering per-frame lines. */
static int same_intro_key(const SssvSceneSnapshot* a,
                          const SssvSceneSnapshot* b) {
    if (a->valid != b->valid || a->source != b->source) {
        return 0;
    }
    if (a->valid == 0u) {
        return 1;
    }
    return a->level == b->level &&
           a->animals == b->animals &&
           a->objects_used == b->objects_used &&
           a->particles_active == b->particles_active &&
           a->particles_id35 == b->particles_id35 &&
           a->particles_other == b->particles_other &&
           a->particle_ids0 == b->particle_ids0 &&
           a->particle_ids1 == b->particle_ids1 &&
           a->particle_ids2 == b->particle_ids2 &&
           a->particle_ids3 == b->particle_ids3 &&
           a->player_id == b->player_id &&
           a->player_state == b->player_state &&
           a->player_move == b->player_move &&
           a->player_can_move == b->player_can_move &&
           a->level_progress == b->level_progress &&
           a->fade_state == b->fade_state &&
           a->fade_id == b->fade_id &&
           a->fade_step == b->fade_step &&
           a->cam_id == b->cam_id &&
           a->cam_mode == b->cam_mode &&
           a->cam_area == b->cam_area &&
           a->cam_cell == b->cam_cell &&
           a->cam_mask == b->cam_mask &&
           a->xlu_enabled == b->xlu_enabled &&
           a->xlu_dl == b->xlu_dl;
}

int sssv_native_scene_is_gameplay(const SssvSceneSnapshot* s) {
    if (s == NULL || s->valid == 0u ||
        s->source != SSSV_SCENE_SOURCE_OVERLAY2) {
        return 0;
    }
    if (s->overlay_state != 2u) {
        return 0;
    }
    /* overlay_menu0 open (BANK SELECT / zone select / brief/pause) is not
       gameplay; INPUT_MODE_USER==0; no initialisation/transition in flight. */
    if (s->overlay_menu0 != 0u || s->input_mode != 0u ||
        s->initialisation_state != 0u) {
        return 0;
    }
    /* Playable level ID range 1..32 (SMASHING_START==1 .. SECRET_LEVEL==32);
       DMA_INTRO==36, END_CREDITS==35 and 0/33/34 are never gameplay. */
    if (s->level < 1u || s->level > 32u) {
        return 0;
    }
    if (s->level_ready == 0u) {
        return 0;
    }
    if (s->loaded_level != (int32_t)s->level) {
        return 0;
    }
    return 1;
}

int sssv_native_scene_format_presented(const SssvSceneSnapshot* snapshot,
                                       uint32_t task_seq, uint64_t game_frame,
                                       char* out, size_t out_len) {
    char temp[768];
    SssvSceneSnapshot zero;
    const SssvSceneSnapshot* s;
    int written;
    size_t length;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    if (snapshot->valid == 0u) {
        zero = empty_snapshot();
        s = &zero;
    } else {
        s = snapshot;
    }
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_SCENE_PRESENTED frame=%llu seq=%u src=%u state=%u "
        "overlay_state=%u ctrl=%u tcnt=%u pwin=%u pdrawn=%u spin=%u "
        "nidx=%u timer=%u level=%u overlay_id=%u progress=%u input_mode=%u "
        "attract=%u camui=%u menu0=%u init=%u c0426=%u "
        "ready=%u pad=%u g00c=%u g020=%u pending=%u",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)s->source, (unsigned)s->scene_state,
        (unsigned)s->overlay_state, (unsigned)s->controller_connected,
        (unsigned)s->title_counter, (unsigned)s->press_window,
        (unsigned)s->press_drawn, (unsigned)s->logo_spin,
        (unsigned)s->newscaster_index, (unsigned)s->scene_timer,
        (unsigned)s->level, (unsigned)s->overlay_id,
        (unsigned)s->level_progress, (unsigned)s->input_mode,
        (unsigned)s->attract_state, (unsigned)s->camera_ui_state,
        (unsigned)s->overlay_menu0, (unsigned)s->initialisation_state,
        (unsigned)s->c0426, (unsigned)s->start_ready, (unsigned)s->pad,
        (unsigned)s->guard00c, (unsigned)s->guard020,
        (unsigned)s->transition_pending);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

int sssv_native_scene_format_detail_presented(
    const SssvSceneSnapshot* snapshot, uint32_t task_seq, uint64_t game_frame,
    char* out, size_t out_len) {
    char temp[768];
    int written;
    size_t length;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame=%llu seq=%u src=%u "
        "state=%u overlay_state=%u level=%u loaded=%d lready=%u c0426=%u "
        "overlay_id=%u menu0=%u mflow=%u mscreen=%d manim=%d msub=%u "
        "mchoice=%u bank=%u curlev=%d animals=%u pok=%u pid=%d pstate=%u "
        "pmove=%u pcan=%u input_mode=%u init=%u progress=%u",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)snapshot->source, (unsigned)snapshot->scene_state,
        (unsigned)snapshot->overlay_state, (unsigned)snapshot->level,
        (int)snapshot->loaded_level, (unsigned)snapshot->level_ready,
        (unsigned)snapshot->c0426, (unsigned)snapshot->overlay_id,
        (unsigned)snapshot->overlay_menu0, (unsigned)snapshot->menu_flow,
        (int)snapshot->menu_screen, (int)snapshot->menu_anim,
        (unsigned)snapshot->menu_sub, (unsigned)snapshot->menu_choice,
        (unsigned)snapshot->bank, (int)snapshot->cur_level,
        (unsigned)snapshot->animals, (unsigned)snapshot->player_ok,
        (int)snapshot->player_id, (unsigned)snapshot->player_state,
        (unsigned)snapshot->player_move, (unsigned)snapshot->player_can_move,
        (unsigned)snapshot->input_mode,
        (unsigned)snapshot->initialisation_state,
        (unsigned)snapshot->level_progress);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

int sssv_native_scene_format_intro_presented(
    const SssvSceneSnapshot* snapshot, uint32_t task_seq, uint64_t game_frame,
    char* out, size_t out_len) {
    char temp[768];
    int written;
    size_t length;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_INTRO_PRESENTED frame=%llu seq=%u level=%u animals=%u "
        "objects=%u particles=%u pid=%d pstate=%u pmove=%u pcan=%u "
        "progress=%u tick=%u fade=%u fid=%d fstep=%u ftime=%u "
        "camid=%d cmode=%d carea=%d ccell=%d camx=%d camy=%d camz=%d "
        "cmask=%u xlu=%u xludl=%u p35=%u poth=%u "
        "pidm0=%u pidm1=%u pidm2=%u pidm3=%u "
        "p35r=%u p35g=%u p35b=%u p35o=%u p35envbad=%u",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)snapshot->level, (unsigned)snapshot->animals,
        (unsigned)snapshot->objects_used,
        (unsigned)snapshot->particles_active,
        (int)snapshot->player_id, (unsigned)snapshot->player_state,
        (unsigned)snapshot->player_move,
        (unsigned)snapshot->player_can_move,
        (unsigned)snapshot->level_progress,
        (unsigned)snapshot->gameplay_tick,
        (unsigned)snapshot->fade_state, (int)snapshot->fade_id,
        (unsigned)snapshot->fade_step, (unsigned)snapshot->fade_timer,
        (int)snapshot->cam_id, (int)snapshot->cam_mode,
        (int)snapshot->cam_area, (int)snapshot->cam_cell,
        (int)snapshot->cam_x, (int)snapshot->cam_y, (int)snapshot->cam_z,
        (unsigned)snapshot->cam_mask, (unsigned)snapshot->xlu_enabled,
        (unsigned)snapshot->xlu_dl, (unsigned)snapshot->particles_id35,
        (unsigned)snapshot->particles_other, (unsigned)snapshot->particle_ids0,
        (unsigned)snapshot->particle_ids1, (unsigned)snapshot->particle_ids2,
        (unsigned)snapshot->particle_ids3, (unsigned)snapshot->id35_red,
        (unsigned)snapshot->id35_green, (unsigned)snapshot->id35_blue,
        (unsigned)snapshot->id35_other_color,
        (unsigned)snapshot->id35_env_mismatch);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

int sssv_native_scene_format_starfield_presented(
    const SssvSceneSnapshot* snapshot, uint32_t task_seq, uint64_t game_frame,
    char* out, size_t out_len) {
    char temp[768];
    int written;
    size_t length;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_STARFIELD_PRESENTED frame=%llu seq=%u level=%u src=%u "
        "cmask=%u camfull=%u cambg=%d camid=%d cmode=%d cammodeid=%d "
        "camarea=%d ccell=%d careaidx=%d careamode=%d camtable=%u "
        "starinit=%u bgarg=%d dispatch=%u producer=%u cand=%u "
        "depthok=%u ndcok=%u phiok=%u rectok=%u boundok=%u emitted=%u "
        "rdepth=%u rndc=%u rphi=%u rrect=%u rbounds=%u",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)snapshot->level, (unsigned)snapshot->source,
        (unsigned)snapshot->cam_mask, (unsigned)snapshot->cam_mask_full0,
        (int)snapshot->cam_bg_mode, (int)snapshot->cam_id,
        (int)snapshot->cam_mode, (int)snapshot->cam_mode_id,
        (int)snapshot->cam_area, (int)snapshot->cam_cell,
        (int)snapshot->cam_area_index, (int)snapshot->cam_area_mode_id,
        (unsigned)snapshot->cam_table_mask0,
        (unsigned)snapshot->star_init_calls, (int)snapshot->star_bg_mode,
        (unsigned)snapshot->star_dispatch, (unsigned)snapshot->star_producer,
        (unsigned)snapshot->star_candidates,
        (unsigned)snapshot->star_pass_depth,
        (unsigned)snapshot->star_pass_ndc,
        (unsigned)snapshot->star_pass_phi,
        (unsigned)snapshot->star_pass_rect,
        (unsigned)snapshot->star_pass_bounds,
        (unsigned)snapshot->star_emitted,
        (unsigned)snapshot->star_reject_depth,
        (unsigned)snapshot->star_reject_ndc,
        (unsigned)snapshot->star_reject_phi,
        (unsigned)snapshot->star_reject_rect,
        (unsigned)snapshot->star_reject_bounds);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

static int same_starfield_key(const SssvSceneSnapshot* a,
                              const SssvSceneSnapshot* b) {
    if (a->valid != b->valid || a->source != b->source) {
        return 0;
    }
    if (a->valid == 0u) {
        return 1;
    }
    return a->level == b->level &&
           a->cam_mask == b->cam_mask &&
           a->cam_mask_full0 == b->cam_mask_full0 &&
           a->cam_bg_mode == b->cam_bg_mode &&
           a->cam_id == b->cam_id &&
           a->cam_mode == b->cam_mode &&
           a->cam_mode_id == b->cam_mode_id &&
           a->cam_area == b->cam_area &&
           a->cam_cell == b->cam_cell &&
           a->cam_area_index == b->cam_area_index &&
           a->cam_area_mode_id == b->cam_area_mode_id &&
           a->cam_table_mask0 == b->cam_table_mask0 &&
           a->star_init_calls == b->star_init_calls &&
           a->star_bg_mode == b->star_bg_mode &&
           a->star_dispatch == b->star_dispatch &&
           a->star_producer == b->star_producer &&
           a->star_candidates == b->star_candidates &&
           a->star_pass_depth == b->star_pass_depth &&
           a->star_pass_ndc == b->star_pass_ndc &&
           a->star_pass_phi == b->star_pass_phi &&
           a->star_pass_rect == b->star_pass_rect &&
           a->star_pass_bounds == b->star_pass_bounds &&
           a->star_emitted == b->star_emitted &&
           a->star_reject_depth == b->star_reject_depth &&
           a->star_reject_ndc == b->star_reject_ndc &&
           a->star_reject_phi == b->star_reject_phi &&
           a->star_reject_rect == b->star_reject_rect &&
           a->star_reject_bounds == b->star_reject_bounds;
}

int sssv_native_scene_format_gameplay_progress(
    const SssvSceneSnapshot* snapshot, uint32_t task_seq, uint64_t game_frame,
    char* out, size_t out_len) {
    char temp[768];
    int written;
    size_t length;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_GAMEPLAY_PROGRESS frame=%llu seq=%u level=%u loaded=%d "
        "menu0=%u input_mode=%u init=%u lready=%u progress=%u animals=%u "
        "pok=%u pid=%d px=%d py=%d pz=%d phead=%d phealth=%d pmove=%u "
        "pstate=%u pcan=%u pad=%u ga=%u gb=%u glr=%u gdp=%u sx=%d sy=%d "
        "gtick=%u tasks=%u pow=%u",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)snapshot->level, (int)snapshot->loaded_level,
        (unsigned)snapshot->overlay_menu0, (unsigned)snapshot->input_mode,
        (unsigned)snapshot->initialisation_state,
        (unsigned)snapshot->level_ready, (unsigned)snapshot->level_progress,
        (unsigned)snapshot->animals, (unsigned)snapshot->player_ok,
        (int)snapshot->player_id, (int)snapshot->player_x,
        (int)snapshot->player_y, (int)snapshot->player_z,
        (int)snapshot->player_heading, (int)snapshot->player_health,
        (unsigned)snapshot->player_move, (unsigned)snapshot->player_state,
        (unsigned)snapshot->player_can_move, (unsigned)snapshot->pad,
        (unsigned)snapshot->game_a, (unsigned)snapshot->game_b,
        (unsigned)snapshot->game_lr, (unsigned)snapshot->game_dpad,
        (int)snapshot->stick_x, (int)snapshot->stick_y,
        (unsigned)snapshot->gameplay_tick, (unsigned)snapshot->tasks,
        (unsigned)snapshot->powercells);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

int sssv_native_scene_format_terrain_state(
    const SssvSceneSnapshot* snapshot, uint32_t task_seq, uint64_t game_frame,
    char* out, size_t out_len) {
    char temp[768];
    int written;
    size_t length;
    int tile_x;
    int tile_z;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    tile_x = snapshot->player_x >> 6;
    tile_z = snapshot->player_z >> 6;
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_TERRAIN_STATE frame=%llu seq=%u level=%u "
        "px=%d py=%d pz=%d tilex=%d tilez=%d cellx=%d cellz=%d "
        "camid=%d cmode=%d carea=%d ccell=%d camx=%d camy=%d camz=%d "
        "cmask=%u xluen=%u xludl=%u "
        "wtx=%d wtz=%d wtw=%d wtd=%d wmode=%d wframe=%d wblend=%d "
        "wphase=%d wscroll=%d wtick=%d wvis=%u "
        "fogmin=%d fogmax=%d fogr=%d fogg=%d fogb=%d",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)snapshot->level, (int)snapshot->player_x,
        (int)snapshot->player_y, (int)snapshot->player_z, tile_x, tile_z,
        (tile_x - 4) >> 4, (tile_z - 8) >> 4, (int)snapshot->cam_id,
        (int)snapshot->cam_mode, (int)snapshot->cam_area,
        (int)snapshot->cam_cell, (int)snapshot->cam_x, (int)snapshot->cam_y,
        (int)snapshot->cam_z, (unsigned)snapshot->cam_mask,
        (unsigned)snapshot->xlu_enabled, (unsigned)snapshot->xlu_dl,
        (int)snapshot->water_tile_x, (int)snapshot->water_tile_z,
        (int)snapshot->water_tile_w, (int)snapshot->water_tile_d,
        (int)snapshot->water_mode, (int)snapshot->water_frame,
        (int)snapshot->water_blend, (int)snapshot->water_phase,
        (int)snapshot->water_scroll, (int)snapshot->water_tick,
        (unsigned)snapshot->water_visible, (int)snapshot->fog_min,
        (int)snapshot->fog_max, (int)snapshot->fog_r, (int)snapshot->fog_g,
        (int)snapshot->fog_b);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

static int progress_input_changed(const SssvSceneSnapshot* s) {
    const SssvSceneSnapshot* p = &g_last_progress;
    return s->pad != p->pad || s->game_a != p->game_a ||
           s->game_b != p->game_b || s->game_lr != p->game_lr ||
           s->game_dpad != p->game_dpad || s->stick_x != p->stick_x ||
           s->stick_y != p->stick_y;
}

static int progress_state_changed(const SssvSceneSnapshot* s) {
    const SssvSceneSnapshot* p = &g_last_progress;
    return s->player_ok != p->player_ok || s->player_id != p->player_id ||
           s->player_can_move != p->player_can_move ||
           s->player_health != p->player_health ||
           s->player_move != p->player_move ||
           s->player_state != p->player_state ||
           s->tasks != p->tasks || s->powercells != p->powercells ||
           s->animals != p->animals ||
           s->level_progress != p->level_progress;
}

static int progress_input_active(const SssvSceneSnapshot* s) {
    return s->pad != 0u || s->game_a != 0u || s->game_b != 0u ||
           s->game_lr != 0u || s->game_dpad != 0u ||
           s->stick_x != 0 || s->stick_y != 0;
}

static int progress_due(const SssvSceneSnapshot* s, uint64_t game_frame) {
    uint64_t delta;
    if (!sssv_native_scene_is_gameplay(s)) {
        return 0;
    }
    if (g_progress_count >= SSSV_GAMEPLAY_PROGRESS_MAX_LINES) {
        return 0;
    }
    if (!g_have_progress) {
        return 1;
    }
    /* Strictly advancing presented frames only: a repeated/frozen presented
       frame never produces new progress evidence. */
    if (game_frame <= g_last_progress_frame) {
        return 0;
    }
    delta = game_frame - g_last_progress_frame;
    if (progress_input_changed(s) || progress_state_changed(s)) {
        return 1;
    }
    if (progress_input_active(s) &&
        delta >= SSSV_GAMEPLAY_PROGRESS_ACTIVE_INTERVAL) {
        return 1;
    }
    if (delta >= SSSV_GAMEPLAY_PROGRESS_INTERVAL) {
        return 1;
    }
    return 0;
}

int sssv_native_scene_emit_presented(const SssvSceneSnapshot* snapshot,
                                     uint32_t task_seq, uint64_t game_frame) {
    char line[768];
    int emitted = 0;
    if (snapshot == NULL) {
        return 0;
    }
    if (!snapshot_matches_last(snapshot)) {
        /* Format first and only commit edge-trigger state after the line was
           actually emitted, so a format/print failure cannot lose a transition. */
        if (sssv_native_scene_format_presented(snapshot, task_seq, game_frame,
                                               line, sizeof(line))) {
            if (printf("%s\n", line) >= 0) {
                fflush(stdout);
                commit_emitted(snapshot);
                emitted = 1;
            }
        }
    }
    if (snapshot->valid != 0u &&
        snapshot->source == SSSV_SCENE_SOURCE_OVERLAY2 &&
        !detail_matches_last(snapshot)) {
        if (sssv_native_scene_format_detail_presented(
                snapshot, task_seq, game_frame, line, sizeof(line))) {
            if (printf("%s\n", line) >= 0) {
                fflush(stdout);
                commit_detail(snapshot);
                emitted = 1;
            }
        }
    }
    if (snapshot->valid != 0u &&
        snapshot->source == SSSV_SCENE_SOURCE_OVERLAY2 &&
        snapshot->level == 36u) {
        const int intro_due =
            !g_have_intro || !same_intro_key(&g_last_intro, snapshot) ||
            game_frame < g_last_intro_frame ||
            game_frame - g_last_intro_frame >= 30u;
        if (intro_due &&
            sssv_native_scene_format_intro_presented(
                snapshot, task_seq, game_frame, line, sizeof(line))) {
            if (printf("%s\n", line) >= 0) {
                fflush(stdout);
                g_last_intro = *snapshot;
                g_last_intro_frame = game_frame;
                g_have_intro = 1;
                emitted = 1;
            }
        }
    }
    if (progress_due(snapshot, game_frame)) {
        if (sssv_native_scene_format_gameplay_progress(
                snapshot, task_seq, game_frame, line, sizeof(line))) {
            if (printf("%s\n", line) >= 0) {
                fflush(stdout);
                g_last_progress = *snapshot;
                g_last_progress_frame = game_frame;
                g_progress_count++;
                g_have_progress = 1;
                emitted = 1;
            }
        }
        if (sssv_native_scene_format_terrain_state(
                snapshot, task_seq, game_frame, line, sizeof(line))) {
            if (printf("%s\n", line) >= 0) {
                fflush(stdout);
                emitted = 1;
            }
        }
    }
    if (snapshot->valid != 0u &&
        snapshot->source == SSSV_SCENE_SOURCE_OVERLAY2 &&
        snapshot->level >= 1u && snapshot->level <= 32u &&
        snapshot->star_dispatch != 0u &&
        g_starfield_count < SSSV_STARFIELD_PRESENTED_MAX_LINES) {
        const int starfield_due =
            !g_have_starfield || !same_starfield_key(&g_last_starfield, snapshot) ||
            game_frame < g_last_starfield_frame ||
            game_frame - g_last_starfield_frame >= 30u;
        if (starfield_due &&
            sssv_native_scene_format_starfield_presented(
                snapshot, task_seq, game_frame, line, sizeof(line))) {
            if (printf("%s\n", line) >= 0) {
                fflush(stdout);
                g_last_starfield = *snapshot;
                g_last_starfield_frame = game_frame;
                g_starfield_count++;
                g_have_starfield = 1;
                emitted = 1;
            }
        }
    }
    return emitted;
}

void sssv_native_scene_reset_emitter(void) {
    g_last_emitted = empty_snapshot();
    g_have_last = 0;
    g_last_detail = empty_snapshot();
    g_have_detail = 0;
    g_last_intro = empty_snapshot();
    g_last_intro_frame = 0;
    g_have_intro = 0;
    g_last_progress = empty_snapshot();
    g_last_progress_frame = 0;
    g_progress_count = 0;
    g_have_progress = 0;
    g_last_starfield = empty_snapshot();
    g_last_starfield_frame = 0;
    g_starfield_count = 0;
    g_have_starfield = 0;
}
