# ADR 0003B — NVK driver selection and production enablement (proposed)

- **Status:** **PROPOSED — NOT ACCEPTED.** Split from ADR 0003 on 2026-12-11 (architect C1).
- **Date:** 2026-12-11.
- **Deciders:** project owner.
- **Related:** [ADR 0003A](0003a-rt64-vulkan-route.md) ·
  [ADR 0003](0003-nvk-renderer-path.md) (historical) ·
  [driver provenance](../m03/t05/driver-provenance.md) ·
  [pipeline cache](../m03/t05/pipeline-cache-feasibility.md) ·
  [teardown review](../m03/t05/descriptor-teardown-review.md) ·
  [architect review](../m03/t05/adr-0003-architect-review.md)

---

## Decision status

**No driver or production-enablement decision is made.** This ADR records the open
decision, the evidence that constrains it, and the gates that must close before the
renderer can be called production-ready.

## The open decision (C4)

Choose **one**:

1. **Option P — tested prebuilt NVK binary.** `nxvk switch-mesa-25.0.7-r1`
   (`libvulkan.a` SHA-256 `FF65A74B…`, tarball `4AB244F9…`; both published hashes
   verified). MIT/permissive for this lineage. **Deterministic source-to-binary
   reproduction is not established** (container, Rust nightly and host packages are not
   pinned), and the exact build-time nxvk commit is **not asserted** — only the branch
   head was observed. It would be a non-reproducible binary dependency with a future
   commit pin, archived hash, local-only use and a re-test rule.
2. **Option A — source-built driver.** The source is pinned; reproducibility is
   **not yet established** and nothing has been built here. It must be built
   reproducibly, then re-tested on V01–V06.

The ADR must not name `mesa-switch @ 4a04094` as the production row while the hardware
evidence is Option P; that lineage was never tested here.

## Gate matrix (C1–C8)

| ID | Condition | Status 2026-12-11 | Evidence / blocker |
|---|---|---|---|
| C1 | Correct the ADR: one gate predicate, driver as an open decision, V04 qualification, G1/G3 scope, patch/effort count, deko3d as contingency | **PASS** | split done; 0003A has a single explicit predicate and the compile-enablement patch count (4 RT64 files/7 hunks, 6 plume hunks); this ADR now sizes C3/C5/C6/C7 and the T05b seam separately. No acceptance recorded |
| C2 | V06 hardware: runtime indices, sparse 8191, production variable counts, one-attachment dual-source | **PASS** | `RESULT: PASS checks=113 failures=0`; artifact `690DD630…`; indices exact; state A exact; state B 1 LSB red (declared ±1 LSB blend tolerance, oracle unchanged). The old two-attachment attachment-1 observation is **not reproduced** and remains **unclassified**; V06's one-attachment fixture does not re-test it |
| C3 | Pipeline-cache measurement: 3+ cold / 3+ warm process runs, persisted bytes, header validation, byte-identical readback, medians; 8 uber pipelines; `respv::Optimizer::run` separately | **MEASURED** | [`pipeline-cache-results.md`](../m03/t05/pipeline-cache-results.md) §1: 5 fresh-process samples per A/B/D, 5 recreate rounds for C, 8 genuine uber states. A state0 median 6.718 s / states1–7 ~2.11 s; B state0 ~6.72 s / states1–7 0.043–0.051 ms; D load 614,552 B in ~0.27 ms, state0 2.5–3.35 ms, 8/8 hits; 614,552 B / 4 object records; identical output in every scenario. The cache blob is **not byte-stable across load/save**: seed 614,552 B / `c4874376...` becomes 614,548 B / `a0c4f185...` after a D load, stable across D; a production writer must re-hash/re-size after every save. `respv` is measured in C6, not inside C3; thread-count comparison NOT PERFORMED |
| C4 | Driver choice: Option P binary vs reproducible source build; licence consequence | **OPEN (owner)** | owner selected Option P for the **experimental** integration only (2026-12-11); production provenance/deterministic rebuild/source-build conditions remain unresolved |
| C5 | Descriptor lifetime under churn: bounded create/use/destroy with valid resources and full synchronization; adopt order-B; regression fixture | **MEASURED (order-B)** | 110/110 and 1000/1000 churn iterations PASS, app-owned peak 46,144 B → 0 B; the order-A control is **NOT PERFORMED** by instruction, so this is a soak, not a regression proof. Driver heap query returns zero despite the extension; no driver-level leak claim |
| C6 | Runtime specialization + texture decode | **MEASURED (RGBA8 scope)** | 3 non-default spec states: raw vs respv-baked readbacks identical, pixel `(255,0,0,7)`; all 6 optimized blobs match host SHA and pass `spirv-val`; corrected `TextureDecodeCS` `8D153E66…` (Rgba8 storage image) matches a derived 8-bit oracle for 11 formats: RGBA16, IA16, IA8, I8, I4, IA4, RGBA32, CI4 palette 0/1, CI8 RGBA16/IA16, with a declared ±1 LSB UNORM tolerance — 39 checks / 0 failures on hardware. YUV and CI8 palette selection remain untested; the production texture-cache dispatch is exercised by the textured RT64 draw, not by this direct compute fixture |
| C7 | Minimal RT64 frame: `RendererContext` → RT64 application → plume Vulkan → shader library → 8 uber pipelines → textured draw → present → readback | **PARTIAL (T05b)** | Genuine pinned RT64 Application (not `RendererContext`), F3DEX GBI, VI `VK_NN_vi_surface` swapchain, GPU readback and clean teardown; 3/10/100-frame runs PASS (307/0 at 100); a real RGBA16 textured quad through image/tile/TMEM load, TextureCache/TextureDecodeCS, textured raster and VI present PASS (13/0). Not closed: no runtime `RendererContext` glue, no 8-uber-pipeline proof through the application, physical panel output not asserted, and the deadlock fix required disabling NVK `presentWait` (capability quirk) |
| C8 | Evidence hygiene: ELF + map + NRO per run; applet type/timestamps/clocks; F3DEX/S2D/S2DEX explicitly NOT VERIFIED | **PASS (corpus) / PARTIAL (hygiene)** | 62/62 SPIR-V modules validate (56 RT64 + 6 frontend) under `vulkan1.0 + scalar-block-layout`; perf runs archive NRO/ELF/map in `out/frozen/m03-t05/`, record self/on-card hashes, live logs and `APP_EXIT=clean`; applet type and clocks are not recorded for the C3/C5/C6 runs; F3DEX/S2D/S2DEX NOT VERIFIED |

### C7 scope amendment (owner-authorized, 2026-12-11)

To avoid a T05/T06 dependency cycle, the owner authorized a **feasibility-only**
isolated, ROM-independent RT64 target using the pinned RT64 fork and compatible
Plume Vulkan integration, Option P's loaderless dispatch, actual RT64
initialization/resource creation, a minimal deterministic synthetic frame,
GPU readback, and clean teardown. It does not authorize game initialization, a
production renderer switch, ADR supersession, or general T06/M04 work. The C7
criterion is unchanged. The execution attempt stopped at the source-verified
platform seam (SDL2 application window, no `__SWITCH__` swapchain arm, volk
loader); the exact boundary and the smallest additional authorization are in
[`c7-boundary.md`](../m03/t05/c7-boundary.md).

Additional evidence relevant to production enablement:

- **Pipeline creation cost:** V05 measured 569.68 ms for the largest raster pipeline
  (one sample, warm compiler); C3's cold first uber pipeline is ~6.7 s and the next seven
  are ~2.1 s each without an application cache. An empty `VkPipelineCache` makes states
  1-7 ~0.045 ms; a persisted 614,552 B cache makes the first pipeline 2.5-3.35 ms and the
  rest ~0.045 ms (8/8 hits); C6 respv baking cuts 654-692 ms to 50-127 ms. The remaining
  performance gate is **cold start plus the full RT64 eager pipeline population** (all
  shader records, not only the 8 uber states), not "no cache exists".

## Consequences

- The renderer route (0003A) and the driver/production decision (0003B) are separate. A
  route acceptance cannot silently promote an experimental binary driver to production;
  0003A may be accepted while this ADR remains proposed. Neither acceptance implies the
  other.
- T05 remains **OPEN**. C2, C3, C5, C6 and the C8 corpus are now measured;
  C4 is the owner's choice; **C7 is NOT PERFORMED** and is not waived. T05 cannot
  close on a renamed shader fixture or on a written waiver that does not name
  the residual risk. The C7 boundary and the smallest T05b authorization are
  recorded in [`c7-boundary.md`](../m03/t05/c7-boundary.md).
- Production-scope sizing added to the old patch/effort discussion: **C3 pipeline cache
  M**, **C5 descriptor lifetime/churn S-M**, **C6 runtime specialization/texture decode
  S-M**, **C7 first RT64 frame M**, **T05b platform seam M-L** (volk/loaderless dispatch,
  headless Switch window, VI swapchain), **C13 content bring-up L (open-ended)**. These are
  work items, not a schedule promise.

## Acceptance

**Not accepted.** The owner decides after the gate matrix is satisfied or explicitly
waives a named condition in writing. Until then Option P is an **experimental test
dependency**, not a production dependency. 0003A is an independent decision and is not
blocked by this ADR.
