/*
 * SSSV native framebuffer readback and conversion contract (M04A N05/N08).
 *
 * The original game double-buffers two 320x240 RGBA5551 (big-endian 16-bit)
 * framebuffers and consumes previous-frame pixels on CPU at several transition
 * and menu boundaries. Fast3D renders the same 4:3 image upscaled into the
 * Switch display target; this module converts the SDK's presented-frame
 * readback (host-order RGBA5551, bottom-up rows) into the game's N64
 * framebuffer layout (big-endian RGBA5551, top-down rows, 320x240) without
 * cropping the upscaled image or including pillarbox bars.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_NATIVE_FB_WIDTH 320u
#define SSSV_NATIVE_FB_HEIGHT 240u
#define SSSV_NATIVE_FB_STRIDE_BYTES (SSSV_NATIVE_FB_WIDTH * 2u)
#define SSSV_NATIVE_FB_BYTES (SSSV_NATIVE_FB_STRIDE_BYTES * SSSV_NATIVE_FB_HEIGHT)

/* Pinned SDK deko3d readback ring is 8 MiB of RGBA8 (kReadbackSize). */
#define SSSV_NATIVE_FB_MAX_SOURCE_PIXELS 2097152u

#define SSSV_FB_OK 0
#define SSSV_FB_ERR (-1)

typedef struct {
    uint32_t source_width;   /* actual GPU framebuffer width (pixels) */
    uint32_t source_height;  /* actual GPU framebuffer height (pixels) */
    uint32_t content_x;      /* active 4:3 game content rectangle */
    uint32_t content_y;
    uint32_t content_width;
    uint32_t content_height;
} SssvFramebufferGeometry;

typedef struct {
    int framebuffer_id;      /* SDK/backend framebuffer id containing the game image */
    uint32_t source_width;
    uint32_t source_height;
    uint32_t view_width;     /* interpreter mCurDimensions width used for aspect */
    uint32_t view_height;
    uint32_t viewport_x;     /* viewport rectangle in target pixels (top-left origin) */
    uint32_t viewport_y;
    uint32_t viewport_width;
    uint32_t viewport_height;
} SssvFramebufferTarget;

typedef struct {
    void* user;
    /* Renderer-owner query: chooses the GPU framebuffer holding the last
       presented game image and its viewport geometry. Returns SSSV_FB_OK or
       SSSV_FB_ERR with a short reason. */
    int (*query_target)(void* user, SssvFramebufferTarget* out,
                        char* reason, size_t reason_size);
    /* Renderer-owner readback call (SDK ReadFramebufferToCPU semantics):
       fills width*height tight, host-order RGBA5551 pixels with row 0 the
       bottom displayed row. Returns SSSV_FB_OK/SSSV_FB_ERR. */
    int (*read_framebuffer)(void* user, int framebuffer_id,
                            uint32_t width, uint32_t height,
                            uint16_t* rgba16_bottom_up,
                            char* reason, size_t reason_size);
    /* Renderer-owner texture-cache invalidation after a successful readback and
       before the guest CPU consumer rewrites fixed-address texture storage
       (transition tiles, pause background). No renderer draw may occur between
       this clear and the guest write for that buffer; the next draw imports
       the fresh bytes because the address-keyed cache was cleared first. */
    void (*invalidate_texture_cache)(void* user);
} SssvFramebufferReadbackOps;

/* Compute the active 4:3 content rectangle from the renderer geometry. */
int sssv_native_fb_geometry(const SssvFramebufferTarget* target,
                            SssvFramebufferGeometry* out,
                            char* reason, size_t reason_size);

/* Point-sample each native pixel centre from the upscaled 4:3 content region,
   vertically flip bottom-up to top-down and store N64 big-endian RGBA5551
   bytes. Writes exactly SSSV_NATIVE_FB_BYTES bytes on success and never
   partially writes on failure. */
int sssv_native_fb_convert(const uint16_t* source_bottom_up,
                           const SssvFramebufferGeometry* geometry,
                           uint8_t* destination, size_t destination_bytes,
                           char* reason, size_t reason_size);

/* Production orchestration used by the renderer owner: query target, allocate
   scratch, read the frame, verify the readback wrote pixels, convert into the
   game framebuffer and invalidate the texture cache. Destination is untouched
   on failure. */
int sssv_native_fb_capture(const SssvFramebufferReadbackOps* ops,
                           void* destination,
                           char* reason, size_t reason_size);

#ifdef __cplusplus
}
#endif
