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

/* Implemented in lus_platform.cpp when SSSVNX_WITH_LIBULTRASHIP is defined. */
int sssv_native_lus_init(void);
void sssv_native_lus_shutdown(void);

/* Implemented in libultra_compat.c. Closes libnx thread handles only for
   threads that signalled completion within a bounded wait. */
void sssv_native_threads_shutdown(void);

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
