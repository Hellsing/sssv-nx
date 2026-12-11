# V04-5j oracle correction — dual-source output is not attachment 1

- **Date:** 2026-12-11
- **Affects:** `docs/m03/t05/v03-v04-hardware-results.md` §5, the V04-5 fixture in
  `switch/experiments/rt64-vk/v04.cpp`, and any downstream claim that the raster
  fixture proved a second attachment output.
- **Status:** the previous oracle was **wrong**; the prior V04-5j PASS is
  reclassified as an observation of driver behaviour, not a conformance result.

---

## 1. What the previous report claimed

The V04-5 fixture declares two fragment outputs. The probe assumed the second
output (`Location 0, Index 1`) was attachment 1, expected attachment 1 to remain
at its clear value, then observed all 1,024 pixels of attachment 1 written as
`(255,255,255,255)`. The report changed the expected value to match the hardware
and called V04-5j PASS.

That is the exact failure mode the owner prohibited: redefining an oracle to
match observed output.

## 2. What the pinned SPIR-V actually declares

The pinned `RasterPSSpecConstant` / `RasterPSDynamic` blobs were parsed with the
official SPIR-V grammar from Mesa's source tree. The fragment output decorations
are:

| Variable | Name | Location | Index |
|---|---|---|---|
| id 6 | `out.var.SV_TARGET0` | 0 | 0 |
| id 7 | `out.var.SV_TARGET1` | 0 | **1** |

There is **no** `Location 1` fragment output in either blob. This is the
authoring pattern for dual-source blending: one color attachment, two blend
sources.

## 3. What Vulkan says

In the Vulkan fragment output interface, `Location` selects the color attachment
and `Index` selects the fragment output index used by dual-source blending. It is
not an attachment number. With `dualSrcBlend` enabled:

- output `Location 0, Index 0` is the first color for attachment 0;
- output `Location 0, Index 1` is the second color for attachment 0, consumed by
  blend factors `SRC1_COLOR` / `SRC1_ALPHA`;
- attachment 1 has no fragment output and must keep its clear value.

The pinned RT64 shader uses `SRC1_ALPHA` in its raster blend path
(`lib/rt64/src/render/rt64_raster_shader.cpp:336-337`), and NVK 25.0.7 advertises
`dualSrcBlend = true` (`nvk_physical_device.c`). The probe enables
`enabled.features.dualSrcBlend = g_dev.features.dualSrcBlend`.

## 4. Corrected classification

| Item | Previous | Corrected |
|---|---|---|
| V04-5j expected attachment 1 | `(255,255,255,255)` | **invalid oracle** |
| Attachment 1 after the draw | treated as PASS | **driver-deviation observation** |
| Attachment 0 `(0,0,0,7)` | PASS | **PASS** (unchanged; independent of dual-source) |
| Dual-source correctness | claimed proven | **NOT PROVEN**; the fixture had two attachments and no dual-source blend state |
| V04-5 overall | PASS | **PASS for shader execution / FAIL for the old dual-source claim** |

The observed attachment-1 write is not a valid Vulkan result for this shader
interface. It is recorded as a **potential NVK driver defect candidate**. It is
not used as an oracle, and it is not hidden by changing an expected value. A
minimal one-attachment dual-source fixture (V06) is the corrected test: if the
driver writes a nonexistent attachment 1 or produces a blend result inconsistent
with the mathematical oracle, that is a driver bug.

## 5. Code change

`v04.cpp` no longer asserts attachment 1. It asserts attachment 0 only and logs
the attachment-1 sample as an observation. The new `v06.cpp` fixture renders the
same genuine dynamic shader into **one** attachment with dual-source blend
factors and a derived expected result. It is a new artifact identity
(`out/rt64-vk-v06/rt64-vk.nro`), not a rebuild of the frozen V03/V04 NRO.

## 6. Evidence

- SPIR-V parse: `out/analysis/spirv_inspect.py`, official
  `spirv.core.grammar.json` from the Mesa source tree.
- Interfaces: `RasterPSSpecConstant.hlsl.spirv.c`,
  `RasterPSDynamic.hlsl.spirv.c`.
- Vulkan interface rules: <https://docs.vulkan.org/spec/latest/chapters/interfaces.html>
- RT64 blend use: `SSSV-upstream/lib/rt64/src/render/rt64_raster_shader.cpp:336`.
- NVK feature: `C:\tools\sssv-m03\nvk-research\nxvk-25.0.7\src\nouveau\vulkan\nvk_physical_device.c:317`.

## 7. Hardware status

V06 is compiled and hashed but **NOT YET RUN** on the console. The V04-5
attachment-1 observation stands as recorded hardware behaviour; the V06
one-attachment result is the evidence that will decide whether it is a driver
defect. Until V06 runs, the dual-source status is **NOT TESTED / potential driver
defect**.
