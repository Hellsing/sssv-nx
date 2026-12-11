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
| C1 | Correct the ADR: one gate predicate, driver as an open decision, V04 qualification, G1/G3 scope, patch/effort count, deko3d as contingency | **PARTIAL** | split done; 0003A now has a single explicit predicate and a patch count (4 RT64 files/7 hunks, 6 plume hunks); this ADR still needs its own production-scope sizing reviewed before C1 closes |
| C2 | V06 hardware: runtime indices, sparse 8191, production variable counts, one-attachment dual-source | **PASS** | `RESULT: PASS checks=113 failures=0`; artifact `690DD630…`; indices exact; state A exact; state B 1 LSB red (declared ±1 LSB blend tolerance, oracle unchanged). The old two-attachment attachment-1 observation is **not reproduced** and remains **unclassified**; V06's one-attachment fixture does not re-test it |
| C3 | Pipeline-cache measurement: 3+ cold / 3+ warm process runs, persisted bytes, header validation, byte-identical readback, medians; 8 uber pipelines; `respv::Optimizer::run` separately | **NOT PERFORMED** | no cache fixture exists yet; RT64/plume has no `VkPipelineCache`; V05 was skipped when V06 had 2 failures and is not a cache measurement |
| C4 | Driver choice: Option P binary vs reproducible source build; licence consequence | **OPEN (owner)** | provenance review complete; deterministic rebuild not established |
| C5 | Descriptor lifetime under churn: bounded create/use/destroy with valid resources and full synchronization; adopt order-B; regression fixture | **PARTIAL** | order-B workaround recorded; no churn fixture/hardware count yet; the old hang is confounded by the invalid UAB layout (`VUID-VkDescriptorSetAllocateInfo-pSetLayouts-03044`) and is **not** a confirmed NVK defect |
| C6 | Runtime specialization + texture decode | **OPEN** | V04 ran zero spec constants; no `TextureDecodeCS`/upload fixture |
| C7 | Minimal RT64 frame: `RendererContext` → RT64 application → plume Vulkan → shader library → 8 uber pipelines → textured draw → present → readback | **OPEN** | no integration seam has run; requires T06/M04-authorised implementation |
| C8 | Evidence hygiene: ELF + map + NRO per run; applet type/timestamps/clocks; F3DEX/S2D/S2DEX explicitly NOT VERIFIED | **PARTIAL** | new acceptance + V06 artifacts archived with ELF/map/manifest under `out/frozen/m03-t05/`; clock state not independently verified; F3DEX/S2D/S2DEX NOT VERIFIED |

Additional evidence relevant to production enablement:

- **Pipeline creation cost:** 569.68 ms for the largest raster pipeline (V05, one sample);
  submit+fence 0.060 ms; dispatch 5.6 µs. Production playability depends on a cache or an
  ubershader budget. This remains the strongest open performance gate.
- **Dual-source blending:** source inspection of every RT64 uber raster pipeline
  shows `SRC1_ALPHA`/`ONE_MINUS_SRC1_ALPHA` for colour, with alpha factors left at
  `ONE/ZERO`. V06 confirms second-source consumption; state B shows a ≤1 LSB blend
  quantization on red. No shader/pipeline redesign is indicated. C7 (an actual
  8-uber-pipeline frame) has not run.
- **Texture indexing:** the genuine dynamic path works for a uniform index per draw and
  variable descriptor counts 4/64. Divergent indices **within one draw are not possible**
  through this parameter path: `rdpTileIndex` comes from per-draw `RenderIndices`, and the
  shader's `NonUniformResourceIndex` is exercised with a uniform value per draw.
- **Teardown:** both orders are legal; the order-A hang is an **unexplained,
  order-dependent driver-defect candidate with an application-usage confound** (the old
  UAB layout/pool combination violated `VUID-VkDescriptorSetAllocateInfo-pSetLayouts-03044`,
  so the defect is **not proven**). The working rule is resources before pool. A churn
  fixture and, if needed, a human-authored Mesa patch (Mesa's `src/nouveau` AI policy)
  are required.

## Consequences

- The renderer route (0003A) and the driver/production decision (0003B) are separate. A
  route acceptance cannot silently promote an experimental binary driver to production;
  0003A may be accepted while this ADR remains proposed. Neither acceptance implies the
  other.
- T05 remains **OPEN** until at least C3 and C5 are measured, C2 is recorded (done), C4
  is chosen by the owner, and C6–C8 are either **passed** or **explicitly waived in
  writing by the owner**. "Dispositioned" never means silently dropped; a waiver must
  name the condition and the residual risk. No milestone closure through weakened
  criteria.
- Production-scope sizing added to the old patch/effort discussion: **C3 pipeline cache
  M**, **C5 descriptor lifetime/churn S–M**, **C6 runtime specialization/texture decode
  S–M**, **C7 first RT64 frame M**, **C13 content bring-up L (open-ended)**. These are
  work items, not a schedule promise.
- Binary distribution of the driver, NROs or ROM-derived data remains prohibited
  (`docs/licensing/position.md` §4–5; D-14).

## Acceptance

**Not accepted.** The owner decides after the gate matrix is satisfied or explicitly
waives a named condition in writing. Until then Option P is an **experimental test
dependency**, not a production dependency. 0003A is an independent decision and is not
blocked by this ADR.
