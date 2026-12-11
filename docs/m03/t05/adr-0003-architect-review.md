# ADR 0003 — architecture review (2026-12-11)

- **Reviewer:** ECC `architect` subagent (independent of the implementation work)
- **Inputs:** ADR 0003, V03/V04 results, V04-5 correction, V06 fixture, nxlink
  acceptance, driver provenance, pipeline-cache feasibility, teardown review,
  renderer reassessment, PROGRESS/HANDOFF.
- **Verdict:** **REVISE** the ADR, not ACCEPT/REJECT/BLOCKED.
- **Not accepted on the owner's behalf.** This is a recommendation.

---

## 1. Why REVISE

The Vulkan route is supported by the evidence, but ADR 0003 contains **three
different acceptance predicates**:

| Location | Predicate | Problem |
|---|---|---|
| §Decision | "If V01–V05 pass … adopt" | V05 is measured, not a gate; V04-5j is withdrawn |
| §Acceptance | decide after the "V01–V05 hardware gate" | Same stale gate |
| Evidence update | decide "after V06 runs" | The only predicate consistent with the evidence |

Accepting the ADR as written would ratify a gate that has not been met.
Additionally:

- The driver row names `mesa-switch @ 4a04094` (a different lineage) while every
  hardware result is Option P (`nxvk switch-mesa-25.0.7`). The ADR has not made
  that row conditional.
- "Remaining integration is small" understates the work: it excludes a
  `VkPipelineCache` (none exists in plume/RT64) and the descriptor-pool lifetime
  rule, both discovered by the evidence.
- V04-5's attachment-0 result is valid; the dual-source claim is withdrawn and
  the old fixture was invalid (two attachments, no dual-source blend state).
  V06 is the first valid dual-source test and has not run.

The reviewer recommends splitting the decision:

- **ADR-0003A — renderer route (RT64 + Vulkan + plume):** can be accepted on the
  existing evidence, subject to the document corrections.
- **ADR-0003B — driver selection and production enablement:** withhold until
  C2–C5 are satisfied.

## 2. Conditions (ordered)

### C1 — Correct the decision record (document, no hardware)

1. Gate = V01, V02, V03 pass; V04 pass for surviving fixtures with V04-5j
   excluded; V06 pass; pipeline-cache cold/warm measured; teardown rule recorded.
2. Move the driver from a decision row to an **open decision**: Option P bytes
   (tested, non-reproducible) vs a source-built driver re-tested on V01–V06.
3. Qualify V04: default-spec-state fixtures; runtime specialization and texture
   sampling unverified.
4. Qualify "G1/G3 resolved" as "resolved for the Vulkan fixtures".
5. Add pipeline-cache and lifetime-rule work to the patch/effort discussion.
6. Call deko3d a contingency, not a near-term mitigation.

### C2 — Run V06 on hardware (blocking)

- Runtime indices 0,1,2,3,8191; all 1,024 pixels per index.
- One-attachment dual-source control: the corrected discriminating oracle is
  `(128,64,32,0)`; an ignored `Index 1`/default second source yields alpha 7.
  Record a mismatch, never change the oracle.
- Test a production-shaped variable descriptor count (live cache size, e.g. 8 or
  64), not only 8,192.
- The old attachment-1 observation is **unclassified**, not a confirmed driver
  defect; V06 decides.

Why this is critical: every RT64 uber raster pipeline uses dual-source blending
(`rt64_raster_shader.cpp:470`, blend factors at `:332–339`), and most N64 content
is alpha-blended. A failure here changes the shader/pipeline design.

### C3 — Pipeline-cache measurement (blocking for production)

- 3+ cold and 3+ warm process runs; persisted cache bytes; header validation;
  byte-identical readback; median/range.
- Measure the **eight uber pipelines' total**, at `rasterShaderThreads = 1` and
  default; measure `respv::Optimizer::run` separately from
  `vkCreateGraphicsPipelines`; verify rewritten SPIR-V is deterministic.
- Record the zero UAB limit properties as a known driver quirk.

### C4 — Driver selection/provenance (owner)

Choose either Option P as a non-reproducible binary dependency (commit pin,
archived hash, local-only, re-test rule) or Option A built reproducibly in a
pinned container and re-tested. Record the licence consequence: 25.0.7 is
MIT/permissive; nxvk 26.x is GPL-2.0-or-later. `SSSV_Recomp` has no licence, so
binary distribution remains blocked.

### C5 — Lifetime defect under production churn (engineering + hardware)

plume creates one pool per descriptor set and destroys it in the set destructor;
RT64 recreates the texture set as the cache grows. The current "resources before
pool" rule is a workaround. A reviewed churn repro (with recovery boundary) is
required; adopt the order-B rule in plume and add a regression fixture. Any Mesa
patch must be human-authored (Mesa's `src/nouveau` policy).

### C6 — Runtime specialization + texture decode

V04 executed 7 of 56 blobs with zero spec constants. Add one non-zero specialized
state with a derived oracle and a `TextureDecodeCS`/upload fixture.

### C7 — Minimal RT64 frame

No integration seam has run: `RendererContext` → RT64 application → plume Vulkan
→ shader library → 8 uber pipelines → textured draw through `gTextures[]` →
present → readback. One textured triangle with a derived oracle is the boundary
between "RT64's parts work" and "RT64 works".

### C8 — Evidence hygiene

Archive ELF + map + NRO for every run (two tested artifacts already lost their
matching ELF/map); record applet type, timestamps, clock state; keep
F3DEX/S2D/S2DEX gameplay explicitly NOT VERIFIED.

## 3. Strongest counter-argument

The ADR is directional and already says to decide after V06. Waiting creates
false precision; if V06 exposes a driver bug, a workaround or driver fix is the
rational response, not abandoning the cheap renderer route. The deko3d fallback
is 8–14 weeks of permanent-fork work and provides little option value. The real
risk is spending the budget on fixtures while the production seam is never
exercised.

The reviewer still chose REVISE because the conditions are on the critical path:
dual-source is in every uber draw, pipeline cost decides playability, and the
lifetime issue is a hang in RT64's actual resource pattern. C1 is a small
document correction that prevents recording "V01–V05 passed" when V04-5j did not.

## 4. What the evidence establishes

| Evidence | Establishes | Does not establish |
|---|---|---|
| V01 | loaderless NVK init, API 1.3.305, descriptor indexing, 2.3 GiB heap | driver stability/conformance; production driver lineage |
| V02 | VI surface, 3×1280×720 FIFO swapchain, clear frame, clean exit | RT64's own presentation/pacing |
| V03 | all declared layouts create; 8,192-entry variable/partial/UAB set; updates | draw-time indexing; production variable count; 8,192 distinct images |
| V04 | 7/56 blobs execute byte/value-exact; raster default state attachment 0 | runtime specialization; texture sampling; dual-source; TextureDecodeCS; F3DEX/S2D/S2DEX |
| V05 | pipeline creation 569.68 ms; submit 0.060 ms; dispatch 5.6 µs | frame time; peak memory; stock clocks; cache benefit; concurrent creation |
| V06 | **nothing yet** (compiled/hashed) | everything it is designed to test |
| nxlink acceptance | one deploy→launch→live marker→clean exit→on-card hash cycle | repeatability; full 11-check acceptance; screenshot evidence |

## 5. Production scope (work items, not a schedule promise)

| # | Work package | Relative size |
|---|---|---|
| 1 | Driver SDK import, loaderless dispatch, `vk_video`, volk alias | S |
| 2 | RT64 platform hunks | S |
| 3 | Plume Vulkan platform hunks | S–M |
| 4 | Build system: DXC, `file_to_c`, zstd off, no SDL2/NFD | S–M |
| 5 | RendererContext → RT64 application glue | S–M |
| 6 | Frame loop/presentation/pacing | M |
| 7 | **VkPipelineCache** load/validate/persist/invalidate | M |
| 8 | **Descriptor lifetime rule + churn audit + regression** | S–M |
| 9 | Dual-source workaround if V06 fails | Unknown/L |
| 10 | Shader corpus validation (49 untested blobs, respv, TextureDecodeCS) | M |
| 11 | Memory budget / RDRAM / peak measurement | M |
| 12 | Driver source build (Option A) | M–L |
| 13 | First content bring-up (F3DEX/S2D/S2DEX) | L, open-ended |
| 14 | Stock-clock performance tuning | M–L |

"First honest RT64 frame" is M (items 1–8); "production renderer in the game" is
L (item 13 dominates). The ADR should not describe the remaining work as only
the platform hunk set.

## 6. Top risks

1. **Dual-source blending on GM20B is on the critical path.** Every uber raster
   pipeline uses `SRC1_ALPHA`/`INV_SRC1_ALPHA`; a failure forces a shader/pipeline
   redesign or a human-authored Mesa patch.
2. **Pipeline cost with no proven cache.** 569.68 ms for one raster pipeline;
   8 eager uber pipelines + post-blend + per-state pipelines; no cache in the
   backend. If the cache does not help, only ubershader-only remains.
3. **Driver quality/provenance on an unsupported GPU.** Mesa says Tegra is
   unsupported; the conformance gate is bypassed; two anomalies appeared in a
   small probe; the tested binary is not source-reproducible; the ADR's named
   production driver is a different lineage; Mesa's AI policy forbids
   agent-authored patches.

## 7. Recommendation to the owner

Endorse the route, correct ADR 0003 (C1), run V06 (C2) and the cache measurement
(C3), then decide the driver/production claim (C4) with C5–C8 as integration
gates. Do not record "V01–V05 passed"; record what the evidence actually says.
Do not accept ADR 0003 on the owner's behalf.
