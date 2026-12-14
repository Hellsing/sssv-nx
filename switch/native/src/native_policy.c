#include "native_policy.h"

/* Baseline extracted from the pre-session-14 implementation; kept temporarily
   so the new policy test fails at runtime for the intended defects. */
int sssv_copy_bounded_path(char* dst, size_t dst_size, const char* src) {
    if (dst == NULL || dst_size == 0) {
        return 0;
    }
    if (src == NULL || src[0] == '\0') {
        return 0;
    }
    size_t i = 0;
    for (; src[i] != '\0' && i + 1 < dst_size; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
    return 0;
}

int sssv_map_n64_priority(int priority) {
    if (priority < 0) {
        priority = 0;
    } else if (priority > 255) {
        priority = 255;
    }
    return 0x2C + ((255 - priority) * (0x3F - 0x2C)) / 256;
}
