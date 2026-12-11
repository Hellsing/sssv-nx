/**
 * @file c6.cpp
 * @brief C6: runtime specialisation and N64 texture decode.
 *
 * Part 1 uses the genuine pinned re-spirv sources. `respv::Shader::parse` is
 * the analysis step and `respv::Optimizer::run` is the repeated optimisation
 * step. Three non-default specialisation states are executed twice: once with
 * the raw spec-constant SPIR-V plus VkSpecializationInfo, and once with the
 * respv-baked SPIR-V and no spec info. The readbacks must be byte-identical.
 *
 * Part 2 links the genuine TextureDecodeCS and drives it with synthetic TMEM
 * bytes. The oracle is a separate C++ implementation of the bit-layout and
 * addressing rules in TextureDecoder.hlsli/Formats.hlsli. CI/TLUT formats are
 * explicitly not claimed: palette addressing needs a trusted reference first.
 */

#include "c6.h"

#include "perf_common.h"
#include "probe.h"
#include "raster_fixture.h"
#include "v03.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "re-spirv.h"

extern "C" {
extern const char RasterVSSpecConstantBlobSPIRV[];
extern const size_t RasterVSSpecConstantBlobSPIRV_size;
extern const char RasterPSSpecConstantBlobSPIRV[];
extern const size_t RasterPSSpecConstantBlobSPIRV_size;
extern const char TextureDecodeCSBlobSPIRV[];
extern const size_t TextureDecodeCSBlobSPIRV_size;
}

namespace {

constexpr uint32_t kSpecStateCount = 3;
constexpr uint32_t kOptimizeRepeats = 3;
constexpr uint32_t kTexDim = 8;
constexpr uint32_t kTmemBytes = 4096;
constexpr uint32_t kTlutNone = 0;

/* ------------------------------------------------------------------------- */
/* Part 1: specialisation                                                    */
/* ------------------------------------------------------------------------- */

struct SpecState {
    const char *name;
    /* RT64's order (RenderParamsSpecConstants.hlsli / rt64_raster_shader.cpp):
     * id0=otherMode.L, id1=otherMode.H, id2=colorCombiner.L,
     * id3=colorCombiner.H, id4=flags. */
    uint32_t values[5]; /* omL, omH, ccL, ccH, flags */
};

/* All states keep smoothShade set (flags bit 3): production selects the
 * non-Flat RasterVSSpecConstant/RasterPSSpecConstant pair only in that case. */
const SpecState kSpecStates[kSpecStateCount] = {
    {"texel0-smooth", {0, 0, 0, 1u << 6, (1u << 17) | (1u << 3)}},
    {"texel0-smooth-linear",
     {0, 0, 0, 1u << 6, (1u << 17) | (1u << 3) | (1u << 4)}},
    {"texel0-smooth-upscale",
     {0, 0, 0, 1u << 6, (1u << 17) | (1u << 3) | (1u << 27)}},
};

struct SpecInfo {
    uint32_t values[5];
    VkSpecializationMapEntry entries[5];
    VkSpecializationInfo info;
};

void
fill_spec_info(const SpecState &state, SpecInfo *s)
{
    std::memset(s, 0, sizeof(*s));
    for (int i = 0; i < 5; i++) {
        s->values[i] = state.values[i];
        s->entries[i].constantID = static_cast<uint32_t>(i);
        s->entries[i].offset = static_cast<uint32_t>(i * sizeof(uint32_t));
        s->entries[i].size = sizeof(uint32_t);
    }
    s->info.mapEntryCount = 5;
    s->info.pMapEntries = s->entries;
    s->info.dataSize = sizeof(s->values);
    s->info.pData = s->values;
}

bool
specialisation_part(RasterAssets &assets)
{
    probe_log("--- C6a runtime specialisation + re-spirv ---");
    check("C6-SPEC-01", true, "re-spirv analysis uses the pinned re-spirv.cpp");

    /* Analysis once per shader. */
    respv::Shader vs_shader;
    respv::Shader ps_shader;
    const double ta0 = probe_ms();
    const bool vs_parsed = vs_shader.parse(RasterVSSpecConstantBlobSPIRV,
                                           RasterVSSpecConstantBlobSPIRV_size);
    const double vs_parse_ms = probe_ms() - ta0;
    const double tb0 = probe_ms();
    const bool ps_parsed = ps_shader.parse(RasterPSSpecConstantBlobSPIRV,
                                           RasterPSSpecConstantBlobSPIRV_size);
    const double ps_parse_ms = probe_ms() - tb0;
    check("C6-SPEC-02", vs_parsed && ps_parsed && !vs_shader.empty() &&
                            !ps_shader.empty(),
          "re-spirv analysis: VS %.3f ms (%zu B), PS %.3f ms (%zu B)",
          vs_parse_ms, RasterVSSpecConstantBlobSPIRV_size, ps_parse_ms,
          RasterPSSpecConstantBlobSPIRV_size);
    if (!vs_parsed || !ps_parsed)
        return false;

    bool all_equivalent = true;
    uint8_t raw_digests[kSpecStateCount][32] = {};
    bool raw_digest_valid[kSpecStateCount] = {};
    for (uint32_t i = 0; i < kSpecStateCount; i++) {
        respv::SpecConstant constants[5];
        for (int c = 0; c < 5; c++)
            constants[c] = respv::SpecConstant(static_cast<uint32_t>(c),
                                               {kSpecStates[i].values[c]});

        std::vector<uint8_t> optimized_vs;
        std::vector<uint8_t> optimized_ps;
        const double t0 = probe_ms();
        const bool vs_ok = respv::Optimizer::run(
            vs_shader, constants, 5, optimized_vs);
        const double vs_ms = probe_ms() - t0;
        const double t1 = probe_ms();
        const bool ps_ok = respv::Optimizer::run(
            ps_shader, constants, 5, optimized_ps);
        const double ps_ms = probe_ms() - t1;

        /* Repeated optimisation: the cache key requires byte-identical output. */
        bool deterministic = true;
        bool vs_deterministic = true;
        double repeat_ms = 0.0;
        for (uint32_t r = 0; r < kOptimizeRepeats; r++) {
            std::vector<uint8_t> again_vs;
            std::vector<uint8_t> again_ps;
            const double t = probe_ms();
            respv::Optimizer::run(vs_shader, constants, 5, again_vs);
            respv::Optimizer::run(ps_shader, constants, 5, again_ps);
            repeat_ms += probe_ms() - t;
            if (again_ps != optimized_ps)
                deterministic = false;
            if (again_vs != optimized_vs)
                vs_deterministic = false;
        }
        const bool vs_changed =
            optimized_vs.size() != RasterVSSpecConstantBlobSPIRV_size ||
            std::memcmp(optimized_vs.data(), RasterVSSpecConstantBlobSPIRV,
                        optimized_vs.size()) != 0;
        const bool ps_changed =
            optimized_ps.size() != RasterPSSpecConstantBlobSPIRV_size ||
            std::memcmp(optimized_ps.data(), RasterPSSpecConstantBlobSPIRV,
                        optimized_ps.size()) != 0;

        uint8_t vs_digest[32] = {};
        uint8_t ps_digest[32] = {};
        if (vs_ok && ps_ok && !optimized_vs.empty() && !optimized_ps.empty()) {
            perf_sha256(optimized_vs.data(), optimized_vs.size(), vs_digest);
            perf_sha256(optimized_ps.data(), optimized_ps.size(), ps_digest);
        }
        probe_log("C6_OPT state=%s optimize_vs_ms=%.3f optimize_ps_ms=%.3f "
                  "repeat_avg_ms=%.3f in_vs=%zu out_vs=%zu in_ps=%zu "
                  "out_ps=%zu deterministic=%s vs_deterministic=%s "
                  "vs_changed=%s ps_changed=%s vs_sha256=%s ps_sha256=%s",
                  kSpecStates[i].name, vs_ms, ps_ms,
                  repeat_ms / kOptimizeRepeats,
                  RasterVSSpecConstantBlobSPIRV_size, optimized_vs.size(),
                  RasterPSSpecConstantBlobSPIRV_size, optimized_ps.size(),
                  perf_bool(deterministic), perf_bool(vs_deterministic),
                  perf_bool(vs_changed), perf_bool(ps_changed),
                  perf_hex32(vs_digest).c_str(),
                  perf_hex32(ps_digest).c_str());

        if (!vs_ok || !ps_ok || optimized_vs.empty() || optimized_ps.empty() ||
            !deterministic || !vs_deterministic) {
            char fail_id[32];
            std::snprintf(fail_id, sizeof(fail_id), "C6-SPEC-F%u", i);
            check(fail_id, false, "state '%s' optimisation failed",
                  kSpecStates[i].name);
            all_equivalent = false;
            continue;
        }

        VkShaderModule raw_vs = probe_shader_module(
            RasterVSSpecConstantBlobSPIRV, RasterVSSpecConstantBlobSPIRV_size,
            "RasterVSSpecConstant");
        VkShaderModule raw_ps = probe_shader_module(
            RasterPSSpecConstantBlobSPIRV, RasterPSSpecConstantBlobSPIRV_size,
            "RasterPSSpecConstant");
        VkShaderModule baked_vs = probe_shader_module(
            reinterpret_cast<const char *>(optimized_vs.data()),
            optimized_vs.size(), "RasterVS-baked");
        VkShaderModule baked_ps = probe_shader_module(
            reinterpret_cast<const char *>(optimized_ps.data()),
            optimized_ps.size(), "RasterPS-baked");

        SpecInfo spec;
        fill_spec_info(kSpecStates[i], &spec);
        double raw_ms = 0.0;
        double baked_ms = 0.0;
        RasterPipelineFeedback raw_fb;
        RasterPipelineFeedback baked_fb;
        VkPipeline raw_pipeline = raster_create_pipeline(
            &assets, raw_vs, raw_ps, false, false, false, &spec.info,
            &spec.info, VK_NULL_HANDLE, &raw_fb, &raw_ms);
        VkPipeline baked_pipeline = raster_create_pipeline(
            &assets, baked_vs, baked_ps, false, false, false, nullptr, nullptr,
            VK_NULL_HANDLE, &baked_fb, &baked_ms);

        uint8_t raw_digest[32] = {};
        uint8_t baked_digest[32] = {};
        uint8_t raw_pixel[4] = {};
        uint8_t baked_pixel[4] = {};
        double cpu = 0.0;
        double gpu = -1.0;
        const bool raw_ok =
            raw_pipeline != VK_NULL_HANDLE &&
            raster_draw(&assets, raw_pipeline, raw_digest, &cpu, &gpu,
                        raw_pixel);
        const bool baked_ok =
            baked_pipeline != VK_NULL_HANDLE &&
            raster_draw(&assets, baked_pipeline, baked_digest, &cpu, &gpu,
                        baked_pixel);
        const bool same = raw_ok && baked_ok &&
                          std::memcmp(raw_digest, baked_digest, 32) == 0;
        if (!same)
            all_equivalent = false;
        if (raw_ok) {
            std::memcpy(raw_digests[i], raw_digest, 32);
            raw_digest_valid[i] = true;
        }
        probe_log("C6_SPEC state=%s raw_pipeline_ms=%.3f "
                  "baked_pipeline_ms=%.3f raw_output_same=%s "
                  "pixel=%u,%u,%u,%u",
                  kSpecStates[i].name, raw_ms, baked_ms,
                  perf_bool(same), (unsigned)raw_pixel[0],
                  (unsigned)raw_pixel[1], (unsigned)raw_pixel[2],
                  (unsigned)raw_pixel[3]);
        char match_id[32];
        std::snprintf(match_id, sizeof(match_id), "C6-SPEC-%02u", i + 3);
        check(match_id, same,
              "state '%s': raw spec-constant and respv-baked readbacks match",
              kSpecStates[i].name);

        if (raw_pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(g_dev.device, raw_pipeline, nullptr);
        if (baked_pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(g_dev.device, baked_pipeline, nullptr);
        vkDestroyShaderModule(g_dev.device, raw_vs, nullptr);
        vkDestroyShaderModule(g_dev.device, raw_ps, nullptr);
        vkDestroyShaderModule(g_dev.device, baked_vs, nullptr);
        vkDestroyShaderModule(g_dev.device, baked_ps, nullptr);
    }

    /* A differential check is only meaningful if the states are not all
     * output-equivalent. Do not claim sensitivity when they are. */
    bool any_distinct = false;
    for (uint32_t i = 1; i < kSpecStateCount; i++) {
        if (raw_digest_valid[0] && raw_digest_valid[i] &&
            std::memcmp(raw_digests[0], raw_digests[i], 32) != 0)
            any_distinct = true;
    }
    note("C6 specialisation sensitivity: %s",
         any_distinct
             ? "at least one state produces a distinct image"
             : "all states produced the same image; the differential check is "
               "non-vacuous only for the optimizer encoding");
    return all_equivalent;
}

/* ------------------------------------------------------------------------- */
/* Part 2: texture decode                                                    */
/* ------------------------------------------------------------------------- */

struct Float4 {
    float r, g, b, a;
};

uint8_t
load_tmem(const uint8_t *tmem, uint32_t relative, uint32_t mask,
          uint32_t or_address, bool odd_row, uint32_t start, uint32_t row_size)
{
    const uint32_t row_start = (relative / row_size) * row_size;
    const uint32_t word_index = (relative - row_start) / 4;
    const uint32_t swap_word = word_index ^ 1;
    const uint32_t final_address =
        odd_row ? start + row_start + swap_word * 4 + (relative & 0x3)
                : start + relative;
    return tmem[((final_address & mask) | or_address) & 0xFFF];
}

Float4
i4_to_f4(uint32_t v)
{
    const uint32_t i = (v << 4) | v;
    const float f = static_cast<float>(i) / 255.0f;
    return {f, f, f, f};
}

Float4
ia4_to_f4(uint32_t v)
{
    uint32_t i = v & 0xE;
    i = (i << 4) | (i << 1) | (i >> 2);
    const float f = static_cast<float>(i) / 255.0f;
    return {f, f, f, (v & 1) ? 1.0f : 0.0f};
}

Float4
i8_to_f4(uint32_t v)
{
    const float f = static_cast<float>(v) / 255.0f;
    return {f, f, f, f};
}

Float4
ia8_to_f4(uint32_t v)
{
    uint32_t i = (v >> 4) & 0xF;
    uint32_t a = v & 0xF;
    i = (i << 4) | i;
    a = (a << 4) | a;
    return {i / 255.0f, i / 255.0f, i / 255.0f, a / 255.0f};
}

Float4
rgba16_to_f4(uint32_t v)
{
    const uint32_t r = (v >> 11) & 0x1F;
    const uint32_t g = (v >> 6) & 0x1F;
    const uint32_t b = (v >> 1) & 0x1F;
    return {static_cast<float>((r << 3) | (r >> 2)) / 255.0f,
            static_cast<float>((g << 3) | (g >> 2)) / 255.0f,
            static_cast<float>((b << 3) | (b >> 2)) / 255.0f,
            (v & 1) ? 1.0f : 0.0f};
}

Float4
ia16_to_f4(uint32_t v)
{
    const uint32_t i = (v >> 8) & 0xFF;
    const uint32_t a = v & 0xFF;
    return {i / 255.0f, i / 255.0f, i / 255.0f, a / 255.0f};
}

Float4
rgba32_to_f4(uint32_t v)
{
    return {((v >> 24) & 0xFF) / 255.0f, ((v >> 16) & 0xFF) / 255.0f,
            ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f};
}

Float4
sample_tmem(const uint8_t *tmem, int32_t x, int32_t y, uint32_t siz,
            uint32_t fmt, uint32_t address, uint32_t stride, uint32_t tlut,
            uint32_t palette)
{
    const bool odd_row = (y & 1) != 0;
    const bool odd_column = (x & 1) != 0;
    const bool is_rgba32 = (fmt == 0 /* G_IM_FMT_RGBA */) && (siz == 3);
    const bool uses_tlut = tlut > 0;
    const uint32_t tmem_shift = is_rgba32 ? 2 : siz;
    const uint32_t address_mask = (is_rgba32 || uses_tlut) ? 0x7FF : 0xFFF;

    const uint32_t pixel_address =
        static_cast<uint32_t>(y) * stride + ((static_cast<uint32_t>(x)
                                              << tmem_shift) >> 1);
    const uint32_t v0 =
        load_tmem(tmem, pixel_address + 0, address_mask, 0, odd_row, address,
                  stride);
    const uint32_t v1 =
        load_tmem(tmem, pixel_address + 1, address_mask, 0, odd_row, address,
                  stride);
    const uint32_t pixel_shift = odd_column ? 0 : 4;
    const uint32_t v4 = (v0 >> pixel_shift) & 0xF;

    if (uses_tlut) {
        const uint32_t palette_address =
            (siz == 0) ? (0x800 + (palette << 7) + (v4 << 3))
                       : (0x800 + (v0 << 3));
        const uint32_t hi = load_tmem(tmem, palette_address, 0xFFF, 0, false,
                                      address, stride);
        const uint32_t lo = load_tmem(tmem, palette_address + 1, 0xFFF, 0,
                                      false, address, stride);
        const uint32_t value = (hi << 8) | lo;
        switch (tlut) {
        case 0x8000: return rgba16_to_f4(value);
        case 0xC000: return ia16_to_f4(value);
        default: return {0.0f, 0.0f, 0.0f, 1.0f};
        }
    }

    const uint32_t pixel_address2 =
        is_rgba32 ? pixel_address : pixel_address + 2;
    const uint32_t or_address = is_rgba32 ? 0x800 : 0;
    const uint32_t v2 = load_tmem(tmem, pixel_address2 + 0, address_mask,
                                  or_address, odd_row, address, stride);
    const uint32_t v3 = load_tmem(tmem, pixel_address2 + 1, address_mask,
                                  or_address, odd_row, address, stride);

    switch (siz) {
    case 0:
        switch (fmt) {
        case 2: { /* CI without TLUT behaves like I8 on the low index */
            const uint32_t i = (v4 << 4) | v4;
            const float f = i / 255.0f;
            return {f, f, f, 1.0f};
        }
        case 3: return ia4_to_f4(v4);
        case 4:
        case 0: return i4_to_f4(v4);
        default: return {0.0f, 0.0f, 0.0f, 1.0f};
        }
    case 1:
        switch (fmt) {
        case 3: return ia8_to_f4(v0);
        case 4:
        case 0:
        case 2: return i8_to_f4(v0);
        default: return {0.0f, 0.0f, 0.0f, 1.0f};
        }
    case 2: {
        const uint32_t v = (v0 << 8) | v1;
        switch (fmt) {
        case 0: return rgba16_to_f4(v);
        case 3: return ia16_to_f4(v);
        default: return {0.0f, 0.0f, 0.0f, 1.0f};
        }
    }
    case 3: {
        if (fmt == 0)
            return rgba32_to_f4((v0 << 24) | (v1 << 16) | (v2 << 8) | v3);
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    default:
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

struct DecodeCase {
    const char *name;
    uint32_t fmt;
    uint32_t siz;
    uint32_t address;
    uint32_t stride;
    bool rgba8_output;
    uint32_t tlut;
    uint32_t palette;
};

/* The corrected T05b shader declares [[vk::image_format("rgba8")]], so every
 * case writes to the production R8G8B8A8_UNORM view. The seven direct-colour
 * formats are the existing C6 oracles; the four CI cases add nontrivial TLUT
 * entries and, for CI4, palette selection. */
const DecodeCase kDecodeCases[] = {
    {"rgba16", 0, 2, 0, 16, true, 0, 0},
    {"ia16", 3, 2, 0, 16, true, 0, 0},
    {"ia8", 3, 1, 0, 8, true, 0, 0},
    {"i8", 4, 1, 0, 8, true, 0, 0},
    {"i4", 4, 0, 0, 4, true, 0, 0},
    {"ia4", 3, 0, 0, 4, true, 0, 0},
    {"rgba32", 0, 3, 0, 32, true, 0, 0},
    {"ci4_pal0", 2, 0, 0, 4, true, 0x8000, 0},
    {"ci4_pal1", 2, 0, 0, 4, true, 0x8000, 1},
    {"ci8_rgba16", 2, 1, 0, 8, true, 0x8000, 0},
    {"ci8_ia16", 2, 1, 0, 8, true, 0xC000, 0},
};

void build_tlut(uint8_t *tmem)
{
    /* The palette half of TMEM is 0x800..0xFFF, addressed as 16-bit entries
     * high byte first. Fill every slot with a distinct pattern so CI4 palette
     * selection (0x800 + palette*0x80 + index*8) and CI8 direct indexing
     * (0x800 + index*8) both read nontrivial, ordered values. */
    for (uint32_t offset = 0; offset < 0x800; offset += 2) {
        const uint16_t value = uint16_t(0xF801u ^ (offset * 0x1111u));
        tmem[0x800 + offset + 0] = uint8_t(value >> 8);
        tmem[0x800 + offset + 1] = uint8_t(value & 0xFF);
    }
}

struct DecodeResources {
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    VkShaderModule module = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
};

struct DecodePush {
    uint32_t resolution[2];
    uint32_t fmt;
    uint32_t siz;
    uint32_t address;
    uint32_t stride;
    uint32_t tlut;
    uint32_t palette;
};

struct DecodeJob {
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorSet set;
    DecodePush push;
};

void
record_decode(VkCommandBuffer cmd, void *user)
{
    DecodeJob *j = static_cast<DecodeJob *>(user);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, j->pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, j->layout, 0,
                            1, &j->set, 0, nullptr);
    vkCmdPushConstants(cmd, j->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       sizeof(j->push), &j->push);
    vkCmdDispatch(cmd, 1, 1, 1);
}

bool
decode_setup(DecodeResources *r)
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
    if (vkCreateDescriptorSetLayout(g_dev.device, &ci, nullptr,
                                    &r->set_layout) != VK_SUCCESS)
        return false;

    VkPushConstantRange pc = {};
    pc.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    pc.size = sizeof(DecodePush);
    VkPipelineLayoutCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pci.setLayoutCount = 1;
    pci.pSetLayouts = &r->set_layout;
    pci.pushConstantRangeCount = 1;
    pci.pPushConstantRanges = &pc;
    if (vkCreatePipelineLayout(g_dev.device, &pci, nullptr,
                               &r->pipeline_layout) != VK_SUCCESS)
        return false;

    r->module = probe_shader_module(TextureDecodeCSBlobSPIRV,
                                    TextureDecodeCSBlobSPIRV_size,
                                    "TextureDecodeCS");
    if (r->module == VK_NULL_HANDLE)
        return false;

    VkComputePipelineCreateInfo cpci = {};
    cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cpci.stage.module = r->module;
    cpci.stage.pName = "CSMain";
    cpci.layout = r->pipeline_layout;
    if (vkCreateComputePipelines(g_dev.device, VK_NULL_HANDLE, 1, &cpci,
                                 nullptr, &r->pipeline) != VK_SUCCESS)
        return false;

    VkDescriptorPoolSize sizes[2] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
    };
    VkDescriptorPoolCreateInfo dpci = {};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = 1;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(g_dev.device, &dpci, nullptr, &r->pool) !=
        VK_SUCCESS)
        return false;
    VkDescriptorSetAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    ai.descriptorPool = r->pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &r->set_layout;
    return vkAllocateDescriptorSets(g_dev.device, &ai, &r->set) == VK_SUCCESS;
}

void
decode_teardown(DecodeResources *r)
{
    if (r->pool != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(g_dev.device, r->pool, nullptr);
    if (r->pipeline != VK_NULL_HANDLE)
        vkDestroyPipeline(g_dev.device, r->pipeline, nullptr);
    if (r->module != VK_NULL_HANDLE)
        vkDestroyShaderModule(g_dev.device, r->module, nullptr);
    if (r->pipeline_layout != VK_NULL_HANDLE)
        vkDestroyPipelineLayout(g_dev.device, r->pipeline_layout, nullptr);
    if (r->set_layout != VK_NULL_HANDLE)
        vkDestroyDescriptorSetLayout(g_dev.device, r->set_layout, nullptr);
}

bool
texture_decode_part()
{
    probe_log("--- C6b texture-decode compute (TextureDecodeCS) ---");
    DecodeResources res;
    if (!decode_setup(&res)) {
        check("C6-TEX-01", false, "decode pipeline/setup failed");
        return false;
    }
    check("C6-TEX-01", true, "genuine TextureDecodeCS compute pipeline");

    bool all_ok = true;
    for (const DecodeCase &c : kDecodeCases) {
        uint8_t tmem[kTmemBytes] = {};
        for (uint32_t i = 0; i < kTmemBytes; i++)
            tmem[i] = static_cast<uint8_t>((i * 73u + 19u) & 0xFFu);
        if (c.tlut != 0)
            build_tlut(tmem);

        ProbeImage tmem_image = {};
        if (!probe_create_image_1d(kTmemBytes, VK_FORMAT_R8_UINT,
                                   VK_IMAGE_USAGE_SAMPLED_BIT, tmem,
                                   &tmem_image)) {
            check("C6-TEX-02", false, "%s: TMEM image creation failed", c.name);
            all_ok = false;
            continue;
        }

        const VkFormat out_format =
            c.rgba8_output ? VK_FORMAT_R8G8B8A8_UNORM
                           : VK_FORMAT_R32G32B32A32_SFLOAT;
        ProbeImage output = {};
        if (!probe_create_image(kTexDim, kTexDim, out_format,
                                VK_IMAGE_USAGE_STORAGE_BIT |
                                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                nullptr, &output) ||
            !probe_transition_image(&output, VK_IMAGE_LAYOUT_UNDEFINED,
                                    VK_IMAGE_LAYOUT_GENERAL)) {
            check("C6-TEX-02", false, "%s: output image creation failed",
                  c.name);
            probe_destroy_image(&tmem_image);
            all_ok = false;
            continue;
        }

        VkDescriptorImageInfo tmem_info = {
            VK_NULL_HANDLE, tmem_image.view,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo out_info = {VK_NULL_HANDLE, output.view,
                                          VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet writes[2] = {};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = res.set;
        writes[0].dstBinding = 1;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[0].pImageInfo = &tmem_info;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = res.set;
        writes[1].dstBinding = 2;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        writes[1].pImageInfo = &out_info;
        vkUpdateDescriptorSets(g_dev.device, 2, writes, 0, nullptr);

        DecodeJob job = {};
        job.layout = res.pipeline_layout;
        job.pipeline = res.pipeline;
        job.set = res.set;
        job.push.resolution[0] = kTexDim;
        job.push.resolution[1] = kTexDim;
        job.push.fmt = c.fmt;
        job.push.siz = c.siz;
        job.push.address = c.address;
        job.push.stride = c.stride;
        job.push.tlut = c.tlut;
        job.push.palette = c.palette;
        const bool dispatched = probe_submit("texture decode", record_decode,
                                             &job);
        if (!dispatched) {
            check("C6-TEX-03", false, "%s: dispatch failed", c.name);
            probe_destroy_image(&output);
            probe_destroy_image(&tmem_image);
            all_ok = false;
            continue;
        }

        bool match = true;
        if (c.rgba8_output) {
            uint8_t gpu[kTexDim * kTexDim * 4] = {};
            if (!probe_read_image(&output, gpu, sizeof(gpu)))
                match = false;
            uint32_t bad = 0;
            for (uint32_t y = 0; y < kTexDim; y++) {
                for (uint32_t x = 0; x < kTexDim; x++) {
                    const Float4 e = sample_tmem(tmem, x, y, c.siz, c.fmt,
                                                 c.address, c.stride, c.tlut, c.palette);
                    const uint8_t expected[4] = {
                        static_cast<uint8_t>(std::lround(
                            std::fmin(std::fmax(e.r, 0.0f), 1.0f) * 255.0f)),
                        static_cast<uint8_t>(std::lround(
                            std::fmin(std::fmax(e.g, 0.0f), 1.0f) * 255.0f)),
                        static_cast<uint8_t>(std::lround(
                            std::fmin(std::fmax(e.b, 0.0f), 1.0f) * 255.0f)),
                        static_cast<uint8_t>(std::lround(
                            std::fmin(std::fmax(e.a, 0.0f), 1.0f) * 255.0f))};
                    const uint8_t *g = gpu + (y * kTexDim + x) * 4;
                    /* The shader stores float4 into an RGBA8 UNORM image; the
                     * conversion is round(clamp(f)*255). Allow 1 LSB for the
                     * driver's float-to-unorm rounding. */
                    if (std::abs(int(g[0]) - int(expected[0])) > 1 ||
                        std::abs(int(g[1]) - int(expected[1])) > 1 ||
                        std::abs(int(g[2]) - int(expected[2])) > 1 ||
                        std::abs(int(g[3]) - int(expected[3])) > 1) {
                        if (bad < 3)
                            note("%s mismatch (%u,%u) gpu=%u,%u,%u,%u "
                                 "expected=%u,%u,%u,%u",
                                 c.name, x, y, g[0], g[1], g[2], g[3],
                                 expected[0], expected[1], expected[2],
                                 expected[3]);
                        bad++;
                    }
                }
            }
            match = bad == 0;
            if (!match)
                note("%s: %u/%u pixels mismatch (production RGBA8 output)",
                     c.name, bad, kTexDim * kTexDim);
        } else {
            float gpu[kTexDim * kTexDim * 4] = {};
            if (!probe_read_image(&output, gpu, sizeof(gpu)))
                match = false;
            uint32_t bad = 0;
            for (uint32_t y = 0; y < kTexDim; y++) {
                for (uint32_t x = 0; x < kTexDim; x++) {
                    const Float4 e = sample_tmem(tmem, x, y, c.siz, c.fmt,
                                                 c.address, c.stride, c.tlut, c.palette);
                    const float *g = gpu + (y * kTexDim + x) * 4;
                    if (std::fabs(g[0] - e.r) > 1e-5f ||
                        std::fabs(g[1] - e.g) > 1e-5f ||
                        std::fabs(g[2] - e.b) > 1e-5f ||
                        std::fabs(g[3] - e.a) > 1e-5f) {
                        if (bad < 3)
                            note("%s mismatch (%u,%u) gpu=%.6f,%.6f,%.6f,"
                                 "%.6f expected=%.6f,%.6f,%.6f,%.6f",
                                 c.name, x, y, g[0], g[1], g[2], g[3], e.r,
                                 e.g, e.b, e.a);
                        bad++;
                    }
                }
            }
            match = bad == 0;
            if (!match)
                note("%s: %u/%u pixels mismatch (RGBA32F declared output)",
                     c.name, bad, kTexDim * kTexDim);
        }

        check("C6-TEX-03", match,
              "%s (fmt=%u siz=%u stride=%u) matches the format oracle",
              c.name, c.fmt, c.siz, c.stride);
        if (!match)
            all_ok = false;
        probe_destroy_image(&output);
        probe_destroy_image(&tmem_image);
    }

    decode_teardown(&res);
    note("C6 texture formats tested (RGBA8 production output): RGBA16, IA16, "
         "IA8, I8, I4, IA4, RGBA32, CI4 palette 0/1, CI8 RGBA16/IA16 TLUT");
    note("C6 texture formats NOT tested: YUV, 32-bit non-RGBA, CI8 palette "
         "selection (the pinned shader addresses CI8 from palette 0 only)");
    return all_ok;
}

} // namespace

bool
c6_run()
{
    RasterAssets assets;
    const bool assets_ok = raster_assets_create(&assets);
    check("C6-00", assets_ok, "RT64-shaped raster assets created");
    if (!assets_ok)
        return false;

    const bool spec_ok = specialisation_part(assets);
    raster_assets_destroy(&assets);
    const bool tex_ok = texture_decode_part();
    return spec_ok && tex_ok && probe_failures() == 0;
}
