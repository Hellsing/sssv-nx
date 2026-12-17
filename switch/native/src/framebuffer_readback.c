#include "framebuffer_readback.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_reason(char* reason, size_t reason_size, const char* text) {
    if (reason == NULL || reason_size == 0u) {
        return;
    }
    if (text == NULL) {
        text = "";
    }
    snprintf(reason, reason_size, "%s", text);
}

int sssv_native_fb_geometry(const SssvFramebufferTarget* target,
                            SssvFramebufferGeometry* out,
                            char* reason, size_t reason_size) {
    uint64_t numerator;
    uint64_t denominator;
    uint64_t content_width;
    if (target == NULL || out == NULL) {
        set_reason(reason, reason_size, "null-argument");
        return SSSV_FB_ERR;
    }
    if (target->source_width == 0u || target->source_height == 0u) {
        set_reason(reason, reason_size, "zero-source-dimension");
        return SSSV_FB_ERR;
    }
    if (target->view_width == 0u || target->view_height == 0u ||
        target->viewport_width == 0u || target->viewport_height == 0u) {
        set_reason(reason, reason_size, "zero-view-dimension");
        return SSSV_FB_ERR;
    }
    /* Bound every dimension before the aspect numerator multiply so even
       direct callers of this helper cannot overflow uint64_t. */
    if (target->source_width > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target->source_height > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target->view_width > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target->view_height > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target->viewport_width > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target->viewport_height > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS) {
        set_reason(reason, reason_size, "dimension-too-large");
        return SSSV_FB_ERR;
    }
    if ((uint64_t)target->view_width * 3u <
        (uint64_t)target->view_height * 4u) {
        set_reason(reason, reason_size, "aspect-narrower-than-4:3");
        return SSSV_FB_ERR;
    }
    if ((uint64_t)target->viewport_x + target->viewport_width >
            target->source_width ||
        (uint64_t)target->viewport_y + target->viewport_height >
            target->source_height) {
        set_reason(reason, reason_size, "viewport-out-of-bounds");
        return SSSV_FB_ERR;
    }
    /*
     * Interpreter::AdjXForAspectRatio multiplies clip-space x by
     * (4/3) / (view_width/view_height). Native x spans the whole viewport,
     * so the active 4:3 content width in target pixels is f * viewport_width,
     * centered horizontally; y spans the full viewport height.
     */
    numerator = (uint64_t)target->viewport_width * 4u *
                (uint64_t)target->view_height;
    denominator = (uint64_t)3u * (uint64_t)target->view_width;
    content_width = numerator / denominator;
    if (content_width == 0u ||
        content_width > target->viewport_width) {
        set_reason(reason, reason_size, "invalid-content-width");
        return SSSV_FB_ERR;
    }
    memset(out, 0, sizeof(*out));
    out->source_width = target->source_width;
    out->source_height = target->source_height;
    out->content_x = target->viewport_x +
                     (target->viewport_width - (uint32_t)content_width) / 2u;
    out->content_y = target->viewport_y;
    out->content_width = (uint32_t)content_width;
    out->content_height = target->viewport_height;
    if ((uint64_t)out->content_x + out->content_width > out->source_width ||
        (uint64_t)out->content_y + out->content_height > out->source_height) {
        set_reason(reason, reason_size, "content-out-of-bounds");
        return SSSV_FB_ERR;
    }
    return SSSV_FB_OK;
}

int sssv_native_fb_convert(const uint16_t* source_bottom_up,
                           const SssvFramebufferGeometry* geometry,
                           uint8_t* destination, size_t destination_bytes,
                           char* reason, size_t reason_size) {
    uint32_t ny;
    if (source_bottom_up == NULL || geometry == NULL || destination == NULL) {
        set_reason(reason, reason_size, "null-argument");
        return SSSV_FB_ERR;
    }
    if (destination_bytes < SSSV_NATIVE_FB_BYTES) {
        set_reason(reason, reason_size, "destination-too-small");
        return SSSV_FB_ERR;
    }
    if (geometry->source_width == 0u || geometry->source_height == 0u ||
        geometry->content_width == 0u || geometry->content_height == 0u) {
        set_reason(reason, reason_size, "invalid-geometry");
        return SSSV_FB_ERR;
    }
    if ((uint64_t)geometry->content_x + geometry->content_width >
            geometry->source_width ||
        (uint64_t)geometry->content_y + geometry->content_height >
            geometry->source_height) {
        set_reason(reason, reason_size, "content-out-of-bounds");
        return SSSV_FB_ERR;
    }
    for (ny = 0u; ny < SSSV_NATIVE_FB_HEIGHT; ++ny) {
        uint32_t nx;
        uint64_t src_top_row =
            (uint64_t)geometry->content_y +
            ((uint64_t)(2u * ny + 1u) * geometry->content_height) /
                (2u * SSSV_NATIVE_FB_HEIGHT);
        uint32_t src_bu_row;
        if (src_top_row >= geometry->source_height) {
            set_reason(reason, reason_size, "content-out-of-bounds");
            return SSSV_FB_ERR;
        }
        src_bu_row = geometry->source_height - 1u - (uint32_t)src_top_row;
        for (nx = 0u; nx < SSSV_NATIVE_FB_WIDTH; ++nx) {
            uint64_t src_col =
                (uint64_t)geometry->content_x +
                ((uint64_t)(2u * nx + 1u) * geometry->content_width) /
                    (2u * SSSV_NATIVE_FB_WIDTH);
            uint16_t pixel;
            size_t dst_offset;
            if (src_col >= geometry->source_width) {
                set_reason(reason, reason_size, "content-out-of-bounds");
                return SSSV_FB_ERR;
            }
            pixel = source_bottom_up[(size_t)src_bu_row *
                                         geometry->source_width +
                                     (size_t)src_col];
            dst_offset = ((size_t)ny * SSSV_NATIVE_FB_WIDTH + nx) * 2u;
            /* N64 RGBA5551 framebuffer bytes are big-endian 16-bit values. */
            destination[dst_offset] = (uint8_t)(pixel >> 8);
            destination[dst_offset + 1u] = (uint8_t)(pixel & 0xFFu);
        }
    }
    return SSSV_FB_OK;
}

int sssv_native_fb_capture(const SssvFramebufferReadbackOps* ops,
                           void* destination,
                           char* reason, size_t reason_size) {
    SssvFramebufferTarget target;
    SssvFramebufferGeometry geometry;
    uint64_t pixel_count;
    uint16_t* scratch;
    size_t i;
    int rc;
    if (reason != NULL && reason_size > 0u) {
        reason[0] = '\0';
    }
    if (ops == NULL || ops->query_target == NULL ||
        ops->read_framebuffer == NULL || destination == NULL) {
        set_reason(reason, reason_size, "invalid-argument");
        return SSSV_FB_ERR;
    }
    memset(&target, 0, sizeof(target));
    rc = ops->query_target(ops->user, &target, reason, reason_size);
    if (rc != SSSV_FB_OK) {
        if (reason != NULL && reason_size > 0u && reason[0] == '\0') {
            set_reason(reason, reason_size, "query-target-failed");
        }
        return SSSV_FB_ERR;
    }
    if (target.framebuffer_id < 0 || target.source_width == 0u ||
        target.source_height == 0u) {
        set_reason(reason, reason_size, "invalid-target");
        return SSSV_FB_ERR;
    }
    if (target.source_width > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target.source_height > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS) {
        set_reason(reason, reason_size, "source-too-large");
        return SSSV_FB_ERR;
    }
    pixel_count = (uint64_t)target.source_width * target.source_height;
    if (pixel_count == 0u ||
        pixel_count > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS) {
        set_reason(reason, reason_size, "source-too-large");
        return SSSV_FB_ERR;
    }
    rc = sssv_native_fb_geometry(&target, &geometry, reason, reason_size);
    if (rc != SSSV_FB_OK) {
        return SSSV_FB_ERR;
    }
    scratch = (uint16_t*)malloc((size_t)pixel_count * sizeof(uint16_t));
    if (scratch == NULL) {
        set_reason(reason, reason_size, "scratch-allocation-failed");
        return SSSV_FB_ERR;
    }
    for (i = 0; i < (size_t)pixel_count; ++i) {
        scratch[i] = (i & 1u) != 0u ? 0xA5A5u : 0x5A5Au;
    }
    rc = ops->read_framebuffer(ops->user, target.framebuffer_id,
                               target.source_width, target.source_height,
                               scratch, reason, reason_size);
    if (rc != SSSV_FB_OK) {
        if (reason != NULL && reason_size > 0u && reason[0] == '\0') {
            set_reason(reason, reason_size, "read-framebuffer-failed");
        }
        free(scratch);
        return SSSV_FB_ERR;
    }
    {
        int changed = 0;
        uint16_t first_sentinel = 0x5A5Au;
        uint16_t last_sentinel = ((size_t)(pixel_count - 1u) & 1u) != 0u
                                     ? 0xA5A5u
                                     : 0x5A5Au;
        for (i = 0; i < (size_t)pixel_count; ++i) {
            uint16_t sentinel = (i & 1u) != 0u ? 0xA5A5u : 0x5A5Au;
            if (scratch[i] != sentinel) {
                changed = 1;
                break;
            }
        }
        if (!changed) {
            set_reason(reason, reason_size, "readback-unchanged");
            free(scratch);
            return SSSV_FB_ERR;
        }
        /* The SDK readback is void and clamps w/h silently. A partial or
           clamped read leaves the tail of the scratch buffer untouched, so
           require both ends of the requested image to have been written.
           (For current consumers no job sampling the rewritten storage is
           submitted until after the guest frame completes, so clearing the
           address-keyed texture cache before the CPU write is sufficient.) */
        if (scratch[0] == first_sentinel ||
            scratch[pixel_count - 1u] == last_sentinel) {
            set_reason(reason, reason_size, "readback-incomplete");
            free(scratch);
            return SSSV_FB_ERR;
        }
    }
    rc = sssv_native_fb_convert(scratch, &geometry, (uint8_t*)destination,
                                SSSV_NATIVE_FB_BYTES, reason, reason_size);
    free(scratch);
    if (rc != SSSV_FB_OK) {
        return SSSV_FB_ERR;
    }
    if (ops->invalidate_texture_cache != NULL) {
        ops->invalidate_texture_cache(ops->user);
    }
    return SSSV_FB_OK;
}
