# C3/C5/C6/C8 hardware results — pipeline cache, churn, specialisation, corpus

- **Date:** 2026-12-11
- **Console:** FW 22.5.0 / Atmosphère 1.12.2, application mode
- **Driver:** Option P NVK 25.0.7, API 1.3.305, vendor `0x10de`, device `0x0000`,
  `pipelineCacheUUID 320f9ecba1ee353e5afad22c26d42a17`
- **Artifact:** `out/rt64-perf-build/rt64-perf.nro`, 12,574,776 B,
  SHA-256 `F12669AF2152F92A4047E26861DB3FE6D527CC06613AEF3AE3B74920CDFD659C`;
  matching ELF/map/NACP/CMake cache under
  `out/frozen/m03-t05/20261211-152126-rt64-perf-final/`
- **Fixtures:** `switch/experiments/rt64-perf/` (C3/C5/C6) on the V03/V04
  device bring-up and layout builders; `tools/m03/t05/respv_host.cpp` and
  `tools/m03/t05/c3_aggregate.py` for host-side verification/aggregation
- **Reproducibility:** a clean rebuild in the recorded build directory
  reproduces NRO `F12669AF…659C` and ELF `0CB50457…8DC4` exactly. A different
  build directory changes the linker build-id (the T05 convention already
  records this); that artifact was not hardware-tested.
- **Clocks:** not read. All times are configuration-specific; no stock-clock
  claim is made.

---

## 1. C3 — pipeline cache

### 1.1 Method

Eight genuine `RasterShaderUber` states (`zCmp`, `zUpd`, `cvgAdd` = index bits
0/1/2), genuine `RasterVSDynamic`/`RasterPSDynamic`, RGBA8 colour + D32 depth,
`SRC1_ALPHA`/`ONE_MINUS_SRC1_ALPHA` blending, culling off, `NoN` on (EXT depth
clip enabled and set false), three input slots. Two shader modules are created
once and reused, as the real uber path does. Each scenario is a fresh
application process. **This is not a cold-GPU measurement**: the in-process
driver caches start empty, GPU/system caches do not.

Pinned call sites: `rt64_raster_shader.cpp:403-490` (the 8-state loop and
thread assignment), `:561-585` (state 0 first, then the rest),
`rt64_raster_shader_cache.cpp:75-105` (uber cache setup). The module pair cost
**0.599–0.606 ms** per process. A draw + readback is **0.42–0.43 ms CPU /
0.139–0.142 ms GPU timestamp** per state; all states are fully covered
(1,024/1,024 pixels).

| Scenario | Cache object | Runs |
|---|---|---|
| A | `VK_NULL_HANDLE` | 5 |
| B | empty `VkPipelineCache` | 5 (one seed with `--cache-write`) |
| C | populated in-memory cache, destroy/recreate each state 5× | 1 process, 40 recreates |
| D | persisted 614,552 B cache loaded | 5 |

### 1.2 Per-pipeline medians (ms, 5 samples)

| State | A (no cache) | B (empty cache) | D (persisted) |
|---:|---:|---:|---:|
| 0 | 6717.722 | 6720.418 | 2.730 |
| 1 | 2122.555 | 0.050 | 0.048 |
| 2 | 2111.000 | 0.045 | 0.046 |
| 3 | 2107.870 | 0.045 | 0.045 |
| 4 | 2110.782 | 0.044 | 0.045 |
| 5 | 2106.574 | 0.044 | 0.044 |
| 6 | 2110.658 | 0.043 | 0.044 |
| 7 | 2111.426 | 0.043 | 0.044 |

Ranges and every sample: `out/analysis/c3-summary.json`. Scenario C recreate
median **0.046 ms**, 40/40 feedback cache hits. Scenario D: 8/8 feedback hits,
cache load 0.26–0.27 ms.

Key observations:

- **A vs B:** without any cache, every state after the first costs ~2.1 s; with
  an empty `VkPipelineCache`, states 1–7 are ~0.045 ms. The cache object changes
  the in-process behaviour even before it is persisted.
- **D:** the persisted cache cuts state 0 from 6.72 s to 2.5–3.35 ms (~2,000×)
  and states 1–7 to ~0.045 ms. The benefit is real, not assumed.
- **Serialized content:** 614,552 B, header OK, **4 object records**
  (Mesa's object count at offset 32). The seed SHA is
  `c4874376…e25a`; after a D load the re-serialized blob is 614,548 B
  (`a0c4f185…4e51`), stable across all five D runs. The 4-byte difference is
  recorded, not hidden.
- **Output identity:** every state in every scenario produced the identical
  32×32 RGBA8 SHA-256 (all states `c17894d7…f307`). The draw is deterministic
  across cache states.

### 1.3 Persistence implementation

`switch/experiments/rt64-perf/c3.cpp`: 32 MiB bound, `VK_INCOMPLETE` re-query,
header `headerSize/headerVersion/vendorID/deviceID/pipelineCacheUUID` checks
(little-endian), meta schema/probe/pin/shader-SHA/size/SHA-256 checks, temp file
+ rename with a recorded overwrite fallback, rejection before
`vkCreatePipelineCache`. The app never feeds an unvalidated blob to the driver.
A rejected D run aborts instead of being measured as a cold run.

**Negative test (2026-12-11):** the valid cache file was left in place and only
the meta schema was deliberately changed to `rt64-perf-c3-WRONG`. Run
`c3d-negative-20261211-1601` rejected it:
`C3-03 persisted cache rejected (META_MISMATCH, meta schema mismatch); D aborted
rather than measured as a cold run`, `RESULT: FAIL checks=24 failures=1`,
`APP_EXIT=clean`. No malformed header reached NVK. The original meta was then
restored and `c3d-recovery-20261211-1605` loaded the cache and passed (8/8 hits).

**Cache blob is not byte-stable across load/save.** The seed is 614,552 B
(`c4874376…`); a D load re-serializes to 614,548 B (`a0c4f185…`), stable across
all five D runs. A production writer must re-hash and re-size after every save;
"identical" applies to the rendered output, not the cache file bytes.

### 1.4 Not measured

- `respv::Optimizer::run` is measured in C6, not inside C3 (the uber states use
  the dynamic blobs, which do not invoke respv).
- Thread-count comparison (`rasterShaderThreads = 1` vs default) was **NOT
  PERFORMED**; the fixture creates serially, which is the recommended Switch
  value.
- The 16-entry variable texture sets are smaller than the 8,192-entry V03-C
  worst case. The layout is the same; the set size is a deliberate cost bound.
- Applet type is not recorded in the C3/C5/C6 run logs; the nxlink runner
  records `foreground=normal`, but C8's "applet type" hygiene item is **partial**
  for these runs. Clocks are not read at all.

---

## 2. C5 — descriptor/resource churn

Two runs, both PASS:

| Run | Requested | Completed | App peak | App end | Total median |
|---|---:|---:|---:|---:|---:|
| `c5-20261211-1530-100` | 110 (10 warm-up + 100) | 110 | 46,144 B | 0 B | 58.466 ms |
| `c5-20261211-1532-1000` | 1000 (10 warm-up + 990) | 1000 | 46,144 B | 0 B | 66.852 ms |

Stage medians for the 1000 run: pool 0.311 ms, resources 5.688 ms, descriptor
sets 0.026 ms, compute pipeline 57.659 ms, dispatch 0.376 ms. Each iteration
creates the real common/texture/framebuffer/RSP sets plus the `TextureDecode`
set, genuine `TextureDecodeCS`, dispatches it, waits on the fence, reads back a
sample every 50 iterations, and destroys resources **before** the pool.

What this proves: the order-B teardown survives 1,110 bounded iterations with
no abort, no device loss, and application-owned memory returning to zero.
What it does **not** prove: the original order-A hang is not reproduced or
fixed (the order-A control is NOT PERFORMED by instruction), and driver-internal
leak freedom is not claimed. `VK_EXT_memory_budget` is enabled but NVK reports
zero usage/budget for the only heap, so driver memory is **unavailable**.

---

## 3. C6 — runtime specialisation and texture decode

### 3.1 re-spirv

| State | VS optimize | PS optimize | PS repeat avg | Input→output VS | Input→output PS |
|---|---:|---:|---:|---|---|
| `texel0-smooth` | 0.080 ms | 3.974 ms | 3.519 ms | 4,332→2,692 B | 282,352→17,520 B |
| `texel0-smooth-linear` | 0.056 ms | 3.690 ms | 3.662 ms | 4,332→2,692 B | 282,352→26,212 B |
| `texel0-smooth-upscale` | 0.056 ms | 3.702 ms | 3.635 ms | 4,332→2,692 B | 282,352→17,112 B |

Analysis (`respv::Shader::parse`): VS 0.144 ms, PS 11.150 ms. Every state is
byte-identical across repeats (`vs_deterministic=yes`, `deterministic=yes`) and
changes the input. **All six optimized blobs re-created on the host with the
same SHA-256 as the device and pass `spirv-val --target-env vulkan1.0
--scalar-block-layout`.** `spirv-dis` on
`out/respv-host/dev1-RasterPSSpecConstant.spvasm` succeeds and contains **zero**
`OpSpecConstant`/`SpecId` instructions: the five constants are baked. Spec order
is RT64's: `omL, omH, ccL, ccH, flags`.

### 3.2 Specialized execution

Raw spec-constant shader + `VkSpecializationInfo` vs respv-baked shader:
readbacks identical for all three states; pixel `(255,0,0,7)` (red texture,
coverage alpha 7) — the analytic V06 anchor. Raw pipeline creation 654–692 ms;
baked pipeline creation 50–127 ms. The three states are **output-equivalent**
(only smooth/linear/upscale flags vary with a 1×1 texture), so the differential
check is non-vacuous for the optimizer encoding, not for image sensitivity; this
is recorded, not hidden.

### 3.3 Texture decode

Genuine `TextureDecodeCS`, R8_UINT TMEM (byte-addressed, big-endian), RGBA32F
declared output. Seven format cases match a separate C++ oracle derived from the
N64 bit layouts and the pinned `TextureDecoder.hlsli` addressing rules:

| Format | siz | stride | Result |
|---|---:|---:|---|
| RGBA16 | 2 | 16 | PASS |
| IA16 | 2 | 16 | PASS |
| IA8 | 1 | 8 | PASS |
| I8 | 1 | 8 | PASS |
| I4 | 0 | 4 | PASS |
| IA4 | 0 | 4 | PASS |
| RGBA32 | 3 | 32 | PASS |

**Not tested at the time of this run:** CI4/CI8/TLUT (palette addressing
needs a trusted reference), YUV, 32-bit non-RGBA. **Production decode output is
RGBA8 while the pinned shader declares `Rgba32f`**; that combination is a
storage-image format mismatch and is not presented as a pass. This is the same
class of latent issue the V04/V06 fixtures did not exercise.

> **Superseded for CI4/CI8/TLUT by the T05b RGBA8 run (2026-12-11):** the
> corrected `TextureDecodeCS` (`8D153E66…`, `[[vk::image_format("rgba8")]]`)
> passes 11 formats, including CI4 palette bank 0/1 and CI8 RGBA16/IA16 TLUT
> decode, 39 checks / 0 failures. CI4 selects a 16-entry palette bank; CI8
> indexes the 256-entry TMEM TLUT directly and has no separate palette-bank
> feature. YUV and 32-bit non-RGBA remain untested. The production decode
> format mismatch above is resolved by the corrected shader for the tested
> RGBA8 path.

---

## 4. C8 — SPIR-V corpus

`spirv-val` v2024.4, `--target-env vulkan1.0 --scalar-block-layout`:

- 56/56 RT64 modules in `SSSV-upstream/build-m02/src/shaders` PASS (prior run).
- **6/6 frontend modules** in `SSSV-upstream/build-m02/shaders` PASS:
  `InterfacePS`, `InterfaceVS`, `LauncherModelPS`, `LauncherModelVS`,
  `LauncherShadowPS`, `LauncherShadowVS`.
- **Total 62/62.** Device `scalarBlockLayout` and `dualSrcBlend` were enabled
  and recorded (V03-A16/A17).

The 62-module inventory is the complete pinned corpus in those two directories;
no module was added or removed.

---

## 5. Netloader restoration

The acceptance record §7 had no post-final-cycle restoration proof. A **later
bounded nxlink transaction** (`c3a-20261211-1500`) uploaded the perf NRO,
launched it, matched the host/self/on-card SHA-256, and exited with
`APP_EXIT=clean`. That is the missing evidence: restoration after the final
acceptance cycle was demonstrated by a real upload+launch, not by the HOME
screenshot. The HOME frame alone remains insufficient, as stated in §7.5.

## 6. Evidence paths

| Item | Path |
|---|---|
| C3 A/B/C/D runs | `out/hil/runs/c3{a,b,c,d}-20261211-*` |
| C3 negative/recovery | `out/hil/runs/c3d-negative-20261211-1601`, `c3d-recovery-20261211-1605` |
| C3 aggregate | `out/analysis/c3-summary.{json,md}` |
| C5 runs | `out/hil/runs/c5-20261211-1530-100`, `…-1532-1000` |
| C6 run | `out/hil/runs/c6-20261211-1540` |
| host re-spirv outputs | `out/respv-host/dev{1,2,3}-*.spv` |
| artifact | `out/rt64-perf-build/` and `out/frozen/m03-t05/` |
