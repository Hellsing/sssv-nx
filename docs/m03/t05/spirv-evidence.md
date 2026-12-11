# SPIR-V evidence — pinned RT64 raster blobs

> **Superseding update — 2026-12-11.** Genuine Khronos SPIRV-Tools **v2024.4** was
> built project-local and the full 56-blob corpus validated. See §8. The
> "not installed / NOT PERFORMED" statements in the original text below are
> **historical** and no longer describe the current state.

- **Date:** 2026-12-11
- **Tooling:** Khronos `spirv-val` and `spirv-dis` are **not installed** on this
  host. No independent validation or disassembly was performed with them.
- **Substitute:** a focused parser reads the official
  `spirv.core.grammar.json` from the Mesa source tree
  (`C:\tools\sssv-m03\nvk-research\mesa-switch-4a04094\src\compiler\spirv\spirv.core.grammar.json`)
  for opcode and decoration names. It is not a validator and does not replace
  `spirv-val`.
- **Raw output:** `out/analysis/spirv-report.txt`.

---

## 1. Header and entry points

| Blob | Instructions | Unique opcodes | Entry | Execution model | Version |
|---|---:|---:|---|---|---|
| `RasterPSDynamic` | 6,717 | 98 | `PSMain` | 4 = Fragment | SPIR-V 1.0 |
| `RasterPSSpecConstant` | 16,570 | 96 | `PSMain` | 4 = Fragment | SPIR-V 1.0 |
| `RasterVSDynamic` | 254 | 50 | `VSMain` | 0 = Vertex | SPIR-V 1.0 |

Magic `0x07230203`, generator `0x000E0000` (DXC), schema 0. The bound is 4,625 /
12,444 / 135 respectively.

## 2. Fragment outputs

Both fragment blobs declare exactly two outputs:

| Id | Name | Location | Index |
|---|---|---|---|
| `SV_TARGET0` | `out.var.SV_TARGET0` | 0 | 0 |
| `SV_TARGET1` | `out.var.SV_TARGET1` | 0 | **1** |

There is no `Location 1` output. This is the dual-source authoring pattern:
`Index 1` is the second blend input for attachment `Location 0`, not attachment 1.
The earlier V04-5j oracle is therefore invalid; see
[`v04-5-oracle-correction.md`](v04-5-oracle-correction.md).

## 3. Dynamic texture path

`RasterPSDynamic` contains:

| Opcode | Count | Relevance |
|---|---:|---|
| `OpAccessChain` | 63 | runtime descriptor/buffer indexing |
| `OpImageFetch` | 15 | direct `gTextures[index].Load(...)` path |
| `OpImageSampleExplicitLod` | 36 | sampled-image path |
| `OpSampledImage` | 36 | sampler + image pairing |
| `OpTypeImage` | 2 | `gTextures` and `gTMEM` image types |
| `OpTypeSampledImage` | 1 | sampled-image type |
| `OpLoad` | 96 | resource loads |
| `OpStore` | 16 | output/state stores |

`RasterPSSpecConstant` contains 113 `OpImageFetch` and 162
`OpImageSampleExplicitLod`, i.e. the texture-sampling code is present even in the
spec-constant variant. V04-5 never reached it because the compiled default state
had texturing disabled. V06 forces the dynamic variant's `usesTexture0` path and
selects `gpuTile.textureIndex` at runtime.

## 4. Struct offsets (std430 as compiled)

Dumped with `OpMemberDecorate ... Offset` (official grammar):

| Struct | Member offsets (bytes) |
|---|---|
| `RenderParams` | 0, 4, 8, 12, 16 |
| `RenderIndices` | 0, 4, 8, 12, 16 |
| `GPUTile` | 0, 8, 16, 24, 32, 36, 48 |
| `RDPTile` | 0, 4, 8, …, 60 (64 B) |
| `FramebufferParams` | 0, 8, 16 |
| `RasterParams` (push constant) | 0, 4, 16, 24 |

`v06.cpp` matches these offsets. In particular `GPUTile.textureIndex` is at byte
32 and `GPUTile.flags` at byte 48.

## 5. What this establishes

- The dual-source interface is **observed** in the pinned SPIR-V: `Location 0`,
  `Index 0/1`, no `Location 1`.
- The dynamic shader contains runtime `OpAccessChain`/`OpImageFetch` paths and
  the `NonUniformResourceIndex` authoring pattern in source.
- The struct layout used by V06 is **derived from the compiled SPIR-V**, not
  guessed.

## 6. What this does not establish

- It is **not** an independent validation. `spirv-val` was not run; a malformed
  module could still parse with this tool.
- It does **not** prove that V06 executes on hardware. That is a separate gate.
- It does **not** prove full F3DEX/S2D/S2DEX coverage.

## 7. Consolidated tooling request (not installed)

The smallest compatible portable dependency is the Khronos SPIRV-Tools
`v2024.4` release (the same revision the Option P build workflow uses), providing
`spirv-val` and `spirv-dis`. It is a standalone Windows x64 binary set; no
system-wide installer and no global PATH change are required if placed under a
project-local tools directory. Approval is requested before installation. Until
then, `spirv-val` / `spirv-dis` remain **NOT PERFORMED**.

---

## 8. Genuine SPIRV-Tools validation (2026-12-11)

- **Source:** KhronosGroup/SPIRV-Tools `v2024.4`, full commit
  `4d2f0b40bfe290dea6c6904dafdf7fd8328ba346` (tag ref verified); SPIRV-Headers
  `3f17b2af6784bfa2c5aa5dbb8e0e74a607dd8b3b` (from the v2024.4 `DEPS`).
- **Archives:** `SPIRV-Tools-v2024.4.tar.gz` SHA-256
  `8620A1FF8886B9ED33905464B085C444725597C1115242E0B82E213B7B3558A1`;
  `SPIRV-Headers-3f17b2a.tar.gz` SHA-256
  `2301E11E5C77213258D6863BF4E6C607A8C6431FA8336E98AC6A2131BD6284F8`.
- **Build:** MSVC 19.52.37032.0 x64, CMake 4.3.1 + Ninja, `SPIRV_SKIP_TESTS=ON`.
- **Binaries:** `spirv-val.exe` SHA-256
  `A2C24EE19AB3A4C5DDB80C90843D35101E2C34283C24E2A7CF26D803D9E53E87`;
  `spirv-dis.exe` SHA-256
  `C35BA9CCED88EEB8A00DFD9F7461665F4A3FEDF16B59BBD7C34FD682F27C97B3`.
  `--version`: `SPIRV-Tools v2024.4 unknown hash, 2026-12-11T12:26:10+00:00`;
  `spirv-dis` target SPIR-V 1.5.
- **Invocation paths:**
  `C:\tools\sssv-m03\spirv-tools\build\tools\spirv-val.exe` and `spirv-dis.exe`.
  Not committed; not on PATH.
- **Target environment:** `--target-env vulkan1.0 --scalar-block-layout`. This is
  the real pinned configuration: RT64's CMake uses
  `-fspv-target-env=vulkan1.0 -fvk-use-dx-layout`, and plume enables
  `VK_EXT_scalar_block_layout`. Strict `vulkan1.0` without scalar layout fails 13
  blobs (the `RDPParams` vec3 at offset 92, `RasterParams` push constants); that is
  a property of the DX layout, not a shader defect. `--relax-block-layout` alone
  does not accept them.
- **Corpus:** all **56** `.hlsl.spv` files in
  `SSSV-upstream/build-m02/src/shaders` � **56 PASS / 0 FAIL**. Summary:
  `out/analysis/spirv-validation.txt`.
- **Disassembly:** `out/analysis/spirv/RasterPSDynamic.{spvasm,named.spvasm}` and
  `RasterVSDynamic.spvasm`. Fragment outputs `Location 0 Index 0/1`; capabilities
  `ShaderNonUniform` and `SampledImageArrayNonUniformIndexing`; extension
  `SPV_EXT_descriptor_indexing`; `gTextures` set 1 binding 0, `gTMEM` set 2 binding 0.
- **Device enablement:** the probe now enables and records `scalarBlockLayout`
  (chained `VkPhysicalDeviceScalarBlockLayoutFeatures`) and `dualSrcBlend`;
  `V03-A16/A17` report both `yes` on hardware.
- **Limitations:** the validator proves module validity under that environment, not
  driver execution. Execution evidence is V04/V06. A grammar parser remains
  supplementary evidence, not a validator.

## 9. Frontend modules - complete 62-module corpus (2026-12-11)

The six frontend modules under `SSSV-upstream/build-m02/shaders` were validated
with the same pinned tool and environment:

| Module | Result |
|---|---|
| `InterfacePS.hlsl.spv` | PASS |
| `InterfaceVS.hlsl.spv` | PASS |
| `LauncherModelPS.hlsl.spv` | PASS |
| `LauncherModelVS.hlsl.spv` | PASS |
| `LauncherShadowPS.hlsl.spv` | PASS |
| `LauncherShadowVS.hlsl.spv` | PASS |

Command (per module):
`spirv-val --target-env vulkan1.0 --scalar-block-layout <module>` - exit 0.
**Total corpus: 56 RT64 + 6 frontend = 62/62 PASS.** No module was added,
removed or regenerated. This completes the C8 corpus requirement; the clock
observability limitation remains separate.
