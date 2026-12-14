/* Platform-independent native policy helpers (M04A). */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Copy a non-empty path into dst only when the complete string and its
 * terminator fit. Returns 0 on success, -1 on NULL/empty input or insufficient
 * capacity. dst is left unchanged on failure; the path is never truncated. */
int sssv_copy_bounded_path(char* dst, size_t dst_size, const char* src);

/* nx-hbloader's NPDM priority mask permits Horizon priorities 0x1C..0x3B
 * (lower numeric value = higher scheduling priority). */
#define SSSVNX_HORIZON_PRIORITY_MIN 0x1C
#define SSSVNX_HORIZON_PRIORITY_MAX 0x3B

/* Map N64 OSPriority (0 idle .. 255 most important; larger = more important)
 * into the permitted Horizon range. Returns a value in
 * [SSSVNX_HORIZON_PRIORITY_MIN, SSSVNX_HORIZON_PRIORITY_MAX] with p=0 at the
 * lowest scheduling priority (0x3B) and p=255 at the highest (0x1C). */
int sssv_map_n64_priority(int priority);

#ifdef __cplusplus
}
#endif
