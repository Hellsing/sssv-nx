#include "native_args.h"

#include <stddef.h>
#include <string.h>

static void clear_config(SssvLaunchConfig* config) {
    if (config == NULL) {
        return;
    }
    memset(config, 0, sizeof(*config));
    config->mode = SSSV_LAUNCH_NORMAL;
    config->error[0] = '\0';
}

static int fail_config(SssvLaunchConfig* config, const char* error) {
    /* A rejected launch must not carry any partially parsed identity, path,
       timing or checkpoint field into the caller's fail-closed path. */
    clear_config(config);
    config->mode = SSSV_LAUNCH_INVALID;
    config->error[0] = '\0';
    if (error != NULL) {
        size_t n = 0;
        while (error[n] != '\0' && n + 1 < sizeof(config->error)) {
            config->error[n] = error[n];
            ++n;
        }
        config->error[n] = '\0';
    }
    return -1;
}

void sssv_launch_config_defaults(SssvLaunchConfig* config) {
    clear_config(config);
}

int sssv_launch_run_id_valid(const char* run_id) {
    if (run_id == NULL || run_id[0] == '\0') {
        return 0;
    }
    size_t len = 0;
    while (run_id[len] != '\0') {
        if (len >= SSSV_LAUNCH_RUN_ID_MAX) {
            return 0;
        }
        const char c = run_id[len];
        const int alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                          (c >= '0' && c <= '9');
        const int first_ok = alpha || c == '_' || c == '-';
        const int rest_ok = alpha || c == '_' || c == '-' || c == '.';
        if (len == 0 ? !first_ok : !rest_ok) {
            return 0;
        }
        ++len;
    }
    return len >= 1 && len <= SSSV_LAUNCH_RUN_ID_MAX;
}

int sssv_launch_save_id_valid(const char* save_id) {
    return sssv_save_id_valid(save_id);
}

static int parse_decimal(const char* value, int min_value, int max_value, int* out) {
    if (value == NULL || value[0] == '\0' || out == NULL) {
        return -1;
    }
    unsigned long parsed = 0;
    for (size_t i = 0; value[i] != '\0'; ++i) {
        const char c = value[i];
        if (c < '0' || c > '9') {
            return -1;
        }
        parsed = parsed * 10u + (unsigned long)(c - '0');
        if (parsed > (unsigned long)max_value) {
            return -1;
        }
    }
    if ((int)parsed < min_value || (int)parsed > max_value) {
        return -1;
    }
    *out = (int)parsed;
    return 0;
}

static int valid_path_value(const char* value) {
    if (value == NULL || value[0] == '\0') {
        return 0;
    }
    if (strncmp(value, "sdmc:/", 6) != 0) {
        return 0;
    }
    size_t len = 0;
    while (value[len] != '\0') {
        if (len >= SSSV_LAUNCH_PATH_MAX) {
            return 0;
        }
        const unsigned char c = (unsigned char)value[len];
        if (c < 0x20 || c == 0x7F || c == '\\') {
            return 0;
        }
        ++len;
    }
    if (len <= 6) {
        return 0;
    }
    const char* p = value + 6;
    while (*p != '\0') {
        const char* start = p;
        while (*p != '\0' && *p != '/') {
            ++p;
        }
        const size_t seg = (size_t)(p - start);
        if (seg == 0 || (seg == 1 && start[0] == '.') ||
            (seg == 2 && start[0] == '.' && start[1] == '.')) {
            return 0;
        }
        if (*p == '/') {
            ++p;
        }
    }
    return 1;
}

static int has_prefix(const char* text, const char* prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

int sssv_parse_launch_config(int argc, char** argv, SssvLaunchConfig* config) {
    if (config == NULL) {
        return -1;
    }
    clear_config(config);
    if (argc > 1 && argv == NULL) {
        return fail_config(config, "invalid-argv");
    }

    int has_seconds = 0;
    int has_stall = 0;
    int has_rom = 0;
    int has_assets = 0;
    int has_platform = 0;
    int parsed_seconds = 0;
    int parsed_stall = 0;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (arg == NULL || arg[0] == '\0') {
            return fail_config(config, "empty-argument");
        }

        if (has_prefix(arg, "--seconds")) {
            if (!has_prefix(arg, "--seconds=")) {
                return fail_config(config, "invalid-seconds");
            }
            if (has_seconds) {
                return fail_config(config, "duplicate-seconds");
            }
            if (parse_decimal(arg + 10, 1, SSSV_LAUNCH_SECONDS_MAX, &parsed_seconds) != 0) {
                return fail_config(config, "invalid-seconds");
            }
            has_seconds = 1;
        } else if (has_prefix(arg, "--stall-seconds")) {
            if (!has_prefix(arg, "--stall-seconds=")) {
                return fail_config(config, "invalid-stall-seconds");
            }
            if (has_stall) {
                return fail_config(config, "duplicate-stall-seconds");
            }
            if (parse_decimal(arg + 16, SSSV_LAUNCH_STALL_MIN, SSSV_LAUNCH_STALL_MAX,
                              &parsed_stall) != 0) {
                return fail_config(config, "invalid-stall-seconds");
            }
            has_stall = 1;
        } else if (has_prefix(arg, "--run-id")) {
            if (!has_prefix(arg, "--run-id=")) {
                return fail_config(config, "invalid-run-id");
            }
            if (config->has_run_id) {
                return fail_config(config, "duplicate-run-id");
            }
            const char* value = arg + 9;
            if (!sssv_launch_run_id_valid(value)) {
                return fail_config(config, "invalid-run-id");
            }
            size_t n = 0;
            while (value[n] != '\0') {
                config->run_id[n] = value[n];
                ++n;
            }
            config->run_id[n] = '\0';
            config->has_run_id = 1;
        } else if (has_prefix(arg, "--save-id")) {
            if (!has_prefix(arg, "--save-id=")) {
                return fail_config(config, "invalid-save-id");
            }
            if (config->has_save_id) {
                return fail_config(config, "duplicate-save-id");
            }
            const char* value = arg + 10;
            if (!sssv_save_id_valid(value)) {
                return fail_config(config, "invalid-save-id");
            }
            size_t n = 0;
            while (value[n] != '\0') {
                config->save_id[n] = value[n];
                ++n;
            }
            config->save_id[n] = '\0';
            config->has_save_id = 1;
        } else if (has_prefix(arg, "--rom")) {
            if (!has_prefix(arg, "--rom=")) {
                return fail_config(config, "invalid-rom");
            }
            if (has_rom) {
                return fail_config(config, "duplicate-rom");
            }
            const char* value = arg + 6;
            if (!valid_path_value(value)) {
                return fail_config(config, "invalid-rom");
            }
            config->rom_path = value;
            has_rom = 1;
        } else if (has_prefix(arg, "--assets")) {
            if (!has_prefix(arg, "--assets=")) {
                return fail_config(config, "invalid-assets");
            }
            if (has_assets) {
                return fail_config(config, "duplicate-assets");
            }
            const char* value = arg + 9;
            if (!valid_path_value(value)) {
                return fail_config(config, "invalid-assets");
            }
            config->asset_dir = value;
            has_assets = 1;
        } else if (strcmp(arg, "--platform-checkpoint") == 0) {
            if (has_platform) {
                return fail_config(config, "duplicate-platform-checkpoint");
            }
            config->platform_checkpoint = 1;
            has_platform = 1;
        } else {
            return fail_config(config, "unknown-argument");
        }
    }

    if (has_stall && !has_seconds) {
        return fail_config(config, "stall-without-seconds");
    }
    if (has_seconds) {
        config->mode = SSSV_LAUNCH_BOUNDED;
        config->seconds = parsed_seconds;
        config->stall_seconds =
            has_stall ? parsed_stall : SSSV_LAUNCH_STALL_DEFAULT;
    } else {
        config->mode = SSSV_LAUNCH_NORMAL;
        config->seconds = 0;
        config->stall_seconds = 0;
    }
    return 0;
}
