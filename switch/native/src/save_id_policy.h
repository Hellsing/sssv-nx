/*
 * Shared strict save-isolation identifier policy (N07/session 43).
 *
 * An isolated disposable save lives under
 * /switch/sssv-game/saves/<id>/default.sav. The identifier must start with
 * the approved m04- prefix (the HIL policy permits only saves/m04-* and
 * saves/save-diag-* folders) and stays a single bounded path component.
 * Header-only so the launch parser, the portable EEPROM store and host tests
 * all evaluate the exact same predicate.
 */
#pragma once

#include <stddef.h>

#define SSSV_SAVE_ID_PREFIX "m04-"
#define SSSV_SAVE_ID_PREFIX_LEN 4u
#define SSSV_SAVE_ID_MAX 36u /* 4-char prefix + 32-char suffix */

static inline int sssv_save_id_valid(const char* id) {
    size_t len = 0;
    size_t i;
    if (id == NULL) {
        return 0;
    }
    while (id[len] != '\0') {
        if (len >= SSSV_SAVE_ID_MAX) {
            return 0;
        }
        ++len;
    }
    /* 5..36 bytes: prefix plus at least one suffix character. */
    if (len < SSSV_SAVE_ID_PREFIX_LEN + 1u || len > SSSV_SAVE_ID_MAX) {
        return 0;
    }
    for (i = 0; i < SSSV_SAVE_ID_PREFIX_LEN; ++i) {
        if (id[i] != SSSV_SAVE_ID_PREFIX[i]) {
            return 0;
        }
    }
    for (i = SSSV_SAVE_ID_PREFIX_LEN; i < len; ++i) {
        const char c = id[i];
        const int alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const int digit = (c >= '0' && c <= '9');
        const int first = (i == SSSV_SAVE_ID_PREFIX_LEN);
        if (first) {
            if (!(alpha || digit)) {
                return 0;
            }
            continue;
        }
        if (!(alpha || digit || c == '.' || c == '_' || c == '-')) {
            return 0;
        }
        /* Reject FAT alias/traversal-shaped names: trailing dot or '..'. */
        if (c == '.' && i + 1u == len) {
            return 0;
        }
        if (c == '.' && id[i - 1u] == '.') {
            return 0;
        }
    }
    return 1;
}
