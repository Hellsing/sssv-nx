# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M00 closed and accepted (2026-12-10). M01 not yet opened.** Pre-code.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote.

## What changed in the last session

1. Added the state layer: `AGENTS.md`, `PROJECT.md`, `MASTER_PLAN.md`, `PROGRESS.md`, `RISKS.md`, `milestones/index.md`, `milestones/M00-bootstrap.md`.
2. Ran the shader pipeline inventory and **overturned the earlier risk framing**.
3. Corrected two research errors: 36 `.hlsl` files (not 56), five spec constants (not ~47).
4. Recorded the `deps.lock.md` §6.1 verification results — all nine checks passed.
5. ADR 0001 accepted. Status line changed; decision content untouched.

## The one thing to know

**R3 (shader permutation explosion) is defused. R3b replaces it.**

RT64 has two raster paths:

- **`RasterShaderUber`** — always compiled, `DYNAMIC_RENDER_PARAMS`, push-constant state, **8 pipelines** (`zCmp × zUpd × cvgAdd`) + 3 post-blend variants, from a fixed set of SPIR-V blobs. No runtime compilation.
- **`RasterShader`** — per-description runtime codegen, needs DXC via `ShaderCompiler`, which is `#ifdef _WIN32` only, behind `ENABLE_OPTIMIZED_SHADER_GENERATION`.

`rt64_framebuffer_renderer.cpp:1610` promotes from uber to optimized when available. `ubershadersOnly` disables that promotion and is an existing supported mode.

RT64 already compiles HLSL→SPIR-V at build time and already vendors SPIRV-Cross (used for its Metal backend). So the port needs **SPIR-V → GLSL → uam → DKSH** and no new front end.

**The live risk is R3b: uber-only raster performance on GM20B.** Performance, not feasibility. Measurable at M05.

## What is not done

- **M01 not opened.** No milestone file exists for it yet.
- **Formal blind resume test not run.** The state files were reviewed directly instead. Cheap to run at M01 start.
- No toolchain installed. Disk ≈26 GB against a 30 GB target.

## Immediate next action

Write `docs/milestones/M01-toolchain-smoke.md`, with the disk-space decision as its first task.

## Constraints to carry forward

- Build tree stays in OneDrive (owner decision D-1). Accepted risk R8. The concrete hazard: `RecompiledFuncs/` or `patches.bin` reaching cloud storage is a licensing breach.
- License request deferred (D-3). Do not chase it. M11 stays blocked.
- No system installs without approval.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
