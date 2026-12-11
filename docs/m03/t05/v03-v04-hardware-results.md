# V03/V04 hardware results — RT64 descriptor and shader feasibility on NVK

- **Date:** 2026-12-11
- **Driver:** Option P, NVK 25.0.7 (`nvk-switch-mesa-25.0.7-r1`), prebuilt ICD archive
- **Device:** NVIDIA Tegra X1 (NVK gm20b), Vulkan API 1.3.305
- **Console:** FW 22.5.0 / Atmosphère 1.12.2, application mode via Sphaira NXLink
- **Probe:** `switch/experiments/rt64-vk/`, artifact hashes in §9
- **Status:** V03 PASS, V04 PASS for shader execution; the V04-5 dual-source attachment-1 oracle is **withdrawn** and reclassified (see §5 and [`v04-5-oracle-correction.md`](v04-5-oracle-correction.md))

This file records what the hardware actually did. The static expectations it
tests against are in [`v03/README.md`](v03/README.md) and
[`v03/rt64-declared-layouts.md`](v03/rt64-declared-layouts.md).

---

## 1. What was under test

The two layouts that gate RT64's Vulkan path, reproduced range for range:

| Set | Ranges | Composition |
|---|---|---|
| `FramebufferRendererDescriptorCommonSet` | 66 (non-RT) | 2 UBO, 19 SSBO, 18 immutable samplers, 4 storage texel, 22 storage image, 1 sampled image |
| `FramebufferRendererDescriptorTextureSet` | 1, count **8192** | variable / partially bound / update-after-bind sampled images |
| `FramebufferRendererDescriptorFramebufferSet` | 3 | 1 UBO, 2 sampled images |
| `RSPProcessDescriptorSet` | 21 | 12 uniform texel, 9 SSBO |

Pipeline layouts: raster = 4 sets + 32-byte push constants; RSP = 1 set + 16
bytes; fb-write = 2 sets + 36 bytes; video interface = 1 set + 20 bytes.

## 2. V03-A — device capability comparison: PASS (23/23)

`maxBoundDescriptorSets=32`, per-stage and per-set storage buffers, storage
images, sampled images, samplers and uniform buffers all report **1048576**,
`maxPushConstantsSize=256`, `maxPerStageResources=4294967295`,
`maxStorageBufferRange=4294967295`, `maxImageDimension2D=16384`.

Every feature the layouts need is present: `runtimeDescriptorArray`,
`descriptorBindingPartiallyBound`, `descriptorBindingVariableDescriptorCount`,
and update-after-bind for sampled images, storage images, storage buffers,
uniform texel buffers and storage texel buffers.

Caveat recorded: the indexing properties
`maxPerStageDescriptorUpdateAfterBind{Sample,Storage}*` report **0**, and
`maxUpdateAfterBindDescriptorsInAllPools` reports **0**. The 8,192-descriptor
update-after-bind set nevertheless allocates and updates successfully (§4), so
the zero is not observed as a functional limit here.

## 3. V03-B — layout and pipeline-layout construction: PASS

| ID | Object | Result |
|---|---|---|
| B01 | 18 samplers | created |
| B02 | common set, 66 ranges, 18 immutable samplers | `VK_SUCCESS` |
| B03 | RSP set, 21 ranges | `VK_SUCCESS` |
| B04 | framebuffer set, 3 ranges | `VK_SUCCESS` |
| B05 | texture set, 8192 variable/partial/update-after-bind | `VK_SUCCESS` |
| B06–B09 | histogram / fb-write buffer / fb-write texture / video sets | `VK_SUCCESS` |
| B10 | raster pipeline layout, 4 sets + 32 B push | `VK_SUCCESS` |
| B11–B15 | RSP, histogram, fb-write, video, fullscreen pipeline layouts | `VK_SUCCESS` |

**A successful layout is not V03 PASS on its own.** The fixtures in §5 are what
turn these into execution evidence.

## 4. V03-C — worst-case texture descriptor set: PASS

| Measurement | Result |
|---|---|
| Pool: 8192 sampled images + 21 storage buffers + 3 sets | created in **0.19–0.20 ms** |
| Variable descriptor counts `{0,1,64,1024,8192}` allocated | `VK_SUCCESS`, **0.01 ms** |
| 8,192 descriptors written in one `vkUpdateDescriptorSets` | **0.29 ms** |
| Sparse writes at `{0,1,64,1024,8191}`, 8,187 unbound | accepted (partially bound) |
| Pool with exactly 8,192 sampled-image slots, 8,192-count set | `VK_SUCCESS` |

Resident texture memory for the fully populated set is **one 1×1 image (4 B
pixel + a view)**. Declared capacity, allocated descriptors, populated
descriptors and resident memory are four different quantities; the 8,192 figure
is a capacity, not 8,192 textures.

## 5. V04 — genuine shader execution

| Fixture | Shader | Result | Evidence |
|---|---|---|---|
| V04-1 | `HistogramClearCS` | **PASS** | 64-byte buffer byte-equal to the CPU model of `(x*y) >> 2` word stores: words 0–10 and 12 zeroed, 11 and 13–15 `0xFFFFFFFF` |
| V04-2 | `FbWriteColorCS` | **PASS** | 16 RGBA8 texels round-trip byte-exact through a storage texel buffer + sampled image, `fmt=RGBA`, `siz=32b` |
| V04-3 | `RSPProcessCS` | **PASS** | `dstPos=(0.7500,-0.7500,1.7500,1.0000)`, `dstTc=(0.2500,0.7500)`, `dstCol=(1.00000,0.50196,0.25098,1.00000)` — exact match to the analytic CPU reference |
| V04-4 | `FullScreenVS` + `VideoInterfacePSRegular` | **PASS** | 4×4 output equals the source RGB with alpha forced to 1.0, gamma 1.0 |
| V04-5 | `RasterVSSpecConstant` + `RasterPSSpecConstant` | **PASS (attachment 0 only)** | pipeline created with 66 + 8192 + 8192 + 3 ranges; all 1024 pixels of attachment 0 `(0,0,0,7)`; attachment 1 sample logged as an observation, not an oracle |

V04-5's expected colour is derived, not recorded: the `RenderParams` spec
constants in the pinned blob carry `SpecId` 0–4 (PS) and 0/1/4 (VS) and default
to zero. The probe creates the pipeline with those defaults and does not
override them, so otherMode and the colour combiner are zero. The combiner's
`(combined - combined) * combined + combined` with an initial zero gives
`(0,0,0,0)`; the blender with a zero otherMode returns RGB 0 and alpha 1; and
coverage-destination CLAMP writes `min(8/255, 7/255) = 7/255`. The observed
`(0,0,0,7)` is exactly that. **Runtime specialization was not varied**: the
blobs are specializable, but this fixture only proves the default state.

**Dual-source oracle withdrawn (V04-5j).** The PS declares both outputs as
`Location 0`, `Index 0/1`. In Vulkan, `Index` is the dual-source blend input for
the corresponding `Location`, not a second attachment. Attachment 1 has no
fragment output and must keep its clear value. The first hardware run wrote all
1,024 pixels of attachment 1, which is **not valid Vulkan behaviour for this
interface**; the previous report changed the oracle to match it and called that
PASS. That oracle is wrong and is withdrawn. Attachment 0's `(0,0,0,7)` check is
unchanged and valid; attachment 1 is now a driver-deviation observation. The
corrected one-attachment dual-source fixture is `V06` in
`switch/experiments/rt64-vk/v06.cpp`. See
[`v04-5-oracle-correction.md`](v04-5-oracle-correction.md).

**What this does not prove.** The all-zero state never executes the texture
sampling path, so *dynamic indexing into the 8,192-entry sampled-image array at
draw time* is not exercised by this blob. The array is declared, allocated,
bound and updated, and `RSPProcessCS` indexes its structured buffers
dynamically, but descriptor-array indexing remains **NOT TESTED** until a
`DYNAMIC_RENDER_PARAMS` raster blob (or an equivalent fixture) runs. F3DEX,
S2D and S2DEX support is likewise not inferred from these fixtures.

## 6. V05 — bounded performance and memory: measured

Two consecutive runs on the same artifact. Every value below is from the
second run; the timing-independent numbers were reproduced by the first run
within ~1% (submit 0.060 vs 0.060 ms, 16 MiB copy 4.45 vs 4.44 ms, 64 dispatches
0.358 vs 0.358 ms, 64 MiB host write 12.36 vs 12.38 ms). **Pipeline creation
times exist only for the second run**: the first run's build had no timing
instrumentation around `vkCreate*Pipelines`. Whole-probe elapsed was 3768.5 ms
(second) and 3646.5 ms (first).
These are measurements, not gates. Clocks were not changed, and the probe
cannot read the applied CPU/GPU/memory clocks, so the numbers are
**configuration-specific**, not stock-clock figures.

| Measurement | Method | Result |
|---|---|---|
| `vkCreateInstance` | wall clock around the call | **0.58 ms** |
| `vkCreateDevice` | wall clock around the call | **26.71 ms** |
| Compute pipeline, `HistogramClearCS` | `vkCreateComputePipelines` | **2.70 ms** |
| Compute pipeline, `FbWriteColorCS` | `vkCreateComputePipelines` | **52.63 ms** |
| Compute pipeline, `RSPProcessCS` (21 ranges) | `vkCreateComputePipelines` | **61.97 ms** |
| Graphics pipeline, `VideoInterfacePSRegular` | `vkCreateGraphicsPipelines` | **6.34 ms** |
| Graphics pipeline, raster (4 sets, 2×8192, 282 KB SPIR-V) | `vkCreateGraphicsPipelines` | **569.68 ms** |
| Empty submit + fence | 32 iterations | **0.060 ms/op** |
| `vkQueueWaitIdle`, idle queue | 16 calls | **0.024 ms** |
| Host write into mapped coherent memory, 64 MiB | `memset` | **12.36 ms → 5177 MiB/s** |
| Allocation, 64 MiB | `vkAllocateMemory` + bind + map | **26.44 ms** |
| Allocation, 4 MiB | same | **2.09 ms** |
| Device-side buffer copy, 16 MiB | `vkCmdCopyBuffer` | **4.45 ms → 3597 MiB/s** |
| Single-descriptor updates | 1024 `vkUpdateDescriptorSets` calls | **0.06 ms total (0.1 µs each)** |
| Bulk 8192-descriptor update | one call (V03-C) | **0.29 ms** |
| GPU time, 64 dispatches | timestamp queries, `timestampPeriod=1.000 ns` | **0.358 ms total, 5.6 µs each** |
| Whole probe | instance → final check | **3768.5 ms** (3646.5 first run) |

Memory accounting, kept separate as required:

- Driver-advertised heap: **2304 MiB**, one heap, one type,
  `flags=0x0000000e` (`HOST_VISIBLE | HOST_COHERENT | HOST_CACHED`, not
  `DEVICE_LOCAL`).
- Application-visible memory is not reported by the driver; the probe allocated
  ~100 MiB across V05 and observed no allocation failure.
- Peak observed consumption was **not measured**. The 2304 MiB figure is not
  free memory and must not be read as a budget.

Actionable finding: **the cost is in pipeline creation, not in submission.**
The largest RT64 raster pipeline costs ~570 ms to create, while a submit+fence
round-trip is 60 µs and a dispatch is 5.6 µs. RT64's ubershader strategy limits
how many pipelines are created, but any per-state specialization strategy must
budget ~0.5 s per raster variant at first use. **There is no `VkPipelineCache`
in `plume_vulkan.cpp` or in RT64's render layer** (`git grep PipelineCache` →
no match), so a fresh process recompiles every pipeline. A pipeline cache is
required for acceptable first-frame behaviour.

## 7. Defects found and corrected during the work

All three were in the probe; the driver hung on two of them because the probe
fed it a malformed structure. Recorded because the symptom (a hang) is exactly
what a driver defect looks like.

1. **Immutable samplers indexed by range position.** The layout builder passed
   `immutable[6..23]` for samplers declared at range indices 6..23, reading six
   elements past the 18-entry array and handing garbage handles to the driver.
   `vkCreateDescriptorSetLayout` then hung. Fixed with a separate sampler
   ordinal; the 66-range set now creates.
2. **One `VkDescriptorImageInfo` for `descriptorCount = 8192`.** The spec
   requires an array of `descriptorCount` elements; the driver read past a
   single element and hung inside `vkUpdateDescriptorSets`. Fixed with a real
   8,192-element array of identical descriptors.
3. **Oracle, not a defect:** the histogram CPU model initially decoded SPIR-V
   opcode 194 as `OpBitwiseAnd` instead of `OpShiftRightLogical`, predicting two
   written words where the shader writes thirteen. The hardware output matched
   `>> 2` exactly.

## 8. Driver lifetime defect (observed, not yet isolated)

The first complete raster run **hung during teardown**. With markers on every
destruction step, the hang localised to `vkFreeMemory` of a buffer whose
descriptor pool had already been destroyed:

- order A (hung): destroy pipeline/modules → **destroy descriptor pool** →
  destroy framebuffer/render pass → destroy buffer views → destroy buffers.
- order B (completes): destroy buffers → framebuffer/render pass →
  **descriptor pool** → images.

Both orders are legal Vulkan. The observable rule for this driver is:
**destroy resources before the descriptor pool that referenced them.** This is
classified as a driver lifetime defect candidate, not an architectural
limitation, because the same API sequence works when reordered. It matters for
RT64 because RT64 destroys descriptor pools and buffers during teardown and
resource churn; the Vulkan backend must adopt the ordering rule (or the defect
must be fixed) before production integration.

## 9. Artifacts

Source revision of the probe: **`fe5dc98`** (`switch/experiments/rt64-vk/`).

| Artifact | Size | SHA-256 |
|---|---|---|
| Tested NRO, second run (on the console's SD card) | 12,337,208 | `0C95B58A…18C57C9E` |
| Tested NRO, first full PASS | 12,337,208 | `D97F9838…65C35C7` |
| Raw log, first PASS | 9,211 B | `88C537DD…8ECD70` |
| Raw log, second PASS | 9,555 B | `FED17041…D5CA2B33` |

The two NRO hashes differ because the second build added V05 instrumentation, not
because behaviour changed. A later comment-only edit and rebuild produced a third
hash (`97EEB9F4…`): the probe is compiled with `-g`, so shifting line numbers
changes the debug line table and the binary. Identify a tested artifact by its
recorded hash and keep that exact file, not "the newest build in `out/`".

The tested NRO remains on the console's SD card. The host `out/rt64-vk/rt64-vk.elf`
and `.map` were overwritten by the later rebuild, so they match the current
sources rather than the tested binary; the tested ELF is reproducible from
`fe5dc98` with the recorded build command. No evidence is lost, but a future run
should archive the ELF and map next to the NRO hash.

Pinned shader blob SHA-256 (from `<upstream>/build-m02/src/shaders/`):

| Blob | SHA-256 |
|---|---|
| `HistogramClearCS.hlsl.spirv.c` | `5E74CF83…C8298D` |
| `FbWriteColorCS.hlsl.spirv.c` | `112ACBC7…6EEAC5` |
| `RSPProcessCS.hlsl.spirv.c` | `349E8916…0BAD9E6D` |
| `VideoInterfacePSRegular.hlsl.spirv.c` | `88F52125…B141535D` |
| `FullScreenVS.hlsl.spirv.c` | `DB83E02E…D959E35D2C` |
| `RasterVSSpecConstant.hlsl.spirv.c` | `5522A3DC…D167EE944E` |
| `RasterPSSpecConstant.hlsl.spirv.c` | `E09E8321…1EF37445` |

Raw evidence: `out/hil/evidence/20261211-rt64-vk/` (both logs),
`out/hil/runs/shot-20261211-090338-lq4i/` (PASS screen),
`out/hil/runs/shot-20261211-090355-b28o/` (post-exit screen).

## 10. Verdict and decision inputs

- **V03: PASS** — every RT64 layout and pipeline layout is accepted; the
  8,192-entry texture set allocates, updates and partially binds.
- **V04: PASS for shader execution** — four genuine compute/graphics fixtures
  including the full 66-range raster path execute with byte- or value-exact
  results. The old V04-5j attachment-1 oracle is **withdrawn**; dual-source
  mapping is a potential driver defect until V06 runs.
- **V05: measured** — numbers above; pipeline creation dominates, submission
  and descriptor updates are cheap.

Renderer-reassessment classification for the **Vulkan path only**:

| Gate | Status |
|---|---|
| G1 (shader format) | **resolved for Vulkan** — RT64's SPIR-V executes; no DEKO3D format arm needed |
| G2 (HLSL→GLSL) | **not applicable to Vulkan** — RT64 already emits SPIR-V offline |
| G3 (descriptor capacity) | **resolved for Vulkan** — 66 ranges, 18 immutable samplers, 26 storage-class descriptors, 2×8192 sampled images all create and execute |

deko3d's G1/G2/G3 remain exactly as recorded; nothing here resolves them.

Remaining unverified:

1. Dynamic indexing into the 8,192-entry sampled-image array **at draw time**
   (the all-zero spec-constant state never samples).
2. Runtime specialization of raster state: the blobs are specializable
   (`SpecId` 0–4) but only the compiled default state was executed, so the
   per-state pipeline path is untested.
3. Pipeline caching and first-frame cost budget (570 ms per raster variant;
   no `VkPipelineCache` exists in the backend).
4. The destruction-order driver defect above.
5. Dual-source blending mapping: the V04-5j attachment-1 result is not a valid
   oracle; V06 (one attachment, dual-source blend factors) is prepared but not
   yet executed.
6. Full game rendering: F3DEX, S2D and S2DEX coverage is **not inferred** from
   these fixtures.

