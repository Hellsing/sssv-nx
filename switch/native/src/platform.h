#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SssvNativeBootOptions {
    const char* route;
    const char* build_id;
    const char* sssv_pin;
    const char* lus_pin;
    const char* rom_path;
    const char* asset_dir;
    int seconds;
} SssvNativeBootOptions;

int sssv_native_platform_init(const SssvNativeBootOptions* options);
void sssv_native_platform_log(const char* fmt, const char* arg);
void sssv_native_platform_shutdown(void);
void sssv_native_request_exit(void);

/* Polls the documented Minus+ZR hold shortcut on the main thread. Returns 1
   once after 20 consecutive polls and remains latched until shutdown. */
int sssv_native_platform_poll_user_exit(void);

/* Returns 1 while the Minus+ZR exit combo is currently held (or already
   latched), so the input bridge can keep the chord gameplay-neutral. */
int sssv_native_platform_exit_combo_held(void);

/* Implemented in lus_platform.cpp when SSSVNX_WITH_LIBULTRASHIP is defined. */
int sssv_native_lus_init(void);
void sssv_native_lus_shutdown(void);

#if defined(SSSVNX_WITH_LIBULTRASHIP)
/* Returns 1 while the SDK window is still running. SDL's Switch backend owns
   applet message pumping; the SDK applet hook and SDL_QUIT update this state.
   Project code must not call appletMainLoop() a second time. */
int sssv_native_lus_running(void);
#endif

/* Implemented in libultra_compat.c. Closes libnx thread handles only for
   threads that signalled completion within a bounded wait. */
void sssv_native_threads_shutdown(void);

/* Stop the scheduler retrace/worker threads before the renderer is destroyed. */
void sssv_native_scheduler_shutdown(void);

/* Shared first-failure record (run_state.c). */
int sssv_run_state_fail(const char* reason);
int sssv_run_state_failed(void);

/* Implemented in libultra_native_extra.c; diagnostic counter only. */
uint32_t sssv_native_dma_failures(void);

/* Set when the scheduler worker had no graphics hook and retired a task
   without producing a frame. A native PASS is invalid while this is set. */
int sssv_native_scheduler_failed(void);

/* Weak hook implemented by the game glue once the address model and data
   pipeline are wired (N04). The bring-up image has no definition. */
int sssv_native_game_boot(void);
int sssv_native_game_run_frame(void);

#ifdef __cplusplus
}
#endif
