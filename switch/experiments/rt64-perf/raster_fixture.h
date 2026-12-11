/**
 * @file raster_fixture.h
 * @brief Shared RT64-shaped raster assets for C3 and C6.
 *
 * The descriptor sets, resources and draw are the V06-proven fixture shape:
 * the real 66-range common set, two 16-entry variable texture sets, the
 * framebuffer set, and the genuine RasterVS/PS entry points. The depth target
 * is added here because the eight uber states include depth states.
 */

#pragma once

#include "probe.h"

#include <cstdint>

struct RasterAssets {
    ProbeBuffer ubo = {};
    ProbeBuffer instance_rdp = {};
    ProbeBuffer rdptiles = {};
    ProbeBuffer gputiles = {};
    ProbeBuffer render_indices = {};
    ProbeBuffer dynamic_params = {};
    ProbeBuffer fb_params = {};
    ProbeBuffer dummy_ssbo = {};
    ProbeBuffer vertex_buffer = {};

    ProbeImage dummy_storage = {};
    ProbeImage dummy_sampled = {};
    ProbeImage dummy_tmem = {};
    ProbeImage texture = {};
    ProbeImage color = {};
    ProbeImage depth = {};

    VkRenderPass pass = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet sets[4] = {};
    VkBufferView texel_view = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    bool timestamps = false;
};

struct RasterPipelineFeedback {
    VkPipelineCreationFeedbackEXT pipeline = {};
    VkPipelineCreationFeedbackEXT stage[2] = {};
    bool valid = false;
};

/** Requires v03_create_rt64_layouts() to have succeeded. */
bool raster_assets_create(RasterAssets *assets);

void raster_assets_destroy(RasterAssets *assets);

/**
 * Draw one full-cover triangle through `pipeline` and read back the 32x32
 * colour target. `digest` is the SHA-256 of the 4 KiB RGBA8 readback.
 */
bool raster_draw(RasterAssets *assets, VkPipeline pipeline, uint8_t digest[32],
                 double *cpu_ms, double *gpu_ms, uint8_t pixel0[4]);

/**
 * Create one pipeline with the exact RT64 uber state bits. When supported, the
 * EXT depth-clip state is set to depthClipEnable=false (RT64's NoN=true).
 */
VkPipeline raster_create_pipeline(
    RasterAssets *assets, VkShaderModule vs, VkShaderModule fs, bool z_cmp,
    bool z_upd, bool cvg_add, const VkSpecializationInfo *vs_spec,
    const VkSpecializationInfo *fs_spec, VkPipelineCache cache,
    RasterPipelineFeedback *feedback, double *ms);
