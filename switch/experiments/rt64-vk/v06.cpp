/**
 * @file v06.cpp
 * @brief V06: genuine RT64 DYNAMIC_RENDER_PARAMS raster path.
 *
 * Closes the gap left by V04-5: the all-zero spec-constant state never sampled
 * `gTextures[]`. This fixture links the pinned `RasterVSDynamic` /
 * `RasterPSDynamic` blobs and drives `gpuTile.textureIndex` from a real
 * `GPUTiles` storage buffer at draw time:
 *
 *   RenderParams.ccH D1 selects TEXEL0 as the color combiner result.
 *   GPUTile.textureIndex selects the descriptor-array element.
 *
 * Four 1x1 RGBA8 textures plus a sparse high index (8191) give distinguishable
 * colors. Each draw expects the selected texture's RGB with coverage alpha
 * 7/255 (the shader's zero-otherMode CVG_DST_CLAMP path). A second pipeline
 * renders the same shader into ONE attachment with dual-source blending
 * factors; this is the V04-5 oracle correction: Location 0 Index 1 is the
 * second blend input, not attachment 1.
 */

#include "probe.h"
#include "v03.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

extern "C" {
extern const char RasterVSDynamicBlobSPIRV[];
extern const size_t RasterVSDynamicBlobSPIRV_size;
extern const char RasterPSDynamicBlobSPIRV[];
extern const size_t RasterPSDynamicBlobSPIRV_size;
}

namespace {

struct RenderParams {
    uint32_t ccL, ccH, omL, omH, flags;
};
struct RenderIndices {
    uint32_t instanceIndex, faceIndicesStart, rdpTileIndex, rdpTileCount, highlightColor;
};
struct GPUTile {
    float ulScale[2];
    float tcScale[2];
    uint32_t texelShift[2];
    uint32_t texelMask[2];
    uint32_t textureIndex;
    float textureDimensions[3];
    uint32_t flags;
};
struct RDPTile {
    int32_t fmt, siz, stride, address, palette;
    int32_t masks, maskt;
    float shifts, shiftt, uls, ult, lrs, lrt;
    int32_t cms, cmt;
    uint32_t nativeSampler;
};
struct FramebufferParams {
    float resolution[2];
    float resolutionScale[2];
    float horizontalMisalignment;
};
struct RasterParams {
    uint32_t renderIndex;
    uint32_t padding[3];
    float screenScale[2];
    float screenOffset[2];
};

static_assert(sizeof(RenderParams) == 20, "RenderParams layout");
static_assert(offsetof(RenderParams, ccL) == 0, "ccL");
static_assert(offsetof(RenderParams, ccH) == 4, "ccH");
static_assert(offsetof(RenderParams, omL) == 8, "omL");
static_assert(offsetof(RenderParams, omH) == 12, "omH");
static_assert(offsetof(RenderParams, flags) == 16, "flags");
static_assert(sizeof(RenderIndices) == 20, "RenderIndices layout");
static_assert(offsetof(RenderIndices, instanceIndex) == 0, "instanceIndex");
static_assert(offsetof(GPUTile, textureIndex) == 32, "textureIndex");
static_assert(offsetof(GPUTile, flags) == 48, "GPUTile flags");
static_assert(sizeof(GPUTile) == 52, "GPUTile layout");
static_assert(sizeof(RDPTile) == 64, "RDPTile layout");
static_assert(sizeof(RasterParams) == 32, "RasterParams layout");

constexpr uint32_t kDim = 32;
constexpr uint32_t kTextureCount = 8192;

VkDescriptorPool
make_pool(const VkDescriptorPoolSize *sizes, uint32_t count, uint32_t max_sets,
          bool update_after_bind)
{
    VkDescriptorPoolCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    if (update_after_bind)
        ci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    ci.maxSets = max_sets;
    ci.poolSizeCount = count;
    ci.pPoolSizes = sizes;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    const VkResult r = vkCreateDescriptorPool(g_dev.device, &ci, nullptr, &pool);
    if (r != VK_SUCCESS) {
        note("V06 vkCreateDescriptorPool -> %s", vk_result_str(r));
        return VK_NULL_HANDLE;
    }
    return pool;
}

bool
alloc_set(VkDescriptorPool pool, VkDescriptorSetLayout layout,
          uint32_t variable_count, VkDescriptorSet *out)
{
    VkDescriptorSetVariableDescriptorCountAllocateInfo vc = {};
    VkDescriptorSetAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    ai.descriptorPool = pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &layout;
    if (variable_count != UINT32_MAX) {
        vc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
        vc.descriptorSetCount = 1;
        vc.pDescriptorCounts = &variable_count;
        ai.pNext = &vc;
    }
    return vkAllocateDescriptorSets(g_dev.device, &ai, out) == VK_SUCCESS;
}

struct DrawJob {
    VkRenderPass pass;
    VkFramebuffer framebuffer;
    VkPipeline pipeline;
    VkPipelineLayout layout;
    VkDescriptorSet *sets;
    uint32_t set_count;
    VkExtent2D extent;
    const void *push;
    uint32_t push_size;
    VkBuffer vertex_buffer;
    uint32_t vertex_count;
    VkClearValue clear;
    VkBuffer host_written;
};

void
record_draw(VkCommandBuffer cmd, void *user)
{
    DrawJob *j = static_cast<DrawJob *>(user);
    {
        VkMemoryBarrier mb = {};
        mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        mb.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_HOST_BIT,
                             VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0, 1, &mb, 0, nullptr, 0, nullptr);
    }

    VkRenderPassBeginInfo bi = {};
    bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    bi.renderPass = j->pass;
    bi.framebuffer = j->framebuffer;
    bi.renderArea.extent = j->extent;
    bi.clearValueCount = 1;
    bi.pClearValues = &j->clear;
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp = {};
    vp.width = static_cast<float>(j->extent.width);
    vp.height = static_cast<float>(j->extent.height);
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc = {};
    sc.extent = j->extent;
    vkCmdSetScissor(cmd, 0, 1, &sc);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, j->pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, j->layout, 0,
                            j->set_count, j->sets, 0, nullptr);
    vkCmdPushConstants(cmd, j->layout,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, j->push_size, j->push);
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &j->vertex_buffer, &off);
    vkCmdDraw(cmd, j->vertex_count, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
}

bool
create_pass(VkImageView view, VkRenderPass *pass, VkFramebuffer *fb)
{
    VkAttachmentDescription a = {};
    a.format = VK_FORMAT_R8G8B8A8_UNORM;
    a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    a.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkSubpassDependency dep = {};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    ci.attachmentCount = 1;
    ci.pAttachments = &a;
    ci.subpassCount = 1;
    ci.pSubpasses = &sub;
    ci.dependencyCount = 1;
    ci.pDependencies = &dep;
    if (vkCreateRenderPass(g_dev.device, &ci, nullptr, pass) != VK_SUCCESS)
        return false;
    VkFramebufferCreateInfo fci = {};
    fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fci.renderPass = *pass;
    fci.attachmentCount = 1;
    fci.pAttachments = &view;
    fci.width = kDim;
    fci.height = kDim;
    fci.layers = 1;
    return vkCreateFramebuffer(g_dev.device, &fci, nullptr, fb) == VK_SUCCESS;
}

struct Vertex {
    float px, py, pz, pw;
    float u, v;
    float r, g, b, a;
};

VkPipeline
create_raster_pipeline(const V03Layouts *L, VkRenderPass pass, VkShaderModule vs,
                       VkShaderModule fs, bool dual_source)
{
    VkPipelineColorBlendAttachmentState blend = {};
    blend.colorWriteMask = 0xF;
    if (dual_source) {
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC1_COLOR;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC1_ALPHA;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo cb = {};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds = {};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkPipelineViewportStateCreateInfo vp = {};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = {};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = {};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo dss = {};
    dss.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    VkVertexInputBindingDescription vib = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription via[3] = {};
    via[0] = {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    via[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, 16};
    via[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 24};
    VkPipelineVertexInputStateCreateInfo vi = {};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vib;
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
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "PSMain";
    VkGraphicsPipelineCreateInfo gci = {};
    gci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gci.stageCount = 2;
    gci.pStages = stages;
    gci.pVertexInputState = &vi;
    gci.pInputAssemblyState = &ia;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms;
    gci.pDepthStencilState = &dss;
    gci.pColorBlendState = &cb;
    gci.pDynamicState = &ds;
    gci.layout = L->raster_pipeline;
    gci.renderPass = pass;
    VkPipeline p = VK_NULL_HANDLE;
    const VkResult r = vkCreateGraphicsPipelines(g_dev.device, VK_NULL_HANDLE, 1,
                                                 &gci, nullptr, &p);
    note("V06 vkCreateGraphicsPipelines(dual_source=%d) -> %s",
         dual_source ? 1 : 0, vk_result_str(r));
    return p;
}

} // namespace

void
v06_run()
{
    const V03Layouts *L = v03_layouts();
    if (L == nullptr) {
        check("V06", false, "raster layouts unavailable");
        return;
    }
    probe_log("--- V06 genuine DYNAMIC_RENDER_PARAMS texture indexing ---");

    /* Textures at 0..3 and one sparse high index. All 1x1 so addressing cannot
     * change the sampled texel; only the descriptor index selects the color. */
    const uint8_t colors[5][4] = {
        {255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255},
        {255, 255, 0, 255}, {255, 0, 255, 255},
    };
    const uint32_t indices[5] = {0, 1, 2, 3, 8191};
    ProbeImage textures[5] = {};
    for (int i = 0; i < 5; ++i) {
        if (!probe_create_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                                VK_IMAGE_USAGE_SAMPLED_BIT, colors[i],
                                &textures[i])) {
            check("V06a", false, "texture creation failed");
            return;
        }
    }

    ProbeImage target = {};
    if (!probe_create_image(kDim, kDim, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, nullptr,
                            &target)) {
        check("V06a", false, "render target creation failed");
        return;
    }
    VkRenderPass pass = VK_NULL_HANDLE;
    VkFramebuffer fb = VK_NULL_HANDLE;
    if (!create_pass(target.view, &pass, &fb)) {
        check("V06a", false, "render pass/framebuffer failed");
        return;
    }
    check("V06a", true, "one-attachment 32x32 render pass");

    ProbeBuffer ubo = {}, instance_rdp = {}, rdptiles = {}, gputiles = {},
               render_indices = {}, dynamic_params = {}, fb_params = {},
               dummy_ssbo = {}, vertex_buffer = {};
    ProbeImage dummy_storage = {}, dummy_sampled = {};
    bool ok =
        probe_create_buffer(256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &ubo) &&
        probe_create_buffer(128, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &instance_rdp) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &rdptiles) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &gputiles) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &render_indices) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &dynamic_params) &&
        probe_create_buffer(20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &fb_params) &&
        probe_create_buffer(256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                     VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT,
                            &dummy_ssbo) &&
        probe_create_image(1, 1, VK_FORMAT_R32G32B32A32_SFLOAT,
                           VK_IMAGE_USAGE_STORAGE_BIT, nullptr, &dummy_storage) &&
        probe_create_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_SAMPLED_BIT, nullptr, &dummy_sampled);
    check("V06b", ok, "common-set backing buffers/images created");
    if (!ok)
        return;

    FramebufferParams fbp = {{static_cast<float>(kDim), static_cast<float>(kDim)}, {1.0f, 1.0f}, 0.0f};
    probe_upload(&fb_params, &fbp, sizeof(fbp));

    RenderIndices ri = {0, 0, 0, 1, 0};
    probe_upload(&render_indices, &ri, sizeof(ri));

    RenderParams rp = {};
    // One-cycle mode reads the second-cycle mux fields. D1 = TEXEL0 at H bits
    // 6..8; A/B/C stay zero, so (0-0)*0 + TEXEL0 = TEXEL0.
    rp.ccL = 0;
    rp.ccH = 1u << 6;
    rp.flags = 1u << 17; // usesTexture0
    probe_upload(&dynamic_params, &rp, sizeof(rp));

    RDPTile tile = {};
    tile.fmt = 0;
    tile.siz = 3;
    tile.masks = 1;
    tile.maskt = 1;
    tile.uls = 0.0f;
    tile.ult = 0.0f;
    tile.lrs = 1.0f;
    tile.lrt = 1.0f;
    tile.cms = 0;
    tile.cmt = 0;
    probe_upload(&rdptiles, &tile, sizeof(tile));

    GPUTile gpu = {};
    gpu.ulScale[0] = gpu.ulScale[1] = 1.0f;
    gpu.tcScale[0] = gpu.tcScale[1] = 1.0f;
    gpu.texelMask[0] = gpu.texelMask[1] = 0xFFFFFFFFu;
    gpu.textureIndex = 0;
    gpu.textureDimensions[0] = gpu.textureDimensions[1] = gpu.textureDimensions[2] = 1.0f;
    probe_upload(&gputiles, &gpu, sizeof(gpu));

    VkDescriptorPoolSize ps[6] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 24},
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 8},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 32},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 * kTextureCount + 8},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 18},
    };
    VkDescriptorPool pool = make_pool(ps, 6, 5, true);
    VkDescriptorSet sets[4] = {};
    if (pool == VK_NULL_HANDLE ||
        !alloc_set(pool, L->common, UINT32_MAX, &sets[0]) ||
        !alloc_set(pool, L->texture, kTextureCount, &sets[1]) ||
        !alloc_set(pool, L->texture, kTextureCount, &sets[2]) ||
        !alloc_set(pool, L->framebuffer, UINT32_MAX, &sets[3])) {
        check("V06c", false, "descriptor pool/sets failed");
        return;
    }
    check("V06c", true, "common + 2x8192 variable + framebuffer sets");

    VkBufferView texel_view = probe_buffer_view(dummy_ssbo.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkDescriptorBufferInfo ubo_info = {ubo.buffer, 0, 256};
    VkDescriptorBufferInfo ssbo_info = {dummy_ssbo.buffer, 0, VK_WHOLE_SIZE};
    VkDescriptorImageInfo storage_info = {VK_NULL_HANDLE, dummy_storage.view, VK_IMAGE_LAYOUT_GENERAL};
    VkDescriptorImageInfo sampled_info = {VK_NULL_HANDLE, dummy_sampled.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    VkWriteDescriptorSet writes[66] = {};
    uint32_t wc = 0;
    auto add_buf = [&](uint32_t b, VkDescriptorType t, const VkDescriptorBufferInfo *i) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[0]; w.dstBinding = b; w.descriptorCount = 1;
        w.descriptorType = t; w.pBufferInfo = i;
    };
    auto add_img = [&](uint32_t b, VkDescriptorType t, const VkDescriptorImageInfo *i) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[0]; w.dstBinding = b; w.descriptorCount = 1;
        w.descriptorType = t; w.pImageInfo = i;
    };
    add_buf(1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo_info);
    VkDescriptorBufferInfo real[5] = {
        {instance_rdp.buffer, 0, VK_WHOLE_SIZE},
        {rdptiles.buffer, 0, VK_WHOLE_SIZE},
        {gputiles.buffer, 0, VK_WHOLE_SIZE},
        {render_indices.buffer, 0, VK_WHOLE_SIZE},
        {dynamic_params.buffer, 0, VK_WHOLE_SIZE},
    };
    for (uint32_t b = 2; b <= 6; ++b)
        add_buf(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &real[b - 2]);
    add_buf(25, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo_info);
    for (uint32_t b = 27; b <= 40; ++b)
        add_buf(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &ssbo_info);
    for (uint32_t b = 41; b <= 44; ++b) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[0]; w.dstBinding = b; w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        w.pTexelBufferView = &texel_view;
    }
    for (uint32_t b = 45; b <= 66; ++b)
        add_img(b, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &storage_info);
    add_img(67, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &sampled_info);
    vkUpdateDescriptorSets(g_dev.device, wc, writes, 0, nullptr);
    check("V06d", wc == 48, "common set writable ranges=%u", wc);

    VkWriteDescriptorSet fw[3] = {};
    VkDescriptorBufferInfo fbi = {fb_params.buffer, 0, VK_WHOLE_SIZE};
    for (int i = 0; i < 3; ++i) {
        fw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        fw[i].dstSet = sets[3];
        fw[i].dstBinding = static_cast<uint32_t>(i);
        fw[i].descriptorCount = 1;
        fw[i].descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                      : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        fw[i].pBufferInfo = i == 0 ? &fbi : nullptr;
        fw[i].pImageInfo = i == 0 ? nullptr : &sampled_info;
    }
    vkUpdateDescriptorSets(g_dev.device, 3, fw, 0, nullptr);

    for (int i = 0; i < 5; ++i) {
        VkDescriptorImageInfo info = {VK_NULL_HANDLE, textures[i].view,
                                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet w = {};
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[1];
        w.dstBinding = 0;
        w.dstArrayElement = indices[i];
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        w.pImageInfo = &info;
        vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
    }
    // Set 2 (gTMEM) is intentionally left partially bound: this state never
    // decodes TMEM, and binding a 2D RGBA8 view to a 1D-uint array is invalid.
    // A future TMEM fixture must create a 1D R32_UINT view.
    check("V06e2", true, "gTMEM set left partially bound (not accessed)");
    check("V06e", true, "sparse textures at 0..3 and 8191");

    const Vertex verts[3] = {
        {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.5f, 0.25f, 0.125f, 0.5f},
        {64.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.5f, 0.25f, 0.125f, 0.5f},
        {0.0f, 64.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.5f, 0.25f, 0.125f, 0.5f},
    };
    if (!probe_create_buffer(sizeof(verts), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vertex_buffer)) {
        check("V06f", false, "vertex buffer failed");
        return;
    }
    probe_upload(&vertex_buffer, verts, sizeof(verts));

    VkShaderModule vs = probe_shader_module(RasterVSDynamicBlobSPIRV,
                                            RasterVSDynamicBlobSPIRV_size, "RasterVSDynamic");
    VkShaderModule fs = probe_shader_module(RasterPSDynamicBlobSPIRV,
                                            RasterPSDynamicBlobSPIRV_size, "RasterPSDynamic");
    check("V06f", vs != VK_NULL_HANDLE && fs != VK_NULL_HANDLE,
          "genuine dynamic shader modules");

    VkPipeline pipeline = create_raster_pipeline(L, pass, vs, fs, false);
    VkPipeline dual = create_raster_pipeline(L, pass, vs, fs, true);
    check("V06g", pipeline != VK_NULL_HANDLE && dual != VK_NULL_HANDLE,
          "dynamic and dual-source pipelines");

    RasterParams pc = {0, {0, 0, 0}, {1.0f, 1.0f}, {0.0f, 0.0f}};
    DrawJob job = {};
    job.pass = pass;
    job.framebuffer = fb;
    job.pipeline = pipeline;
    job.layout = L->raster_pipeline;
    job.sets = sets;
    job.set_count = 4;
    job.extent = {kDim, kDim};
    job.push = &pc;
    job.push_size = sizeof(pc);
    job.vertex_buffer = vertex_buffer.buffer;
    job.vertex_count = 3;
    job.clear.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    job.host_written = gputiles.buffer;

    int bad_total = 0;
    for (int i = 0; i < 5; ++i) {
        gpu.textureIndex = indices[i];
        probe_upload(&gputiles, &gpu, sizeof(gpu));
        if (!probe_submit("V06 draw", record_draw, &job)) {
            check("V06h", false, "draw index %u submit failed", indices[i]);
            bad_total++;
            continue;
        }
        uint8_t out[kDim * kDim * 4] = {};
        if (!probe_read_image(&target, out, sizeof(out))) {
            check("V06h", false, "readback index %u failed", indices[i]);
            bad_total++;
            continue;
        }
        int bad = 0;
        for (uint32_t p = 0; p < kDim * kDim; ++p) {
            const uint8_t *q = out + p * 4;
            if (!(q[0] == colors[i][0] && q[1] == colors[i][1] &&
                  q[2] == colors[i][2] && q[3] == 7))
                bad++;
        }
        bad_total += bad;
        check("V06h", bad == 0,
              "index %u -> all %u pixels (%u,%u,%u,7); mismatches=%d sample=%u,%u,%u,%u",
              indices[i], kDim * kDim, colors[i][0], colors[i][1], colors[i][2],
              bad, out[0], out[1], out[2], out[3]);
    }

    /* Production shape: RT64 ends the texture set with the live cache size, not
     * the declared 8192. Allocate a small variable-count set and draw the same
     * runtime index through it. */
    VkDescriptorSet small_set = VK_NULL_HANDLE;
    if (alloc_set(pool, L->texture, 4, &small_set)) {
        for (int i = 0; i < 4; ++i) {
            VkDescriptorImageInfo info = {VK_NULL_HANDLE, textures[i].view,
                                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet w = {};
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = small_set;
            w.dstBinding = 0;
            w.dstArrayElement = static_cast<uint32_t>(i);
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            w.pImageInfo = &info;
            vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
        }
        VkDescriptorSet small_sets[4] = {sets[0], small_set, sets[2], sets[3]};
        gpu.textureIndex = 3;
        probe_upload(&gputiles, &gpu, sizeof(gpu));
        job.sets = small_sets;
        if (probe_submit("V06 small-set draw", record_draw, &job)) {
            uint8_t out[kDim * kDim * 4] = {};
            if (probe_read_image(&target, out, sizeof(out))) {
                int bad = 0;
                for (uint32_t p = 0; p < kDim * kDim; ++p) {
                    const uint8_t *q = out + p * 4;
                    if (!(q[0] == colors[3][0] && q[1] == colors[3][1] &&
                          q[2] == colors[3][2] && q[3] == 7))
                        bad++;
                }
                check("V06j", bad == 0,
                      "variable-count 4 set, index 3 -> yellow; mismatches=%d", bad);
            } else {
                check("V06j", false, "variable-count set readback failed");
            }
        } else {
            check("V06j", false, "variable-count set draw failed");
        }
        job.sets = sets;
    } else {
        check("V06j", false, "variable-count 4 set allocation failed");
    }

    /* V04-5 oracle correction: one attachment + dual-source blend.
     * The second output (Location 0 Index 1) must feed blending for attachment 0.
     * SHADE + FORCE_BL/framebuffer/second-source-one makes resultColor the SHADE
     * RGB with alpha 7/255, and resultAlpha=(1,1,1,7/255). With SRC1_COLOR /
     * SRC1_ALPHA / ZERO the expected attachment 0 is (128,64,32,0). If the
     * driver ignores Index 1 and supplies a default second source of 1, the
     * alpha is 7 - a discriminating failure. */
    if (dual != VK_NULL_HANDLE) {
        RenderParams shade = {};
        // One-cycle D1 = SHADE (color and alpha) at H bits 6..8 and 0..2.
        // omL: FORCE_BL | M0=PM_FRAMEBUFFER_COLOR | B0=B_ONE makes
        // Blender::usesAlphaBlend true and stores the coverage alpha 7/255 in
        // resultAlpha.a, while resultColor.rgb stays the SHADE color.
        shade.ccL = 0;
        shade.ccH = (4u << 6) | 4u;
        shade.omL = 0x484000u;
        shade.flags = 0;
        probe_upload(&dynamic_params, &shade, sizeof(shade));
        job.pipeline = dual;
        job.host_written = dynamic_params.buffer;
        if (probe_submit("V06 dual-source draw", record_draw, &job)) {
            uint8_t out[kDim * kDim * 4] = {};
            if (probe_read_image(&target, out, sizeof(out))) {
                int bad = 0;
                for (uint32_t p = 0; p < kDim * kDim; ++p) {
                    const uint8_t *q = out + p * 4;
                    if (!(q[0] == 128 && q[1] == 64 && q[2] == 32 && q[3] == 0))
                        bad++;
                }
                check("V06i", bad == 0,
                      "dual-source attachment0 all (128,64,32,0); mismatches=%d sample=%u,%u,%u,%u",
                      bad, out[0], out[1], out[2], out[3]);
            } else {
                check("V06i", false, "dual-source readback failed");
            }
        } else {
            check("V06i", false, "dual-source draw submit failed");
        }
    }

    note("V06 cleanup: pipeline");
    if (pipeline != VK_NULL_HANDLE) vkDestroyPipeline(g_dev.device, pipeline, nullptr);
    if (dual != VK_NULL_HANDLE) vkDestroyPipeline(g_dev.device, dual, nullptr);
    if (vs != VK_NULL_HANDLE) vkDestroyShaderModule(g_dev.device, vs, nullptr);
    if (fs != VK_NULL_HANDLE) vkDestroyShaderModule(g_dev.device, fs, nullptr);
    probe_destroy_buffer(&vertex_buffer);
    probe_destroy_buffer_view(texel_view);
    probe_destroy_buffer_traced(&ubo, "v06_ubo");
    probe_destroy_buffer_traced(&instance_rdp, "v06_instance_rdp");
    probe_destroy_buffer_traced(&rdptiles, "v06_rdptiles");
    probe_destroy_buffer_traced(&gputiles, "v06_gputiles");
    probe_destroy_buffer_traced(&render_indices, "v06_render_indices");
    probe_destroy_buffer_traced(&dynamic_params, "v06_dynamic_params");
    probe_destroy_buffer_traced(&fb_params, "v06_fb_params");
    probe_destroy_buffer_traced(&dummy_ssbo, "v06_dummy_ssbo");
    vkDestroyFramebuffer(g_dev.device, fb, nullptr);
    vkDestroyRenderPass(g_dev.device, pass, nullptr);
    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
    for (auto &t : textures) probe_destroy_image(&t);
    probe_destroy_image(&dummy_storage);
    probe_destroy_image(&dummy_sampled);
    probe_destroy_image(&target);
    probe_log("[i] V06 dynamic-index mismatches=%d", bad_total);
}
