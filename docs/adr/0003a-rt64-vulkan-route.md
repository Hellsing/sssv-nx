# ADR 0003A — RT64 + Vulkan + plume renderer route (proposed)

- **Status:** **PROPOSED — NOT ACCEPTED.** Split from ADR 0003 on 2026-12-11 after the
  ECC `architect` review returned REVISE (C1). The owner decides.
- **Date:** 2026-12-11.
- **Deciders:** project owner.
- **Related:** [ADR 0001](0001-target-architecture.md) ·
  [ADR 0002](0002-plume-interface-strategy.md) ·
  [ADR 0003B](0003b-nvk-driver-production.md) ·
  [architect review](../m03/t05/adr-0003-architect-review.md) ·
  [V03/V04 results](../m03/t05/v03-v04-hardware-results.md) ·
  [V06 results](../m03/t05/v06-dynamic-fixture.md) ·
  [SPIR-V validation](../m03/t05/spirv-evidence.md)
- **Historical record:** [ADR 0003](0003-nvk-renderer-path.md) is retained for
  traceability. It is superseded **in part** by this ADR and by 0003B; it is not
  rewritten, and its earlier evidence updates remain valid as history.

---

## Context

ADR 0001 selected RT64 `9166076` through `plume` + `plume_deko3d`. T05 measured G1–G3
(no deko3d shader format, no HLSL→GLSL stage, 23 storage ranges vs 16 slots), which the
Vulkan route removes: RT64's own `plume` Vulkan backend consumes the pinned SPIR-V blobs,
and NVK advertises the descriptor-indexing features and limits the layouts need.

On 2026-12-11 the physical console (FW 22.5.0 / Atmosphère 1.12.2, Option P NVK 25.0.7)
produced the following **Vulkan-route** evidence:

| Gate | Result | Evidence |
|---|---|---|
| V01 driver initialization | **PASS** | API 1.3.305, descriptor indexing, 2.3 GiB heap |
| V02 native presentation | **PASS** | VI surface, 3×1280×720 FIFO, clear frame, clean exit |
| V03 RT64 descriptor/resource layouts | **PASS** | 66-range common set, 21-range RSP set, 8192-entry variable/partial/UAB texture set |
| V04 surviving fixtures (V04-5j excluded) | **PASS** | 7/56 blobs; `HistogramClearCS`, `FbWriteColorCS`, `RSPProcessCS`, `VideoInterfacePSRegular`, raster attachment 0; V04-5j withdrawn |
| V06 runtime texture indexing | **PASS** | genuine `RasterVSDynamic`/`RasterPSDynamic`; indices 0,1,2,3,8191 exact; variable counts 4 and 64 exact |
| Dual-source blending | **PASS** | one attachment; production `SRC1_ALPHA`/`ONE_MINUS_SRC1_ALPHA`; state A readback exact `(32,16,8,7)` and `(128,112,104,7)`; ignored second source would be `(128,64,32,7)` |
| SPIR-V validation | **PASS** | 56/56 blobs, SPIRV-Tools v2024.4, `--target-env vulkan1.0 --scalar-block-layout` (DXC target vulkan1.0; plume enables `VK_EXT_scalar_block_layout`) |
| Native nxlink acceptance | **PASS ×2** | two complete deploy→launch→live-log→clean-exit→post-exit capture cycles, self-hash identity |

**Qualification (C1):** V04 is a **default-spec-state** fixture set. Runtime
specialization (C6) and a full RT64 frame (C7) remain unexercised. "G1/G3 resolved"
means **resolved for the Vulkan fixtures**, not for full F3DEX/S2D/S2DEX rendering.

## Decision (proposed)

Adopt **RT64 `9166076` + Vulkan + `plume` Vulkan + the ADR 0002 interface** as the
renderer route for the production port, with these fixed points:

| Layer | Choice |
|---|---|
| Game code | `SSSV_Recomp` recompilation output, unchanged |
| Runtime | N64ModernRuntime `ca568b6`, minimal Switch patch queue |
| Renderer | RT64 `9166076`, unchanged pin; F3DEX/S2DEX/extended GBI preserved |
| Graphics API | Vulkan through RT64's `plume` Vulkan backend |
| Interface | sa2-nx plume superset (ADR 0002) |
| Shaders | the 56 pinned SPIR-V blobs; host DXC at build; `re-spirv` runtime specialization |
| Presentation | `VK_NN_vi_surface` on the default NWindow; RGBA8; FIFO; 3 images |
| Fallback | deko3d plume — **contingency only**, not a near-term parallel implementation |

**Out of scope of 0003A:** driver selection, production enablement, pipeline caching,
descriptor-lifetime policy, and the first content bring-up. Those are 0003B.

## Alternatives

- **deko3d:** retained as a contingency. It needs an effectively permanent fork of RT64's
  descriptor model and shader corpus (8–14 engineering weeks plus console debugging) and
  is not a near-term mitigation.
- **libultraship/OpenGL:** no evidence of the S2DEX + extended `0x64` coverage SSSV needs.
- **GLideN64:** excluded by GPL-2.0-only vs the GPL-3.0 runtime (D-14).

## Consequences

Positive: no renderer data-model change; the Vulkan backend and SPIR-V corpus exist at the
pin; the 23-vs-16 deko3d capacity problem does not apply; the route is now supported by
executed fixtures, not source reading.

Negative: the route depends on an experimental, unofficial driver (0003B); the production
seam (C7) is still unexercised; the shader corpus is only partially executed (7/56 before
V06, 9/56 with V06's genuine blobs); F3DEX/S2D/S2DEX is NOT VERIFIED.

## Acceptance

**Not accepted.** The owner may accept this route when satisfied that the gate above is
met. Acceptance of 0003A does **not** accept Option P as a production dependency and does
not authorise T06/M04. 0003B remains open.
