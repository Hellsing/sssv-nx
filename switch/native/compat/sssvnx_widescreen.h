/*
 * Generic widescreen presentation visibility helpers.
 *
 * The CPU visibility/projection code in the staged game works in N64 U10.2
 * screen coordinates. Fast3D maps those through the active viewport and the
 * SDK horizontal aspect factor (AdjXForAspectRatio), while RDP scissors are
 * scaled from the native 320-wide canvas. This module derives the actually
 * visible horizontal bounds from a snapshot of the real SDK viewport,
 * scissor and output aspect instead of assuming 4:3 or a fixed window size.
 *
 * Bounded cinematic scenes (non-interactive levels) keep the authored original
 * 320x240 framing: the game uses the full 320-wide canvas and Fast3D compresses
 * the RDP scissor through the same aspect transform as 2D/3D, so a finite
 * original-framed set fills its active scissor without scene-specific fills.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_WIDESCREEN_MODE_DEFAULT 0u
#define SSSV_WIDESCREEN_MODE_GAMEPLAY 1u
#define SSSV_WIDESCREEN_MODE_BOUNDED_ORIGINAL 2u

typedef struct SssvWidescreenSurface {
    int32_t valid;
    float viewport_center_x;
    float viewport_width;
    float scissor_left_x;
    float scissor_right_x;
    float output_width;
    float output_height;
    float adj_x;
} SssvWidescreenSurface;

/* Interactive gameplay levels are 1..32. Everything else (menus/no level,
 * credits, DMA intro) is a bounded, non-interactive original-framing scene. */
static inline int sssv_widescreen_bounded_original_level(int level) {
    return (level < 1 || level > 32) ? 1 : 0;
}

/* Pure computation, exported for host regression tests. Bounds are in N64
 * U10.2 horizontal screen units. The result never narrows the original
 * [0, 4 * screen_width] gameplay interval; it only expands into the margins
 * that the active scissor/viewport/aspect actually exposes. */
void sssv_widescreen_compute_bounds(const SssvWidescreenSurface* surface,
                                    int32_t screen_width,
                                    float* out_3d_min, float* out_3d_max,
                                    float* out_2d_min, float* out_2d_max);

/* Renderer-owned publication of the current SDK surface snapshot. */
void sssv_native_widescreen_publish_surface(const SssvWidescreenSurface* surface);
void sssv_native_widescreen_reset(void);

/* Guest visibility helpers (thread-safe snapshot read). */
void sssv_native_widescreen_visible_x(int game_screen_width,
                                      float* out_min, float* out_max);
void sssv_native_widescreen_visible_2d_x(int game_screen_width,
                                         float* out_min, float* out_max);

#ifdef __cplusplus
}
#endif
