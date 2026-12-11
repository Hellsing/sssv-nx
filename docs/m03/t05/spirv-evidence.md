# SPIR-V evidence — pinned RT64 raster blobs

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
