// SSSVRecomp-NX 2026-12-11 (T05b) — project-owned readback extension.
//
// This translation unit includes the genuine plume Vulkan header and casts the
// interface pointers it is handed. It lives outside the pinned backend so the
// RT64 patch set stays limited to platform enablement.

#include "plume_vulkan.h"

#include "rt64_platform.h"

#if defined(SSSVNX_T05B_PROBE)
#include "t05b_probe.h"
#endif

namespace plume {
    bool CaptureFramebufferColor(RenderCommandList *commandList, RenderFramebuffer *framebuffer, RenderBuffer *destination, uint32_t width, uint32_t height) {
        VulkanCommandList *vulkanCommandList = static_cast<VulkanCommandList *>(commandList);
        VulkanFramebuffer *vulkanFramebuffer = static_cast<VulkanFramebuffer *>(framebuffer);
        VulkanBuffer *vulkanBuffer = static_cast<VulkanBuffer *>(destination);
        if ((vulkanCommandList == nullptr) || (vulkanFramebuffer == nullptr) || (vulkanBuffer == nullptr)) {
            return false;
        }

        if (vulkanFramebuffer->colorAttachments.empty()) {
            return false;
        }

        VulkanTexture *source = const_cast<VulkanTexture *>(vulkanFramebuffer->colorAttachments[0]);
        if ((source == nullptr) || (source->vk == VK_NULL_HANDLE)) {
            return false;
        }
        if (vulkanBuffer->vk == VK_NULL_HANDLE) {
            return false;
        }

        // Derive the copy extent from the actual framebuffer, not from the
        // caller's expectation. A recycled or recreated swapchain with a
        // different extent fails closed instead of copying out of bounds.
        if ((width != vulkanFramebuffer->width) || (height != vulkanFramebuffer->height)) {
            fprintf(stderr, "[t05b] capture extent mismatch requested=%ux%u framebuffer=%ux%u\n",
                width, height, vulkanFramebuffer->width, vulkanFramebuffer->height);
            return false;
        }

        // barriers() ends the active render pass before transitioning.
        RenderTextureBarrier toCopySource(source, RenderTextureLayout::COPY_SOURCE);
        vulkanCommandList->barriers(RenderBarrierStage::COPY, nullptr, 0, &toCopySource, 1);

        VkBufferImageCopy region = {};
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1;
        region.imageExtent.width = vulkanFramebuffer->width;
        region.imageExtent.height = vulkanFramebuffer->height;
        region.imageExtent.depth = 1;
        vkCmdCopyImageToBuffer(vulkanCommandList->vk, source->vk, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vulkanBuffer->vk, 1, &region);
#if defined(SSSVNX_T05B_PROBE)
        // Actual GPU readback copy request (the host mapping is counted
        // separately when the buffer is consumed).
        sssvnx_t05b_present_note_readback_copy();
#endif

        RenderTextureBarrier toColorWrite(source, RenderTextureLayout::COLOR_WRITE);
        vulkanCommandList->barriers(RenderBarrierStage::GRAPHICS, nullptr, 0, &toColorWrite, 1);
        return true;
    }
}
