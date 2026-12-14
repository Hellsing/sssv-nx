/*
 * Portable control-artifact helpers (M04A N08 / session 12 C0).
 *
 * No libnx or game dependency: the host test and the Switch main() share this
 * argument validation, bounded-workload parsing and resource-ownership logic.
 */
#ifndef SSSV_CONTROL_CORE_H
#define SSSV_CONTROL_CORE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_CONTROL_RUN_ID_MAX 64u
#define SSSV_CONTROL_HOLD_MS_DEFAULT 400u
#define SSSV_CONTROL_HOLD_MS_MAX 2000u
#define SSSV_CONTROL_NXLINK_MAX_ATTEMPTS 5

enum {
    SSSV_CONTROL_ARGS_OK = 0,
    SSSV_CONTROL_ARGS_MISSING_RUN_ID = 1,
    SSSV_CONTROL_ARGS_INVALID_RUN_ID = 2,
    SSSV_CONTROL_ARGS_INVALID_HOLD = 3,
    SSSV_CONTROL_ARGS_DUPLICATE_RUN_ID = 4,
};

typedef struct {
    int socket_owned;
    int auto_sleep_owned;
    int nxlink_owned;
    int nxlink_fd;
    int nxlink_errno;
    int nxlink_attempts;
} SssvControlResources;

int sssv_control_run_id_valid(const char* value);
int sssv_control_parse_args(int argc, char** argv, char* out_run_id,
                            size_t capacity, unsigned* out_hold_ms);
const char* sssv_control_args_reason(int code);
int sssv_control_selftest_ok(int args_code, int applet_type);

void sssv_control_resources_init(SssvControlResources* resources);
int sssv_control_resource_note_auto_sleep(SssvControlResources* resources, int rc);
int sssv_control_resource_note_socket(SssvControlResources* resources, int rc);
int sssv_control_resource_note_nxlink(SssvControlResources* resources, int fd, int err);
int sssv_control_resource_take_close_fd(SssvControlResources* resources);
int sssv_control_resource_take_socket_exit(SssvControlResources* resources);
int sssv_control_resource_take_auto_sleep_restore(SssvControlResources* resources);

#ifdef __cplusplus
}
#endif

#endif
