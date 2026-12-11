/**
 * @file raster_fixture.cpp
 * @brief Shared RT64-shaped raster assets for C3 and C6.
 */

#include "raster_fixture.h"

#include "perf_common.h"
#include "v03.h"

#include <cstddef>
#include <cstring>

namespace {

constexpr uint32_t kDim = 32;

struct Vertex {
    float px, py, pz, pw;
    float u, v;
    float r, g, b, a;
};

struct DrawJob {
    RasterAssets *assets;
    VkPipeline pipeline;
    VkQueryPool queries;
    bool timestamps;
};

float
timestamp_ms(uint64_t ticks)
{
    return static_cast<double>(ticks) *
           static_cast<double>(g_dev.props.limits.timestampPeriod) / 1000000.0;
}

void
record_draw(VkCommandBuffer cmd, void *user)
{
    DrawJob *j = static_cast<DrawJob *>(user);
    RasterAssets *a = j->assets;

    {
        VkMemoryBarrier mb = {};
        mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        mb.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_HOST_BIT,
                             VK_PIPELINE_STAGE_VERTEX_INPUT_BIT |
                                 VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0, 1, &mb, 0, nullptr, 0, nullptr);
    }

    if (j->timestamps) {
        vkCmdResetQueryPool(cmd, j->queries, 0, 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, j->queries,
                            0);
    }

    VkClearValue clears[2] = {};
    clears[0].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    clears[1].depthStencil.depth = 1.0f;

    VkRenderPassBeginInfo bi = {};
    bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    bi.renderPass = a->pass;
    bi.framebuffer = a->framebuffer;
    bi.renderArea.extent = {kDim, kDim};
    bi.clearValueCount = 2;
    bi.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp = {};
    vp.width = static_cast<float>(kDim);
    vp.height = static_cast<float>(kDim);
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc = {};
    sc.extent = {kDim, kDim};
    vkCmdSetScissor(cmd, 0, 1, &sc);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, j->pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                            v03_layouts()->raster_pipeline, 0, 4, a->sets, 0,
                            nullptr);

    struct {
        uint32_t render_index;
        uint32_t padding[3];
        float screen_scale[2];
        float screen_offset[2];
    } pc = {0, {0, 0, 0}, {1.0f, 1.0f}, {0.0f, 0.0f}};
    vkCmdPushConstants(cmd, v03_layouts()->raster_pipeline,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(pc), &pc);

    /* RT64's real input model: three slots with independent strides. */
    VkBuffer buffers[3] = {a->vertex_buffer.buffer, a->vertex_buffer.buffer,
                           a->vertex_buffer.buffer};
    VkDeviceSize offsets[3] = {0, 48, 72};
    vkCmdBindVertexBuffers(cmd, 0, 3, buffers, offsets);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);

    if (j->timestamps)
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            j->queries, 1);
}

} // namespace

bool
raster_assets_create(RasterAssets *a)
{
    if (!probe_create_image(kDim, kDim, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                            nullptr, &a->color))
        return false;
    if (!probe_create_image(kDim, kDim, VK_FORMAT_D32_SFLOAT,
                            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, nullptr,
                            &a->depth))
        return false;

    VkAttachmentDescription attachments[2] = {};
    attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    attachments[1] = attachments[0];
    attachments[1].format = VK_FORMAT_D32_SFLOAT;
    attachments[1].finalLayout =
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference color_ref = {0,
                                       VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depth_ref = {
        1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &color_ref;
    sub.pDepthStencilAttachment = &depth_ref;

    VkSubpassDependency dep = {};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                       VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                       VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo rci = {};
    rci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rci.attachmentCount = 2;
    rci.pAttachments = attachments;
    rci.subpassCount = 1;
    rci.pSubpasses = &sub;
    rci.dependencyCount = 1;
    rci.pDependencies = &dep;
    if (vkCreateRenderPass(g_dev.device, &rci, nullptr, &a->pass) != VK_SUCCESS)
        return false;

    VkImageView views[2] = {a->color.view, a->depth.view};
    VkFramebufferCreateInfo fci = {};
    fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fci.renderPass = a->pass;
    fci.attachmentCount = 2;
    fci.pAttachments = views;
    fci.width = kDim;
    fci.height = kDim;
    fci.layers = 1;
    if (vkCreateFramebuffer(g_dev.device, &fci, nullptr, &a->framebuffer) !=
        VK_SUCCESS)
        return false;

    bool ok =
        probe_create_buffer(256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &a->ubo) &&
        probe_create_buffer(128, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &a->instance_rdp) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &a->rdptiles) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &a->gputiles) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &a->render_indices) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &a->dynamic_params) &&
        probe_create_buffer(20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                            &a->fb_params) &&
        probe_create_buffer(256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                     VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT,
                            &a->dummy_ssbo) &&
        probe_create_image(1, 1, VK_FORMAT_R32G32B32A32_SFLOAT,
                           VK_IMAGE_USAGE_STORAGE_BIT, nullptr,
                           &a->dummy_storage) &&
        probe_create_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_SAMPLED_BIT, nullptr,
                           &a->dummy_sampled);
    const uint32_t tmem_zero = 0;
    ok = ok && probe_create_image_1d(1, VK_FORMAT_R32_UINT,
                                     VK_IMAGE_USAGE_SAMPLED_BIT, &tmem_zero,
                                     &a->dummy_tmem);
    if (!ok)
        return false;
    if (!probe_transition_image(&a->dummy_storage, VK_IMAGE_LAYOUT_UNDEFINED,
                                VK_IMAGE_LAYOUT_GENERAL))
        return false;

    struct {
        uint32_t instance_index, face_indices_start, rdp_tile_index,
            rdp_tile_count, highlight_color;
    } ri = {0, 0, 0, 1, 0};
    probe_upload(&a->render_indices, &ri, sizeof(ri));

    struct {
        uint32_t cc_l, cc_h, om_l, om_h, flags;
    } rp = {};
    rp.cc_h = 1u << 6;   /* D1 = TEXEL0, the V06-proven encoding */
    rp.flags = 1u << 17; /* usesTexture0 */
    probe_upload(&a->dynamic_params, &rp, sizeof(rp));

    struct {
        float resolution[2];
        float resolution_scale[2];
        float horizontal_misalignment;
    } fbp = {{static_cast<float>(kDim), static_cast<float>(kDim)},
             {1.0f, 1.0f},
             0.0f};
    probe_upload(&a->fb_params, &fbp, sizeof(fbp));

    struct {
        int32_t fmt, siz, stride, address, palette;
        int32_t masks, maskt;
        float shifts, shiftt, uls, ult, lrs, lrt;
        int32_t cms, cmt;
        uint32_t native_sampler;
    } tile = {};
    tile.fmt = 0;
    tile.siz = 3;
    tile.masks = 1;
    tile.maskt = 1;
    tile.lrs = 1.0f;
    tile.lrt = 1.0f;
    probe_upload(&a->rdptiles, &tile, sizeof(tile));

    struct {
        float ul_scale[2];
        float tc_scale[2];
        uint32_t texel_shift[2];
        uint32_t texel_mask[2];
        uint32_t texture_index;
        float texture_dimensions[3];
        uint32_t flags;
    } gpu = {};
    gpu.ul_scale[0] = gpu.ul_scale[1] = 1.0f;
    gpu.tc_scale[0] = gpu.tc_scale[1] = 1.0f;
    gpu.texel_mask[0] = gpu.texel_mask[1] = 0xFFFFFFFFu;
    gpu.texture_index = 0;
    gpu.texture_dimensions[0] = gpu.texture_dimensions[1] =
        gpu.texture_dimensions[2] = 1.0f;
    probe_upload(&a->gputiles, &gpu, sizeof(gpu));

    const uint8_t red[4] = {255, 0, 0, 255};
    if (!probe_create_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_SAMPLED_BIT, red, &a->texture))
        return false;

    VkDescriptorPoolSize sizes[6] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 24},
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 8},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 32},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 512},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 18},
    };
    VkDescriptorPoolCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pci.maxSets = 8;
    pci.poolSizeCount = 6;
    pci.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(g_dev.device, &pci, nullptr, &a->pool) !=
        VK_SUCCESS)
        return false;

    VkDescriptorSetAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    ai.descriptorPool = a->pool;
    ai.descriptorSetCount = 1;
    VkDescriptorSetLayout layout = v03_layouts()->common;
    ai.pSetLayouts = &layout;
    if (vkAllocateDescriptorSets(g_dev.device, &ai, &a->sets[0]) != VK_SUCCESS)
        return false;
    VkDescriptorSetVariableDescriptorCountAllocateInfo vc = {};
    vc.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
    vc.descriptorSetCount = 1;
    uint32_t count = 16;
    vc.pDescriptorCounts = &count;
    layout = v03_layouts()->texture;
    for (int i = 0; i < 2; i++) {
        ai.pNext = &vc;
        if (vkAllocateDescriptorSets(g_dev.device, &ai, &a->sets[1 + i]) !=
            VK_SUCCESS)
            return false;
    }
    ai.pNext = nullptr;
    layout = v03_layouts()->framebuffer;
    if (vkAllocateDescriptorSets(g_dev.device, &ai, &a->sets[3]) != VK_SUCCESS)
        return false;

    a->texel_view = probe_buffer_view(a->dummy_ssbo.buffer, VK_FORMAT_R32_UINT,
                                      0, VK_WHOLE_SIZE);
    if (a->texel_view == VK_NULL_HANDLE)
        return false;

    VkDescriptorBufferInfo ubo_info = {a->ubo.buffer, 0, 256};
    VkDescriptorBufferInfo ssbo_info = {a->dummy_ssbo.buffer, 0, VK_WHOLE_SIZE};
    VkDescriptorImageInfo storage_info = {VK_NULL_HANDLE, a->dummy_storage.view,
                                          VK_IMAGE_LAYOUT_GENERAL};
    VkDescriptorImageInfo sampled_info = {
        VK_NULL_HANDLE, a->dummy_sampled.view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    VkWriteDescriptorSet writes[66] = {};
    uint32_t wc = 0;
    auto add_buf = [&](uint32_t b, VkDescriptorType t,
                       const VkDescriptorBufferInfo *i) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = a->sets[0];
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = t;
        w.pBufferInfo = i;
    };
    auto add_img = [&](uint32_t b, VkDescriptorType t,
                       const VkDescriptorImageInfo *i) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = a->sets[0];
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = t;
        w.pImageInfo = i;
    };
    add_buf(1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo_info);
    VkDescriptorBufferInfo real[5] = {
        {a->instance_rdp.buffer, 0, VK_WHOLE_SIZE},
        {a->rdptiles.buffer, 0, VK_WHOLE_SIZE},
        {a->gputiles.buffer, 0, VK_WHOLE_SIZE},
        {a->render_indices.buffer, 0, VK_WHOLE_SIZE},
        {a->dynamic_params.buffer, 0, VK_WHOLE_SIZE},
    };
    for (uint32_t b = 2; b <= 6; ++b)
        add_buf(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &real[b - 2]);
    add_buf(25, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo_info);
    for (uint32_t b = 27; b <= 40; ++b)
        add_buf(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &ssbo_info);
    for (uint32_t b = 41; b <= 44; ++b) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = a->sets[0];
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        w.pTexelBufferView = &a->texel_view;
    }
    for (uint32_t b = 45; b <= 66; ++b)
        add_img(b, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &storage_info);
    add_img(67, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &sampled_info);
    vkUpdateDescriptorSets(g_dev.device, wc, writes, 0, nullptr);

    VkWriteDescriptorSet fw[3] = {};
    VkDescriptorBufferInfo fbi = {a->fb_params.buffer, 0, VK_WHOLE_SIZE};
    for (int i = 0; i < 3; ++i) {
        fw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        fw[i].dstSet = a->sets[3];
        fw[i].dstBinding = static_cast<uint32_t>(i);
        fw[i].descriptorCount = 1;
        fw[i].descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                      : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        fw[i].pBufferInfo = i == 0 ? &fbi : nullptr;
        fw[i].pImageInfo = i == 0 ? nullptr : &sampled_info;
    }
    vkUpdateDescriptorSets(g_dev.device, 3, fw, 0, nullptr);

    VkDescriptorImageInfo tex_info = {
        VK_NULL_HANDLE, a->texture.view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet tw = {};
    tw.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    tw.dstSet = a->sets[1];
    tw.dstBinding = 0;
    tw.dstArrayElement = 0;
    tw.descriptorCount = 1;
    tw.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    tw.pImageInfo = &tex_info;
    vkUpdateDescriptorSets(g_dev.device, 1, &tw, 0, nullptr);

    VkDescriptorImageInfo tmem_info = {
        VK_NULL_HANDLE, a->dummy_tmem.view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    tw.dstSet = a->sets[2];
    tw.pImageInfo = &tmem_info;
    vkUpdateDescriptorSets(g_dev.device, 1, &tw, 0, nullptr);

    /* RT64 binds three separate input slots. Pack three contiguous arrays so
     * the slot offsets are real: positions at 0 (3x16 B), UVs at 48 (3x8 B),
     * colours at 72 (3x16 B). Binding one interleaved array with offsets
     * 0/16/24 would fetch garbage for vertices 1 and 2. */
    struct Packed {
        float position[3][4];
        float uv[3][2];
        float color[3][4];
    } packed = {
        {{0.0f, 0.0f, 0.0f, 1.0f},
         {64.0f, 0.0f, 0.0f, 1.0f},
         {0.0f, 64.0f, 0.0f, 1.0f}},
        {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}},
        {{0.5f, 0.25f, 0.125f, 0.5f},
         {0.5f, 0.25f, 0.125f, 0.5f},
         {0.5f, 0.25f, 0.125f, 0.5f}},
    };
    static_assert(sizeof(packed.position) == 48, "position slot size");
    static_assert(offsetof(Packed, uv) == 48, "uv slot offset");
    static_assert(offsetof(Packed, color) == 72, "colour slot offset");
    if (!probe_create_buffer(sizeof(packed), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                             &a->vertex_buffer))
        return false;
    probe_upload(&a->vertex_buffer, &packed, sizeof(packed));

    a->timestamps = g_dev.props.limits.timestampPeriod > 0.0f;
    if (a->timestamps) {
        VkQueryPoolCreateInfo qci = {};
        qci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qci.queryCount = 2;
        if (vkCreateQueryPool(g_dev.device, &qci, nullptr, &a->queries) !=
            VK_SUCCESS)
            a->timestamps = false;
    }
    return true;
}

void
raster_assets_destroy(RasterAssets *a)
{
    /* resources before the pool: the order-B rule the hardware hang proved. */
    if (a->queries != VK_NULL_HANDLE)
        vkDestroyQueryPool(g_dev.device, a->queries, nullptr);
    if (a->texel_view != VK_NULL_HANDLE)
        vkDestroyBufferView(g_dev.device, a->texel_view, nullptr);
    probe_destroy_buffer(&a->vertex_buffer);
    probe_destroy_buffer(&a->dummy_ssbo);
    probe_destroy_buffer(&a->fb_params);
    probe_destroy_buffer(&a->dynamic_params);
    probe_destroy_buffer(&a->render_indices);
    probe_destroy_buffer(&a->gputiles);
    probe_destroy_buffer(&a->rdptiles);
    probe_destroy_buffer(&a->instance_rdp);
    probe_destroy_buffer(&a->ubo);
    probe_destroy_image(&a->dummy_tmem);
    probe_destroy_image(&a->dummy_sampled);
    probe_destroy_image(&a->dummy_storage);
    probe_destroy_image(&a->texture);
    if (a->pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(g_dev.device, a->pool, nullptr);
    if (a->framebuffer != VK_NULL_HANDLE)
        vkDestroyFramebuffer(g_dev.device, a->framebuffer, nullptr);
    if (a->pass != VK_NULL_HANDLE)
        vkDestroyRenderPass(g_dev.device, a->pass, nullptr);
    probe_destroy_image(&a->depth);
    probe_destroy_image(&a->color);
}

bool
raster_draw(RasterAssets *a, VkPipeline pipeline, uint8_t digest[32],
            double *cpu_ms, double *gpu_ms, uint8_t pixel0[4])
{
    DrawJob job = {a, pipeline, a->queries, a->timestamps};
    const double t0 = probe_ms();
    const bool submitted = probe_submit("raster draw", record_draw, &job);
    *cpu_ms = probe_ms() - t0;
    if (!submitted)
        return false;

    *gpu_ms = -1.0;
    if (a->timestamps) {
        uint64_t stamps[2] = {};
        const VkResult qr = vkGetQueryPoolResults(
            g_dev.device, a->queries, 0, 2, sizeof(stamps), stamps,
            sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        if (qr == VK_SUCCESS)
            *gpu_ms = timestamp_ms(stamps[1] - stamps[0]);
    }

    uint8_t pixels[kDim * kDim * 4] = {};
    if (!probe_read_image(&a->color, pixels, sizeof(pixels)))
        return false;

    uint32_t nonzero = 0;
    for (uint32_t i = 0; i < kDim * kDim; i++) {
        const uint8_t *p = pixels + i * 4;
        if (p[0] | p[1] | p[2] | p[3])
            nonzero++;
    }
    if (nonzero != kDim * kDim) {
        check("RASTER-DRAW", false,
              "draw covered %u/%u pixels (pixel0=%u,%u,%u,%u)", nonzero,
              kDim * kDim, (unsigned)pixels[0], (unsigned)pixels[1],
              (unsigned)pixels[2], (unsigned)pixels[3]);
        return false;
    }
    perf_sha256(pixels, sizeof(pixels), digest);
    if (pixel0 != nullptr)
        std::memcpy(pixel0, pixels, 4);
    return true;
}

VkPipeline
raster_create_pipeline(RasterAssets *a, VkShaderModule vs, VkShaderModule fs,
                       bool z_cmp, bool z_upd, bool cvg_add,
                       const VkSpecializationInfo *vs_spec,
                       const VkSpecializationInfo *fs_spec,
                       VkPipelineCache cache,
                       RasterPipelineFeedback *feedback, double *ms)
{
    VkPipelineColorBlendAttachmentState blend = {};
    blend.colorWriteMask = 0xF;
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC1_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor =
        cvg_add ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ZERO;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;

    VkPipelineColorBlendStateCreateInfo cb = {};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;

    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT,
                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds = {};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;

    VkPipelineViewportStateCreateInfo vp = {};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationDepthClipStateCreateInfoEXT depth_clip = {};
    depth_clip.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT;
    depth_clip.depthClipEnable = VK_FALSE;

    VkPipelineRasterizationStateCreateInfo rs = {};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    if (g_dev.depth_clip_enable)
        rs.pNext = &depth_clip;

    VkPipelineMultisampleStateCreateInfo ms_state = {};
    ms_state.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms_state.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo dss = {};
    dss.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    dss.depthTestEnable = (z_cmp || z_upd) ? VK_TRUE : VK_FALSE;
    dss.depthWriteEnable = z_upd ? VK_TRUE : VK_FALSE;
    dss.depthCompareOp = z_cmp ? VK_COMPARE_OP_LESS : VK_COMPARE_OP_ALWAYS;
    dss.depthBoundsTestEnable = VK_FALSE;
    dss.stencilTestEnable = VK_FALSE;

    VkVertexInputBindingDescription vib[3] = {};
    vib[0] = {0, 16, VK_VERTEX_INPUT_RATE_VERTEX};
    vib[1] = {1, 8, VK_VERTEX_INPUT_RATE_VERTEX};
    vib[2] = {2, 16, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription via[3] = {};
    via[0] = {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    via[1] = {1, 1, VK_FORMAT_R32G32_SFLOAT, 0};
    via[2] = {2, 2, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    VkPipelineVertexInputStateCreateInfo vi = {};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 3;
    vi.pVertexBindingDescriptions = vib;
    vi.vertexAttributeDescriptionCount = 3;
    vi.pVertexAttributeDescriptions = via;

    VkPipelineInputAssemblyStateCreateInfo ia = {};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "VSMain";
    stages[0].pSpecializationInfo = vs_spec;
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "PSMain";
    stages[1].pSpecializationInfo = fs_spec;

    VkGraphicsPipelineCreateInfo gci = {};
    gci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gci.stageCount = 2;
    gci.pStages = stages;
    gci.pVertexInputState = &vi;
    gci.pInputAssemblyState = &ia;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms_state;
    gci.pDepthStencilState = &dss;
    gci.pColorBlendState = &cb;
    gci.pDynamicState = &ds;
    gci.layout = v03_layouts()->raster_pipeline;
    gci.renderPass = a->pass;

    VkPipelineCreationFeedbackCreateInfoEXT fbci = {};
    if (g_dev.pipeline_creation_feedback && feedback != nullptr) {
        fbci.sType = VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO_EXT;
        fbci.pPipelineCreationFeedback = &feedback->pipeline;
        fbci.pipelineStageCreationFeedbackCount = 2;
        fbci.pPipelineStageCreationFeedbacks = feedback->stage;
        gci.pNext = &fbci;
    }

    VkPipeline pipeline = VK_NULL_HANDLE;
    const double t0 = probe_ms();
    const VkResult r = vkCreateGraphicsPipelines(g_dev.device, cache, 1, &gci,
                                                 nullptr, &pipeline);
    *ms = probe_ms() - t0;
    if (feedback != nullptr)
        feedback->valid = g_dev.pipeline_creation_feedback;
    if (r != VK_SUCCESS) {
        note("raster pipeline (zCmp=%d zUpd=%d cvgAdd=%d) -> %s", z_cmp, z_upd,
             cvg_add, vk_result_str(r));
        return VK_NULL_HANDLE;
    }
    return pipeline;
}
