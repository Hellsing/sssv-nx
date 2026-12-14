#include "control_core.h"

#include <string.h>

static int parse_hold_ms(const char* text, unsigned* out) {
    if (text == NULL || text[0] == '\0' || out == NULL) {
        return 0;
    }
    unsigned value = 0;
    for (size_t i = 0; text[i] != '\0'; ++i) {
        const char c = text[i];
        if (c < '0' || c > '9') {
            return 0;
        }
        value = value * 10u + (unsigned)(c - '0');
        if (value > SSSV_CONTROL_HOLD_MS_MAX) {
            return 0;
        }
    }
    *out = value;
    return 1;
}

int sssv_control_run_id_valid(const char* value) {
    if (value == NULL || value[0] == '\0') {
        return 0;
    }
    const char first = value[0];
    const int first_ok = (first >= 'A' && first <= 'Z') ||
                         (first >= 'a' && first <= 'z') ||
                         (first >= '0' && first <= '9') ||
                         first == '_' || first == '-';
    if (!first_ok) {
        return 0;
    }
    size_t length = 1;
    for (size_t i = 1; value[i] != '\0'; ++i) {
        if (length >= SSSV_CONTROL_RUN_ID_MAX) {
            return 0;
        }
        const char c = value[i];
        const int ok = (c >= 'A' && c <= 'Z') ||
                       (c >= 'a' && c <= 'z') ||
                       (c >= '0' && c <= '9') ||
                       c == '.' || c == '_' || c == '-';
        if (!ok) {
            return 0;
        }
        ++length;
    }
    return 1;
}

int sssv_control_parse_args(int argc, char** argv, char* out_run_id,
                            size_t capacity, unsigned* out_hold_ms) {
    if (out_hold_ms != NULL) {
        *out_hold_ms = SSSV_CONTROL_HOLD_MS_DEFAULT;
    }
    if (out_run_id != NULL && capacity > 0) {
        out_run_id[0] = '\0';
    }
    if (argc <= 0 || argv == NULL || out_run_id == NULL || capacity == 0 ||
        out_hold_ms == NULL) {
        return SSSV_CONTROL_ARGS_MISSING_RUN_ID;
    }

    int found_run_id = 0;
    unsigned hold = SSSV_CONTROL_HOLD_MS_DEFAULT;
    int hold_seen = 0;
    int result = SSSV_CONTROL_ARGS_MISSING_RUN_ID;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (arg == NULL) {
            continue;
        }
        if (strncmp(arg, "--run-id=", 9) == 0) {
            if (found_run_id) {
                result = SSSV_CONTROL_ARGS_DUPLICATE_RUN_ID;
                break;
            }
            found_run_id = 1;
            const char* value = arg + 9;
            if (!sssv_control_run_id_valid(value)) {
                result = SSSV_CONTROL_ARGS_INVALID_RUN_ID;
                break;
            }
            const size_t length = strlen(value);
            if (length + 1u > capacity) {
                result = SSSV_CONTROL_ARGS_INVALID_RUN_ID;
                break;
            }
            memcpy(out_run_id, value, length + 1u);
            result = SSSV_CONTROL_ARGS_OK;
        } else if (strcmp(arg, "--run-id") == 0) {
            result = SSSV_CONTROL_ARGS_INVALID_RUN_ID;
            found_run_id = 1;
            break;
        } else if (strncmp(arg, "--hold-ms=", 10) == 0) {
            unsigned parsed = 0;
            if (hold_seen || !parse_hold_ms(arg + 10, &parsed)) {
                result = SSSV_CONTROL_ARGS_INVALID_HOLD;
                break;
            }
            hold_seen = 1;
            hold = parsed;
        }
    }

    if (result == SSSV_CONTROL_ARGS_OK) {
        *out_hold_ms = hold;
    } else if (capacity > 0) {
        out_run_id[0] = '\0';
    }
    return result;
}

const char* sssv_control_args_reason(int code) {
    switch (code) {
        case SSSV_CONTROL_ARGS_OK:
            return "none";
        case SSSV_CONTROL_ARGS_MISSING_RUN_ID:
            return "missing_run_id";
        case SSSV_CONTROL_ARGS_INVALID_RUN_ID:
            return "invalid_run_id";
        case SSSV_CONTROL_ARGS_INVALID_HOLD:
            return "invalid_hold_ms";
        case SSSV_CONTROL_ARGS_DUPLICATE_RUN_ID:
            return "duplicate_run_id";
        default:
            return "unknown";
    }
}

int sssv_control_selftest_ok(int args_code, int applet_type) {
    return args_code == SSSV_CONTROL_ARGS_OK && applet_type >= 0;
}

void sssv_control_resources_init(SssvControlResources* resources) {
    if (resources == NULL) {
        return;
    }
    memset(resources, 0, sizeof(*resources));
    resources->nxlink_fd = -1;
}

int sssv_control_resource_note_auto_sleep(SssvControlResources* resources, int rc) {
    if (resources == NULL) {
        return 0;
    }
    if (rc == 0) {
        resources->auto_sleep_owned = 1;
        return 1;
    }
    return 0;
}

int sssv_control_resource_note_socket(SssvControlResources* resources, int rc) {
    if (resources == NULL) {
        return 0;
    }
    if (rc == 0) {
        resources->socket_owned = 1;
        return 1;
    }
    return 0;
}

int sssv_control_resource_note_nxlink(SssvControlResources* resources, int fd, int err) {
    if (resources == NULL) {
        return 0;
    }
    resources->nxlink_attempts += 1;
    if (fd >= 0) {
        if (!resources->nxlink_owned) {
            resources->nxlink_owned = 1;
            resources->nxlink_fd = fd;
            resources->nxlink_errno = 0;
        }
        return 1;
    }
    resources->nxlink_errno = err;
    return 0;
}

int sssv_control_resource_take_close_fd(SssvControlResources* resources) {
    if (resources == NULL || !resources->nxlink_owned) {
        return -1;
    }
    const int fd = resources->nxlink_fd;
    resources->nxlink_owned = 0;
    resources->nxlink_fd = -1;
    return fd;
}

int sssv_control_resource_take_socket_exit(SssvControlResources* resources) {
    if (resources == NULL || !resources->socket_owned) {
        return 0;
    }
    resources->socket_owned = 0;
    return 1;
}

int sssv_control_resource_take_auto_sleep_restore(SssvControlResources* resources) {
    if (resources == NULL || !resources->auto_sleep_owned) {
        return 0;
    }
    resources->auto_sleep_owned = 0;
    return 1;
}
