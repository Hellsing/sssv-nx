#include "native_policy.h"

int sssv_copy_bounded_path(char* dst, size_t dst_size, const char* src) {
    if (dst == NULL || dst_size == 0 || src == NULL || src[0] == '\0') {
        return -1;
    }
    size_t len = 0;
    while (src[len] != '\0') {
        if (len + 1 >= dst_size) {
            return -1;
        }
        ++len;
    }
    for (size_t i = 0; i <= len; ++i) {
        dst[i] = src[i];
    }
    return 0;
}

int sssv_map_n64_priority(int priority) {
    if (priority < 0) {
        priority = 0;
    } else if (priority > 255) {
        priority = 255;
    }
    const int span = SSSVNX_HORIZON_PRIORITY_MAX - SSSVNX_HORIZON_PRIORITY_MIN;
    /* Ceiling division keeps every p>0 strictly more important (numerically
       lower) than idle p=0 and preserves the game's 8/10/20 ordering. */
    const int offset = (priority * span + 254) / 255;
    return SSSVNX_HORIZON_PRIORITY_MAX - offset;
}
