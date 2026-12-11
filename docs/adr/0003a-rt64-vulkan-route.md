# ADR 0003A — RT64 + Vulkan + plume renderer route (accepted route-only)

- **Status:** **ACCEPTED — ROUTE ONLY (2026-12-11).** The owner authorized
  route-only acceptance after the C1 corrections and the architect re-review.
  This accepts the renderer **route**, not a production dependency and not
  ADR 0003B. Acceptance scope is exactly the single predicate below.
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
- **Supersedes, route-only:** ADR 0001 §Decision rows **Graphics RHI**
  (`plume` + `plume_deko3d` → Vulkan/plume) and **Presentation** (deko3d →
  `VK_NN_vi_surface`). ADR 0001's decision, context and alternatives are not
  rewritten. deko3d stays as the contingency. This supersession does not extend
  to driver provenance, distribution or production readiness.

> **Post-closure status (2026-12-11, later the same day).** T05 is **CLOSED**.
> C7 was satisfied by the owner's physical-panel observation of the frozen
> textured artifact `AC0742F5…` (approximately 2-3 seconds, run
> `t05c-panel-observe-20261211-2032`). The C7 rows, the acceptance paragraph
> and the "C7 remains PARTIAL / T05 OPEN" wording below record the state **at
> acceptance time** and are retained as history. They are superseded by
> [`../m03/t05/closure-20261211.md`](../m03/t05/closure-20261211.md). The
> acceptance predicate and the route decision are unchanged.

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
| Dual-source blending | **PASS** | one attachment; production `SRC1_ALPHA`/`ONE_MINUS_SRC1_ALPHA`; state A readback exact `(32,16,8,7)` and `(128,112,104,7)`; state B `(95,48,24,7)`/`(127,64,32,7)` is ≤1 LSB red against the derived `(96,48,24,7)`/`(128,64,32,7)`. A **±1 LSB blend tolerance** was declared for the pass criterion; the derived numbers were not changed. Ignored second source would be `(128,64,32,7)`, distinct from states A/B |
| Texture-index divergence | **uniform per draw** | `rdpTileIndex` is per-draw instance data; `NonUniformResourceIndex` is exercised with one value per draw. Divergent indices within a single draw are **not possible** through the genuine parameter path (V06 §8) |
| SPIR-V validation | **PASS** | 56/56 blobs, SPIRV-Tools v2024.4, `--target-env vulkan1.0 --scalar-block-layout` (DXC target vulkan1.0; plume enables `VK_EXT_scalar_block_layout`) |
| Native nxlink acceptance | **PASS ×2** | two complete deploy→launch→live-log→clean-exit→post-exit capture cycles, self-hash identity |

**Qualification (C1):** V04 is a **default-spec-state** fixture set. Runtime
specialization (C6) and a full RT64 frame (C7) remain unexercised. "G1/G3 resolved"
means **resolved for the Vulkan fixtures**, not for full F3DEX/S2D/S2DEX rendering.

## Decision (accepted route-only)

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
descriptor-lifetime policy, runtime specialization (C6), and the first content
bring-up. Those are 0003B.

## Alternatives

- **deko3d:** retained as a contingency. It needs an effectively permanent fork of RT64's
  descriptor model and shader corpus (8–14 engineering weeks plus console debugging) and
  is not a near-term mitigation.
- **libultraship/OpenGL:** no evidence of the S2DEX + extended `0x64` coverage SSSV needs.
- **GLideN64:** excluded by GPL-2.0-only vs the GPL-3.0 runtime (D-14).

## Consequences

Positive: no renderer data-model change; the Vulkan backend and SPIR-V corpus exist at the
pin; the 23-vs-16 deko3d capacity problem does not apply; the route is now supported by
executed fixtures for the resource, dynamic-index and dual-source surfaces. It is **not**
supported by an RT64 frame or by content execution; C7 and F3DEX/S2D/S2DEX remain
source-only.

Negative: the route depends on an experimental, unofficial driver (0003B); the production
seam (C7) is still unexercised; the executed shader set is partial (**10/56** distinct
blobs: V04/V06 plus C6's `TextureDecodeCS`; C8's 62/62 is validation, not execution);
F3DEX/S2D/S2DEX is NOT VERIFIED.

**Patch/effort context (restored from ADR 0003):** the **compile-enablement** patch set is
**4 RT64 files / 7 hunks** (including the `__SWITCH__` window header guard) and **6 plume
hunks**. It does not include the `switch/` renderer-context glue, the frame loop, the
pipeline-cache work (C3), the descriptor-lifetime work (C5), or the separate **T05b**
platform seam (headless Switch window, `VK_NN_vi_surface` swapchain, volk/loaderless
dispatch; see [`c7-boundary.md`](../m03/t05/c7-boundary.md)). Those are T05b/0003B items.
This is not a schedule promise.

## Gate predicate (single, explicit)

0003A was accepted on 2026-12-11 because **all** of the following held:

1. V01, V02 and V03 pass on the physical console;
2. V04 passes for the surviving fixtures, with V04-5j excluded;
3. V06 passes (runtime indices 0–3/8191, production variable counts, one-attachment
   dual-source within the declared ±1 LSB blend tolerance);
4. the 56-blob SPIR-V corpus validates under the pinned DXC/plume environment;
5. at least one complete native nxlink acceptance cycle passes with artifact identity.

All five are met as of 2026-12-11. C3, C4, C5, C6, C7 and C8 are **not** part of this
predicate; they are 0003B gates.

## Subsequent evidence (not part of this predicate)

The **10/56 executed** qualification in *Consequences* is the pre-T05b count.
The T05b frame additionally executes the raster (`RasterVSDynamic`/
`RasterPSDynamic`) and VI modules on hardware, but the executed set remains
partial and F3DEX/S2D/S2DEX content is still NOT VERIFIED; C8's 62/62 remains
validation, not execution. The table below is the post-decision evidence.

After the predicate was met, the 0003B gates produced:

| Gate | Result |
|---|---|
| C3 pipeline cache | **measured** — 5 fresh-process samples per A/B/D, 5 recreate rounds for C; D cuts the first pipeline from 6.718 s to 2.5–3.35 ms with 8/8 feedback hits; 614,552 B / 4 serialized objects; identical output in every scenario ([results](../m03/t05/pipeline-cache-results.md)) |
| C5 descriptor churn | **order-B soak PASS** — 110/110 and 1000/1000; app-owned peak 46,144 B → 0; order-A control NOT PERFORMED; driver heap reports zero |
| C6 specialisation/texture | **PASS (scoped)** — 3 non-default states raw vs respv-baked identical, pixel `(255,0,0,7)`; 6/6 optimized blobs match host SHA and `spirv-val`; corrected RGBA8 `TextureDecodeCS` `8D153E66…` passes 11 formats (RGBA16, IA16, IA8, I8, I4, IA4, RGBA32, CI4 palette bank 0/1, CI8 RGBA16/IA16), 39/0 checks. YUV and 32-bit non-RGBA remain untested. The old “CI8 palette selection” wording is withdrawn: CI8 indexes the 256-entry TLUT directly; CI4 selects a palette bank |
| C8 corpus | **62/62** pinned SPIR-V modules validate; the corrected decode blob validates separately |
| C7 RT64 frame | **PARTIAL — all code-path links measured; physical panel NOT PERFORMED** — genuine `RT64::Application` through the actual Runtime `RendererContext` factory and `send_dl`, F3DEX fill/triangle and a real RGBA16 textured draw through TextureCache/TextureDecodeCS/VI present/GPU readback; direct counters prove 100/100 successful `vkQueuePresentKHR`, 0 failures/skips, image ring 0/1/2, 100 readbacks, one swapchain creation and clean teardown; 8/8 application-created uber pipelines recorded; adapter-mode 27/0, full-dispatch 20/0 and fail-closed partial-init 3/0. Not closed: physical panel observation (owner), production cache/driver, real game microcode hash match and full game dispatch |

This evidence does **not** accept 0003B or close C7. The owner accepted 0003A
route-only on 2026-12-11.

## Acceptance

**ACCEPTED — route only (2026-12-11).** The single gate predicate above was met
and the C1 text corrections were applied. The acceptance covers the renderer
route: RT64 `9166076` + Vulkan + plume Vulkan + the ADR 0002 interface, with the
V01–V06, SPIR-V and native-nxlink evidence named by the predicate.

It does **not** accept Option P as a production dependency, does **not** accept
ADR 0003B, does **not** close C3/C5/C6/C7/C8, and does **not** authorize T06/M04.
C7 remains **PARTIAL — all code-path links measured; physical panel NOT
PERFORMED**. The C7 predicate still open is the physical panel observation; the
production cache/driver (C3/C4) and full game dispatch (T06/M04) are not C7
predicates. The multi-frame synthetic evidence is a platform-seam result, not a
full game frame. 0003B is an independent decision and remains PROPOSED.
