/*
 * SSSV-NX ImGui startup screens, config menu, controller toggle and settings.
 * Public C surface used by startup orchestration and the controller bridge.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize overlay/menu windows after libultraship window/gui/events/audio
   are ready. Registers/validates CVars and applies persisted settings. */
int sssv_gui_init(void);
void sssv_gui_shutdown(void);

/* Draw and present one GUI-only frame (no game renderer commands). Returns 0
   when the window is still running, 1 when the app requested exit, -1 error. */
int sssv_gui_tick(void);

/* Startup screen state. Progress is drawn by the startup orchestration while
   asset extraction/archive work runs on the main thread. */
void sssv_gui_show_progress(const char* phase, uint32_t completed,
                            uint32_t total, const char* detail);
void sssv_gui_show_no_rom(const char* problem);
void sssv_gui_show_error(const char* problem);
/* Hide startup screens, keep the config menu closed and enable R3 toggling. */
void sssv_gui_begin_gameplay(void);

/* 0 none, 1 rescan/retry, 2 exit requested from the startup screen. */
int sssv_gui_startup_action(void);
void sssv_gui_clear_startup_action(void);

/* Snapshot shown in GAME DATA / ABOUT and diagnostics.  The archive facts are
   distinct: asset_count is the descriptor count, archive_entry_count is the
   total ZIP entry count (assets + manifest.bin + manifest.json), payload_bytes
   is the total extracted payload size and archive_file_size is the actual
   archive file size on disk. */
void sssv_gui_set_game_data(const char* rom_path, const char* rom_sha256,
                            const char* rom_order, const char* archive_path,
                            uint32_t archive_version, uint32_t asset_count,
                            uint32_t archive_entry_count,
                            uint64_t archive_file_size, uint64_t payload_bytes,
                            int archive_valid, int rebuilt, int recovered_backup);

/* Called by controller input pump on a physical R3 rising edge. Returns the
   new menu visibility (0 hidden, 1 visible). Ignored during startup screens or
   before gameplay starts. When the menu is visible, R3 closes it predictably
   and safely cancels any pending confirmation modal without accepting it. */
int sssv_gui_request_toggle(void);
int sssv_gui_menu_visible(void);
int sssv_gui_gameplay_active(void);
int sssv_gui_game_input_allowed(void);

/* Re-apply persisted audio volumes to the native AL mixer (called after the
   game audio runtime reset). */
void sssv_gui_apply_audio_settings(void);

/* Returns 1 if the "rebuild archive next startup" CVar was scheduled, and
   clears it (saving once) when requested. */
int sssv_gui_take_rebuild_request(int clear_after_read);

#ifdef __cplusplus
}
#endif
