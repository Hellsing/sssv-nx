# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M00 — Bootstrap & governance**, state `ACTIVE`. Pre-code.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote.

## What changed in the last session

1. Added the state layer: `AGENTS.md`, `docs/PROJECT.md`, `MASTER_PLAN.md`, `PROGRESS.md`, `RISKS.md`, `milestones/index.md`, this file.
2. Ran the shader pipeline inventory and **found the earlier risk framing was wrong** — see below.
3. Corrected two research errors: HLSL file count is **36**, not 56.

## The one thing to know

**R3 (shader permutation explosion) is largely defused.** RT64 has two raster paths:

- **`RasterShaderUber`** — always compiled, uses `DYNAMIC_RENDER_PARAMS`, renders from **8 pipeline states** (`zCmp × zUpd × cvgAdd`) plus 3 post-blend variants, from a **fixed set of SPIR-V blobs**. No runtime shader compilation.
- **`RasterShader`** — per-description runtime codegen, requires DXC via `ShaderCompiler`, which is **`#ifdef _WIN32` only** and gated behind `ENABLE_OPTIMIZED_SHADER_GENERATION`.

`rt64_framebuffer_renderer.cpp:1610` promotes from uber to optimized shaders when available. The `ubershadersOnly` flag disables that promotion. **For the Switch port, uber-only removes the runtime compiler problem entirely.**

RT64 also already vendors **SPIRV-Cross** (`src/contrib/spirv-cross`, used by `src/tools/spirv_cross_msl`) and compiles HLSL→SPIR-V at build time with `-spirv -fspv-target-env=vulkan1.0 -fvk-use-dx-layout`. So the pipeline for us is **SPIR-V → GLSL → uam → DKSH**, with no DXC step needed.

**The new risk is R3b: uber-only raster performance on GM20B.** That is measurable at M05 and is a performance question, not a feasibility one.

## What is not done

- `deps.lock.md` §6 verification not written back as a signed section (T02 remainder).
- Fresh-session resume test not executed (T05 precondition).
- ADR 0001 still `Proposed` — needs user acceptance.
- Shader module count not enumerated (needs the toolchain, so it belongs to M01 now).

## Immediate next action

Write the T02 verification record into `docs/deps.lock.md`, then present M00 for acceptance.

## Constraints to carry forward

- Build tree stays in OneDrive (owner decision D-1). Recorded as accepted risk R8.
- License request deferred (D-3). Do not chase it.
- No system installs without approval. Disk is ≈26 GB against a 30 GB target.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared.
