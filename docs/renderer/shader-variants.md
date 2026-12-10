# RT64 shader pipeline on deko3d

- **Status:** M00-T04 — **revised 2026-12-10 after source inspection**
- **Supersedes:** the earlier version of this document, which was wrong about the core risk
- **Verified against:** `Cellenseres/rt64` @ `9166076`

---

## 1. Correction notice

An earlier draft of this document claimed the renderer risk was a "spec-constant permutation explosion" — thousands of runtime-specialized shader variants that deko3d could not compile.

**That framing was wrong.** It describes RT64's *optimized* shader path, which is:

- gated behind `ENABLE_OPTIMIZED_SHADER_GENERATION`,
- dependent on `ShaderCompiler`, which is created inside `#ifdef _WIN32`,
- therefore **not the path a Switch port would ever reach.**

RT64 also ships an **uber-shader** path that is always compiled, always available, and needs no runtime shader compilation at all. That is the path the port uses.

Two factual corrections follow from this:

| Earlier claim | Actual | Evidence |
|---|---|---|
| 56 `.hlsl` files | **36** `.hlsl` (+20 `.hlsli`) | directory listing |
| ~47 spec-constant references | **5** spec constants | `rt64_raster_shader.cpp:170–174` |

---

## 2. The two raster paths

### 2.1 Uber path — always available

`RasterShaderUber` (`src/render/rt64_raster_shader.h:77`) is constructed unconditionally by `RasterShaderCache::setup` (`rt64_raster_shader_cache.cpp:105`).

```
shaders:   RasterVSDynamicBlobSPIRV           (1)
           RasterPSDynamicBlobSPIRV           (1, non-MSAA)
           RasterPSDynamicMSBlobSPIRV         (1, MSAA)
pipelines: pipelines[8]                       = zCmp × zUpd × cvgAdd
effects:   postBlendDitherNoise{Add,Sub,SubNegative}   (3)
```

The 8 pipelines are generated in a plain loop (`rt64_raster_shader.cpp:462–471`):

```cpp
for (uint32_t i = 0; i < pipelineCount; i++) {
    creation.zCmp   = i & (1 << 0);
    creation.zUpd   = i & (1 << 1);
    creation.cvgAdd = i & (1 << 2);
    ...
}
```

All render state lives in `interop::RasterParams`, bound as a **push constant** — not as a specialization constant:

```cpp
layoutBuilder.addPushConstant(0, 0, sizeof(interop::RasterParams),
    RenderShaderStageFlag::VERTEX | RenderShaderStageFlag::PIXEL);
```

The shaders are compiled with `DYNAMIC_RENDER_PARAMS`, which is the `#if defined(...)` branch throughout `RasterPS.hlsl` / `RasterVS.hlsl`.

**Consequence: the raster variant set is fixed, small, and enumerable at build time.**

### 2.2 Optimized path — not reachable on Switch

`RasterShader::generateShaderText` (`rt64_raster_shader.cpp:244`) builds shader source **at runtime** by injecting `desc.toShader()` into the shader body. `re-spirv` then optimizes the SPIR-V using five specialization constants (`rt64_raster_shader.cpp:170–174`):

```cpp
specConstants.emplace_back(0, desc.otherMode.L);
specConstants.emplace_back(1, desc.otherMode.H);
specConstants.emplace_back(2, desc.colorCombiner.L);
specConstants.emplace_back(3, desc.colorCombiner.H);
specConstants.emplace_back(4, desc.flags.value);
```

This requires `ShaderCompiler`, which is only instantiated under `#ifdef _WIN32`. On any other target the optimized path cannot run.

### 2.3 How the port forces the uber path

`rt64_framebuffer_renderer.cpp:1610`:

```cpp
RasterShader *gpuShader = p.ubershadersOnly ? nullptr : p.rasterShaderCache->getGPUShader(call.shaderDesc);
```

`getGPUShader` already returns `nullptr` for any shader not yet compiled, and the frame falls back to the uber pipeline. Setting `ubershadersOnly = true` makes that permanent.

This is a **first-class supported mode** — it is exposed as a debug checkbox in `rt64_state.cpp:2518`. The port is not inventing a code path.

---

## 3. The build-time pipeline already exists

RT64 does **not** need a new DXC step for us. Its CMake already does HLSL → SPIR-V at build time (`CMakeLists.txt:113–121`):

```cmake
COMMAND ${DXC} ${DXC_SPV_OPTS} ${ARGN} ${FILENAME} /Fo ${OUTNAME}.spv
COMMAND file_to_c ${OUTNAME}.spv ${TARGET_NAME}BlobSPIRV ${OUTNAME}.spirv.c ${OUTNAME}.spirv.h
```

with

```
DXC_SPV_OPTS = -spirv -fspv-target-env=vulkan1.0 -fvk-use-dx-layout
```

Critically, **SPIRV-Cross is already vendored** (`src/contrib/spirv-cross`) and already used in production for the Metal backend (`src/tools/spirv_cross_msl`). That is strong evidence these shaders survive SPIRV-Cross translation — it is not a theoretical hope, it is a shipped code path for another non-D3D target.

### Revised pipeline for SSSVRecomp-NX

```
HLSL ──DXC (already in RT64's CMake)──► SPIR-V ──SPIRV-Cross──► GLSL ──uam──► DKSH
```

No new front end. No runtime compiler. The work is:

1. Add a GLSL target alongside the existing MSL target in `spirv_cross_msl`-style tooling.
2. Feed the GLSL to `uam` for DKSH.
3. Replace the `createShader(blob, size, entry, RenderShaderFormat::SPIRV)` call with the DKSH equivalent in `plume_deko3d`.

---

## 4. Shader inventory (36 files)

| Stage | Count | Files |
|---|---|---|
| Compute | 20 | `BicubicScalingCS` `BoxFilterCS` `FbChangesClearCS` `FbReadAnyChangesCS` `FbReadAnyFullCS` `FbReinterpretCS` `FbWriteColorCS` `FbWriteDepthCS` `GaussianFilterRGB3x3CS` `HistogramAverageCS` `HistogramClearCS` `HistogramSetCS` `IdleCS` `LuminanceHistogramCS` `RSPModifyCS` `RSPProcessCS` `RSPSmoothNormalCS` `RSPVertexTestZCS` `RSPWorldCS` `TextureDecodeCS` |
| Pixel | 13 | `ComposePS` `DebugPS` `FbChangesDrawColorPS` `FbChangesDrawDepthPS` `Im3DPS` `PostBlendDitherNoisePS` `PostProcessPS` `RasterPS` `RtCopyColorToDepthPS` `RtCopyDepthToColorPS` `TextureCopyPS` `TextureResolvePS` `VideoInterfacePS` |
| Vertex | 3 | `FullScreenVS` `Im3DVS` `RasterVS` |

Not all are on the critical path. `DebugPS`, `Im3D*`, and the histogram family are optional or developer-facing.

---

## 5. The risk, restated

| | Old framing | Actual |
|---|---|---|
| Failure mode | Cannot enumerate variants | Cannot hit target frame rate |
| Severity | Project-fatal | Performance-acceptance |
| When known | After months of M05 | Measurable early in M05 |
| Fix | Reopen ADR 0001 | Tune, reduce features, or accept lower resolution |

**R3b is now the renderer risk**: the uber shader evaluates full feature behaviour for every fragment — all combiner modes, every texture path — instead of a specialized variant that has most branches eliminated. On GM20B that cost is unknown and could be significant.

This is a *better* problem. It is measurable, it degrades gracefully, and it has known levers (resolution scale, disabling optional post effects).

---

## 6. What is still unknown

| Question | Resolve by |
|---|---|
| Exact SPIR-V module count after CMake processing | Enumerate build outputs at M03 (M01 builds no RT64) |
| Whether `uam` accepts SPIRV-Cross GLSL for all 36 shaders | M03/M05, one shader at a time |
| Uber-only frame cost on GM20B | M05, on hardware |
| Whether `RenderShaderFormat` needs a new `DKSH` enumerant | M03 |
| Whether the `RSP*CS` compute shaders are on the game path | M05 profiling |

---

## 7. Measurement plan (moved to M05)

The build-time enumeration that was M00-T06 now belongs to **M03**, because it requires a configured RT64 build. M01 builds no RT64. What M00 established is the *shape*: a bounded set, not an explosion.

At M05:

1. Link RT64 against `plume_deko3d` with `ubershadersOnly` forced true.
2. Count and translate every SPIR-V blob the build emits.
3. Render F3DEX geometry and S2DEX sprites on device.
4. Measure frame time at native, 720p, and 1080p docked.
5. Compare against the desktop reference captured in M02.

**Go/no-go:** a stable 30 FPS floor at 720p handheld, or an explicit owner decision to accept lower. Below that, reopen ADR 0001 trigger 1.
