/**
 * @file c3.cpp
 * @brief C3: pipeline-cache measurement on the eight genuine RT64 uber states.
 *
 * The eight states are the pinned `RasterShaderUber` matrix: zCmp/zUpd/cvgAdd
 * are the low three bits of the pipeline index, alpha blending is always on
 * (SRC1_ALPHA / ONE_MINUS_SRC1_ALPHA), culling is off, NoN is on, the depth
 * target is D32_FLOAT and the colour target is R8G8B8A8_UNORM (usesHDR=false).
 * The two shader modules are created once and reused for all eight pipelines,
 * exactly as `RasterShaderUber` does.
 *
 * Scenarios:
 *   A - fresh process, VK_NULL_HANDLE cache
 *   B - fresh process, empty VkPipelineCache
 *   C - populated in-memory cache; each pipeline destroyed and recreated 5x
 *   D - fresh process, cache bytes persisted by a preceding run
 *
 * A fresh process is not a cold driver/system state; the driver runs in the
 * application process here, so its caches start empty, but GPU/system caches do
 * not. The log names this distinction and never calls the result "cold GPU".
 */

#include "c3.h"

#include "perf_common.h"
#include "probe.h"
#include "raster_fixture.h"
#include "v03.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <sys/stat.h>

extern "C" {
extern const char RasterVSDynamicBlobSPIRV[];
extern const size_t RasterVSDynamicBlobSPIRV_size;
extern const char RasterPSDynamicBlobSPIRV[];
extern const size_t RasterPSDynamicBlobSPIRV_size;
}

namespace {

constexpr uint32_t kStateCount = 8;
constexpr uint32_t kRepeatRounds = 5;
constexpr uint64_t kCacheMaxBytes = 32ull * 1024ull * 1024ull;
constexpr uint64_t kMetaMaxBytes = 4096;

const char *kCacheDir = "sdmc:/switch/sssvnx-perf";
const char *kCachePath = "sdmc:/switch/sssvnx-perf/pipeline.cache";
const char *kMetaPath = "sdmc:/switch/sssvnx-perf/pipeline.cache.meta";
const char *kSchema = "rt64-perf-c3-v1";
const char *kRt64Pin = "9166076c81de25c45b6f87eda32c83a4e627d0b2";

/* ------------------------------------------------------------------------- */
/* Cache header and metadata                                                 */
/* ------------------------------------------------------------------------- */

enum CacheValidation {
    CacheOk = 0,
    CacheMissing,
    CacheTooSmall,
    CacheTooLarge,
    CacheBadHeaderSize,
    CacheBadHeaderVersion,
    CacheVendorMismatch,
    CacheDeviceMismatch,
    CacheUuidMismatch,
    CacheMetaMismatch,
};

const char *
cache_validation_str(CacheValidation v)
{
    switch (v) {
    case CacheOk: return "OK";
    case CacheMissing: return "MISSING";
    case CacheTooSmall: return "TOO_SMALL";
    case CacheTooLarge: return "TOO_LARGE";
    case CacheBadHeaderSize: return "BAD_HEADER_SIZE";
    case CacheBadHeaderVersion: return "BAD_HEADER_VERSION";
    case CacheVendorMismatch: return "VENDOR_MISMATCH";
    case CacheDeviceMismatch: return "DEVICE_MISMATCH";
    case CacheUuidMismatch: return "UUID_MISMATCH";
    case CacheMetaMismatch: return "META_MISMATCH";
    }
    return "UNKNOWN";
}

struct CacheHeaderInfo {
    uint32_t header_size = 0;
    uint32_t header_version = 0;
    uint32_t vendor_id = 0;
    uint32_t device_id = 0;
    uint8_t uuid[VK_UUID_SIZE] = {};
};

bool
validate_cache_blob(const std::vector<uint8_t> &blob, CacheValidation *why,
                    CacheHeaderInfo *info)
{
    *why = CacheOk;
    if (blob.empty() || blob.size() < 32) {
        *why = blob.empty() ? CacheMissing : CacheTooSmall;
        return false;
    }
    if (blob.size() > kCacheMaxBytes) {
        *why = CacheTooLarge;
        return false;
    }

    info->header_size = perf_le32(blob.data() + 0);
    info->header_version = perf_le32(blob.data() + 4);
    info->vendor_id = perf_le32(blob.data() + 8);
    info->device_id = perf_le32(blob.data() + 12);
    std::memcpy(info->uuid, blob.data() + 16, VK_UUID_SIZE);

    if (info->header_size != 32) {
        *why = CacheBadHeaderSize;
        return false;
    }
    if (info->header_version != VK_PIPELINE_CACHE_HEADER_VERSION_ONE) {
        *why = CacheBadHeaderVersion;
        return false;
    }
    if (info->vendor_id != g_dev.props.vendorID) {
        *why = CacheVendorMismatch;
        return false;
    }
    if (info->device_id != g_dev.props.deviceID) {
        *why = CacheDeviceMismatch;
        return false;
    }
    if (std::memcmp(info->uuid, g_dev.props.pipelineCacheUUID, VK_UUID_SIZE) !=
        0) {
        *why = CacheUuidMismatch;
        return false;
    }
    return true;
}

struct CacheMeta {
    std::string schema;
    std::string probe;
    std::string rt64_pin;
    std::string raster_vs_sha;
    std::string raster_ps_sha;
    unsigned long long cache_size = 0;
    std::string cache_sha;
    std::string vendor;
    std::string device;
    std::string uuid;
};

bool
meta_get(const std::string &text, const char *key, std::string *out)
{
    const std::string prefix = std::string(key) + "=";
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t end = text.find('\n', pos);
        const std::string line = text.substr(
            pos, end == std::string::npos ? std::string::npos : end - pos);
        if (line.rfind(prefix, 0) == 0) {
            *out = line.substr(prefix.size());
            return true;
        }
        if (end == std::string::npos)
            break;
        pos = end + 1;
    }
    return false;
}

bool
meta_parse(const std::string &text, CacheMeta *meta)
{
    std::string size;
    if (!(meta_get(text, "schema", &meta->schema) &&
          meta_get(text, "probe", &meta->probe) &&
          meta_get(text, "rt64_pin", &meta->rt64_pin) &&
          meta_get(text, "raster_vs_sha256", &meta->raster_vs_sha) &&
          meta_get(text, "raster_ps_sha256", &meta->raster_ps_sha) &&
          meta_get(text, "cache_size", &size) &&
          meta_get(text, "cache_sha256", &meta->cache_sha) &&
          meta_get(text, "vendor_id", &meta->vendor) &&
          meta_get(text, "device_id", &meta->device) &&
          meta_get(text, "pipeline_cache_uuid", &meta->uuid)))
        return false;
    return std::sscanf(size.c_str(), "%llu", &meta->cache_size) == 1;
}

std::string
blob_sha(const char *data, size_t size)
{
    uint8_t digest[32];
    perf_sha256(data, size, digest);
    return perf_hex32(digest);
}

std::string
uuid_hex(const uint8_t uuid[VK_UUID_SIZE])
{
    char out[VK_UUID_SIZE * 2 + 1] = {};
    for (uint32_t i = 0; i < VK_UUID_SIZE; i++)
        std::snprintf(out + i * 2, 3, "%02x", uuid[i]);
    return out;
}

/* ------------------------------------------------------------------------- */
/* Cache file I/O                                                            */
/* ------------------------------------------------------------------------- */

bool
get_cache_data(VkPipelineCache cache, std::vector<uint8_t> *out, double *ms)
{
    const double t0 = probe_ms();
    size_t size = 0;
    VkResult r = vkGetPipelineCacheData(g_dev.device, cache, &size, nullptr);
    if (r != VK_SUCCESS || size == 0) {
        *ms = probe_ms() - t0;
        note("C3 vkGetPipelineCacheData(size) -> %s size=%zu", vk_result_str(r),
             size);
        out->clear();
        return false;
    }
    if (size > kCacheMaxBytes) {
        *ms = probe_ms() - t0;
        note("C3 cache size %zu exceeds the %llu-byte bound", size,
             (unsigned long long)kCacheMaxBytes);
        out->clear();
        return false;
    }

    bool ok = false;
    for (int attempt = 0; attempt < 4; attempt++) {
        out->resize(size);
        size_t actual = size;
        r = vkGetPipelineCacheData(g_dev.device, cache, &actual, out->data());
        if (r == VK_SUCCESS) {
            out->resize(actual);
            ok = true;
            break;
        }
        if (r == VK_INCOMPLETE) {
            /* `actual` is the number of bytes written, not the required size;
             * re-query with a null pointer to obtain the new required size. */
            size = 0;
            r = vkGetPipelineCacheData(g_dev.device, cache, &size, nullptr);
            if (r != VK_SUCCESS || size == 0 || size > kCacheMaxBytes)
                break;
            continue;
        }
        break;
    }
    *ms = probe_ms() - t0;
    if (!ok)
        note("C3 vkGetPipelineCacheData(data) -> %s", vk_result_str(r));
    return ok;
}

bool
persist_cache(const std::vector<uint8_t> &blob, const std::string &run_id,
              double *write_ms, bool *fallback)
{
    mkdir(kCacheDir, 0777);

    CacheHeaderInfo h = {};
    CacheValidation why = CacheOk;
    if (!validate_cache_blob(blob, &why, &h)) {
        note("C3 refusing to persist an invalid cache: %s",
             cache_validation_str(why));
        return false;
    }

    uint8_t digest[32];
    perf_sha256(blob.data(), blob.size(), digest);
    const std::string cache_sha = perf_hex32(digest);

    char meta[2048];
    const std::string vs_sha =
        blob_sha(RasterVSDynamicBlobSPIRV, RasterVSDynamicBlobSPIRV_size);
    const std::string ps_sha =
        blob_sha(RasterPSDynamicBlobSPIRV, RasterPSDynamicBlobSPIRV_size);
    const int n = std::snprintf(
        meta, sizeof(meta),
        "schema=%s\n"
        "probe=%s\n"
        "rt64_pin=%s\n"
        "state_count=%u\n"
        "raster_vs_sha256=%s\n"
        "raster_ps_sha256=%s\n"
        "cache_size=%llu\n"
        "cache_sha256=%s\n"
        "vendor_id=0x%04x\n"
        "device_id=0x%04x\n"
        "pipeline_cache_uuid=%s\n"
        "run_id=%s\n",
        kSchema, SSSVNX_PROBE_ID, kRt64Pin, kStateCount, vs_sha.c_str(),
        ps_sha.c_str(), (unsigned long long)blob.size(), cache_sha.c_str(),
        h.vendor_id, h.device_id, uuid_hex(h.uuid).c_str(), run_id.c_str());

    const double t0 = probe_ms();
    bool fb = false;
    const bool cache_ok =
        perf_write_atomic(kCachePath, blob.data(), blob.size(), &fb);
    const bool meta_ok =
        n > 0 && perf_write_atomic(kMetaPath, meta, static_cast<size_t>(n),
                                   nullptr);
    *write_ms = probe_ms() - t0;
    *fallback = fb;
    return cache_ok && meta_ok;
}

bool
load_persisted(std::vector<uint8_t> *blob, CacheValidation *why,
               std::string *meta_reason, double *read_ms)
{
    const double t0 = probe_ms();
    const bool file_ok = perf_read_file(kCachePath, *blob, kCacheMaxBytes);
    *read_ms = probe_ms() - t0;
    if (!file_ok) {
        *why = CacheMissing;
        meta_reason->clear();
        return false;
    }

    CacheHeaderInfo h = {};
    if (!validate_cache_blob(*blob, why, &h))
        return false;

    std::vector<uint8_t> meta_bytes;
    if (!perf_read_file(kMetaPath, meta_bytes, kMetaMaxBytes) ||
        meta_bytes.empty()) {
        *why = CacheMetaMismatch;
        *meta_reason = "meta file missing";
        return false;
    }
    const std::string meta_text(meta_bytes.begin(), meta_bytes.end());
    CacheMeta meta;
    if (!meta_parse(meta_text, &meta)) {
        *why = CacheMetaMismatch;
        *meta_reason = "meta parse failed";
        return false;
    }
    if (meta.schema != kSchema) {
        *why = CacheMetaMismatch;
        *meta_reason = "schema mismatch";
        return false;
    }
    if (meta.probe != SSSVNX_PROBE_ID) {
        *why = CacheMetaMismatch;
        *meta_reason = "probe build mismatch";
        return false;
    }
    if (meta.rt64_pin != kRt64Pin) {
        *why = CacheMetaMismatch;
        *meta_reason = "rt64 pin mismatch";
        return false;
    }
    if (meta.raster_vs_sha !=
            blob_sha(RasterVSDynamicBlobSPIRV,
                     RasterVSDynamicBlobSPIRV_size) ||
        meta.raster_ps_sha !=
            blob_sha(RasterPSDynamicBlobSPIRV,
                     RasterPSDynamicBlobSPIRV_size)) {
        *why = CacheMetaMismatch;
        *meta_reason = "shader blob mismatch";
        return false;
    }
    uint8_t digest[32];
    perf_sha256(blob->data(), blob->size(), digest);
    if (meta.cache_sha != perf_hex32(digest)) {
        *why = CacheMetaMismatch;
        *meta_reason = "cache hash mismatch";
        return false;
    }
    if (meta.cache_size != blob->size()) {
        *why = CacheMetaMismatch;
        *meta_reason = "cache size mismatch";
        return false;
    }
    if (meta.uuid != uuid_hex(h.uuid)) {
        *why = CacheMetaMismatch;
        *meta_reason = "uuid meta mismatch";
        return false;
    }
    *meta_reason = "ok";
    return true;
}

/* ------------------------------------------------------------------------- */
/* State pipelines                                                           */
/* ------------------------------------------------------------------------- */

struct StatePipeline {
    VkPipeline pipeline = VK_NULL_HANDLE;
    RasterPipelineFeedback feedback = {};
};

StatePipeline
create_state(RasterAssets &assets, uint32_t state, VkPipelineCache cache,
             VkShaderModule vs, VkShaderModule fs, double *ms)
{
    const bool z_cmp = (state & 1u) != 0;
    const bool z_upd = (state & 2u) != 0;
    const bool cvg_add = (state & 4u) != 0;
    StatePipeline out;
    out.pipeline = raster_create_pipeline(&assets, vs, fs, z_cmp, z_upd,
                                          cvg_add, nullptr, nullptr, cache,
                                          &out.feedback, ms);
    return out;
}

const char *
feedback_hit(const RasterPipelineFeedback &fb)
{
    if (!fb.valid)
        return "-";
    return (fb.pipeline.flags &
            VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT_EXT)
               ? "app-cache-hit"
               : "app-cache-miss";
}

} // namespace

/* ------------------------------------------------------------------------- */
/* Scenario driver                                                           */
/* ------------------------------------------------------------------------- */

bool
c3_run(const std::string &scenario, bool cache_write,
       const std::string &run_id)
{
    const bool is_a = scenario == "A";
    const bool is_b = scenario == "B";
    const bool is_c = scenario == "C";
    const bool is_d = scenario == "D";
    if (!is_a && !is_b && !is_c && !is_d) {
        check("C3", false, "unknown scenario '%s' (expected A/B/C/D)",
              scenario.c_str());
        return false;
    }

    probe_log("--- C3 pipeline cache, scenario %s ---", scenario.c_str());
    note("C3 state matrix: 8 RasterShaderUber states, "
         "zCmp/zUpd/cvgAdd = low three bits; RGBA8 + D32; alpha blend on");
    note("C3 process scope: fresh application process; driver caches start "
         "empty, GPU/system caches do not. Not a cold-GPU measurement.");
    note("C3 device: vendor=0x%04x device=0x%04x uuid=%s", g_dev.props.vendorID,
         g_dev.props.deviceID, uuid_hex(g_dev.props.pipelineCacheUUID).c_str());
    note("C3 optional features: depth_clip=%s pipeline_feedback=%s "
         "memory_budget=%s",
         perf_bool(g_dev.depth_clip_enable),
         perf_bool(g_dev.pipeline_creation_feedback),
         perf_bool(g_dev.memory_budget));

    const VkDeviceSize app_before = probe_allocated_bytes();

    VkShaderModule vs = VK_NULL_HANDLE;
    VkShaderModule fs = VK_NULL_HANDLE;
    const double t_modules = probe_ms();
    vs = probe_shader_module(RasterVSDynamicBlobSPIRV,
                             RasterVSDynamicBlobSPIRV_size, "RasterVSDynamic");
    fs = probe_shader_module(RasterPSDynamicBlobSPIRV,
                             RasterPSDynamicBlobSPIRV_size, "RasterPSDynamic");
    const double modules_ms = probe_ms() - t_modules;
    check("C3-01", vs != VK_NULL_HANDLE && fs != VK_NULL_HANDLE,
          "genuine RasterVSDynamic/RasterPSDynamic modules in %.3f ms",
          modules_ms);
    if (vs == VK_NULL_HANDLE || fs == VK_NULL_HANDLE)
        return false;

    RasterAssets assets;
    const double t_assets = probe_ms();
    const bool assets_ok = raster_assets_create(&assets);
    const double assets_ms = probe_ms() - t_assets;
    check("C3-02", assets_ok, "RT64-shaped assets and descriptor sets in %.2f ms",
          assets_ms);
    if (!assets_ok)
        return false;

    VkPipelineCache cache = VK_NULL_HANDLE;
    std::vector<uint8_t> loaded;
    bool cache_loaded = false;
    double cache_load_ms = 0.0;

    if (is_b || is_c) {
        VkPipelineCacheCreateInfo cci = {};
        cci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
        const double t0 = probe_ms();
        const VkResult r =
            vkCreatePipelineCache(g_dev.device, &cci, nullptr, &cache);
        cache_load_ms = probe_ms() - t0;
        check("C3-03", r == VK_SUCCESS,
              "empty application cache -> %s in %.3f ms", vk_result_str(r),
              cache_load_ms);
        if (r != VK_SUCCESS)
            return false;
    } else if (is_d) {
        CacheValidation why = CacheOk;
        std::string meta_reason;
        double read_ms = 0.0;
        const bool file_ok =
            load_persisted(&loaded, &why, &meta_reason, &read_ms);
        if (file_ok) {
            VkPipelineCacheCreateInfo cci = {};
            cci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
            cci.initialDataSize = loaded.size();
            cci.pInitialData = loaded.data();
            const double t0 = probe_ms();
            const VkResult r =
                vkCreatePipelineCache(g_dev.device, &cci, nullptr, &cache);
            cache_load_ms = probe_ms() - t0;
            cache_loaded = (r == VK_SUCCESS);
            check("C3-03", cache_loaded,
                  "persisted cache loaded (%zu B, header %s) -> %s in %.3f ms",
                  loaded.size(), cache_validation_str(why), vk_result_str(r),
                  cache_load_ms);
        } else {
            check("C3-03", false,
                  "persisted cache rejected (%s, meta %s); D aborted rather "
                  "than measured as a cold run",
                  cache_validation_str(why),
                  meta_reason.empty() ? "n/a" : meta_reason.c_str());
            vkDestroyShaderModule(g_dev.device, vs, nullptr);
            vkDestroyShaderModule(g_dev.device, fs, nullptr);
            raster_assets_destroy(&assets);
            return false;
        }
        note("C3 cache read %.3f ms, load %.3f ms", read_ms, cache_load_ms);
    } else {
        note("C3 scenario A: VK_NULL_HANDLE cache, no cache object created");
    }

    StatePipeline pipes[kStateCount];
    double first_ms[kStateCount] = {};
    int created = 0;
    double create_total = 0.0;
    for (uint32_t i = 0; i < kStateCount; i++) {
        pipes[i] = create_state(assets, i, cache, vs, fs, &first_ms[i]);
        create_total += first_ms[i];
        if (pipes[i].pipeline != VK_NULL_HANDLE)
            created++;
        probe_log("C3_PIPELINE scenario=%s state=%u ms=%.3f cache_hit=%s "
                  "feedback_flags=0x%08x feedback_duration_ns=%llu",
                  scenario.c_str(), i, first_ms[i],
                  feedback_hit(pipes[i].feedback),
                  pipes[i].feedback.valid ? pipes[i].feedback.pipeline.flags
                                          : 0u,
                  (unsigned long long)(pipes[i].feedback.valid
                                           ? pipes[i].feedback.pipeline.duration
                                           : 0ull));
    }
    check("C3-04", created == static_cast<int>(kStateCount),
          "all 8 uber pipelines created (total %.2f ms, median %.2f ms)",
          create_total,
          perf_median(std::vector<double>(first_ms, first_ms + kStateCount)));
    if (created != static_cast<int>(kStateCount))
        return false;

    uint8_t baseline[kStateCount][32] = {};
    double draw_cpu = 0.0;
    double draw_gpu = 0.0;
    bool outputs_ok = true;
    for (uint32_t i = 0; i < kStateCount; i++) {
        double cpu = 0.0;
        double gpu = -1.0;
        if (!raster_draw(&assets, pipes[i].pipeline, baseline[i], &cpu, &gpu, nullptr)) {
            outputs_ok = false;
            break;
        }
        draw_cpu += cpu;
        if (gpu >= 0.0)
            draw_gpu += gpu;
        probe_log("C3_OUTPUT scenario=%s state=%u sample=first sha256=%s "
                  "draw_cpu_ms=%.3f gpu_ms=%.3f",
                  scenario.c_str(), i, perf_hex32(baseline[i]).c_str(), cpu, gpu);
    }
    check("C3-05", outputs_ok,
          "all 8 states drew 32x32 pixels and read back");
    if (!outputs_ok)
        return false;

    uint32_t repeat_hits = 0;
    uint32_t repeat_samples = 0;
    if (is_c) {
        for (uint32_t round = 0; round < kRepeatRounds; round++) {
            for (uint32_t i = 0; i < kStateCount; i++) {
                if (pipes[i].pipeline != VK_NULL_HANDLE)
                    vkDestroyPipeline(g_dev.device, pipes[i].pipeline, nullptr);
                pipes[i].pipeline = VK_NULL_HANDLE;
            }
            for (uint32_t i = 0; i < kStateCount; i++) {
                double ms = 0.0;
                pipes[i] = create_state(assets, i, cache, vs, fs, &ms);
                uint8_t digest[32] = {};
                double cpu = 0.0;
                double gpu = -1.0;
                const bool ok =
                    pipes[i].pipeline != VK_NULL_HANDLE &&
                    raster_draw(&assets, pipes[i].pipeline, digest, &cpu, &gpu, nullptr);
                const bool same =
                    ok && std::memcmp(digest, baseline[i], 32) == 0;
                if (!same)
                    outputs_ok = false;
                repeat_samples++;
                if (pipes[i].feedback.valid &&
                    (pipes[i].feedback.pipeline.flags &
                     VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT_EXT))
                    repeat_hits++;
                probe_log("C3_PIPELINE scenario=C state=%u sample=%u ms=%.3f "
                          "cache_hit=%s output_same=%s",
                          i, round + 1, ms, feedback_hit(pipes[i].feedback),
                          perf_bool(same));
            }
        }
        check("C3-06", outputs_ok,
              "5 destroy/recreate rounds reproduced the first-read output");
        note("C3 scenario C cache hits reported by feedback: %u/%u%s",
             repeat_hits, repeat_samples,
             g_dev.pipeline_creation_feedback ? "" : " (feedback unavailable)");
    }

    std::vector<uint8_t> cache_blob;
    if (cache != VK_NULL_HANDLE) {
        double cache_ms = 0.0;
        if (get_cache_data(cache, &cache_blob, &cache_ms)) {
            uint8_t digest[32];
            perf_sha256(cache_blob.data(), cache_blob.size(), digest);
            size_t second_size = 0;
            const VkResult second =
                vkGetPipelineCacheData(g_dev.device, cache, &second_size,
                                       nullptr);
            CacheHeaderInfo h = {};
            CacheValidation why = CacheOk;
            validate_cache_blob(cache_blob, &why, &h);
            const uint32_t objects =
                cache_blob.size() >= 36 ? perf_le32(cache_blob.data() + 32) : 0;
            probe_log("C3_CACHE_GET ms=%.3f size=%zu sha256=%s "
                      "second_size=%zu second_result=%s header=%s "
                      "vendor=0x%04x device=0x%04x uuid=%s objects=%u",
                      cache_ms, cache_blob.size(),
                      perf_hex32(digest).c_str(), second_size,
                      vk_result_str(second), cache_validation_str(why),
                      h.vendor_id, h.device_id, uuid_hex(h.uuid).c_str(),
                      objects);
            check("C3-07", true,
                  "cache data retrieved (%zu B, second call %zu B, %u object "
                  "records) in %.3f ms",
                  cache_blob.size(), second_size, objects, cache_ms);
            if (objects == 0)
                note("C3 cache contains no serialized object records");
        } else {
            check("C3-07", false,
                  "application cache was empty or unavailable");
        }
    }

    if (cache_write) {
        if (!is_b) {
            check("C3-08", false,
                  "--cache-write is only valid with scenario B (got %s)",
                  scenario.c_str());
        } else if (cache_blob.empty()) {
            check("C3-08", false,
                  "--cache-write requested but the driver returned no cache "
                  "data");
        } else {
            bool fallback = false;
            double write_ms = 0.0;
            const bool ok =
                persist_cache(cache_blob, run_id, &write_ms, &fallback);
            check("C3-08", ok,
                  "cache persisted (%zu B) in %.3f ms (rename_fallback=%s)",
                  cache_blob.size(), write_ms, perf_bool(fallback));
        }
    }

    if (is_d) {
        uint32_t hits = 0;
        if (g_dev.pipeline_creation_feedback) {
            for (uint32_t i = 0; i < kStateCount; i++) {
                if (pipes[i].feedback.pipeline.flags &
                    VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT_EXT)
                    hits++;
            }
        }
        note("C3 scenario D: cache_loaded=%s app_cache_hits=%u/%u",
             perf_bool(cache_loaded), hits, kStateCount);
    }

    for (uint32_t i = 0; i < kStateCount; i++) {
        if (pipes[i].pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(g_dev.device, pipes[i].pipeline, nullptr);
    }
    vkDestroyShaderModule(g_dev.device, vs, nullptr);
    vkDestroyShaderModule(g_dev.device, fs, nullptr);
    if (cache != VK_NULL_HANDLE)
        vkDestroyPipelineCache(g_dev.device, cache, nullptr);
    raster_assets_destroy(&assets);

    const VkDeviceSize app_after = probe_allocated_bytes();
    probe_log("C3_MEM scenario=%s app_before=%llu app_after=%llu delta=%lld",
              scenario.c_str(), (unsigned long long)app_before,
              (unsigned long long)app_after,
              (long long)(app_after - app_before));
    check("C3-09", app_after == app_before,
          "application-owned memory returned to baseline (%llu -> %llu)",
          (unsigned long long)app_before, (unsigned long long)app_after);
    note("C3 GPU draw totals: CPU submit+readback %.3f ms, GPU timestamps %.3f ms",
         draw_cpu, draw_gpu);
    return probe_failures() == 0;
}
