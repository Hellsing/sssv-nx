#pragma once

#include <cstdint>

#include "plume_render_interface.h"

namespace plume {
    // Copies the colour attachment of `framebuffer` into the host-visible
    // `destination` buffer. Recorded from RT64's RenderHookDraw while the
    // present command list is still open, after the VI renderer and before the
    // PRESENT barrier. Implemented in src/plume_capture.cpp against the
    // genuine Vulkan backend objects, so the pinned backend needs only the
    // platform arms in patches/.
    bool CaptureFramebufferColor(RenderCommandList *commandList, RenderFramebuffer *framebuffer, RenderBuffer *destination, uint32_t width, uint32_t height);
}
