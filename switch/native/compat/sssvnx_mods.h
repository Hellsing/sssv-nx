/*
 * Optional player-facing enhancements shared between the R3 settings menu,
 * the native host boundary and the staged game sources.
 *
 * The GUI owns the user CVars on the main thread and publishes one validated
 * snapshot. Guest threads only read the snapshot atomically; they never touch
 * ImGui, config files or the SD card. Enhanced Mods defaults are enabled for
 * fresh/missing/reset/invalid configuration; explicit valid saved values are
 * preserved. Fast forward still starts inactive at 1x until its shortcut is
 * pressed.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Title screen buttons choices (sssv.mods.titleScreenButtons). */
#define SSSV_MODS_TITLE_PLUS_ONLY 0u
#define SSSV_MODS_TITLE_PLUS_A_B 1u

/* Skip startup sequences choices (sssv.mods.skipStartup). */
#define SSSV_MODS_SKIP_ORIGINAL 0u
#define SSSV_MODS_SKIP_PLUS 1u
#define SSSV_MODS_SKIP_PLUS_A 2u

/* Animal detail distance choices (sssv.mods.animalDetail). */
#define SSSV_MODS_DETAIL_ORIGINAL 0u
#define SSSV_MODS_DETAIL_EXTENDED 1u

/* Fast forward rate choices (sssv.mods.fastForward). */
#define SSSV_MODS_FF_OFF 0u
#define SSSV_MODS_FF_2X 2u
#define SSSV_MODS_FF_4X 4u

/* Fast forward activation mode (sssv.mods.fastForwardMode). */
#define SSSV_MODS_FF_MODE_HELD 0u
#define SSSV_MODS_FF_MODE_TOGGLE 1u

/* Fast forward controller shortcut (sssv.mods.fastForwardBinding). */
#define SSSV_MODS_FF_BIND_NONE 0u
#define SSSV_MODS_FF_BIND_MINUS 1u

/* Optional HD texture category switches. Off preserves stock rendering. */
#define SSSV_MODS_HD_OFF 0u
#define SSSV_MODS_HD_ON 1u

/* Shared fresh/missing/reset/invalid defaults. Explicit valid saved config
   values are still preserved by the menu and snapshot validation. */
#define SSSV_MODS_DEFAULT_TITLE_BUTTONS SSSV_MODS_TITLE_PLUS_A_B
#define SSSV_MODS_DEFAULT_SKIP_STARTUP SSSV_MODS_SKIP_PLUS_A
#define SSSV_MODS_DEFAULT_ANIMAL_DETAIL SSSV_MODS_DETAIL_EXTENDED
#define SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE 1 /* UI choice 1 = 2x */
#define SSSV_MODS_DEFAULT_FAST_FORWARD_RATE SSSV_MODS_FF_2X
#define SSSV_MODS_DEFAULT_FAST_FORWARD_MODE SSSV_MODS_FF_MODE_TOGGLE
#define SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING SSSV_MODS_FF_BIND_MINUS
#define SSSV_MODS_DEFAULT_HD SSSV_MODS_HD_ON

typedef struct SssvModsSnapshot {
    uint8_t title_buttons;        /* SSSV_MODS_TITLE_* */
    uint8_t startup_skip;         /* SSSV_MODS_SKIP_* */
    uint8_t skip_cutscene;        /* reserved, kept 0 until verified */
    uint8_t animal_detail;        /* SSSV_MODS_DETAIL_* */
    uint8_t fast_forward_rate;    /* SSSV_MODS_FF_* */
    uint8_t fast_forward_mode;    /* SSSV_MODS_FF_MODE_* */
    uint8_t fast_forward_binding; /* SSSV_MODS_FF_BIND_* */
    uint8_t hd_world;             /* SSSV_MODS_HD_* */
    uint8_t hd_interface;         /* SSSV_MODS_HD_*: HUD + menu + title */
    uint8_t hd_text;              /* SSSV_MODS_HD_*: HD glyph atlas */
} SssvModsSnapshot;

/* Main-thread publication of the validated GUI snapshot. Out-of-range values
   are clamped to safe defaults; the call is lock-free and safe before the
   game threads start. */
void sssv_native_mods_set_snapshot(const SssvModsSnapshot* snapshot);
void sssv_native_mods_get_snapshot(SssvModsSnapshot* out);

/* Fast-forward runtime (main-thread state machine). */
void sssv_native_mods_fast_forward_input(int shortcut_held, int cancel_condition);
void sssv_native_mods_fast_forward_reset(void);
int sssv_native_mods_fast_forward_active(void);
int sssv_native_mods_fast_forward_speed(void); /* 1 when inactive/off */

/* Intro/title input policy used by the staged overlay-1 title code.
   physical_buttons uses the game's N64 button bits. out_skip_bypass is nonzero
   only when an enhanced startup skip may bypass the fresh-save guard without
   writing EEPROM. */
void sssv_native_mods_intro_input(uint32_t physical_buttons,
                                  uint32_t scene_state,
                                  uint32_t hold_guard,
                                  uint32_t timer,
                                  uint32_t popin_active,
                                  uint32_t logo_guard,
                                  uint32_t title_counter,
                                  uint32_t eeprom_fresh,
                                  uint32_t* out_buttons,
                                  uint32_t* out_skip_bypass);

/* Held-button consumption latch: a mapped A/B press that triggered a title or
   startup transition is suppressed until the physical button is released so it
   cannot choose a file, skip a second stage or leak through the R3 menu. */
void sssv_native_mods_consume_buttons(uint32_t port, uint32_t button_mask);
uint32_t sssv_native_mods_filter_buttons(uint32_t port, uint32_t physical_buttons);
void sssv_native_mods_reset_consumed(void);

/* Animal detail threshold helper used by staged visibility.c. The original
   value is returned unless Extended is selected; under high matrix-pool use
   it falls back to the original value to protect the 250-matrix pool. */
uint32_t sssv_native_mods_lod_threshold(uint32_t original_fov,
                                        uint32_t used_matrices);

#ifdef __cplusplus
}
#endif
