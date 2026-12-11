# V06 — genuine `DYNAMIC_RENDER_PARAMS` texture indexing and dual-source control

- **Date:** 2026-12-11.
- **Hardware-tested artifact:** `out/rt64-vk-v06r/rt64-vk.nro`, 12,480,568 B,
  SHA-256 `690DD63065D38B2F0E6731646DD561170DB21A2A0DA36C8EEBC19C474CE0EC01`
  (ELF `EDFF…`/map/`build.ninja`/`CMakeCache` archived with it under
  `out/frozen/m03-t05/20261211-140758-rt64-vk-v06r2/`).
- **Source:** `switch/experiments/rt64-vk/v06.cpp`, `probe.cpp`, `probe.h`,
  `v03.cpp`, `main.cpp` at the current working tree.
- **Status:** **hardware PASS — `RESULT: PASS checks=113 failures=0`** on
  FW 22.5.0 / Atmosphère 1.12.2, Option P NVK 25.0.7, application mode.
  Earlier builds (`664D44F4…`, `36422870…`) were not used as the final
  evidence; each is preserved by hash, not relabelled.

---

## 1. Why this fixture exists

V04-5 executed the spec-constant raster shader with all specialization constants
at zero. That state never enters the texture-sampling path, so the 8,192-entry
`gTextures[]` array was declared, allocated, bound and updated but **never
indexed at draw time**.

V06 links the pinned **`RasterVSDynamic` / `RasterPSDynamic`** blobs (the genuine
`DYNAMIC_RENDER_PARAMS` variants; SPIR-V payloads 4,892 B / 113,152 B) and drives
the index from a real storage buffer:

```hlsl
// TextureSampler.hlsli (pinned RT64 source)
return gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].Load(...);
```

The index is `GPUTiles[globalTileIndex].textureIndex`, read at runtime from the
`GPUTiles` buffer. It is not a compile-time constant.

## 2. Fixture state

| Input | Value | Why |
|---|---|---|
| `RenderParams.ccL` | 0 | color A/B/C zero |
| `RenderParams.ccH` | `1 << 6` | one-cycle D1 = TEXEL0 |
| `RenderParams.omL/omH` | 0 | 1-cycle, no blend, coverage-destination clamp |
| `RenderParams.flags` | `1 << 17` | `usesTexture0`, point sampling, no dynamic tiles |
| `GPUTile.textureIndex` | `0,1,2,3,8191` in separate draws | runtime-selected descriptor index |
| `GPUTile.texelMask` | `0xFFFFFFFF` | no texel masking |
| `RDPTile.masks/maskt` | 1 | 1×1 texture; all UVs hit texel 0 |
| `FbParams.resolution` | 32×32 | small readback |
| Vertex color | `(0.5, 0.25, 0.125, 0.5)` | texture test; `0.75` alpha for dual-source |

Textures are 1×1 RGBA8: 0 red, 1 green, 2 blue, 3 yellow, 8191 magenta.
Expected readback for each index: every one of the 1,024 pixels is the selected
texture's RGB with coverage alpha `7` (`CVG_DST_CLAMP`, `min(8/255, 7/255)`).

Sparse population: only indices 0–3 and 8191 are written; the set is
`PARTIALLY_BOUND`, `VARIABLE_DESCRIPTOR_COUNT` and `UPDATE_AFTER_BIND`. No
invalid/unbound descriptor is sampled. A second draw uses a variable-count 4
set and a third uses 64 (production-shaped live cache size).

## 3. Dual-source control (V04-5 correction) — re-derived from the pinned shader

`OtherMode::blenderInputs()` is `(omL >> 16) & 0xFFFF`; `forceBlend` is
`(omL & 0x4000)`. From `rt64_blender.h` / `RasterPS.hlsl`:

| State | `omL` | Decode | `finalAlpha` = second output alpha |
|---|---|---|---|
| A | `0x40004000` | P0=FB, A0=CC_ALPHA, M0=CC, B0=1MA, forceBlend=1 | `1 - A = 0.25` (A = vertex alpha 0.75) |
| B | `0x484000` | P0=CC, A0=CC_ALPHA, M0=FB, B0=ONE, forceBlend=1 | `A = 0.75` |

`ccH = (4<<6)|4` makes both combiner outputs SHADE `(0.5,0.25,0.125)`;
`CVG_DST_CLAMP` writes `o0.a = 7/255`. RT64's raster pipeline blends **colour**
with `SRC1_ALPHA`/`ONE_MINUS_SRC1_ALPHA` and leaves **alpha** at `ONE/ZERO`.

Derived attachment-0 values (R8G8B8A8_UNORM, dst cleared):

| Draw | State | dst | Derived | Observed | Result |
|---|---|---|---|---|---|
| V06i | A, production | 0 | (32,16,8,7) | (32,16,8,7) | **exact** |
| V06i2 | A, production | 128 gray | (128,112,104,7) | (128,112,104,7) | **exact** |
| V06i3 | B, production | 0 | (96,48,24,7) | (95,48,24,7) | ≤1 LSB red |
| V06i4 | B, alternate `SRC1_COLOR`/`ZERO` | 0 | (128,64,32,7) | (127,64,32,7) | ≤1 LSB red; equation control |

An ignored `Index 1` (driver default second source 1) yields `(128,64,32,7)`.
States A/B are distinct from that witness on RGB, so second-source consumption
is demonstrated. The declared tolerance is **±1 LSB for the blend result**; the
derived expectations were not changed after observing hardware. State B's red is
one LSB low (95 vs 96, 127 vs 128), a driver blend/UNORM quantization property,
not a second-source failure.

## 4. SPIR-V / struct evidence

The pinned dynamic blob's interface was parsed with the official SPIR-V grammar
and validated with genuine SPIRV-Tools v2024.4:

- fragment outputs: `Location 0 Index 0` and `Location 0 Index 1`;
- `OpCapability ShaderNonUniform`, `SampledImageArrayNonUniformIndexing`,
  `OpExtension "SPV_EXT_descriptor_indexing"`;
- descriptor sets: common 0, `gTextures` set 1 binding 0, `gTMEM` set 2 binding 0,
  framebuffer set 3;
- `GPUTile` member offsets `{0,8,16,24,32,36,48}`; `RenderParams` `{0,4,8,12,16}`;
  `RenderIndices` `{0,4,8,12,16}`; `RDPTile` 64 bytes; `RDPParams` 128 bytes with
  `convertK[4]/[5]` at 120/124; `FramebufferParams` `{0,8,16}`; `RasterParams`
  push constants `{0,4,16,24}`.

Validation ran with `--target-env vulkan1.0 --scalar-block-layout` because the
pinned DXC uses `-fspv-target-env=vulkan1.0 -fvk-use-dx-layout` and plume enables
`VK_EXT_scalar_block_layout` (the `RDPParams` vec3 at offset 92 requires it).
All 56 corpus blobs pass under that exact environment; with strict std430 they
would fail, which is why the feature bit is now enabled in `probe.cpp` and
recorded by V03-A.

The `gTMEM` set is no longer relied on as partially bound: a correctly typed
1×1 1D `R32_UINT` image in `SHADER_READ_ONLY_OPTIMAL` is bound at every index
this fixture can select (0–3, 8191). The tested state keeps the TMEM flag clear;
the dummy removes the static/dynamic-access ambiguity.

## 5. Build

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
cmake -S switch/experiments/rt64-vk -B out/rt64-vk-v06r -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$PWD/switch/toolchain.cmake" `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DSSSVNX_NVK_SDK=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1 `
  -DSSSVNX_NVK_COMPAT_INCLUDE=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1-compat/include `
  -DSSSVNX_RT64_SPIRV_DIR=C:/Users/laris/OneDrive/Dokumente/SSSV-upstream/build-m02/src/shaders `
  -DCMAKE_MAKE_PROGRAM="<VS BuildTools>/Ninja/ninja.exe"
cmake --build out/rt64-vk-v06r
```

The V03/V04 NRO (`out/rt64-vk/rt64-vk.nro`, `97EEB9F4…`) and the earlier V06
build (`0F8891D8…`) are not overwritten. Identify an artifact by its full hash
and its build directory, not by "newest".

## 6. Hardware procedure actually used

1. Verify the NRO hash above; keep its ELF/map/build files (archived).
2. Launch via native nxlink: `nxlink -a <host> -s -p
   /switch/sssvnx-rt64-vk/rt64-vk.nro <nro> --args "--run-id=<id> --auto-exit"`.
3. Application mode (`appletGetAppletType() == 0`), auto-sleep disabled by the app.
4. Read the live log; V06 lines are `V06a`–`V06j2` and `V06i`–`V06i4`.
5. A PASS requires all V06 checks and the final `RESULT: PASS`; V05 runs only when
   V03/V04/V06 have zero failures.

## 7. Hardware results (2026-12-11)

`out/hil/runs/v06-20261211-140832/` (live log copied to
`out/analysis/v06-hardware-690DD630.log`):

| Check | Result |
|---|---|
| V03-A16 `dualSrcBlend` / A17 `scalarBlockLayout` | **yes** (enabled, not merely supported) |
| V04-5i raster attachment 0 | **PASS**, 1024/1024 `(0,0,0,7)` |
| V06h indices 0,1,2,3,8191 | **PASS**, 1024/1024 exact per index |
| V06j variable count 4 / V06j2 count 64 | **PASS** |
| V06i/V06i2 production dual-source, dst 0/gray | **PASS exact** |
| V06i3/V06i4 state B | **PASS within ±1 LSB** (red 95/127; G/B/alpha exact) |
| Final | **`RESULT: PASS checks=113 failures=0`** |
| On-card SHA-256 | `690DD630…` = local, 12,480,568 B |
| Post-exit capture | HOME, panel on (console-mode in-app capture returns 0xe0ce) |

V05 was skipped in the earlier 2-failure run; the final 113/0 run executes it.
The on-card hash was verified after the run via the HIL file API; the runner's
in-run HTTP hash call can fail while the app is foreground, so identity is
recorded from the post-run read.

## 8. Known limitations

- Divergent texture indices **within a single draw** are not possible through
  the genuine parameter path: `rdpTileIndex` is per-draw instance data. The
  `NonUniformResourceIndex` is exercised with a uniform value per draw; separate
  draws cover the distinct-index requirement.
- The unused common-set storage images are bound but their layouts are not
  transitioned; this state never accesses them.
- The gTMEM path is not entered by this state (flags bit 8 clear); a TMEM fixture
  needs a real 1D R32_UINT view and a TMEM-decoding state.
- V03-A04's `maxPerStageDescriptorSampledImages` requirement text is still
  16,385; the four-set layout exposes 16,387 (8192+8192+1+2). NVK reports
  1,048,576, so there is no functional gap.
- Full F3DEX/S2D/S2DEX rendering is **not inferred** from these synthetic fixtures.
