# Pipeline-cache feasibility — Option P (NVK 25.0.7)

- **Date:** 2026-12-11
- **Status:** source analysis complete; **hardware experiment NOT PERFORMED**
  (console netloader/control-plane blocked; see `docs/HIL.md` incident notes)
- **Why it matters:** the V05 raster pipeline creation cost **569.68 ms** while a
  submit+fence is **0.060 ms** and a dispatch **5.6 µs**. A fresh process with no
  `VkPipelineCache` recompiles every pipeline.

---

## 1. Source evidence

The packaged Option P archive is a repackaged Mesa 25.0.7 `libnvk.a` (see
[`driver-provenance.md`](driver-provenance.md)). The relevant code is Mesa's
common Vulkan runtime:

- `src/vulkan/runtime/vk_pipeline_cache.c` implements
  `vk_common_GetPipelineCacheData` and the serialized cache blob:
  - 32-byte `VkPipelineCacheHeaderVersionOne`;
  - object count and per-object type/key/data records;
  - `vk_pipeline_cache_object_serialize` skips objects whose ops have no
    `serialize` callback.
- NVK's shader cache object implements both directions:
  - `nvk_shader_serialize` (`nvk_shader.c:1174`)
  - `nvk_deserialize_shader` (`nvk_shader.c:1096`)
  - `.serialize` / `.deserialize` in the shader object ops (`nvk_shader.c:1326`,
    `:1339`).
- The packaged archive's loaderless shim sets
  `MESA_SHADER_CACHE_DISABLE=1` from a constructor. Mesa's **disk** shader cache
  is therefore off; an explicit application `VkPipelineCache` is the only
  persistence route.

**Bounded source conclusion:** the runtime can serialize NVK shader objects, so a
non-empty application cache is plausible. It does **not** prove that a warm
pipeline creation is faster: NAK/NIR compile, descriptor lowering, render-pass
compatibility and driver-side pipeline state may still dominate, and the shader
binary may still be revalidated or relinked.

## 2. What the experiment must measure

The owner's required matrix:

| Step | Measurement |
|---|---|
| Empty cache, first pipeline | wall-clock `vkCreateGraphicsPipelines` with `VK_NULL_HANDLE` cache |
| Repeated creation, same cache | same pipeline, same live cache |
| Cache-data extraction | `vkGetPipelineCacheData` size + SHA-256, first and second call |
| Persistence | write to an approved project-local SD path, read back, hash |
| Application exit + nxlink relaunch | two independent process runs |
| Reload | create `VkPipelineCache` with the persisted bytes |
| Identical creation | same pipeline, same create info, warm cache |
| Identical output | GPU readback equal to the cold run's readback |
| Multiple cold/warm runs | at least 3 each, report median and range |

Header compatibility checks before use:

| Field | Requirement |
|---|---|
| `headerSize` | 32 |
| `headerVersion` | `VK_PIPELINE_CACHE_HEADER_VERSION_ONE` (1) |
| `vendorID` | `VkPhysicalDeviceProperties.vendorID` (tested device `0x10de`) |
| `deviceID` | `VkPhysicalDeviceProperties.deviceID` (GM20B as reported) |
| `pipelineCacheUUID` | exactly equal to the device's 16-byte UUID |

Reject the file on any mismatch, truncation, zero length or allocation failure;
fall back to an empty cache and record `CACHE_REJECTED`. Never feed an invalid
blob to the driver.

Separate the numbers:

- GPU execution time (timestamp queries) from CPU submission/fence time;
- pipeline creation time from shader-module creation;
- cold process time from warm process time;
- cache read/write time and cache file size from compile time.

The architecture review added two required dimensions (2026-12-11):

- measure the **eight uber raster pipelines' total** creation time, not only one;
- measure `respv::Optimizer::run` separately from
  `vkCreateGraphicsPipelines`, and verify the rewritten SPIR-V is identical
  across two runs (otherwise the cache key misses);
- run at `rasterShaderThreads = 1` (the recommended Switch value) and at the
  default thread count, because V05 timed only a single-threaded call.

## 3. Experiment design (prepared, not run)

1. Build a probe variant with a graphics pipeline identical in state to V04-5/V06
   (4 sets, 2×8192 sampled images, genuine `RasterVSDynamic`/`RasterPSDynamic`).
2. Run 0: no cache file. Create the pipeline, time it, read back the draw, write
   cache bytes to `/switch/sssvnx-rt64-vk/pipeline.cache` if non-empty.
3. Run 1: read the file, validate the header, create a cache with the bytes, create
   the same pipeline, time it, read back the draw, compare bytes.
4. Repeat 2–3 for at least three cold and three warm process runs.
5. Record median/range, cache size, memory cost and any `VK_INCOMPLETE` result.
6. If the data is empty or the warm time is not materially lower, record **no
   demonstrated benefit**; do not add a production cache on faith.

The probe must not crash on a malformed cache. The project-level invalidation key
is:

```
driver vendorID + deviceID + pipelineCacheUUID
+ RT64 pin + SPIR-V blob SHA-256 set + probe/build ID
+ cache header version
```

Any change invalidates the file. The cache is device/driver-specific and must
never be committed or shared.

## 4. Production scope (future, not in this task)

If the experiment shows a real benefit, the minimum Plume integration is:

- one `VkPipelineCache` owned by the Vulkan device wrapper;
- load at renderer init after the device is created, validate the header, and
  fall back to an empty cache;
- save at clean shutdown or after a bounded number of pipeline creations;
- store under the application's `/switch/sssvnx-*` directory, bounded size;
- invalidate on the key above;
- never write the cache into the public repository.

This is **not implemented** and must not be implemented in Plume during T05.
RT64's own pipeline cache strategy (ubershaders vs per-state specialization) is a
separate decision.

## 5. Status

| Item | Verdict |
|---|---|
| Source path exists and can serialize shader objects | **observed** |
| Header validation design | **prepared** |
| Hardware cold/warm measurement | **NOT PERFORMED** — console netloader/control-plane blocked |
| Production cache | **not implemented, by instruction** |
| Cache size / time improvement / memory cost | **unknown** |

The 569.68 ms figure remains the only measured pipeline cost. It is
configuration-specific (clocks not read) and must not be generalized to stock
clocks.
