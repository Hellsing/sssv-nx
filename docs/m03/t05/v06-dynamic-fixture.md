# V06 — genuine `DYNAMIC_RENDER_PARAMS` texture-index fixture

- **Date:** 2026-12-11
- **Artifact:** `out/rt64-vk-v06/rt64-vk.nro`, 12,464,184 B,
  SHA-256 `9F3438BAE567B3FA82A9950E5982BADEEF2975088027020AE5628CC536163084`
- **Source:** `switch/experiments/rt64-vk/v06.cpp`
- **Status:** compiled and hash-recorded; **hardware run NOT PERFORMED** (netloader
  freeze/HOME sleep). This is the only remaining V03/V04 gate item besides the
  pipeline-cache measurement.

---

## 1. Why this fixture exists

V04-5 executed the spec-constant raster shader with all specialization constants
at zero. That state never enters the texture-sampling path, so the 8,192-entry
`gTextures[]` array was declared, allocated, bound and updated but **never
indexed at draw time**.

V06 links the pinned **`RasterVSDynamic` / `RasterPSDynamic`** blobs (the genuine
`DYNAMIC_RENDER_PARAMS` variants, 390,188 B / 16,924 B in the M02 build) and
drives the index from a real storage buffer:

```hlsl
// TextureSampler.hlsli (pinned RT64 source)
return gTextures[NonUniformResourceIndex(gpuTile.textureIndex)].Load(...);
```

The index is `GPUTiles[globalTileIndex].textureIndex`, read at runtime from the
`GPUTiles` buffer. It is not a compile-time constant.

## 2. Fixture state

| Input | Value | Why |
|---|---|---|
| `RenderParams.ccL` | `0x0060E200` | 1-cycle combiner `(TEXEL0 - 0) * 1 + 0` |
| `RenderParams.ccH` | 0 | alpha part of the same combiner |
| `RenderParams.omL/omH` | 0 | 1-cycle, no blend, coverage-destination clamp |
| `RenderParams.flags` | `1 << 17` | `usesTexture0`, point sampling, no dynamic tiles |
| `GPUTile.textureIndex` | `0,1,2,3,8191` in separate draws | runtime-selected descriptor index |
| `GPUTile.texelMask` | `0xFFFFFFFF` | no texel masking |
| `RDPTile.masks/maskt` | 1 | 1×1 texture; all UVs hit texel 0 |
| `FbParams.resolution` | 32×32 | small readback |
| Vertex color | `(0.5, 0.25, 0.125, 0.5)` | used by the V06 dual-source control |

Textures are 1×1 RGBA8:

| Index | Color |
|---|---|
| 0 | red `(255,0,0,255)` |
| 1 | green `(0,255,0,255)` |
| 2 | blue `(0,0,255,255)` |
| 3 | yellow `(255,255,0,255)` |
| 8191 | magenta `(255,0,255,255)` |

Expected readback: every one of the 1,024 pixels is the selected texture's RGB
with coverage alpha `7` (the shader's `CVG_DST_CLAMP` path). A pass requires all
five indices and all 1,024 pixels to match.

Sparse population: only indices 0–3 and 8191 are written; the set is declared
`PARTIALLY_BOUND`, `VARIABLE_DESCRIPTOR_COUNT` and `UPDATE_AFTER_BIND` by the
V03 layout. No invalid/unbound descriptor is sampled. Index 8191 proves the high
end of the 8,192-entry array is addressable and populated.

## 3. Dual-source control (V04-5 correction)

A second pipeline renders the same dynamic shader into **one** attachment with:

```
blendEnable = true
srcColorBlendFactor = SRC1_COLOR, dstColorBlendFactor = ZERO
srcAlphaBlendFactor = SRC1_ALPHA, dstAlphaBlendFactor = ZERO
```

The shader state selects `SHADE` (`ccL = 0x446200`: color `(SHADE - 0) *
TEXEL0_ALPHA + 0`, with `texVal0.a = 1` when texturing is off). Expected
attachment 0 is `(128,64,32,7)` — the shader's `SHADE` RGB and coverage alpha.
This is the correct interface: `Location 0 Index 1` is the second blend source
for attachment 0, not attachment 1. If V06 produces a different result or writes
a nonexistent attachment, that is a driver defect, not an oracle change.

## 4. SPIR-V / struct evidence

The pinned dynamic blob's interface was parsed with the official SPIR-V grammar:

- fragment outputs: `Location 0 Index 0` and `Location 0 Index 1`;
- `GPUTile` member offsets: `{0,8,16,24,32,36,48}`;
- `RenderParams`: `{0,4,8,12,16}`;
- `RenderIndices`: `{0,4,8,12,16}`;
- `RDPTile`: 64 bytes, fields at 4-byte intervals;
- `FramebufferParams`: `{0,8,16}`;
- `RasterParams` push constants: `{0,4,16,24}`.

The C++ structs in `v06.cpp` match those offsets. The fixture does not rely on a
handwritten opcode table.

## 5. Build

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
& $cmake -S switch/experiments/rt64-vk -B out/rt64-vk-v06 -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$PWD/switch/toolchain.cmake" `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DSSSVNX_NVK_SDK=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1 `
  -DSSSVNX_NVK_COMPAT_INCLUDE=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1-compat/include `
  -DSSSVNX_RT64_SPIRV_DIR=C:/Users/laris/OneDrive/Dokumente/SSSV-upstream/build-m02/src/shaders `
  -DCMAKE_MAKE_PROGRAM="$ninja"
& $cmake --build out/rt64-vk-v06
```

The frozen V03/V04 NRO (`out/rt64-vk/rt64-vk.nro`, `0C95B58A…`) is **not**
overwritten; V06 has its own build directory and identity. The binary is built
from `-g` sources, so a comment-only change changes its hash; identify it by the
recorded hash, not by "newest".

## 6. Hardware procedure (when netloader is stable)

1. Verify the NRO hash above and keep its ELF/map (`out/rt64-vk-v06/rt64-vk.elf`,
   `rt64-vk.map`).
2. Launch via the native nxlink path; use application mode
   (`appletGetAppletType() == 0`).
3. Read `sdmc:/rt64-vk.log`; V06 lines are `V06a`–`V06i`.
4. A PASS requires `V06a`–`V06i` all PASS and the final `RESULT: PASS`.
5. If V06i fails, compare the readback to `(128,64,32,7)` and record the exact
   sample; do not change the oracle.
6. Re-run V04 (regression) if V06 changed shared initialization. V06 is isolated
   to its own function and does not alter V04's resources.

## 7. Status

| Item | Verdict |
|---|---|
| Source and build | **PASS** (compiles clean; artifact hash recorded) |
| Dynamic SPIR-V interface | **verified statically** |
| Runtime texture-index selection | **prepared; NOT PERFORMED on hardware** |
| Sparse/high index 8191 | **prepared; NOT PERFORMED** |
| Dual-source one-attachment | **prepared; NOT PERFORMED** |
| Full F3DEX/S2D/S2DEX | **not inferred** |
