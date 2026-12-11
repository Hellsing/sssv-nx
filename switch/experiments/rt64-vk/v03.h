/**
 * @file v03.h
 * @brief RT64 descriptor-layout and pipeline-layout objects shared with V04.
 *
 * The layouts reproduce `lib/rt64/src/render/rt64_descriptor_sets.h` at the
 * pinned revision. The V04 fixtures consume these so the pipeline layouts under
 * test are exactly the ones V03 validated.
 */

#pragma once

#include <vulkan/vulkan.h>

struct V03Layouts {
    VkSampler immutable[18];

    /* FramebufferRendererDescriptorCommonSet (66 non-RT ranges),
     * FramebufferRendererDescriptorTextureSet (8192 variable),
     * FramebufferRendererDescriptorFramebufferSet (3). */
    VkDescriptorSetLayout common;
    VkDescriptorSetLayout texture;
    VkDescriptorSetLayout framebuffer;

    /* RSPProcessDescriptorSet (21 ranges). */
    VkDescriptorSetLayout rsp;

    /* Single-range sets used by the compute fixtures. */
    VkDescriptorSetLayout histogram;
    VkDescriptorSetLayout fbwrite_buffer;
    VkDescriptorSetLayout fbwrite_texture;
    VkDescriptorSetLayout video_interface;

    VkPipelineLayout raster_pipeline;
    VkPipelineLayout rsp_pipeline;
    VkPipelineLayout histogram_pipeline;
    VkPipelineLayout fbwrite_pipeline;
    VkPipelineLayout video_pipeline;
    VkPipelineLayout fullscreen_pipeline;
};

/** Layouts created by v03_run(); valid until v03_destroy(). */
const V03Layouts *v03_layouts();
