// SSSVRecomp-NX 2026-12-11 (T05b) — project-owned readback extension.
//
// This translation unit includes the genuine plume Vulkan header and casts the
// interface pointers it is handed. It lives outside the pinned backend so the
// RT64 patch set stays limited to platform enablement.

#include "plume_vulkan.h"

#include "rt64_platform.h"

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

        // barriers() ends the active render pass before transitioning.
        RenderTextureBarrier toCopySource(source, RenderTextureLayout::COPY_SOURCE);
        vulkanCommandList->barriers(RenderBarrierStage::COPY, nullptr, 0, &toCopySource, 1);

        VkBufferImageCopy region = {};
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1;
        region.imageExtent.width = width;
        region.imageExtent.height = height;
        region.imageExtent.depth = 1;
        vkCmdCopyImageToBuffer(vulkanCommandList->vk, source->vk, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vulkanBuffer->vk, 1, &region);

        RenderTextureBarrier toColorWrite(source, RenderTextureLayout::COLOR_WRITE);
        vulkanCommandList->barriers(RenderBarrierStage::GRAPHICS, nullptr, 0, &toColorWrite, 1);
        return true;
    }
}
