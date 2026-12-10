# RT64 shader pipeline on deko3d — variant enumeration

- **Status:** M0-6 record. **Highest technical risk (R3).** Feeds the M3 gate.
- **Date:** 2026-12-10

This is the single subsystem most likely to define the schedule. It is documented separately so it can be reviewed and time-boxed on its own.

---

## 1. The mismatch

RT64 compiles shaders **ahead of time to SPIR-V**, then **specializes them at runtime** using SPIR-V specialization constants.

`rt64_raster_shader.cpp` (≈ lines 68–105) performs the specialization step; the raster pipeline references roughly **47 distinct spec-constant locations**. The HLSL source is **56 `.hlsl` files**, each compiled at build time into a `.hlsl.spirv.h` header.

deko3d has **no runtime GLSL or SPIR-V compiler**. `plume_deko3d` accepts GLSL that `uam` compiles offline to DKSH, with a DKSH cache. Its header states the spec-constant problem explicitly: constants must become compiled variants.

So the pipeline must become:

```
HLSL ──DXC──► SPIR-V ──SPIRV-Cross──► GLSL ──uam──► DKSH
```

with runtime specialization replaced by **build-time variant enumeration**.

---

## 2. Why this is hard

| Property | RT64 assumption | deko3d reality |
|---|---|---|
| Shader specialization | runtime, via `VkSpecializationInfo`-style constants | none |
| Shader language | HLSL → SPIR-V | GLSL → DKSH |
| Compile timing | build-time AST + runtime specialize | offline only |
| Variant cardinality | 1 SPIR-V module × N constant sets | N fully compiled modules |
| Cache | driver-managed pipeline cache | explicit DKSH cache file on SD |

The question is not *whether* the translation is possible — it is **whether the permutation space is small enough** to enumerate at build time without an unacceptable `.nro` size, build duration, or first-run shader-compile stall.

### 2.1 Two failure modes to avoid

- **Enumeration explosion.** If the reachable spec-constant combinations number in the thousands, the `.nro` grows unbounded and build time becomes the bottleneck.
- **Runtime JIT.** A "just compile GLSL at runtime" shortcut is not available, and adding a compiler to the `.nro` is out of scope.

---

## 3. What is known vs unknown

| Item | Value | Confidence |
|---|---|---|
| HLSL source files | 56 | recorded from the pinned fork |
| Spec-constant reference sites in the raster path | ~47 | recorded; **re-count before relying on it** |
| Distinct spec constants (vs references) | **unmeasured** | — |
| Reachable variant count | **UNMEASURED** | — |
| Build-time per variant | **unmeasured** | — |
| `.nro` size impact | **unmeasured** | — |
| uam viability on one representative shader | **unverified** | — |
| SPIRV-Cross handling of DXC output for these shaders | **unverified** | — |

Do not plan against a number that has not been measured. The figures above are inputs to the M0-6 task, not its output.

---

## 4. Procedure (M0-6)

Time-box: 3 working days. Stop at the time-box and record what was learned, even if incomplete.

### Step 1 — Inventory the constants

For each `.hlsl` in the raster path, list every `[[vk::constant_id]]` / specialization constant and its legal range (booleans collapse the space dramatically; integers with wide ranges do not).

Output: `spec-constants.tsv` with `shader, constant, type, legal_values, site`.

### Step 2 — Classify each constant

| Class | Meaning | Effect on cardinality |
|---|---|---|
| **Boolean feature** | on/off | ×2 per constant |
| **Small enum** | 2–4 values | ×n |
| **Derived / redundant** | value is a function of another constant | ×1 — collapse it |
| **Dead** | never read on this platform | ×0 — drop it |

Most real-world shader permutation spaces collapse by an order of magnitude at this step. That is the point of doing it before writing code.

### Step 3 — Compute the reachable set, not the theoretical set

Drive the enumeration from the **actual pipeline configurations** the interpreter constructs, not from the cross-product of all constants. Grep the pipeline-creation call sites and record which combinations are reachable. Theoretical cardinality is meaningless if 95% of it is unreachable.

### Step 4 — Prove the toolchain on one shader

Take the **simplest raster shader** and run the full chain end-to-end:

```
DXC → SPIR-V → SPIRV-Cross → GLSL → uam → DKSH
```

Then load it on hardware and confirm it renders. One shader proving the chain is worth more than any amount of analysis. Record:

- DXC version and flags
- SPIRV-Cross version and target GLSL version
- uam version; whether DKSH cache round-trips
- Any GLSL construct uam rejects

### Step 5 — Measure

| Metric | Method |
|---|---|
| Variant count | Step 3 output |
| Build time for N variants | time the chain on 10, extrapolate |
| DKSH size per variant | compare against common baseline |
| Total `.nro` delta | sum |
| First-run compile stall | cold DKSH cache, time to first frame |

### Step 6 — Go / no-go

| Gate | Pass | Fail action |
|---|---|---|
| Variant count | ≤ ~200 | Reopen ADR 0001 trigger 1 |
| Extra `.nro` size | ≤ ~20 MB | Prune dead constants; re-measure |
| Cold-cache first frame | ≤ 5 s | Pre-bake cache into the release; re-measure |
| uam accepts the GLSL for all raster shaders | yes | Investigate SPIRV-Cross target tweaks; if still failing, escalate |
| Compute shaders (if any) | same treatment | Note: `plume_deko3d` advertises `createComputePipeline` |

A **fail** on variant count or `.nro` size reopens the renderer decision (ADR 0001, revisit trigger 1) **before** M1 is funded, which is the entire reason this task is in M0.

---

## 5. Fallbacks if the chain fails

| Fallback | Cost | When to consider |
|---|---|---|
| Hand-port shaders to GLSL | High, but bounded | If SPIRV-Cross output is unusable but the shader set is small |
| Reduce the supported feature set (drop upscaling, interpolation) | Medium — loses SSSV-specific features | If variant count is dominated by optional features |
| Bake a DKSH cache and ship it | Low, adds release complexity | If only cold-start is the problem |
| Reconsider Strategy C (NVK) | High, unproven | Only if B fails outright |

---

## 6. Status

- [ ] Step 1 — inventory
- [ ] Step 2 — classify
- [ ] Step 3 — reachable set
- [ ] Step 4 — one shader end-to-end on hardware
- [ ] Step 5 — measure
- [ ] Step 6 — go/no-go recorded

**Current status: NOT STARTED.** No variant count exists yet, and no claim in this project should assume one.
