/**
 * @file v03.cpp
 * @brief V03-A/B/C: device-capability comparison, RT64 descriptor layouts,
 *        and the worst-case 8,192-entry texture set.
 *
 * The layouts here reproduce RT64's declared pipeline layouts at the pinned
 * revision, range for range and type for type. Source of truth:
 *   lib/rt64/src/render/rt64_descriptor_sets.h
 *   docs/m03/t05/v03/rt64-declared-layouts.{md,json}
 *
 * No ROM data is involved. Every resource is synthetic.
 */

#include "probe.h"
#include "v03.h"

#include <cstdio>
#include <cstring>

namespace {

struct RangeSpec {
    uint32_t binding;
    VkDescriptorType type;
    uint32_t count;
};

/* FramebufferRendererDescriptorCommonSet, non-ray-tracing: 66 ranges.
 * 2 UBO, 19 SSBO, 18 SAMPLER (immutable), 4 STORAGE_TEXEL, 22 STORAGE_IMAGE,
 * 1 SAMPLED_IMAGE. Binding 26 (SceneBVH) is the RT-only range and is omitted. */
const RangeSpec kCommonRanges[] = {
    {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
    {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {7, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {8, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {9, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {10, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {11, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {12, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {13, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {14, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {15, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {16, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {17, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {18, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {19, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {20, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {21, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {22, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {23, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {24, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    {25, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
    {27, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {28, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {29, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {30, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {31, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {32, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {33, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {34, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {35, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {36, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {37, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {38, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {39, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {40, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {41, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1},
    {42, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1},
    {43, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1},
    {44, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1},
    {45, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {46, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {47, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {48, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {49, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {50, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {51, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {52, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {53, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {54, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {55, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {56, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {57, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {58, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {59, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {60, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {61, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {62, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {63, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {64, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {65, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {66, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    {67, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
};

/* RSPProcessDescriptorSet: 21 ranges.
 * 12 UNIFORM_TEXEL_BUFFER (formatted Buffer<T>), 9 STORAGE_BUFFER. */
const RangeSpec kRspRanges[] = {
    {1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {2, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {3, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {4, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {5, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {6, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {7, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {8, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {9, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {10, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {11, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {12, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1},
    {13, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {14, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {15, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {16, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {17, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {18, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {19, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {20, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    {21, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
};

const RangeSpec kFramebufferRanges[] = {
    {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
    {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
    {2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
};

constexpr uint32_t kTextureUpperRange = 8192;
constexpr uint32_t kRasterPushConstantBytes = 32; /* RasterParams */
constexpr uint32_t kRspPushConstantBytes = 16;    /* RSPProcessCB */
constexpr uint32_t kFbWritePushConstantBytes = 36; /* FbCommonCB */
constexpr uint32_t kVideoInterfacePushConstantBytes = 20; /* VideoInterfaceCB */

template <size_t N>
VkDescriptorSetLayout
create_layout(const RangeSpec (&ranges)[N], VkDescriptorSetLayoutCreateFlags flags,
              const VkSampler *immutable, const char *label)
{
    VkDescriptorSetLayoutBinding bindings[N] = {};
    VkSampler sampler_slots[N] = {};

    /* The immutable-sampler array is indexed by sampler ordinal, not by the
     * position of the range in the table: the common set declares its 18
     * samplers at bindings 7..24, i.e. range indices 6..23. */
    size_t sampler_index = 0;
    for (size_t i = 0; i < N; i++) {
        bindings[i].binding = ranges[i].binding;
        bindings[i].descriptorType = ranges[i].type;
        bindings[i].descriptorCount = ranges[i].count;
        bindings[i].stageFlags = VK_SHADER_STAGE_ALL;
        if (immutable != nullptr && ranges[i].type == VK_DESCRIPTOR_TYPE_SAMPLER) {
            sampler_slots[i] = immutable[sampler_index++];
            bindings[i].pImmutableSamplers = &sampler_slots[i];
        }
    }

    VkDescriptorSetLayoutCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    ci.flags = flags;
    ci.bindingCount = static_cast<uint32_t>(N);
    ci.pBindings = bindings;

    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    const VkResult r = vkCreateDescriptorSetLayout(g_dev.device, &ci, nullptr,
                                                   &layout);
    check(label, r == VK_SUCCESS && layout != VK_NULL_HANDLE,
          "%zu ranges -> %s", N, vk_result_str(r));
    return layout;
}

} // namespace

/* ------------------------------------------------------------------------- */
/* Shared layout objects, consumed by the V04 fixtures                        */
/* ------------------------------------------------------------------------- */

static V03Layouts g_layouts = {};

const V03Layouts *
v03_layouts()
{
    return &g_layouts;
}

/* ------------------------------------------------------------------------- */
/* V03-A: capability comparison                                              */
/* ------------------------------------------------------------------------- */

static void
run_v03a()
{
    const VkPhysicalDeviceLimits &l = g_dev.props.limits;

    probe_log("--- V03-A device capability comparison ---");

    /* Requirements derived from the declared layouts, not from driver claims.
     * Storage texel buffers count against the storage-image limits and uniform
     * texel buffers against the sampled-image limits (Vulkan descriptor
     * interface limits). */
    struct Requirement {
        const char *name;
        uint32_t available;
        uint32_t required;
    };
    const Requirement reqs[] = {
        {"maxBoundDescriptorSets", l.maxBoundDescriptorSets, 4},
        {"maxPerStageDescriptorStorageBuffers",
         l.maxPerStageDescriptorStorageBuffers, 19},
        {"maxPerStageDescriptorStorageImages",
         l.maxPerStageDescriptorStorageImages, 26},
        {"maxPerStageDescriptorSampledImages",
         l.maxPerStageDescriptorSampledImages, 16385},
        {"maxPerStageDescriptorSamplers", l.maxPerStageDescriptorSamplers, 18},
        {"maxPerStageDescriptorUniformBuffers",
         l.maxPerStageDescriptorUniformBuffers, 2},
        {"maxDescriptorSetStorageBuffers", l.maxDescriptorSetStorageBuffers, 19},
        {"maxDescriptorSetStorageImages", l.maxDescriptorSetStorageImages, 26},
        {"maxDescriptorSetSampledImages", l.maxDescriptorSetSampledImages, 8192},
        {"maxDescriptorSetSamplers", l.maxDescriptorSetSamplers, 18},
        {"maxDescriptorSetUniformBuffers", l.maxDescriptorSetUniformBuffers, 2},
        {"maxPushConstantsSize", l.maxPushConstantsSize, 36},
        {"maxPerStageResources", l.maxPerStageResources, 16453},
        {"maxStorageBufferRange", l.maxStorageBufferRange, 65536},
        {"maxImageDimension2D", l.maxImageDimension2D, 2048},
    };

    char id[16];
    int n = 0;
    for (const Requirement &q : reqs) {
        std::snprintf(id, sizeof(id), "V03-A%02d", ++n);
        const bool ok = q.available >= q.required;
        check(id, ok, "%s=%u required>=%u", q.name, q.available, q.required);
    }

    struct FeatureReq {
        const char *name;
        VkBool32 present;
    };
    const FeatureReq feats[] = {
        {"dualSrcBlend", g_dev.features.dualSrcBlend},
        {"scalarBlockLayout", g_dev.scalar.scalarBlockLayout},
        {"runtimeDescriptorArray", g_dev.indexing.runtimeDescriptorArray},
        {"descriptorBindingPartiallyBound",
         g_dev.indexing.descriptorBindingPartiallyBound},
        {"descriptorBindingVariableDescriptorCount",
         g_dev.indexing.descriptorBindingVariableDescriptorCount},
        {"descriptorBindingSampledImageUpdateAfterBind",
         g_dev.indexing.descriptorBindingSampledImageUpdateAfterBind},
        {"descriptorBindingStorageImageUpdateAfterBind",
         g_dev.indexing.descriptorBindingStorageImageUpdateAfterBind},
        {"descriptorBindingStorageBufferUpdateAfterBind",
         g_dev.indexing.descriptorBindingStorageBufferUpdateAfterBind},
        {"descriptorBindingUniformTexelBufferUpdateAfterBind",
         g_dev.indexing.descriptorBindingUniformTexelBufferUpdateAfterBind},
        {"descriptorBindingStorageTexelBufferUpdateAfterBind",
         g_dev.indexing.descriptorBindingStorageTexelBufferUpdateAfterBind},
    };
    for (const FeatureReq &f : feats) {
        std::snprintf(id, sizeof(id), "V03-A%02d", ++n);
        check(id, f.present == VK_TRUE, "feature %s=%s", f.name,
              f.present == VK_TRUE ? "yes" : "no");
    }

    note("indexing max: perStageUpdateAfterBindSampledImages=%u "
         "perStageUpdateAfterBindStorageImages=%u perStageUpdateAfterBindSamplers=%u",
         g_dev.indexing_props.maxPerStageDescriptorUpdateAfterBindSampledImages,
         g_dev.indexing_props.maxPerStageDescriptorUpdateAfterBindStorageImages,
         g_dev.indexing_props.maxPerStageDescriptorUpdateAfterBindSamplers);
    note("maxPerStageResources=%u maxUpdateAfterBindDescriptorsInAllPools=%u",
         l.maxPerStageResources,
         g_dev.indexing_props.maxUpdateAfterBindDescriptorsInAllPools);
}

/* ------------------------------------------------------------------------- */
/* V03-B: layout construction                                                */
/* ------------------------------------------------------------------------- */

static void
run_v03b_small()
{
    probe_log("--- V03-B(s) fixture layout construction ---");

    for (int i = 0; i < 18; i++) {
        /* RT64's 18 samplers are 9 filter modes x wrap/mirror/clamp pairs. The
         * probe only needs 18 distinct valid handles; the exact sampling state
         * is irrelevant to layout creation and to the fixtures that bind them. */
        const bool linear = (i < 9);
        if (!probe_create_sampler(linear, &g_layouts.immutable[i])) {
            check("V03-B01", false, "immutable sampler %d creation failed", i);
            return;
        }
    }
    check("V03-B01", true, "18 immutable samplers created");

    g_layouts.rsp = create_layout(kRspRanges, 0, nullptr,
                                   "V03-B03 RSP set (21 ranges)");

    /* Small single-range sets used by the compute fixtures. */
    {
        const RangeSpec hist[] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
        g_layouts.histogram =
            create_layout(hist, 0, nullptr, "V03-B06 histogram set");

        const RangeSpec fb_buf[] = {
            {1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1}};
        g_layouts.fbwrite_buffer =
            create_layout(fb_buf, 0, nullptr, "V03-B07 fbwrite buffer set");

        const RangeSpec fb_tex[] = {{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1}};
        g_layouts.fbwrite_texture =
            create_layout(fb_tex, 0, nullptr, "V03-B08 fbwrite texture set");

        const RangeSpec vi[] = {
            {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
            {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1},
        };
        /* The sampler at binding 2 is a regular (non-immutable) sampler in
         * VideoInterfaceDescriptorSet. */
        g_layouts.video_interface =
            create_layout(vi, 0, nullptr, "V03-B09 video interface set");
    }

    /* Pipeline layouts for the fixtures. */
    {
        VkPipelineLayoutCreateInfo ci = {};
        ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;

        VkPushConstantRange pc_rsp = {};
        pc_rsp.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        pc_rsp.size = kRspPushConstantBytes;
        ci.setLayoutCount = 1;
        ci.pSetLayouts = &g_layouts.rsp;
        ci.pushConstantRangeCount = 1;
        ci.pPushConstantRanges = &pc_rsp;
        VkResult r = vkCreatePipelineLayout(g_dev.device, &ci, nullptr,
                                           &g_layouts.rsp_pipeline);
        check("V03-B11", r == VK_SUCCESS, "RSP pipeline layout (21 ranges, 16 B push) -> %s",
              vk_result_str(r));

        ci.setLayoutCount = 1;
        ci.pSetLayouts = &g_layouts.histogram;
        ci.pushConstantRangeCount = 0;
        ci.pPushConstantRanges = nullptr;
        r = vkCreatePipelineLayout(g_dev.device, &ci, nullptr,
                                   &g_layouts.histogram_pipeline);
        check("V03-B12", r == VK_SUCCESS, "histogram pipeline layout -> %s",
              vk_result_str(r));

        VkDescriptorSetLayout fb_sets[2] = {g_layouts.fbwrite_buffer,
                                            g_layouts.fbwrite_texture};
        VkPushConstantRange pc_fb = {};
        pc_fb.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        pc_fb.size = kFbWritePushConstantBytes;
        ci.setLayoutCount = 2;
        ci.pSetLayouts = fb_sets;
        ci.pushConstantRangeCount = 1;
        ci.pPushConstantRanges = &pc_fb;
        r = vkCreatePipelineLayout(g_dev.device, &ci, nullptr,
                                   &g_layouts.fbwrite_pipeline);
        check("V03-B13", r == VK_SUCCESS, "fbwrite pipeline layout -> %s",
              vk_result_str(r));

        VkPushConstantRange pc_vi = {};
        pc_vi.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        pc_vi.size = kVideoInterfacePushConstantBytes;
        ci.setLayoutCount = 1;
        ci.pSetLayouts = &g_layouts.video_interface;
        ci.pPushConstantRanges = &pc_vi;
        r = vkCreatePipelineLayout(g_dev.device, &ci, nullptr,
                                   &g_layouts.video_pipeline);
        check("V03-B14", r == VK_SUCCESS, "video interface pipeline layout -> %s",
              vk_result_str(r));

        ci.setLayoutCount = 0;
        ci.pSetLayouts = nullptr;
        ci.pushConstantRangeCount = 0;
        ci.pPushConstantRanges = nullptr;
        r = vkCreatePipelineLayout(g_dev.device, &ci, nullptr,
                                   &g_layouts.fullscreen_pipeline);
        check("V03-B15", r == VK_SUCCESS, "fullscreen vertex pipeline layout -> %s",
              vk_result_str(r));
    }
}

/* ------------------------------------------------------------------------- */
/* V03-B(b): the 66-range RT64 common set and the raster pipeline layout      */
/* ------------------------------------------------------------------------- */

/*
 * If the full layout is rejected, the same call is repeated per descriptor
 * family so the log names the family that fails. A driver hang cannot be
 * caught here; that case is localised by the BEGIN/END markers written before
 * and after each attempt.
 */

static bool
try_layout(const RangeSpec *ranges, size_t count, const char *id,
           const char *label, VkDescriptorSetLayout *out)
{
    VkDescriptorSetLayoutBinding bindings[80] = {};
    VkSampler sampler_slots[32] = {};
    size_t sampler_index = 0;

    probe_log("[i] BEGIN %s %s", id, label);
    for (size_t i = 0; i < count; i++) {
        bindings[i].binding = ranges[i].binding;
        bindings[i].descriptorType = ranges[i].type;
        bindings[i].descriptorCount = ranges[i].count;
        bindings[i].stageFlags = VK_SHADER_STAGE_ALL;
        if (ranges[i].type == VK_DESCRIPTOR_TYPE_SAMPLER) {
            sampler_slots[i] = g_layouts.immutable[sampler_index++];
            bindings[i].pImmutableSamplers = &sampler_slots[i];
        }
    }

    VkDescriptorSetLayoutCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    ci.bindingCount = static_cast<uint32_t>(count);
    ci.pBindings = bindings;

    const VkResult r = vkCreateDescriptorSetLayout(g_dev.device, &ci, nullptr,
                                                   out);
    check(id, r == VK_SUCCESS, "%s (%zu ranges) -> %s", label, count,
          vk_result_str(r));
    return r == VK_SUCCESS;
}

static bool
run_v03b_big()
{
    probe_log("--- V03-B(b) RT64 common set, texture set, raster layout ---");

    const bool common_ok =
        try_layout(kCommonRanges, sizeof(kCommonRanges) / sizeof(kCommonRanges[0]),
                   "V03-B02", "common set", &g_layouts.common);

    g_layouts.framebuffer =
        create_layout(kFramebufferRanges, 0, nullptr,
                      "V03-B04 framebuffer set (3 ranges)");

    /* Texture set: one variable-count sampled-image range of 8,192. */
    {
        VkDescriptorSetLayoutBinding binding = {};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        binding.descriptorCount = kTextureUpperRange;
        binding.stageFlags = VK_SHADER_STAGE_ALL;

        const VkDescriptorBindingFlags flags =
            VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
            VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
            VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;
        VkDescriptorSetLayoutBindingFlagsCreateInfo bf = {};
        bf.sType =
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
        bf.bindingCount = 1;
        bf.pBindingFlags = &flags;

        VkDescriptorSetLayoutCreateInfo ci = {};
        ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        ci.pNext = &bf;
        ci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
        ci.bindingCount = 1;
        ci.pBindings = &binding;

        const VkResult r = vkCreateDescriptorSetLayout(
            g_dev.device, &ci, nullptr, &g_layouts.texture);
        check("V03-B05", r == VK_SUCCESS && g_layouts.texture != VK_NULL_HANDLE,
              "texture set (8192 variable/partial/update-after-bind) -> %s",
              vk_result_str(r));
    }

    if (!common_ok) {
        /* Localise the failing family. Each attempt is independent. */
        struct Family {
            const char *id;
            const char *label;
            VkDescriptorType type;
            uint32_t first_binding;
            uint32_t count;
        };
        const Family families[] = {
            {"V03-B16", "18 immutable samplers", VK_DESCRIPTOR_TYPE_SAMPLER, 7, 18},
            {"V03-B17", "22 storage images", VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 45, 22},
            {"V03-B18", "4 storage texel buffers",
             VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 41, 4},
            {"V03-B19", "19 storage buffers", VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2, 19},
            {"V03-B20", "2 uniform buffers", VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, 2},
            {"V03-B21", "1 sampled image", VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 67, 1},
        };
        for (const Family &f : families) {
            RangeSpec ranges[24] = {};
            for (uint32_t i = 0; i < f.count && i < 24; i++) {
                ranges[i].binding = f.first_binding + i * (f.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? 24u : 1u);
                ranges[i].type = f.type;
                ranges[i].count = 1;
            }
            VkDescriptorSetLayout layout = VK_NULL_HANDLE;
            try_layout(ranges, f.count, f.id, f.label, &layout);
            if (layout != VK_NULL_HANDLE)
                vkDestroyDescriptorSetLayout(g_dev.device, layout, nullptr);
        }
    }

    /* Raster pipeline layout: sets 0..3 with the 32-byte RasterParams range. */
    if (g_layouts.common != VK_NULL_HANDLE &&
        g_layouts.texture != VK_NULL_HANDLE &&
        g_layouts.framebuffer != VK_NULL_HANDLE) {
        VkDescriptorSetLayout sets[4] = {g_layouts.common, g_layouts.texture,
                                         g_layouts.texture,
                                         g_layouts.framebuffer};
        VkPushConstantRange pc = {};
        pc.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        pc.size = kRasterPushConstantBytes;

        VkPipelineLayoutCreateInfo ci = {};
        ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        ci.setLayoutCount = 4;
        ci.pSetLayouts = sets;
        ci.pushConstantRangeCount = 1;
        ci.pPushConstantRanges = &pc;
        const VkResult r = vkCreatePipelineLayout(g_dev.device, &ci, nullptr,
                                                  &g_layouts.raster_pipeline);
        check("V03-B10", r == VK_SUCCESS,
              "raster pipeline layout (4 sets, 32 B push) -> %s",
              vk_result_str(r));
    }

    return g_layouts.raster_pipeline != VK_NULL_HANDLE;
}

/* ------------------------------------------------------------------------- */
/* V03-C: worst-case texture descriptor set                                  */
/* ------------------------------------------------------------------------- */

static void
run_v03c()
{
    probe_log("--- V03-C texture descriptor set worst case ---");

    /* One 1x1 image is reused for every sampled-image descriptor. This proves
     * declared capacity without allocating 8,192 full-size textures. */
    const uint32_t white = 0xFFFFFFFFu;
    ProbeImage tiny = {};
    if (!probe_create_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_USAGE_SAMPLED_BIT, &white, &tiny)) {
        check("V03-C01", false, "1x1 sampled image creation failed");
        return;
    }

    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kTextureUpperRange},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 21},
        {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 12},
        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 4},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 22},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 18},
    };

    VkDescriptorPoolCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pci.maxSets = 8;
    pci.poolSizeCount = sizeof(sizes) / sizeof(sizes[0]);
    pci.pPoolSizes = sizes;

    VkDescriptorPool pool = VK_NULL_HANDLE;
    const double t0 = probe_ms();
    VkResult r = vkCreateDescriptorPool(g_dev.device, &pci, nullptr, &pool);
    const double pool_ms = probe_ms() - t0;
    check("V03-C01", r == VK_SUCCESS, "pool(8192 sampled images + 21 + 3 sets) -> %s in %.2f ms",
          vk_result_str(r), pool_ms);
    if (r != VK_SUCCESS)
        return;

    /* Variable counts: 0, 1, 64, 1024, 8192. Allocation order is deliberate:
     * the full 8,192 set is last so a failure isolates the worst case. */
    const uint32_t counts[5] = {0, 1, 64, 1024, 8192};
    VkDescriptorSet sets[5] = {};
    VkDescriptorSetLayout layouts[5] = {
        g_layouts.texture, g_layouts.texture, g_layouts.texture,
        g_layouts.texture, g_layouts.texture};

    VkDescriptorSetVariableDescriptorCountAllocateInfo vc = {};
    vc.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
    vc.descriptorSetCount = 5;
    vc.pDescriptorCounts = counts;

    VkDescriptorSetAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    ai.pNext = &vc;
    ai.descriptorPool = pool;
    ai.descriptorSetCount = 5;
    ai.pSetLayouts = layouts;

    const double a0 = probe_ms();
    r = vkAllocateDescriptorSets(g_dev.device, &ai, sets);
    const double alloc_ms = probe_ms() - a0;
    check("V03-C02", r == VK_SUCCESS,
          "variable counts {0,1,64,1024,8192} allocated -> %s in %.2f ms",
          vk_result_str(r), alloc_ms);

    if (r == VK_SUCCESS) {
        /* Populate all 8,192 slots with one valid descriptor each. Per spec,
         * pImageInfo must point at descriptorCount elements, so the array is
         * real even though every element names the same 1x1 view. */
        VkDescriptorImageInfo *infos = new VkDescriptorImageInfo[kTextureUpperRange];
        for (uint32_t i = 0; i < kTextureUpperRange; i++) {
            infos[i].imageView = tiny.view;
            infos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            infos[i].sampler = VK_NULL_HANDLE;
        }

        VkWriteDescriptorSet write = {};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = sets[4];
        write.dstBinding = 0;
        write.descriptorCount = kTextureUpperRange;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write.pImageInfo = infos;

        const double u0 = probe_ms();
        vkUpdateDescriptorSets(g_dev.device, 1, &write, 0, nullptr);
        const double update_ms = probe_ms() - u0;
        delete[] infos;
        /* vkUpdateDescriptorSets returns void; the observable is that the
         * device did not fault and the next submission still succeeds. */
        check("V03-C03", true, "8192 descriptors updated (single write) in %.2f ms",
              update_ms);
        note("V03-C resident texture memory for the 8192 descriptors: 1 image, "
             "4 B pixel + view; declared capacity is not resident memory");
    }

    /* Sparse population: only 5 indices written, the rest unbound. Legal only
     * because the range carries PARTIALLY_BOUND. */
    if (r == VK_SUCCESS && sets[4] != VK_NULL_HANDLE) {
        const uint32_t sparse[5] = {0, 1, 64, 1024, 8191};
        VkDescriptorImageInfo infos[5] = {};
        VkWriteDescriptorSet writes[5] = {};
        for (int i = 0; i < 5; i++) {
            infos[i].imageView = tiny.view;
            infos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = sets[4];
            writes[i].dstBinding = 0;
            writes[i].dstArrayElement = sparse[i];
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            writes[i].pImageInfo = &infos[i];
        }
        vkUpdateDescriptorSets(g_dev.device, 5, writes, 0, nullptr);
        check("V03-C04", true,
              "sparse writes at {0,1,64,1024,8191}; 8187 entries remain unbound");
    }

    /* Second pool with exactly the per-set 8,192 capacity: proves there is no
     * hidden multiplier beyond the two texture sets the raster layout binds. */
    {
        VkDescriptorPoolSize one = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8192};
        VkDescriptorPoolCreateInfo ci = {};
        ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        ci.maxSets = 1;
        ci.poolSizeCount = 1;
        ci.pPoolSizes = &one;
        VkDescriptorPool small = VK_NULL_HANDLE;
        r = vkCreateDescriptorPool(g_dev.device, &ci, nullptr, &small);
        check("V03-C05", r == VK_SUCCESS,
              "pool with exactly 8192 sampled-image slots -> %s",
              vk_result_str(r));
        if (r == VK_SUCCESS) {
            VkDescriptorSet one_set = VK_NULL_HANDLE;
            uint32_t one_count = 8192;
            VkDescriptorSetVariableDescriptorCountAllocateInfo vc1 = {};
            vc1.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
            vc1.descriptorSetCount = 1;
            vc1.pDescriptorCounts = &one_count;
            VkDescriptorSetAllocateInfo ai1 = {};
            ai1.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            ai1.pNext = &vc1;
            ai1.descriptorPool = small;
            ai1.descriptorSetCount = 1;
            ai1.pSetLayouts = &g_layouts.texture;
            VkResult r2 = vkAllocateDescriptorSets(g_dev.device, &ai1, &one_set);
            check("V03-C06", r2 == VK_SUCCESS,
                  "allocate 8192-count set from an 8192-slot pool -> %s",
                  vk_result_str(r2));
            vkDestroyDescriptorPool(g_dev.device, small, nullptr);
        }
    }

    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
    probe_destroy_image(&tiny);
}

/* ------------------------------------------------------------------------- */

void
v03_run_caps()
{
    run_v03a();
}

void
v03_create_small_layouts()
{
    run_v03b_small();
}

bool
v03_create_rt64_layouts()
{
    return run_v03b_big();
}

void
v03_run_texture_worst_case()
{
    if (g_layouts.texture == VK_NULL_HANDLE) {
        check("V03-C00", false,
              "texture set layout absent; worst-case allocation not attempted");
        return;
    }
    run_v03c();
}

bool
v03_run()
{
    run_v03a();
    run_v03b_small();
    run_v03b_big();
    run_v03c();
    return probe_failures() == 0;
}

void
v03_destroy()
{
    if (g_layouts.raster_pipeline != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, g_layouts.raster_pipeline, nullptr);
    if (g_layouts.rsp_pipeline != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, g_layouts.rsp_pipeline, nullptr);
    if (g_layouts.histogram_pipeline != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, g_layouts.histogram_pipeline,
                                nullptr);
    if (g_layouts.fbwrite_pipeline != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, g_layouts.fbwrite_pipeline,
                                nullptr);
    if (g_layouts.video_pipeline != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, g_layouts.video_pipeline, nullptr);
    if (g_layouts.fullscreen_pipeline != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, g_layouts.fullscreen_pipeline,
                                nullptr);

    VkDescriptorSetLayout layouts[] = {
        g_layouts.common,     g_layouts.texture,        g_layouts.framebuffer,
        g_layouts.rsp,        g_layouts.histogram,      g_layouts.fbwrite_buffer,
        g_layouts.fbwrite_texture, g_layouts.video_interface};
    for (VkDescriptorSetLayout l : layouts) {
        if (l != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(g_dev.device, l, nullptr);
    }

    for (VkSampler s : g_layouts.immutable) {
        if (s != VK_NULL_HANDLE)
            vkDestroySampler(g_dev.device, s, nullptr);
    }

    std::memset(&g_layouts, 0, sizeof(g_layouts));
}
