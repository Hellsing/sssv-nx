/**
 * @file c5.cpp
 * @brief C5: bounded descriptor/resource lifetime churn on RT64-shaped layouts.
 *
 * Each iteration creates a descriptor pool with the update-after-bind flag,
 * allocates the real RT64 common/texture/framebuffer/RSP sets plus the
 * TextureDecode set, creates the resources those sets reference (UBO, SSBO,
 * storage/ uniform texel views, sampled images, a storage image, R8_UINT TMEM),
 * creates the genuine TextureDecodeCS pipeline, dispatches it, waits on the
 * fence, and destroys every resource before the pool.
 *
 * Staged budget: 10 warm-up, 100 regular, optional continuation to 1000. The
 * fixture stops on the first failed Vulkan operation. A hang is bounded by the
 * harness timeout; the last printed stage identifies where it stopped.
 */

#include "c5.h"

#include "perf_common.h"
#include "probe.h"
#include "v03.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
extern const char TextureDecodeCSBlobSPIRV[];
extern const size_t TextureDecodeCSBlobSPIRV_size;
}

namespace {

constexpr uint32_t kWarmup = 10;
constexpr uint32_t kRegular = 100;
constexpr uint32_t kExtended = 1000;
constexpr uint32_t kDecodeDim = 8;
constexpr uint32_t kTmemBytes = 4096;

struct DecodeCB {
    uint32_t resolution[2];
    uint32_t fmt;
    uint32_t siz;
    uint32_t address;
    uint32_t stride;
    uint32_t tlut;
    uint32_t palette;
};
static_assert(sizeof(DecodeCB) == 32, "TextureDecodeCB is 32 bytes");

struct IterationResources {
    VkDescriptorPool pool = VK_NULL_HANDLE;
    ProbeBuffer ubo = {};
    ProbeBuffer ssbo = {};
    ProbeBuffer instance_rdp = {};
    ProbeBuffer rdptiles = {};
    ProbeBuffer gputiles = {};
    ProbeBuffer render_indices = {};
    ProbeBuffer dynamic_params = {};
    ProbeBuffer fb_params = {};
    ProbeImage sampled = {};
    ProbeImage storage = {};
    ProbeImage tmem = {};
    ProbeImage decode_out = {};
    VkBufferView storage_view = VK_NULL_HANDLE;
    VkBufferView uniform_view = VK_NULL_HANDLE;
    VkDescriptorSet sets[5] = {};
    VkDescriptorSet decode_set = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

struct FullDispatchJob {
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorSet set;
    DecodeCB cb;
};

void
record_full_dispatch(VkCommandBuffer cmd, void *user)
{
    FullDispatchJob *j = static_cast<FullDispatchJob *>(user);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, j->pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, j->layout, 0,
                            1, &j->set, 0, nullptr);
    vkCmdPushConstants(cmd, j->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       sizeof(j->cb), &j->cb);
    vkCmdDispatch(cmd, 1, 1, 1);
}

bool
create_decode_layout(VkDescriptorSetLayout *set_layout,
                     VkPipelineLayout *pipeline_layout)
{
    VkDescriptorSetLayoutBinding bindings[2] = {};
    bindings[0].binding = 1;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    bindings[1].binding = 2;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

    VkDescriptorSetLayoutCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    ci.bindingCount = 2;
    ci.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(g_dev.device, &ci, nullptr, set_layout) !=
        VK_SUCCESS)
        return false;

    VkPushConstantRange pc = {};
    pc.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    pc.size = sizeof(DecodeCB);
    VkPipelineLayoutCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pci.setLayoutCount = 1;
    pci.pSetLayouts = set_layout;
    pci.pushConstantRangeCount = 1;
    pci.pPushConstantRanges = &pc;
    return vkCreatePipelineLayout(g_dev.device, &pci, nullptr, pipeline_layout) ==
           VK_SUCCESS;
}

bool
create_pool(VkDescriptorPool *pool)
{
    VkDescriptorPoolSize sizes[7] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 32},
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 8},
        {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 16},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 32},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 256},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 18},
    };
    VkDescriptorPoolCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    ci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    ci.maxSets = 8;
    ci.poolSizeCount = 7;
    ci.pPoolSizes = sizes;
    return vkCreateDescriptorPool(g_dev.device, &ci, nullptr, pool) == VK_SUCCESS;
}

bool
allocate_set(VkDescriptorPool pool, VkDescriptorSetLayout layout,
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
    return vkAllocateDescriptorSets(g_dev.device, &ai, out) == VK_SUCCESS;
}

void
write_common_set(VkDescriptorSet set, const IterationResources &r)
{
    VkDescriptorBufferInfo ubo_info = {r.ubo.buffer, 0, 256};
    VkDescriptorBufferInfo ssbo_info = {r.ssbo.buffer, 0, VK_WHOLE_SIZE};
    VkDescriptorImageInfo storage_info = {VK_NULL_HANDLE, r.storage.view,
                                          VK_IMAGE_LAYOUT_GENERAL};
    VkDescriptorImageInfo sampled_info = {
        VK_NULL_HANDLE, r.sampled.view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

    VkWriteDescriptorSet writes[66] = {};
    uint32_t wc = 0;
    auto add_buf = [&](uint32_t b, VkDescriptorType t,
                       const VkDescriptorBufferInfo *i) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = t;
        w.pBufferInfo = i;
    };
    auto add_img = [&](uint32_t b, VkDescriptorType t,
                       const VkDescriptorImageInfo *i) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = t;
        w.pImageInfo = i;
    };
    add_buf(1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo_info);
    VkDescriptorBufferInfo real[5] = {
        {r.instance_rdp.buffer, 0, VK_WHOLE_SIZE},
        {r.rdptiles.buffer, 0, VK_WHOLE_SIZE},
        {r.gputiles.buffer, 0, VK_WHOLE_SIZE},
        {r.render_indices.buffer, 0, VK_WHOLE_SIZE},
        {r.dynamic_params.buffer, 0, VK_WHOLE_SIZE},
    };
    for (uint32_t b = 2; b <= 6; ++b)
        add_buf(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &real[b - 2]);
    add_buf(25, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &ubo_info);
    for (uint32_t b = 27; b <= 40; ++b)
        add_buf(b, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &ssbo_info);
    for (uint32_t b = 41; b <= 44; ++b) {
        VkWriteDescriptorSet &w = writes[wc++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = b;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        w.pTexelBufferView = &r.storage_view;
    }
    for (uint32_t b = 45; b <= 66; ++b)
        add_img(b, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &storage_info);
    add_img(67, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &sampled_info);
    vkUpdateDescriptorSets(g_dev.device, wc, writes, 0, nullptr);
}

void
write_texture_set(VkDescriptorSet set, const IterationResources &r,
                  uint32_t count)
{
    std::vector<VkDescriptorImageInfo> infos(count);
    for (uint32_t i = 0; i < count; i++) {
        infos[i].imageView = r.sampled.view;
        infos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    VkWriteDescriptorSet w = {};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set;
    w.dstBinding = 0;
    w.descriptorCount = count;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = infos.data();
    vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
}

void
write_framebuffer_set(VkDescriptorSet set, const IterationResources &r)
{
    VkWriteDescriptorSet fw[3] = {};
    VkDescriptorBufferInfo fbi = {r.fb_params.buffer, 0, VK_WHOLE_SIZE};
    VkDescriptorImageInfo sampled_info = {
        VK_NULL_HANDLE, r.sampled.view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    for (int i = 0; i < 3; ++i) {
        fw[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        fw[i].dstSet = set;
        fw[i].dstBinding = static_cast<uint32_t>(i);
        fw[i].descriptorCount = 1;
        fw[i].descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                      : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        fw[i].pBufferInfo = i == 0 ? &fbi : nullptr;
        fw[i].pImageInfo = i == 0 ? nullptr : &sampled_info;
    }
    vkUpdateDescriptorSets(g_dev.device, 3, fw, 0, nullptr);
}

void
write_rsp_set(VkDescriptorSet set, const IterationResources &r)
{
    VkWriteDescriptorSet writes[21] = {};
    VkDescriptorBufferInfo ssbo_info = {r.ssbo.buffer, 0, VK_WHOLE_SIZE};
    for (uint32_t i = 0; i < 12; i++) {
        VkWriteDescriptorSet &w = writes[i];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = 1 + i;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
        w.pTexelBufferView = &r.uniform_view;
    }
    for (uint32_t i = 0; i < 9; i++) {
        VkWriteDescriptorSet &w = writes[12 + i];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = 13 + i;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w.pBufferInfo = &ssbo_info;
    }
    vkUpdateDescriptorSets(g_dev.device, 21, writes, 0, nullptr);
}

bool
create_iteration(IterationResources *r, VkDescriptorSetLayout decode_layout,
                 VkDescriptorSetLayout rsp_layout, double *sets_ms)
{
    if (!create_pool(&r->pool))
        return false;

    const bool buffers_ok =
        probe_create_buffer(256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &r->ubo) &&
        probe_create_buffer(256,
                            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT |
                                VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT,
                            &r->ssbo) &&
        probe_create_buffer(128, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &r->instance_rdp) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &r->rdptiles) &&
        probe_create_buffer(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &r->gputiles) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &r->render_indices) &&
        probe_create_buffer(24, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            &r->dynamic_params) &&
        probe_create_buffer(20, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                            &r->fb_params);
    if (!buffers_ok)
        return false;

    const uint8_t white[4] = {255, 255, 255, 255};
    if (!probe_create_image(8, 8, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_SAMPLED_BIT, white, &r->sampled))
        return false;
    if (!probe_create_image(8, 8, VK_FORMAT_R32G32B32A32_SFLOAT,
                            VK_IMAGE_USAGE_STORAGE_BIT, nullptr, &r->storage))
        return false;
    if (!probe_transition_image(&r->storage, VK_IMAGE_LAYOUT_UNDEFINED,
                                VK_IMAGE_LAYOUT_GENERAL))
        return false;
    /* TextureDecodeCS declares its output as Rgba32f. Binding RGBA8 is what
     * production RT64 does today, but it is a storage-image format mismatch,
     * so the churn fixture uses the declared format and records that the
     * production combination remains unvalidated. */
    if (!probe_create_image(kDecodeDim, kDecodeDim, VK_FORMAT_R32G32B32A32_SFLOAT,
                            VK_IMAGE_USAGE_STORAGE_BIT |
                                VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                            nullptr, &r->decode_out))
        return false;
    if (!probe_transition_image(&r->decode_out, VK_IMAGE_LAYOUT_UNDEFINED,
                                VK_IMAGE_LAYOUT_GENERAL))
        return false;

    /* TMEM bytes are big-endian 16-bit RGBA16 texels: hi, lo per texel. */
    uint8_t tmem[kTmemBytes] = {};
    for (uint32_t i = 0; i < kDecodeDim * kDecodeDim; i++) {
        const uint16_t value =
            static_cast<uint16_t>(0xF801u | ((i * 37u) & 0x7FEu));
        tmem[i * 2 + 0] = static_cast<uint8_t>(value >> 8);
        tmem[i * 2 + 1] = static_cast<uint8_t>(value & 0xFF);
    }
    if (!probe_create_image_1d(kTmemBytes, VK_FORMAT_R8_UINT,
                               VK_IMAGE_USAGE_SAMPLED_BIT, tmem, &r->tmem))
        return false;

    r->storage_view = probe_buffer_view(r->ssbo.buffer, VK_FORMAT_R32_UINT, 0,
                                        VK_WHOLE_SIZE);
    r->uniform_view = probe_buffer_view(r->ssbo.buffer, VK_FORMAT_R32_UINT, 0,
                                        VK_WHOLE_SIZE);
    if (r->storage_view == VK_NULL_HANDLE || r->uniform_view == VK_NULL_HANDLE)
        return false;

    const double ts0 = probe_ms();
    const V03Layouts *L = v03_layouts();
    if (!allocate_set(r->pool, L->common, UINT32_MAX, &r->sets[0]) ||
        !allocate_set(r->pool, L->texture, 64, &r->sets[1]) ||
        !allocate_set(r->pool, L->texture, 64, &r->sets[2]) ||
        !allocate_set(r->pool, L->framebuffer, UINT32_MAX, &r->sets[3]) ||
        !allocate_set(r->pool, rsp_layout, UINT32_MAX, &r->sets[4]) ||
        !allocate_set(r->pool, decode_layout, UINT32_MAX, &r->decode_set))
        return false;

    write_common_set(r->sets[0], *r);
    write_texture_set(r->sets[1], *r, 64);
    write_texture_set(r->sets[2], *r, 64);
    write_framebuffer_set(r->sets[3], *r);
    write_rsp_set(r->sets[4], *r);

    VkDescriptorImageInfo tmem_info = {
        VK_NULL_HANDLE, r->tmem.view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo out_info = {VK_NULL_HANDLE, r->decode_out.view,
                                      VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet dw[2] = {};
    dw[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    dw[0].dstSet = r->decode_set;
    dw[0].dstBinding = 1;
    dw[0].descriptorCount = 1;
    dw[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    dw[0].pImageInfo = &tmem_info;
    dw[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    dw[1].dstSet = r->decode_set;
    dw[1].dstBinding = 2;
    dw[1].descriptorCount = 1;
    dw[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    dw[1].pImageInfo = &out_info;
    vkUpdateDescriptorSets(g_dev.device, 2, dw, 0, nullptr);
    *sets_ms = probe_ms() - ts0;
    return true;
}

void
destroy_iteration(IterationResources *r)
{
    /* Resources before the pool: the order-B rule the hardware hang proved. */
    if (r->pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, r->pipeline, nullptr);
    if (r->storage_view != VK_NULL_HANDLE)
        vkDestroyBufferView(g_dev.device, r->storage_view, nullptr);
    if (r->uniform_view != VK_NULL_HANDLE)
        vkDestroyBufferView(g_dev.device, r->uniform_view, nullptr);
    probe_destroy_buffer(&r->fb_params);
    probe_destroy_buffer(&r->dynamic_params);
    probe_destroy_buffer(&r->render_indices);
    probe_destroy_buffer(&r->gputiles);
    probe_destroy_buffer(&r->rdptiles);
    probe_destroy_buffer(&r->instance_rdp);
    probe_destroy_buffer(&r->ssbo);
    probe_destroy_buffer(&r->ubo);
    probe_destroy_image(&r->decode_out);
    probe_destroy_image(&r->tmem);
    probe_destroy_image(&r->storage);
    probe_destroy_image(&r->sampled);
    if (r->pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(g_dev.device, r->pool, nullptr);
    *r = IterationResources();
}

} // namespace

bool
c5_run(const std::string &iterations)
{
    probe_log("--- C5 descriptor/resource lifetime churn ---");
    const bool extended = iterations == "1000" || iterations == "all";
    const uint32_t total = extended ? kExtended : (kWarmup + kRegular);

    VkDescriptorSetLayout decode_layout = VK_NULL_HANDLE;
    VkPipelineLayout decode_pipeline_layout = VK_NULL_HANDLE;
    if (!create_decode_layout(&decode_layout, &decode_pipeline_layout)) {
        check("C5-01", false, "decode layout creation failed");
        return false;
    }
    VkShaderModule module = probe_shader_module(
        TextureDecodeCSBlobSPIRV, TextureDecodeCSBlobSPIRV_size,
        "TextureDecodeCS");
    check("C5-01", module != VK_NULL_HANDLE, "genuine TextureDecodeCS module");
    if (module == VK_NULL_HANDLE)
        return false;

    uint64_t usage0[8] = {}, budget0[8] = {}; uint32_t heaps = 0;
    const bool budget0_ok = probe_memory_budget(usage0, budget0, 8, &heaps);
    const VkDeviceSize app0 = probe_allocated_bytes();
    probe_log("C5_MEM stage=start app_bytes=%llu driver_budget=%s",
              (unsigned long long)app0, perf_bool(budget0_ok));
    if (budget0_ok) {
        for (uint32_t h = 0; h < heaps; h++)
            probe_log("C5_HEAP stage=start heap=%u usage=%llu budget=%llu", h,
                      (unsigned long long)usage0[h],
                      (unsigned long long)budget0[h]);
    }

    std::vector<double> total_ms, pool_ms, res_ms, sets_ms, pipe_ms, disp_ms;
    total_ms.reserve(total);
    pool_ms.reserve(total);
    res_ms.reserve(total);
    sets_ms.reserve(total);
    pipe_ms.reserve(total);
    disp_ms.reserve(total);

    uint32_t completed = 0;
    bool aborted = false;
    VkDeviceSize app_peak = app0;

    for (uint32_t i = 0; i < total; i++) {
        IterationResources r;
        const double t0 = probe_ms();

        const double tp0 = probe_ms();
        const bool pool_ok = create_pool(&r.pool);
        const double tp = probe_ms() - tp0;
        if (!pool_ok) {
            probe_log("C5_ABORT iteration=%u stage=pool", i);
            aborted = true;
            break;
        }

        const double tr0 = probe_ms();
        double tset = 0.0;
        const bool created = create_iteration(&r, decode_layout,
                                              v03_layouts()->rsp, &tset);
        const double tr = probe_ms() - tr0;
        if (!created) {
            probe_log("C5_ABORT iteration=%u stage=resources", i);
            destroy_iteration(&r);
            aborted = true;
            break;
        }
        VkComputePipelineCreateInfo pci = {};
        pci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pci.stage.module = module;
        pci.stage.pName = "CSMain";
        pci.layout = decode_pipeline_layout;
        const double tpipe0 = probe_ms();
        const VkResult pr = vkCreateComputePipelines(
            g_dev.device, VK_NULL_HANDLE, 1, &pci, nullptr, &r.pipeline);
        const double tpipe = probe_ms() - tpipe0;
        if (pr != VK_SUCCESS) {
            probe_log("C5_ABORT iteration=%u stage=pipeline result=%s", i,
                      vk_result_str(pr));
            destroy_iteration(&r);
            aborted = true;
            break;
        }
        if (probe_allocated_bytes() > app_peak)
            app_peak = probe_allocated_bytes();

        FullDispatchJob job = {};
        job.layout = decode_pipeline_layout;
        job.pipeline = r.pipeline;
        job.set = r.decode_set;
        job.cb.resolution[0] = kDecodeDim;
        job.cb.resolution[1] = kDecodeDim;
        job.cb.fmt = 0;      /* G_IM_FMT_RGBA */
        job.cb.siz = 2;      /* G_IM_SIZ_16b */
        job.cb.address = 0;
        job.cb.stride = kDecodeDim * 2;
        job.cb.tlut = 0;
        job.cb.palette = 0;

        const double td0 = probe_ms();
        const bool dispatched =
            probe_submit("c5 decode", record_full_dispatch, &job);
        const double td = probe_ms() - td0;
        if (!dispatched) {
            probe_log("C5_ABORT iteration=%u stage=dispatch", i);
            destroy_iteration(&r);
            aborted = true;
            break;
        }

        /* Bounded readback proves the dispatch wrote the actual storage image,
         * not merely that the queue reached a fence. */
        if (i == 0 || (i % 50) == 0) {
            float pixels[kDecodeDim * kDecodeDim * 4] = {};
            const bool read_ok = probe_read_image(
                &r.decode_out, pixels, sizeof(pixels));
            uint32_t nonzero = 0;
            for (uint32_t p = 0; p < kDecodeDim * kDecodeDim; p++) {
                if (pixels[p * 4] != 0.0f || pixels[p * 4 + 1] != 0.0f ||
                    pixels[p * 4 + 2] != 0.0f)
                    nonzero++;
            }
            note("C5 iteration=%u readback=%s nonzero_rgb=%u/%u "
                 "pixel0=%.4f,%.4f,%.4f",
                 i, perf_bool(read_ok), nonzero, kDecodeDim * kDecodeDim,
                 pixels[0], pixels[1], pixels[2]);
            if (!read_ok || nonzero == 0) {
                probe_log("C5_ABORT iteration=%u stage=readback", i);
                destroy_iteration(&r);
                aborted = true;
                break;
            }
        }

        destroy_iteration(&r);
        const double tt = probe_ms() - t0;

        if (i < kWarmup) {
            probe_log("C5_WARMUP iteration=%u total_ms=%.3f dispatch_ms=%.3f",
                      i, tt, td);
        }
        total_ms.push_back(tt);
        pool_ms.push_back(tp);
        res_ms.push_back(tr);
        sets_ms.push_back(tset);
        pipe_ms.push_back(tpipe);
        disp_ms.push_back(td);
        completed++;
    }

    vkDeviceWaitIdle(g_dev.device);
    const VkDeviceSize app_end = probe_allocated_bytes();
    uint64_t usage1[8] = {}, budget1[8] = {}; uint32_t heaps1 = 0;
    const bool budget1_ok = probe_memory_budget(usage1, budget1, 8, &heaps1);

    probe_log("C5_SUMMARY requested=%u completed=%u warmup=%u extended=%s "
              "aborted=%s",
              total, completed, kWarmup, perf_bool(extended),
              perf_bool(aborted));
    probe_log("C5_TIMING total_median=%.3f total_min=%.3f total_max=%.3f",
              perf_median(total_ms), perf_min(total_ms), perf_max(total_ms));
    probe_log("C5_STAGE pool_median=%.3f resources_median=%.3f "
              "sets_median=%.3f pipeline_median=%.3f dispatch_median=%.3f",
              perf_median(pool_ms), perf_median(res_ms), perf_median(sets_ms),
              perf_median(pipe_ms), perf_median(disp_ms));
    if (total_ms.size() > kWarmup) {
        const std::vector<double> regular(total_ms.begin() + kWarmup,
                                          total_ms.end());
        probe_log("C5_TIMING_REGULAR median=%.3f min=%.3f max=%.3f samples=%zu "
                  "(includes readback iterations)",
                  perf_median(regular), perf_min(regular), perf_max(regular),
                  regular.size());
    }
    probe_log("C5_MEM stage=end app_start=%llu app_peak=%llu app_end=%llu "
              "delta=%lld driver_budget=%s",
              (unsigned long long)app0, (unsigned long long)app_peak,
              (unsigned long long)app_end,
              (long long)(app_end - app0), perf_bool(budget1_ok));
    if (budget1_ok) {
        for (uint32_t h = 0; h < heaps1; h++)
            probe_log("C5_HEAP stage=end heap=%u usage=%llu budget=%llu", h,
                      (unsigned long long)usage1[h],
                      (unsigned long long)budget1[h]);
    } else {
        note("C5 driver heap usage unavailable (VK_EXT_memory_budget absent); "
             "no driver-level leak claim is made");
    }

    vkDestroyShaderModule(g_dev.device, module, nullptr);
    vkDestroyPipelineLayout(g_dev.device, decode_pipeline_layout, nullptr);
    vkDestroyDescriptorSetLayout(g_dev.device, decode_layout, nullptr);

    check("C5-02", !aborted && completed == total,
          "completed %u/%u churn iterations without abort", completed, total);
    check("C5-03", app_end == app0,
          "application-owned memory returned to baseline (%llu -> %llu)",
          (unsigned long long)app0, (unsigned long long)app_end);
    check("C5-04", completed > 0,
          "bounded workload executed: warm-up %u, regular %u, extended %s",
          kWarmup, kRegular, perf_bool(extended));
    return !aborted && completed == total;
}
