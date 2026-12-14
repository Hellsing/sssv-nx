#include "native_args.h"

#include <stddef.h>

int sssv_parse_bounded_seconds(const char* value, int fallback) {
    if (value == NULL || value[0] == '\0') {
        return fallback;
    }
    unsigned long parsed = 0;
    for (size_t i = 0; value[i] != '\0'; ++i) {
        const char c = value[i];
        if (c < '0' || c > '9') {
            return fallback;
        }
        parsed = parsed * 10u + (unsigned long)(c - '0');
        if (parsed > 3600ul) {
            return fallback;
        }
    }
    return (int)parsed;
}
