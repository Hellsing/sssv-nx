/* Launch argument classification for the native route.
 *
 * Normal interactive execution is selected by the absence of an explicit
 * bounded-test duration. A bounded test invocation must provide a valid
 * positive --seconds value; malformed, duplicate, conflicting or unknown
 * arguments fail closed instead of silently becoming a normal run or falling
 * back to a default timeout.
 */
#pragma once

#include <stddef.h>

#include "save_id_policy.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_LAUNCH_RUN_ID_MAX 64
#define SSSV_LAUNCH_PATH_MAX 255
#define SSSV_LAUNCH_SAVE_ID_MAX SSSV_SAVE_ID_MAX
#define SSSV_LAUNCH_SECONDS_MAX 3600
#define SSSV_LAUNCH_STALL_MIN 2
#define SSSV_LAUNCH_STALL_MAX 3600
#define SSSV_LAUNCH_STALL_DEFAULT 20

typedef enum {
    SSSV_LAUNCH_NORMAL = 0,  /* run until user/platform exit or fatal failure */
    SSSV_LAUNCH_BOUNDED = 1, /* explicit --seconds test window + stall watchdog */
    SSSV_LAUNCH_INVALID = 2, /* rejected argument list; caller must fail closed */
} SssvLaunchMode;

typedef struct SssvLaunchConfig {
    SssvLaunchMode mode;
    int seconds;               /* bounded only: 1..3600 */
    int stall_seconds;         /* bounded only: 2..3600 (default 20) */
    int platform_checkpoint;   /* --platform-checkpoint */
    int has_run_id;
    char run_id[SSSV_LAUNCH_RUN_ID_MAX + 1];
    int has_save_id;           /* --save-id=m04-<id> isolated disposable save selector */
    char save_id[SSSV_LAUNCH_SAVE_ID_MAX + 1];
    const char* rom_path;      /* NULL: compiled-in default; otherwise borrowed argv pointer */
    const char* asset_dir;     /* NULL: compiled-in default; otherwise borrowed argv pointer */
    char error[64];            /* stable failure token; empty on success */
} SssvLaunchConfig;

void sssv_launch_config_defaults(SssvLaunchConfig* config);

/* Returns 0 on success and -1 on any malformed/duplicate/conflicting argument.
 * On failure config->mode is SSSV_LAUNCH_INVALID and config->error names the
 * failure. argc/argv describe the main() arguments (argv[0] is not parsed). */
int sssv_parse_launch_config(int argc, char** argv, SssvLaunchConfig* config);

/* Same accepted alphabet as the HIL run-id validator:
 * [A-Za-z0-9_-][A-Za-z0-9._-]{0,63}. */
int sssv_launch_run_id_valid(const char* run_id);

/* Strict isolated-save identifier: m04-[A-Za-z0-9][A-Za-z0-9._-]{0,31},
 * no trailing dot and no "..". Mirrors the HIL grammar. */
int sssv_launch_save_id_valid(const char* save_id);

#ifdef __cplusplus
}
#endif
