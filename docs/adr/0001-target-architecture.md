# ADR 0001 — Target architecture for SSSVRecomp-NX

- **Status:** **Accepted** — 2026-12-10 (accepted at M00 exit; decision content unchanged since proposal)
- **Date:** 2026-12-10
- **Deciders:** project owner
- **Related:** [deps.lock.md](../deps.lock.md) · [licensing/position.md](../licensing/position.md) · [renderer/audit.md](../renderer/audit.md) · [renderer/shader-variants.md](../renderer/shader-variants.md)

---

## Context

The goal is a native Nintendo Switch `.nro` that executes Silicon Valley (SSSV, US 1.0) statically recompiled code on ARM64, reusing the existing `SSSV_Recomp` recompilation output, symbol tables, game patches and `N64ModernRuntime`. It is not an emulator, not a RetroArch core, not a Linux/Android port, and not a new recompilation framework.

Three properties of SSSV constrain the renderer choice more tightly than the existing Switch recompilation precedents (DK64, Mega Man 64) do:

1. **SSSV requires S2DEX, not just F3DEX.** DK64 and Mega Man 64 are F3DEX2 titles. S2DEX introduces `uObjBg`, `uObjScaleBg`, `uObjTxtr*`, `uObjSprite`, `uObjMtx` and the `MV_MATRIX` / `MV_SUBMATRIX` / `MV_VIEWPORT` move-word families.

2. **The game patches are compiled against RT64's headers and emit RT64-extended GBI.** `patches/Makefile` sets:

   ```
   -DRT64_EXTENDED_OPCODE=0x64
   -I lib/rt64/include
   -I lib/N64ModernRuntime/ultramodern/include
   ```

   Every `gEX*` call in `patches/sssv_rt64_tagging.h` is wrapped in `rt64_tagging_enabled()`, which reads `FEATURE_RT64_TAGGING`. So the extended opcodes are runtime-gated, but the build dependency on RT64's headers is unconditional.

3. **The pinned RT64 is a fork, not upstream.** The gitlink at `lib/rt64` resolves to `9166076`, which is HEAD of `Cellenseres/rt64`; it is 5 commits ahead of the fork point and is *not* an ancestor of `rt64/rt64` `main`. Upstream carries a *different* S2DEX implementation (`src/gbi/rt64_gbi_s2dex.cpp` + `rt64_gbi_s2dex2.cpp`) that SSSV is not written against. See [deps.lock.md](../deps.lock.md) §3.

The renderer seam in `N64ModernRuntime` is clean and is the only place a renderer must plug in:

```cpp
// ultramodern/include/ultramodern/renderer_context.hpp  (GPL-3.0, excerpt)
class RendererContext {
    virtual bool valid() = 0;
    virtual bool update_config(const GraphicsConfig&, const GraphicsConfig&) = 0;
    virtual void enable_instant_present() = 0;
    virtual void send_dl(const OSTask* task) = 0;   // raw RSP task + RDRAM
    virtual void send_dummy_workload(uint32_t fb_address) = 0;
    virtual void update_screen() = 0;
    virtual void shutdown() = 0;
    virtual uint32_t get_display_framerate() const = 0;
    virtual float get_resolution_scale() const = 0;
};
```

DK64 exploits exactly this seam: its `GLideN64RendererContext` fills a mupen64plus `GFX_INFO{RDRAM, RDRAM_SIZE, …}` and calls `ProcessDList()` / `ProcessRDPList()`. The swap is surgical; the cost lives *inside* the renderer.

Finally, a licensing constraint rules out the obvious shortcut. `GLideN64` is **GPL-2.0-only**; `N64ModernRuntime` is **GPL-3.0**. Those cannot be combined in one distributed binary. DK64Recomp-NX acknowledges this conflict in its own `README.md:391`. The precedent Switch ports therefore are not evidence of legal compatibility.

---

## Decision

Adopt **RT64 (Cellenseres pin `9166076`) rendered through `plume` with the MIT `plume_deko3d` back end**, driven from a `RendererContext` implementation, behind a native minimal Switch frontend, in a separate `switch/` CMake root that does not modify upstream's `CMakeLists.txt`.

Concretely:

| Layer | Choice |
|---|---|
| Recompiled game code | `RecompiledFuncs` + `RecompiledPatches`, generated host-side, unchanged |
| Runtime | `N64ModernRuntime` @ `ca568b6`, minimal Switch patch queue |
| Renderer / HLE interpreter | `Cellenseres/rt64` @ `9166076` (F3DEX + S2DEX + extended GBI + sprite upscaling + interpolation) |
| Graphics RHI | `plume` + `plume_deko3d` (MIT, from the `sa2-nx` lineage) |
| Presentation | `deko3d` (zlib) |
| Audio | `audout` 48 kHz s16 → existing desktop resampler logic |
| Input | `libnx` pad → `ultramodern::input::callbacks_t` |
| Frontend | native minimal menu; no `recompui`, no `recompinput`, no `RecompFrontend` for MVP |
| Build root | `switch/CMakeLists.txt`; upstream tree untouched |

---

## Alternatives considered

### A. GLideN64 on Mesa GL/EGL — **rejected**

The DK64/Mega Man 64 route. Rejected on three independent grounds, any one of which is sufficient:

- **License:** GPL-2.0-only GLideN64 + GPL-3.0 runtime = undistributable combined binary.
- **Capability gap:** SSSV would need adapters for RT64-extended opcode `0x64`, sprite upscaling, and per-command verification of S2DEX `G_OBJ_*_R`, `G_BG_1CYC`, `G_BG_COPY`, `MV_*` coverage — none of which is a supported path in GLideN64.
- **Performance:** Mega Man 64's own README reports 60 FPS as "barely reachable" on GLideN64/Mesa. Mesa 20.1.0 in devkitPro is old and CPU-bound.

**Retained as:** a private, non-distributed diagnostic oracle. Because GLideN64 interprets S2DEX itself, it can help isolate whether a rendering defect is game-side or backend-side. It must never enter a distributed build.

### C. RT64 on Mesa NVK — **deferred**

NVK is not in devkitPro, is roughly two months old at time of writing, and is unproven on GM20B. Keep as a watch item only; not on the critical path.

### D. Port a licensed third-party S2DEX-capable renderer to deko3d — **not pursued**

No candidate was identified that implements S2DEX *and* extended GBI *and* carries a permissive license.

---

## Decision matrix

Scores 1–10, 10 = best.

| Criterion | Weight | A: GLideN64+Mesa | B: RT64+plume | C: RT64+NVK |
|---|---|---|---|---|
| Rendering correctness | 35% | 6 | **9** | 9 |
| Implementation effort | 20% | 7 | 2 | 5 |
| Performance (stock Switch) | 15% | 4 | **8** | 6 |
| Reusability | 10% | 8 | **7** | 5 |
| Maintainability | 10% | 6 | **7** | 4 |
| Licensing / distribution | 10% | **0** | **9** | 9 |
| **Weighted total** | | **5.5** (undistributable) | **7.05** | **6.85** |

B wins on the two axes that cannot be traded away: correctness against SSSV's actual display lists, and the ability to ship at all.

---

## Consequences

### Positive

- S2DEX, RT64-extended GBI, sprite upscaling and frame interpolation are preserved with **zero game-side changes**.
- License-clean stack: RT64 MIT + plume MIT + plume_deko3d MIT + deko3d zlib, atop the GPL-3.0 runtime.
- GPU offload is the only plausible route to the 720p/1080p targets; the GLideN64/Mesa path is CPU-bound by its own project's admission.
- The renderer seam means the rest of the port can proceed independently of renderer progress.

### Negative

- **This is the largest single engineering task in the project** and it is the schedule driver (M3, est. 6–12 weeks).
- RT64 specializes shaders at runtime via SPIR-V specialization constants. deko3d has **no runtime GLSL/SPIR-V compiler**. The pipeline must become `HLSL → DXC → SPIR-V → SPIRV-Cross → GLSL → uam → DKSH`, with spec constants materialized as build-time variants. Variant count is currently **unmeasured** — see [shader-variants.md](../renderer/shader-variants.md). This is risk R3 and the #1 technical risk of the project.
- `plume_deko3d` is third-party MIT code of unknown maturity; full coverage of RT64's RHI calls is unverified.

### Neutral

- The pinned RT64 is a fork; upstream divergence must be managed deliberately, not by tracking `main`.
- `RecompFrontend` is not linked for MVP, so its unknown license state is not yet binding.

---

## Revisit triggers

Reopen this decision if any of the following becomes true:

1. M0-6 shows the RT64 shader variant space is not enumerable within a practical build-time or DKSH-cache budget.
2. M3 shows `plume_deko3d` cannot cover RT64's RHI surface without invasive changes.
3. Measured M3/M7 frame times on retail clocks fail the 30 FPS floor.
4. `Cellenseres` grants a permissive relicense that changes the rendering-correctness calculus.
5. A mature MIT/Apache renderer with real S2DEX coverage appears.
