/**
 * @file v04.cpp
 * @brief V04: execute genuine pinned RT64 SPIR-V on the physical device.
 *
 * Fixtures, in increasing descriptor pressure:
 *   V04-1 HistogramClearCS          compute, 1 SSBO, byte-exact
 *   V04-2 FbWriteColorCS            compute, storage texel buffer + sampled image
 *   V04-3 RSPProcessCS              compute, 12 uniform texel + 9 SSBO
 *   V04-4 VideoInterfacePSRegular   graphics, sampled image + sampler
 *   V04-5 RasterVSSpecConstant/PSSpecConstant
 *                                   graphics, 4 sets, 2x8192 sampled images,
 *                                   66-range common set, 4 storage texel buffers
 *
 * Shader blobs are the pinned M02 build artifacts; they are linked, not
 * regenerated, and their hashes are recorded next to the NRO.
 */

#include "probe.h"
#include "v03.h"

#include <cmath>
#include <cstdio>
#include <cstring>

/* Pinned M02 build artifacts, compiled from RT64 `9166076` by the M02 desktop
 * build. The generated .c files define these globals. */
extern "C" {
extern const char HistogramClearCSBlobSPIRV[];
extern const size_t HistogramClearCSBlobSPIRV_size;
extern const char FbWriteColorCSBlobSPIRV[];
extern const size_t FbWriteColorCSBlobSPIRV_size;
extern const char RSPProcessCSBlobSPIRV[];
extern const size_t RSPProcessCSBlobSPIRV_size;
extern const char VideoInterfacePSRegularBlobSPIRV[];
extern const size_t VideoInterfacePSRegularBlobSPIRV_size;
extern const char FullScreenVSBlobSPIRV[];
extern const size_t FullScreenVSBlobSPIRV_size;
extern const char RasterVSSpecConstantBlobSPIRV[];
extern const size_t RasterVSSpecConstantBlobSPIRV_size;
extern const char RasterPSSpecConstantBlobSPIRV[];
extern const size_t RasterPSSpecConstantBlobSPIRV_size;
}

/* RT64 shared constants (lib/rt64/src/shared/rt64_f3d_defines.h). */
enum {
    G_IM_FMT_RGBA = 0,
    G_IM_SIZ_32b = 3,
};

namespace {

/* ----------------------------------------------------------------------- */
/* Descriptor helpers                                                      */
/* ----------------------------------------------------------------------- */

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
        note("vkCreateDescriptorPool -> %s", vk_result_str(r));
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
        vc.sType =
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
        vc.descriptorSetCount = 1;
        vc.pDescriptorCounts = &variable_count;
        ai.pNext = &vc;
    }

    const VkResult r = vkAllocateDescriptorSets(g_dev.device, &ai, out);
    return r == VK_SUCCESS;
}

void
write_buffer(VkDescriptorSet set, uint32_t binding, VkDescriptorType type,
             VkBuffer buffer, VkDeviceSize range, VkDescriptorBufferInfo *store)
{
    store->buffer = buffer;
    store->offset = 0;
    store->range = range;

    VkWriteDescriptorSet w = {};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set;
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = type;
    w.pBufferInfo = store;
    vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
}

void
write_image(VkDescriptorSet set, uint32_t binding, VkDescriptorType type,
            VkImageView view, VkImageLayout layout, VkDescriptorImageInfo *store)
{
    store->imageView = view;
    store->imageLayout = layout;
    store->sampler = VK_NULL_HANDLE;

    VkWriteDescriptorSet w = {};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set;
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = type;
    w.pImageInfo = store;
    vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
}

void
write_texel(VkDescriptorSet set, uint32_t binding, VkBufferView view)
{
    VkWriteDescriptorSet w = {};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set;
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
    w.pTexelBufferView = &view;
    vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
}

/* ----------------------------------------------------------------------- */
/* Submission helpers                                                      */
/* ----------------------------------------------------------------------- */

struct DispatchJob {
    VkPipeline pipeline;
    VkPipelineLayout layout;
    VkDescriptorSet sets[2];
    uint32_t set_count;
    uint32_t groups[3];
    const void *push;
    uint32_t push_size;
    VkBuffer barrier_buffer;
};

void
record_dispatch(VkCommandBuffer cmd, void *user)
{
    DispatchJob *j = static_cast<DispatchJob *>(user);

    if (j->barrier_buffer != VK_NULL_HANDLE) {
        VkBufferMemoryBarrier b = {};
        b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        b.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.buffer = j->barrier_buffer;
        b.offset = 0;
        b.size = VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_HOST_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0,
                             nullptr, 1, &b, 0, nullptr);
    }

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, j->pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, j->layout, 0,
                            j->set_count, j->sets, 0, nullptr);
    if (j->push != nullptr && j->push_size > 0) {
        vkCmdPushConstants(cmd, j->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           j->push_size, j->push);
    }
    vkCmdDispatch(cmd, j->groups[0], j->groups[1], j->groups[2]);
}

bool
dispatch_once(const char *label, DispatchJob *job)
{
    return probe_submit(label, record_dispatch, job);
}

/* ----------------------------------------------------------------------- */
/* V04-1 HistogramClearCS                                                  */
/* ----------------------------------------------------------------------- */

/*
 * Source: shaders/HistogramClearCS.hlsl, workgroup 8x8x1:
 *   LuminanceHistogram.Store(threadId.x * threadId.y, 0);
 *
 * The pinned SPIR-V lowers the byte address `x*y` to the uint word index
 * `(x*y) >> 2` (word 142: OpShiftRightLogical %20 %19 %const2) and stores zero
 * there. With a 1x1x1 dispatch the product set is {0..10,12,14,15,16,18,20,
 * 21,24,25,28,30,35,36,42,49}, so the written word indices are
 * {0..10,12} and words 11 and 13..15 keep 0xFFFFFFFF. That is the CPU
 * reference; the first hardware run confirmed exactly this pattern.
 */
void
v04_histogram(const V03Layouts *L)
{
    probe_log("--- V04-1 HistogramClearCS ---");

    ProbeBuffer buf = {};
    if (!probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &buf)) {
        check("V04-1", false, "storage buffer creation failed");
        return;
    }
    std::memset(buf.mapped, 0xFF, 64);

    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPool pool = make_pool(&ps, 1, 1, false);
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (pool == VK_NULL_HANDLE || !alloc_set(pool, L->histogram, UINT32_MAX, &set)) {
        check("V04-1", false, "descriptor set allocation failed");
        return;
    }

    VkDescriptorBufferInfo bi = {};
    write_buffer(set, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, buf.buffer,
                 VK_WHOLE_SIZE, &bi);

    VkShaderModule module = probe_shader_module(
        HistogramClearCSBlobSPIRV, HistogramClearCSBlobSPIRV_size,
        "HistogramClearCS");
    check("V04-1a", module != VK_NULL_HANDLE, "HistogramClearCS shader module");

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (module != VK_NULL_HANDLE) {
        const double tp = probe_ms();
        pipeline = probe_compute_pipeline(module, L->histogram_pipeline, nullptr,
                                          "HistogramClearCS");
        note("V05 pipeline: HistogramClearCS compute %.2f ms", probe_ms() - tp);
        check("V04-1b", pipeline != VK_NULL_HANDLE,
              "compute pipeline (1 SSBO, 8x8x1)");
    }

    bool submitted = false;
    if (pipeline != VK_NULL_HANDLE) {
        DispatchJob job = {};
        job.pipeline = pipeline;
        job.layout = L->histogram_pipeline;
        job.sets[0] = set;
        job.set_count = 1;
        job.groups[0] = 1;
        job.groups[1] = 1;
        job.groups[2] = 1;
        job.barrier_buffer = buf.buffer;
        submitted = dispatch_once("HistogramClearCS dispatch", &job);
        check("V04-1c", submitted, "dispatch 1x1x1 executed");
    }

    if (submitted) {
        const uint8_t *bytes = static_cast<const uint8_t *>(buf.mapped);
        char observed[128];
        int pos = 0;
        for (int i = 0; i < 16; i++) {
            pos += std::snprintf(observed + pos, sizeof(observed) - pos,
                                 "%02x ", bytes[i]);
        }

        /* CPU reference from the instruction stream: word index = (x*y) >> 2. */
        uint8_t expected[64];
        std::memset(expected, 0xFF, sizeof(expected));
        for (uint32_t x = 0; x < 8; x++) {
            for (uint32_t y = 0; y < 8; y++) {
                const uint32_t index = (x * y) >> 2;
                std::memset(expected + index * 4, 0, 4);
            }
        }

        bool equal = (std::memcmp(bytes, expected, 64) == 0);
        check("V04-1d", equal,
              "output matches CPU reference; observed[0..15]=%s", observed);
        if (!equal) {
            for (int i = 0; i < 16; i++)
                note("word[%d]=0x%08x expected=0x%08x", i,
                     reinterpret_cast<const uint32_t *>(bytes)[i],
                     reinterpret_cast<const uint32_t *>(expected)[i]);
        }
    }

    if (pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, pipeline, nullptr);
    if (module != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, module, nullptr);
    if (pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
    probe_destroy_buffer(&buf);
}

/* ----------------------------------------------------------------------- */
/* V04-2 FbWriteColorCS                                                    */
/* ----------------------------------------------------------------------- */

/*
 * Source: shaders/FbWriteColorCS.hlsl, workgroup 8x8x1.
 * With siz = G_IM_SIZ_32b (3) and fmt = G_IM_FMT_RGBA (0) the shader path is
 * Float4ToRGBA32 then EndianSwapUINT32, which stores the RGBA8 bytes in
 * R,G,B,A order. So the storage texel buffer must contain exactly the input
 * image's bytes, row-major.
 */
void
v04_fbwrite(const V03Layouts *L)
{
    probe_log("--- V04-2 FbWriteColorCS ---");

    const uint32_t kDim = 4;
    uint8_t input[16 * 4];
    for (uint32_t i = 0; i < 16; i++) {
        input[i * 4 + 0] = static_cast<uint8_t>(i * 16 + 1);
        input[i * 4 + 1] = static_cast<uint8_t>(255 - i * 7);
        input[i * 4 + 2] = static_cast<uint8_t>(i * 3 + 5);
        input[i * 4 + 3] = static_cast<uint8_t>(i % 2 ? 0 : 255);
    }

    ProbeImage image = {};
    if (!probe_create_image(kDim, kDim, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_SAMPLED_BIT, input, &image)) {
        check("V04-2", false, "input image creation failed");
        return;
    }

    ProbeBuffer output = {};
    if (!probe_create_buffer(16 * 4, VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT,
                             &output)) {
        check("V04-2", false, "output texel buffer creation failed");
        return;
    }
    std::memset(output.mapped, 0xCD, 64);

    VkBufferView out_view = probe_buffer_view(
        output.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    check("V04-2a", out_view != VK_NULL_HANDLE,
          "R32_UINT storage texel buffer view");

    const VkDescriptorPoolSize ps[2] = {
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
    };
    VkDescriptorPool pool = make_pool(ps, 2, 2, false);
    VkDescriptorSet sets[2] = {};
    bool allocated = pool != VK_NULL_HANDLE &&
                     alloc_set(pool, L->fbwrite_buffer, UINT32_MAX, &sets[0]) &&
                     alloc_set(pool, L->fbwrite_texture, UINT32_MAX, &sets[1]);
    check("V04-2b", allocated, "2 descriptor sets allocated");
    if (!allocated)
        return;

    write_texel(sets[0], 1, out_view);
    VkDescriptorImageInfo ii = {};
    write_image(sets[1], 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, image.view,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, &ii);

    /* FbCommonCB: offset(0,0), resolution(4,4), fmt=RGBA, siz=32b,
     * ditherPattern=0, ditherRandomSeed=0, usesHDR=0. */
    struct {
        uint32_t offset[2];
        uint32_t resolution[2];
        uint32_t fmt;
        uint32_t siz;
        uint32_t dither_pattern;
        uint32_t dither_seed;
        uint32_t uses_hdr;
    } pc = {{0, 0}, {kDim, kDim}, G_IM_FMT_RGBA, G_IM_SIZ_32b, 0, 0, 0};

    VkShaderModule module = probe_shader_module(
        FbWriteColorCSBlobSPIRV, FbWriteColorCSBlobSPIRV_size, "FbWriteColorCS");
    check("V04-2c", module != VK_NULL_HANDLE, "FbWriteColorCS shader module");

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (module != VK_NULL_HANDLE) {
        const double tp = probe_ms();
        pipeline = probe_compute_pipeline(module, L->fbwrite_pipeline, nullptr,
                                          "FbWriteColorCS");
        note("V05 pipeline: FbWriteColorCS compute %.2f ms", probe_ms() - tp);
        check("V04-2d", pipeline != VK_NULL_HANDLE,
              "compute pipeline (storage texel + sampled image)");
    }

    bool submitted = false;
    if (pipeline != VK_NULL_HANDLE) {
        DispatchJob job = {};
        job.pipeline = pipeline;
        job.layout = L->fbwrite_pipeline;
        job.sets[0] = sets[0];
        job.sets[1] = sets[1];
        job.set_count = 2;
        job.groups[0] = 1;
        job.groups[1] = 1;
        job.groups[2] = 1;
        job.push = &pc;
        job.push_size = sizeof(pc);
        job.barrier_buffer = output.buffer;
        submitted = dispatch_once("FbWriteColorCS dispatch", &job);
        check("V04-2e", submitted, "dispatch 1x1x1 executed");
    }

    /* Both descriptor sets must be bound: the shader reads set 0 binding 1
     * (storage texel buffer) and set 1 binding 0 (sampled image). */
    if (submitted) {
        const uint8_t *bytes = static_cast<const uint8_t *>(output.mapped);
        bool equal = true;
        int first = -1;
        for (int i = 0; i < 64; i++) {
            if (bytes[i] != input[i]) {
                equal = false;
                if (first < 0)
                    first = i;
            }
        }
        check("V04-2f", equal,
              "output equals input RGBA8 bytes (first mismatch index=%d)", first);
        if (!equal) {
            for (int i = 0; i < 64; i += 4)
                note("texel[%d] got %02x%02x%02x%02x expected %02x%02x%02x%02x",
                     i / 4, bytes[i], bytes[i + 1], bytes[i + 2], bytes[i + 3],
                     input[i], input[i + 1], input[i + 2], input[i + 3]);
        }
    }

    if (pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, pipeline, nullptr);
    if (module != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, module, nullptr);
    probe_destroy_buffer_view(out_view);
    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
    probe_destroy_buffer(&output);
    probe_destroy_image(&image);
}

/* ----------------------------------------------------------------------- */
/* V04-3 RSPProcessCS                                                      */
/* ----------------------------------------------------------------------- */

/* Shared layouts (lib/rt64/src/shared/): RSPViewport = 2x float3, stride 24;
 * RSPFog = 2 floats; RSPLight = 3x float4 + 3 floats; RSPLookAt = 2x float3;
 * mat4 = 64 B. Verified against the SPIR-V member offsets. */
struct Vec3 {
    float x, y, z;
};

void
v04_rsp(const V03Layouts *L)
{
    probe_log("--- V04-3 RSPProcessCS ---");

    /* One vertex, identity transforms, no fog, no lights. */
    const float src_pos[3] = {1.0f, 2.0f, 3.0f};
    const float src_vel[3] = {0.0f, 0.0f, 0.0f};
    const float src_tc[2] = {0.25f, 0.75f};
    const float src_tc_vel[2] = {0.0f, 0.0f};
    const uint32_t src_col[4] = {255, 128, 64, 255};
    const int32_t src_norm[4] = {0, 0, 127, 0};
    const uint32_t idx0 = 0;
    const uint32_t light_counts = 0;

    ProbeBuffer b_pos, b_vel, b_tc, b_tcvel, b_col, b_norm;
    ProbeBuffer b_vpidx, b_widx, b_fogidx, b_lightidx, b_lightcnt, b_lookidx;
    ProbeBuffer b_viewport, b_fog, b_light, b_lookat, b_viewproj, b_world;
    ProbeBuffer b_dstpos, b_dsttc, b_dstcol;

    bool created =
        probe_create_buffer(sizeof(src_pos), VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_pos) &&
        probe_create_buffer(sizeof(src_vel), VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_vel) &&
        probe_create_buffer(sizeof(src_tc), VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_tc) &&
        probe_create_buffer(sizeof(src_tc_vel), VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_tcvel) &&
        probe_create_buffer(sizeof(src_col), VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_col) &&
        probe_create_buffer(sizeof(src_norm), VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_norm) &&
        probe_create_buffer(4, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_vpidx) &&
        probe_create_buffer(4, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_widx) &&
        probe_create_buffer(4, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_fogidx) &&
        probe_create_buffer(4, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_lightidx) &&
        probe_create_buffer(4, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_lightcnt) &&
        probe_create_buffer(4, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT, &b_lookidx) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_viewport) &&
        probe_create_buffer(8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_fog) &&
        probe_create_buffer(48, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_light) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_lookat) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_viewproj) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_world) &&
        probe_create_buffer(16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_dstpos) &&
        probe_create_buffer(8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_dsttc) &&
        probe_create_buffer(16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b_dstcol);
    check("V04-3a", created, "21 buffers created (12 uniform texel, 9 storage)");
    if (!created)
        return;

    probe_upload(&b_pos, src_pos, sizeof(src_pos));
    probe_upload(&b_vel, src_vel, sizeof(src_vel));
    probe_upload(&b_tc, src_tc, sizeof(src_tc));
    probe_upload(&b_tcvel, src_tc_vel, sizeof(src_tc_vel));
    probe_upload(&b_col, src_col, sizeof(src_col));
    probe_upload(&b_norm, src_norm, sizeof(src_norm));
    probe_upload(&b_vpidx, &idx0, 4);
    probe_upload(&b_widx, &idx0, 4);
    probe_upload(&b_fogidx, &idx0, 4);
    probe_upload(&b_lightidx, &idx0, 4);
    probe_upload(&b_lightcnt, &light_counts, 4);
    probe_upload(&b_lookidx, &idx0, 4);

    const Vec3 scale = {0.5f, 0.5f, 0.5f};
    const Vec3 translate = {0.25f, 0.25f, 0.25f};
    std::memcpy(b_viewport.mapped, &scale, 12);
    std::memcpy(static_cast<uint8_t *>(b_viewport.mapped) + 12, &translate, 12);

    float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    probe_upload(&b_viewproj, identity, sizeof(identity));
    probe_upload(&b_world, identity, sizeof(identity));

    VkBufferView v_pos = probe_buffer_view(b_pos.buffer, VK_FORMAT_R32_SFLOAT, 0, VK_WHOLE_SIZE);
    VkBufferView v_vel = probe_buffer_view(b_vel.buffer, VK_FORMAT_R32_SFLOAT, 0, VK_WHOLE_SIZE);
    VkBufferView v_tc = probe_buffer_view(b_tc.buffer, VK_FORMAT_R32_SFLOAT, 0, VK_WHOLE_SIZE);
    VkBufferView v_tcvel = probe_buffer_view(b_tcvel.buffer, VK_FORMAT_R32_SFLOAT, 0, VK_WHOLE_SIZE);
    VkBufferView v_col = probe_buffer_view(b_col.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_norm = probe_buffer_view(b_norm.buffer, VK_FORMAT_R32_SINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_vpidx = probe_buffer_view(b_vpidx.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_widx = probe_buffer_view(b_widx.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_fogidx = probe_buffer_view(b_fogidx.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_lightidx = probe_buffer_view(b_lightidx.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_lightcnt = probe_buffer_view(b_lightcnt.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);
    VkBufferView v_lookidx = probe_buffer_view(b_lookidx.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);

    check("V04-3b",
          v_pos && v_vel && v_tc && v_tcvel && v_col && v_norm && v_vpidx &&
              v_widx && v_fogidx && v_lightidx && v_lightcnt && v_lookidx,
          "12 uniform texel buffer views");

    VkDescriptorPoolSize ps[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 12},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 9},
    };
    VkDescriptorPool pool = make_pool(ps, 2, 1, false);
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (pool == VK_NULL_HANDLE || !alloc_set(pool, L->rsp, UINT32_MAX, &set)) {
        check("V04-3c", false, "RSP descriptor set allocation failed");
        return;
    }
    check("V04-3c", true, "RSP descriptor set (21 ranges) allocated");

    /* Bindings 1..12 are texel buffers, 13..21 storage buffers. Writes must be
     * issued after each view/buffer info is initialised; the arrays below keep
     * the pointed-to info alive for the call. */
    VkBufferView views[12] = {v_pos, v_vel, v_tc, v_tcvel, v_col, v_norm,
                              v_vpidx, v_widx, v_fogidx, v_lightidx,
                              v_lightcnt, v_lookidx};
    VkWriteDescriptorSet writes[21] = {};
    for (uint32_t i = 0; i < 12; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set;
        writes[i].dstBinding = i + 1;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
        writes[i].pTexelBufferView = &views[i];
    }

    VkBuffer storage[9] = {b_viewport.buffer, b_fog.buffer, b_light.buffer,
                           b_lookat.buffer, b_viewproj.buffer, b_world.buffer,
                           b_dstpos.buffer, b_dsttc.buffer, b_dstcol.buffer};
    VkDescriptorBufferInfo infos[9] = {};
    for (uint32_t i = 0; i < 9; i++) {
        infos[i].buffer = storage[i];
        infos[i].offset = 0;
        infos[i].range = VK_WHOLE_SIZE;
        writes[12 + i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[12 + i].dstSet = set;
        writes[12 + i].dstBinding = 13 + i;
        writes[12 + i].descriptorCount = 1;
        writes[12 + i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[12 + i].pBufferInfo = &infos[i];
    }
    vkUpdateDescriptorSets(g_dev.device, 21, writes, 0, nullptr);
    check("V04-3d", true, "21 descriptor ranges written");

    struct {
        uint32_t vertex_start;
        uint32_t vertex_count;
        float prev_weight;
        float cur_weight;
    } pc = {0, 1, 0.0f, 1.0f};

    VkShaderModule module = probe_shader_module(
        RSPProcessCSBlobSPIRV, RSPProcessCSBlobSPIRV_size, "RSPProcessCS");
    check("V04-3e", module != VK_NULL_HANDLE, "RSPProcessCS shader module");

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (module != VK_NULL_HANDLE) {
        const double tp = probe_ms();
        pipeline = probe_compute_pipeline(module, L->rsp_pipeline, nullptr,
                                          "RSPProcessCS");
        note("V05 pipeline: RSPProcessCS compute %.2f ms", probe_ms() - tp);
        check("V04-3f", pipeline != VK_NULL_HANDLE,
              "compute pipeline (21 ranges, 64x1x1)");
    }

    bool submitted = false;
    if (pipeline != VK_NULL_HANDLE) {
        DispatchJob job = {};
        job.pipeline = pipeline;
        job.layout = L->rsp_pipeline;
        job.sets[0] = set;
        job.set_count = 1;
        job.groups[0] = 1;
        job.groups[1] = 1;
        job.groups[2] = 1;
        job.push = &pc;
        job.push_size = sizeof(pc);
        job.barrier_buffer = b_dstpos.buffer;
        submitted = dispatch_once("RSPProcessCS dispatch", &job);
        check("V04-3g", submitted, "dispatch 1x1x1 executed");
    }

    if (submitted) {
        const float *dst_pos = static_cast<const float *>(b_dstpos.mapped);
        const float *dst_tc = static_cast<const float *>(b_dsttc.mapped);
        const float *dst_col = static_cast<const float *>(b_dstcol.mapped);

        const float exp_pos[4] = {0.75f, -0.75f, 1.75f, 1.0f};
        const float exp_tc[2] = {0.25f, 0.75f};
        const float exp_col[4] = {1.0f, 128.0f / 255.0f, 64.0f / 255.0f, 1.0f};

        auto close = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
        bool pos_ok = true, tc_ok = true, col_ok = true;
        for (int i = 0; i < 4; i++)
            pos_ok = pos_ok && close(dst_pos[i], exp_pos[i]);
        for (int i = 0; i < 2; i++)
            tc_ok = tc_ok && close(dst_tc[i], exp_tc[i]);
        for (int i = 0; i < 4; i++)
            col_ok = col_ok && close(dst_col[i], exp_col[i]);

        check("V04-3h", pos_ok, "dstPos=(%.4f,%.4f,%.4f,%.4f) expected "
              "(0.7500,-0.7500,1.7500,1.0000)",
              dst_pos[0], dst_pos[1], dst_pos[2], dst_pos[3]);
        check("V04-3i", tc_ok, "dstTc=(%.4f,%.4f) expected (0.2500,0.7500)",
              dst_tc[0], dst_tc[1]);
        check("V04-3j", col_ok, "dstCol=(%.5f,%.5f,%.5f,%.5f) expected "
              "(1.00000,0.50196,0.25098,1.00000)",
              dst_col[0], dst_col[1], dst_col[2], dst_col[3]);
    }

    if (pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, pipeline, nullptr);
    if (module != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, module, nullptr);
    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);

    VkBufferView all_views[12] = {v_pos, v_vel, v_tc, v_tcvel, v_col, v_norm,
                                  v_vpidx, v_widx, v_fogidx, v_lightidx,
                                  v_lightcnt, v_lookidx};
    for (VkBufferView v : all_views)
        probe_destroy_buffer_view(v);

    ProbeBuffer *all[21] = {&b_pos, &b_vel, &b_tc, &b_tcvel, &b_col, &b_norm,
                            &b_vpidx, &b_widx, &b_fogidx, &b_lightidx,
                            &b_lightcnt, &b_lookidx, &b_viewport, &b_fog,
                            &b_light, &b_lookat, &b_viewproj, &b_world,
                            &b_dstpos, &b_dsttc, &b_dstcol};
    for (ProbeBuffer *b : all)
        probe_destroy_buffer(b);
}

/* ----------------------------------------------------------------------- */
/* Render pass helper                                                      */
/* ----------------------------------------------------------------------- */

struct RenderTarget {
    VkRenderPass pass;
    VkFramebuffer framebuffer;
    VkPipeline pipeline;
    VkExtent2D extent;
    uint32_t attachments;
};

bool
create_render_pass(uint32_t attachment_count, VkFormat format, VkExtent2D extent,
                   VkImageView *views, RenderTarget *out)
{
    VkAttachmentDescription attachments[2] = {};
    for (uint32_t i = 0; i < attachment_count; i++) {
        attachments[i].format = format;
        attachments[i].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[i].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[i].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    }

    VkAttachmentReference refs[2] = {};
    for (uint32_t i = 0; i < attachment_count; i++) {
        refs[i].attachment = i;
        refs[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    VkSubpassDescription subpass = {};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = attachment_count;
    subpass.pColorAttachments = refs;

    VkSubpassDependency dep = {};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    ci.attachmentCount = attachment_count;
    ci.pAttachments = attachments;
    ci.subpassCount = 1;
    ci.pSubpasses = &subpass;
    ci.dependencyCount = 1;
    ci.pDependencies = &dep;

    VkResult r = vkCreateRenderPass(g_dev.device, &ci, nullptr, &out->pass);
    if (r != VK_SUCCESS) {
        note("vkCreateRenderPass -> %s", vk_result_str(r));
        return false;
    }

    VkFramebufferCreateInfo fci = {};
    fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fci.renderPass = out->pass;
    fci.attachmentCount = attachment_count;
    fci.pAttachments = views;
    fci.width = extent.width;
    fci.height = extent.height;
    fci.layers = 1;
    r = vkCreateFramebuffer(g_dev.device, &fci, nullptr, &out->framebuffer);
    if (r != VK_SUCCESS) {
        note("vkCreateFramebuffer -> %s", vk_result_str(r));
        return false;
    }

    out->extent = extent;
    out->attachments = attachment_count;
    return true;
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
    VkClearValue clear[2];
    uint32_t clear_count;
    uint32_t vertex_stride;
    VkShaderStageFlags push_stages;
};

void
record_draw(VkCommandBuffer cmd, void *user)
{
    DrawJob *j = static_cast<DrawJob *>(user);

    VkMemoryBarrier host_barrier = {};
    host_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host_barrier.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
    host_barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_HOST_BIT,
                         VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0, 1, &host_barrier, 0, nullptr, 0, nullptr);

    VkRenderPassBeginInfo bi = {};
    bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    bi.renderPass = j->pass;
    bi.framebuffer = j->framebuffer;
    bi.renderArea.offset.x = 0;
    bi.renderArea.offset.y = 0;
    bi.renderArea.extent = j->extent;
    bi.clearValueCount = j->clear_count;
    bi.pClearValues = j->clear;
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp = {};
    vp.width = static_cast<float>(j->extent.width);
    vp.height = static_cast<float>(j->extent.height);
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &vp);

    VkRect2D scissor = {};
    scissor.extent = j->extent;
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, j->pipeline);
    if (j->set_count > 0) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, j->layout,
                                0, j->set_count, j->sets, 0, nullptr);
    }
    if (j->push != nullptr && j->push_size > 0) {
        vkCmdPushConstants(cmd, j->layout, j->push_stages, 0, j->push_size,
                           j->push);
    }
    if (j->vertex_buffer != VK_NULL_HANDLE) {
        VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &j->vertex_buffer, &offset);
    }
    vkCmdDraw(cmd, j->vertex_count, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
}

/* ----------------------------------------------------------------------- */
/* V04-4 VideoInterfacePSRegular + FullScreenVS                            */
/* ----------------------------------------------------------------------- */

void
v04_video_interface(const V03Layouts *L)
{
    probe_log("--- V04-4 VideoInterfacePSRegular ---");

    const uint32_t kDim = 4;
    uint8_t input[16 * 4];
    for (uint32_t i = 0; i < 16; i++) {
        input[i * 4 + 0] = static_cast<uint8_t>((i * 37) & 0xFF);
        input[i * 4 + 1] = static_cast<uint8_t>((i * 53 + 11) & 0xFF);
        input[i * 4 + 2] = static_cast<uint8_t>((i * 97 + 7) & 0xFF);
        input[i * 4 + 3] = static_cast<uint8_t>(i % 3 == 1 ? 0 : 1);
    }

    ProbeImage source = {};
    if (!probe_create_image(kDim, kDim, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_SAMPLED_BIT, input, &source)) {
        check("V04-4", false, "source texture creation failed");
        return;
    }

    VkSampler sampler = VK_NULL_HANDLE;
    probe_create_sampler(false, &sampler);

    ProbeImage target = {};
    if (!probe_create_image(kDim, kDim, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, nullptr,
                            &target)) {
        check("V04-4", false, "render target creation failed");
        return;
    }

    RenderTarget rt = {};
    if (!create_render_pass(1, VK_FORMAT_R8G8B8A8_UNORM, {kDim, kDim},
                            &target.view, &rt)) {
        check("V04-4a", false, "render pass/framebuffer creation failed");
        return;
    }
    check("V04-4a", true, "4x4 single-attachment render pass");

    const VkDescriptorPoolSize ps[2] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    };
    VkDescriptorPool pool = make_pool(ps, 2, 1, false);
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (pool == VK_NULL_HANDLE || !alloc_set(pool, L->video_interface, UINT32_MAX, &set)) {
        check("V04-4b", false, "descriptor set allocation failed");
        return;
    }
    check("V04-4b", true, "video interface descriptor set allocated");

    VkDescriptorImageInfo ii = {};
    ii.sampler = sampler;
    ii.imageView = source.view;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkWriteDescriptorSet w[2] = {};
    w[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w[0].dstSet = set;
    w[0].dstBinding = 1;
    w[0].descriptorCount = 1;
    w[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w[0].pImageInfo = &ii;
    VkDescriptorImageInfo si = {};
    si.sampler = sampler;
    w[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w[1].dstSet = set;
    w[1].dstBinding = 2;
    w[1].descriptorCount = 1;
    w[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    w[1].pImageInfo = &si;
    vkUpdateDescriptorSets(g_dev.device, 2, w, 0, nullptr);

    VkShaderModule vs = probe_shader_module(FullScreenVSBlobSPIRV,
                                            FullScreenVSBlobSPIRV_size,
                                            "FullScreenVS");
    VkShaderModule fs = probe_shader_module(
        VideoInterfacePSRegularBlobSPIRV, VideoInterfacePSRegularBlobSPIRV_size,
        "VideoInterfacePSRegular");
    check("V04-4c", vs != VK_NULL_HANDLE && fs != VK_NULL_HANDLE,
          "vertex and fragment shader modules");

    VkPipelineColorBlendAttachmentState blend = {};
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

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
    gci.pVertexInputState = nullptr;
    gci.pInputAssemblyState = nullptr;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms;
    gci.pDepthStencilState = &dss;
    gci.pColorBlendState = &cb;
    gci.pDynamicState = &ds;
    gci.layout = L->video_pipeline;
    gci.renderPass = rt.pass;

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vs != VK_NULL_HANDLE && fs != VK_NULL_HANDLE) {
        /* No vertex input: FullScreenVS derives position from VertexIndex. */
        VkPipelineVertexInputStateCreateInfo vi = {};
        vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        VkPipelineInputAssemblyStateCreateInfo ia = {};
        ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        gci.pVertexInputState = &vi;
        gci.pInputAssemblyState = &ia;

        const double tp_vi = probe_ms();
        const VkResult r = vkCreateGraphicsPipelines(
            g_dev.device, VK_NULL_HANDLE, 1, &gci, nullptr, &pipeline);
        note("V05 pipeline: VideoInterface graphics %.2f ms",
             probe_ms() - tp_vi);
        check("V04-4d", r == VK_SUCCESS && pipeline != VK_NULL_HANDLE,
              "graphics pipeline (FullScreenVS + VideoInterfacePSRegular) -> %s",
              vk_result_str(r));
    }

    bool submitted = false;
    if (pipeline != VK_NULL_HANDLE) {
        /* VideoInterfaceCB: videoResolution=(4,4), textureResolution=(4,4),
         * gamma=1.0. */
        struct {
            float video[2];
            float texture[2];
            float gamma;
        } pc = {{4.0f, 4.0f}, {4.0f, 4.0f}, 1.0f};

        DrawJob job = {};
        job.pass = rt.pass;
        job.framebuffer = rt.framebuffer;
        job.pipeline = pipeline;
        job.layout = L->video_pipeline;
        job.sets = &set;
        job.set_count = 1;
        job.extent = {kDim, kDim};
        job.push = &pc;
        job.push_size = sizeof(pc);
        job.push_stages = VK_SHADER_STAGE_FRAGMENT_BIT;
        job.vertex_count = 3;
        job.clear[0].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
        job.clear_count = 1;

        submitted = probe_submit("VideoInterface draw", record_draw, &job);
        check("V04-4e", submitted, "3-vertex draw executed");
    }

    if (submitted) {
        uint8_t out[16 * 4] = {};
        if (!probe_read_image(&target, out, sizeof(out))) {
            check("V04-4f", false, "readback failed");
        } else {
            bool equal = true;
            int first = -1;
            for (int i = 0; i < 16; i++) {
                const bool alpha_ok = (out[i * 4 + 3] == 255);
                const bool rgb_ok = (out[i * 4 + 0] == input[i * 4 + 0] &&
                                     out[i * 4 + 1] == input[i * 4 + 1] &&
                                     out[i * 4 + 2] == input[i * 4 + 2]);
                if (!(alpha_ok && rgb_ok)) {
                    equal = false;
                    if (first < 0)
                        first = i;
                }
            }
            check("V04-4f", equal,
                  "output = input RGB with alpha forced to 1.0 "
                  "(first mismatch texel=%d)", first);
            if (!equal) {
                for (int i = 0; i < 16; i++)
                    note("texel[%d] got %02x%02x%02x%02x expected %02x%02x%02x%02x",
                         i, out[i * 4], out[i * 4 + 1], out[i * 4 + 2],
                         out[i * 4 + 3], input[i * 4], input[i * 4 + 1],
                         input[i * 4 + 2], 255);
            }
        }
    }

    if (pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, pipeline, nullptr);
    if (vs != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, vs, nullptr);
    if (fs != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, fs, nullptr);
    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
    vkDestroyFramebuffer(g_dev.device, rt.framebuffer, nullptr);
    vkDestroyRenderPass(g_dev.device, rt.pass, nullptr);
    if (sampler != VK_NULL_HANDLE)
        vkDestroySampler(g_dev.device, sampler, nullptr);
    probe_destroy_image(&target);
    probe_destroy_image(&source);
}

/* ----------------------------------------------------------------------- */
/* V04-5 RasterVSSpecConstant + RasterPSSpecConstant                       */
/* ----------------------------------------------------------------------- */

/*
 * State: the pinned blob's RenderParams spec constants carry SpecId 0..4 in the
 * PS (0/1/4 in the VS) and default to zero. The probe creates the pipeline with
 * those defaults and does not override them, so the state under test is
 *   otherMode = 0 (1-cycle, no alpha compare, coverage-destination clamp)
 *   colorCombiner = 0 (every mux selects COMBINED, initialised to 0)
 *   flags = 0 (no texture, no culling, no dithering)
 * Derivation of the pixel colour:
 *   combinerColor = (0,0,0,0); Blender with zero otherMode returns rgb=0 and
 *   alpha=1; resultCvg = (8/255) * 1; cvgDst=CLAMP sets
 *   resultColor.a = min(8/255, 7/255) = 7/255. resultAlpha stays (1,1,1,1).
 * The second fragment output is Location 0 Index 1. In Vulkan that is the
 * second source for dual-source blending on attachment 0, NOT attachment 1.
 * Attachment 1 has no fragment output and must stay at its clear value. The
 * dual-source correctness test is V06; this fixture only asserts attachment 0.
 */
void
v04_raster(const V03Layouts *L)
{
    probe_log("--- V04-5 RasterVSSpecConstant + RasterPSSpecConstant ---");

    const uint32_t kDim = 32;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;

    ProbeImage color_target = {};
    ProbeImage alpha_target = {};
    if (!probe_create_image(kDim, kDim, format,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, nullptr,
                            &color_target) ||
        !probe_create_image(kDim, kDim, format,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, nullptr,
                            &alpha_target)) {
        check("V04-5", false, "render target creation failed");
        return;
    }

    VkImageView views[2] = {color_target.view, alpha_target.view};
    RenderTarget rt = {};
    if (!create_render_pass(2, format, {kDim, kDim}, views, &rt)) {
        check("V04-5a", false, "two-attachment render pass failed");
        return;
    }
    check("V04-5a", true, "32x32 two-attachment render pass");

    /* Resources for the 66-range common set. Unused ranges get one shared
     * valid dummy each, so the set is fully valid rather than partially bound. */
    ProbeBuffer dummy_ubo = {};
    ProbeBuffer dummy_ssbo = {};
    ProbeBuffer dummy_texel = {};
    ProbeImage dummy_storage = {};
    ProbeImage dummy_sampled = {};
    ProbeBuffer vr_params = {};
    ProbeBuffer instance_rdp = {};
    ProbeBuffer rdptiles = {};
    ProbeBuffer gputiles = {};
    ProbeBuffer render_indices = {};
    ProbeBuffer fb_params = {};

    bool ok =
        probe_create_buffer(256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &dummy_ubo) &&
        probe_create_buffer(256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &dummy_ssbo) &&
        probe_create_buffer(256, VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT, &dummy_texel) &&
        probe_create_image(1, 1, VK_FORMAT_R32G32B32A32_SFLOAT,
                           VK_IMAGE_USAGE_STORAGE_BIT, nullptr, &dummy_storage) &&
        probe_create_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_SAMPLED_BIT, nullptr, &dummy_sampled) &&
        probe_create_buffer(12, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &vr_params) &&
        probe_create_buffer(128, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &instance_rdp) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &rdptiles) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &gputiles) &&
        probe_create_buffer(20, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &render_indices) &&
        probe_create_buffer(20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &fb_params);
    check("V04-5b", ok, "common-set backing resources created");
    if (!ok)
        return;

    /* FrameParams {frameCount=0, viewUbershaders=0, ditherNoiseStrength=0};
     * FramebufferParams {resolution=(32,32), resolutionScale=(1,1),
     * horizontalMisalignment=0}. */
    const float fb[5] = {32.0f, 32.0f, 1.0f, 1.0f, 0.0f};
    probe_upload(&fb_params, fb, sizeof(fb));

    VkDescriptorPoolSize ps[6] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 19},
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 4},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 22},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 32},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 18},
    };
    VkDescriptorPool pool = make_pool(ps, 6, 4, true);
    VkDescriptorSet sets[2] = {};
    if (pool == VK_NULL_HANDLE ||
        !alloc_set(pool, L->common, UINT32_MAX, &sets[0]) ||
        !alloc_set(pool, L->framebuffer, UINT32_MAX, &sets[1])) {
        check("V04-5c", false, "common/framebuffer descriptor allocation failed");
        return;
    }
    check("V04-5c", true, "common (66 ranges) + framebuffer (3) sets allocated");

    VkBufferView dummy_texel_view =
        probe_buffer_view(dummy_texel.buffer, VK_FORMAT_R32_UINT, 0, VK_WHOLE_SIZE);

    VkDescriptorBufferInfo ubo = {};
    ubo.buffer = dummy_ubo.buffer;
    ubo.range = 256;
    VkDescriptorBufferInfo ssbo = {};
    ssbo.buffer = dummy_ssbo.buffer;
    ssbo.range = VK_WHOLE_SIZE;
    VkDescriptorImageInfo storage_image = {};
    storage_image.imageView = dummy_storage.view;
    storage_image.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    VkDescriptorImageInfo sampled_image = {};
    sampled_image.imageView = dummy_sampled.view;
    sampled_image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkWriteDescriptorSet writes[66] = {};
    uint32_t write_count = 0;
    auto add_buffer = [&](uint32_t binding, VkDescriptorType type,
                          const VkDescriptorBufferInfo *info) {
        VkWriteDescriptorSet &w = writes[write_count++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[0];
        w.dstBinding = binding;
        w.descriptorCount = 1;
        w.descriptorType = type;
        w.pBufferInfo = info;
    };
    auto add_image = [&](uint32_t binding, VkDescriptorType type,
                         const VkDescriptorImageInfo *info) {
        VkWriteDescriptorSet &w = writes[write_count++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[0];
        w.dstBinding = binding;
        w.descriptorCount = 1;
        w.descriptorType = type;
        w.pImageInfo = info;
    };

    add_buffer(1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo); /* FrParams */
    for (uint32_t b = 2; b <= 6; b++)
        add_buffer(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &ssbo);
    add_buffer(25, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo); /* RtParams */
    for (uint32_t b = 27; b <= 40; b++)
        add_buffer(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &ssbo);
    for (uint32_t b = 41; b <= 44; b++) {
        VkWriteDescriptorSet &w = writes[write_count++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = sets[0];
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        w.pTexelBufferView = &dummy_texel_view;
    }
    for (uint32_t b = 45; b <= 66; b++)
        add_image(b, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &storage_image);
    add_image(67, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &sampled_image);
    vkUpdateDescriptorSets(g_dev.device, write_count, writes, 0, nullptr);
    check("V04-5d", write_count == 48,
          "common set: %u writable ranges updated (18 immutable samplers skipped)",
          write_count);

    /* Point the ranges the shader actually reads at the fixture data. */
    write_buffer(sets[0], 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, vr_params.buffer,
                 VK_WHOLE_SIZE, &ubo);
    write_buffer(sets[0], 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, instance_rdp.buffer,
                 VK_WHOLE_SIZE, &ssbo);
    write_buffer(sets[0], 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, rdptiles.buffer,
                 VK_WHOLE_SIZE, &ssbo);
    write_buffer(sets[0], 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, gputiles.buffer,
                 VK_WHOLE_SIZE, &ssbo);
    write_buffer(sets[0], 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                 render_indices.buffer, VK_WHOLE_SIZE, &ssbo);

    /* Framebuffer set: FbParams, background colour, background depth. */
    VkDescriptorBufferInfo fb_info = {};
    fb_info.buffer = fb_params.buffer;
    fb_info.range = VK_WHOLE_SIZE;
    VkDescriptorImageInfo fb_tex = {};
    fb_tex.imageView = dummy_sampled.view;
    fb_tex.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkWriteDescriptorSet fb_writes[3] = {};
    fb_writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    fb_writes[0].dstSet = sets[1];
    fb_writes[0].dstBinding = 0;
    fb_writes[0].descriptorCount = 1;
    fb_writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    fb_writes[0].pBufferInfo = &fb_info;
    for (int i = 1; i <= 2; i++) {
        fb_writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        fb_writes[i].dstSet = sets[1];
        fb_writes[i].dstBinding = i;
        fb_writes[i].descriptorCount = 1;
        fb_writes[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        fb_writes[i].pImageInfo = &fb_tex;
    }
    vkUpdateDescriptorSets(g_dev.device, 3, fb_writes, 0, nullptr);

    /* Texture sets: variable count 8, one valid image at index 0. The declared
     * capacity (8192) is exercised by V03-C; execution uses a count that the
     * zero-state shader can reach. */
    VkDescriptorSet tex_sets[2] = {};
    if (!alloc_set(pool, L->texture, 8, &tex_sets[0]) ||
        !alloc_set(pool, L->texture, 8, &tex_sets[1])) {
        check("V04-5e", false, "variable-count texture set allocation failed");
        return;
    }
    VkDescriptorImageInfo tex_info = {};
    tex_info.imageView = dummy_sampled.view;
    tex_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    for (VkDescriptorSet s : tex_sets) {
        VkWriteDescriptorSet w = {};
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = s;
        w.dstBinding = 0;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        w.pImageInfo = &tex_info;
        vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
    }
    check("V04-5e", true, "two 8-of-8192 variable texture sets updated");

    /* Vertex data: POSITION float4, TEXCOORD float2, COLOR float4. Screen-space
     * full-cover triangle for FbParams.resolution = 32x32. */
    struct Vertex {
        float px, py, pz, pw;
        float u, v;
        float r, g, b, a;
    };
    const Vertex vertices[3] = {
        {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1, 1, 1, 1},
        {64.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1, 1, 1, 1},
        {0.0f, 64.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1, 1, 1, 1},
    };
    ProbeBuffer vb = {};
    if (!probe_create_buffer(sizeof(vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vb)) {
        check("V04-5e2", false, "vertex buffer creation failed");
        return;
    }
    probe_upload(&vb, vertices, sizeof(vertices));

    VkShaderModule vs = probe_shader_module(RasterVSSpecConstantBlobSPIRV,
                                            RasterVSSpecConstantBlobSPIRV_size,
                                            "RasterVSSpecConstant");
    VkShaderModule fs = probe_shader_module(RasterPSSpecConstantBlobSPIRV,
                                            RasterPSSpecConstantBlobSPIRV_size,
                                            "RasterPSSpecConstant");
    check("V04-5f", vs != VK_NULL_HANDLE && fs != VK_NULL_HANDLE,
          "raster vertex/fragment shader modules");

    VkPipelineColorBlendAttachmentState blend[2] = {};
    for (int i = 0; i < 2; i++) {
        blend[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
                                  VK_COLOR_COMPONENT_G_BIT |
                                  VK_COLOR_COMPONENT_B_BIT |
                                  VK_COLOR_COMPONENT_A_BIT;
    }

    VkPipelineColorBlendStateCreateInfo cb = {};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 2;
    cb.pAttachments = blend;

    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds_state = {};
    ds_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    ds_state.dynamicStateCount = 2;
    ds_state.pDynamicStates = dyn;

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

    VkVertexInputBindingDescription vib = {};
    vib.binding = 0;
    vib.stride = sizeof(Vertex);
    vib.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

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
    gci.pDynamicState = &ds_state;
    gci.layout = L->raster_pipeline;
    gci.renderPass = rt.pass;

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vs != VK_NULL_HANDLE && fs != VK_NULL_HANDLE) {
        const double tp_raster = probe_ms();
        const VkResult r = vkCreateGraphicsPipelines(
            g_dev.device, VK_NULL_HANDLE, 1, &gci, nullptr, &pipeline);
        note("V05 pipeline: raster graphics (4 sets, 2x8192 arrays) %.2f ms",
             probe_ms() - tp_raster);
        check("V04-5g", r == VK_SUCCESS && pipeline != VK_NULL_HANDLE,
              "graphics pipeline (4 sets, 66+8192+8192+3 ranges) -> %s",
              vk_result_str(r));
    }

    bool submitted = false;
    if (pipeline != VK_NULL_HANDLE) {
        /* RasterParams: renderIndex=0, padding, screenScale=(1,1),
         * screenOffset=(0,0). */
        struct {
            uint32_t render_index;
            uint32_t padding[3];
            float screen_scale[2];
            float screen_offset[2];
        } pc = {0, {0, 0, 0}, {1.0f, 1.0f}, {0.0f, 0.0f}};

        VkDescriptorSet draw_sets[4] = {sets[0], tex_sets[0], tex_sets[1],
                                        sets[1]};
        DrawJob job = {};
        job.pass = rt.pass;
        job.framebuffer = rt.framebuffer;
        job.pipeline = pipeline;
        job.layout = L->raster_pipeline;
        job.sets = draw_sets;
        job.set_count = 4;
        job.extent = {kDim, kDim};
        job.push = &pc;
        job.push_size = sizeof(pc);
        job.push_stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        job.vertex_buffer = vb.buffer;
        job.vertex_count = 3;
        job.clear[0].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
        job.clear[1].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
        job.clear_count = 2;

        submitted = probe_submit("Raster draw", record_draw, &job);
        check("V04-5h", submitted, "3-vertex draw executed");
    }

    if (submitted) {
        uint8_t color[32 * 32 * 4] = {};
        uint8_t coverage[32 * 32 * 4] = {};
        const bool read_ok = probe_read_image(&color_target, color, sizeof(color)) &&
                             probe_read_image(&alpha_target, coverage, sizeof(coverage));
        if (!read_ok) {
            check("V04-5i", false, "readback failed");
        } else {
            int color_bad = 0;
            for (int i = 0; i < 32 * 32; i++) {
                const uint8_t *p = color + i * 4;
                if (!(p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] == 7))
                    color_bad++;
            }

            /* Index 1 is the second dual-source blend input for attachment 0,
             * not attachment 1. Attachment 1 has no fragment output; the V06
             * one-attachment dual-source fixture is the corrected test. The
             * old V04-5j expectation (attachment 1 fully written) was wrong and
             * is recorded as a driver-deviation observation, not a pass. */
            check("V04-5i", color_bad == 0,
                  "attachment0 all 1024 pixels = (0,0,0,7); mismatches=%d "
                  "(sample rgba=%02x,%02x,%02x,%02x)",
                  color_bad, color[0], color[1], color[2], color[3]);
            note("V04-5 observation: attachment1 sample=(%u,%u,%u,%u); "
                 "Index 1 is dual-source, not a second attachment",
                 coverage[0], coverage[1], coverage[2], coverage[3]);
        }
    }

    note("V04-5 cleanup: pipeline");
    if (pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, pipeline, nullptr);
    note("V04-5 cleanup: shader modules");
    if (vs != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, vs, nullptr);
    if (fs != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, fs, nullptr);
    note("V04-5 cleanup: vertex buffer");
    probe_destroy_buffer(&vb);
    note("V04-5 cleanup: texel buffer view");
    probe_destroy_buffer_view(dummy_texel_view);

    /* Resources before the pool: the first hardware run hung while destroying a
     * buffer after its descriptor pool had already been destroyed. Destroying
     * the pool last tests whether that ordering is what the driver cannot take. */
    note("V04-5 cleanup: buffers");
    struct TracedBuffer {
        ProbeBuffer *buffer;
        const char *label;
    } traced[] = {
        {&dummy_ubo, "dummy_ubo"},       {&dummy_ssbo, "dummy_ssbo"},
        {&dummy_texel, "dummy_texel"},   {&vr_params, "vr_params"},
        {&instance_rdp, "instance_rdp"}, {&rdptiles, "rdptiles"},
        {&gputiles, "gputiles"},         {&render_indices, "render_indices"},
        {&fb_params, "fb_params"},
    };
    for (const TracedBuffer &t : traced)
        probe_destroy_buffer_traced(t.buffer, t.label);

    note("V04-5 cleanup: framebuffer and render pass");
    vkDestroyFramebuffer(g_dev.device, rt.framebuffer, nullptr);
    vkDestroyRenderPass(g_dev.device, rt.pass, nullptr);
    note("V04-5 cleanup: descriptor pool");
    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);

    note("V04-5 cleanup: images");
    probe_destroy_image_traced(&dummy_storage, "dummy_storage");
    probe_destroy_image_traced(&dummy_sampled, "dummy_sampled");
    probe_destroy_image_traced(&alpha_target, "alpha_target");
    probe_destroy_image_traced(&color_target, "color_target");
    note("V04-5 cleanup: complete");
}

} // namespace

/* ------------------------------------------------------------------------- */

void
v04_run_all()
{
    const V03Layouts *L = v03_layouts();
    v04_histogram(L);
    v04_fbwrite(L);
    v04_rsp(L);
    v04_video_interface(L);
}

void
v04_run_raster()
{
    v04_raster(v03_layouts());
}
