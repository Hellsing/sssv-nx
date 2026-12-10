# Renderer audit — what SSSV actually needs

- **Status:** M0-5 record. Feeds the M3 go/no-go gate.
- **Date:** 2026-12-10

This document establishes *what the renderer must do*, *why the two candidate stacks differ*, and *how to measure the gap*. The opcode histogram that finalizes it is an M0-5 deliverable requiring a working desktop build and a ROM — see [baseline-desktop.md](../baseline-desktop.md).

---

## 1. RT64 is an HLE interpreter, not a rasterizer

This is the most commonly misunderstood point and it drives the whole plan.

`src/main/main.cpp` includes `gbi/rt64_gbi_rdp.h`, `rt64_gbi_f3dex.h`, `rt64_gbi_s2d.h`, `rt64_gbi_s2dex.h` and wires them into `RT64::Application::interpreter->gbiManager` (≈ lines 479–501). RT64 **interprets the display lists**; it is not a thin rasterizer sitting behind the runtime. Replacing RT64 therefore does not just mean replacing a blit path — it means replacing the F3DEX and S2DEX microcode emulation.

The fork's S2DEX is an HLE state extension, not a GBI shim. `rt64_gbi_s2dex.h` declares `uObjBg_t`, `uObjScaleBg_t`, `uObjTxtrBlock/Tile/TLUT`, `uObjSprite`, `uObjMtx`, and writes RSP state through `state->rsp->S2D.statuses[sid >> 2]` — i.e. it extends `src/hle/rt64_rsp.h`. SSSV's display lists are authored against *this* behaviour.

---

## 2. Two divergent S2DEX implementations

| | `Cellenseres/rt64` @ `9166076` | `rt64/rt64` @ `d9817c68` |
|---|---|---|
| Files | `src/gbi/rt64_gbi_s2d.*`, `rt64_gbi_s2dex.*` | `src/gbi/rt64_gbi_s2dex.cpp`, `rt64_gbi_s2dex2.cpp` |
| Relationship | 5 commits ahead of base `6dc3d4d9` | 24 commits ahead of same base |
| Ancestry | **not** an ancestor of upstream `main` | — |
| SSSV compatibility | ✅ what SSSV was built against | ❌ untested, different code |

**Do not substitute upstream RT64 for the fork.** The `.gitmodules` URL is misleading; see [deps.lock.md §3](../deps.lock.md).

---

## 3. Capability matrix

| Feature SSSV uses | Evidence | RT64 fork | GLideN64 |
|---|---|---|---|
| F3DEX v1 display lists | `rt64_gbi_f3dex.h`; `main.cpp:61` | ✅ native | ✅ `uCodes/F3DEX.cpp` |
| S2DEX objects / backgrounds | `rt64_gbi_s2dex.h` (`uObjBg`, `uObjSprite`, `uObjTxtr*`, `uObjMtx`) | ✅ fork HLE | ⚠️ `uCodes/S2DEX.cpp` exists; commands limited to `G_OBJLT_TXTRBLOCK/TILE/TLUT`, `G_MW_GENSTAT`, `G_DL_PUSH/NOPUSH` |
| `G_BG_1CYC` / `G_BG_COPY` | fork: `bg1Cyc`, `bgCopy` | ✅ | ⚠️ per-task verification required |
| `G_OBJ_*_R` variants | fork: `objRectangleR`, `objLoadTxRectR` | ✅ | ⚠️ unverified |
| `MV_MATRIX / SUBMATRIX / VIEWPORT` | `S2DEX_MV_*` constants | ✅ | ⚠️ unverified |
| S2DEX `sid` status writes | `state->rsp->S2D.statuses[]` | ✅ | ✅ `G_MW_GENSTAT` |
| RT64 extended GBI `0x64` | `-DRT64_EXTENDED_OPCODE=0x64`; `gEXMatrixGroup*` | ✅ native | ❌ needs an adapter (DK64 wrote `gliden64_rt64ex.cpp`) |
| Sprite upscaling | `SpriteUpscaling::Upscaled`; `config.cpp` option | ✅ native | ❌ no equivalent |
| RGBA32 texture upload | fork commit `9166076` | ✅ | ✅ |
| Prim-depth normalization fix | fork commit `7624780` | ✅ | different code path |
| Frame interpolation | RT64 | ✅ | ❌ no equivalent |
| Widescreen "Expand" | RT64 transform tags | ✅ | ⚠️ approximated only |

**The asymmetry that decides the architecture:** on the RT64 fork, S2DEX, extended GBI and sprite upscaling are *already implemented and are what ships*. On GLideN64 every row marked ⚠️/❌ is an adapter project with unverified per-command coverage against SSSV's specific display lists.

---

## 4. The extended-GBI gate flag

`patches/sssv_rt64_tagging.h` wraps every `gEX*` call in `rt64_tagging_enabled()`, which reads `FEATURE_RT64_TAGGING` from `sssv_patch_feature_flags`.

Feature flags (`patches/sssv_render_context.h`):

- `FEATURE_RENDER_CONTEXT`
- `FEATURE_RT64_TAGGING`
- `FEATURE_CAMERA_CUT_SKIP`

**Why this matters:** tagging can be disabled at runtime. A build with tagging off emits plain F3DEX/S2DEX and is therefore a viable *diagnostic* target for the GLideN64 oracle, and a de-risking path for the MVP. It also isolates whether a visual defect originates in an extended opcode or in base microcode.

**Caveat:** disabling tagging loses widescreen expand and some depth behaviour. It is a diagnostic mode, not a shipping configuration.

---

## 5. The seam

`ultramodern/include/ultramodern/renderer_context.hpp` — the only place a renderer plugs in (GPL-3.0, excerpt):

```cpp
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

DK64 proves the seam works for a foreign renderer: `GLideN64RendererContext` fills a mupen64plus `GFX_INFO{RDRAM, RDRAM_SIZE, …}` and calls `ProcessDList()` / `ProcessRDPList()` (`DK64Recomp-NX/switch/render_gliden64.cpp:162–337`).

For Strategy B, the equivalent implementation hands `task` to `RT64::Application`'s interpreter instead.

---

## 6. Timing context

`ultramodern/src/events.cpp:193`:

```cpp
auto next = ultramodern::get_start() + (total_vis * 1000000us) / (60 * ultramodern::get_speed_multiplier());
```

The VI thread is hardwired to 60 VI/s. `display_refresh_rate` is only *reported* back from `renderer_context->get_display_framerate()`. The Switch's 60 Hz panel matches the runtime's native cadence, so **no timing retune is needed for MVP**, and gameplay cannot be accelerated by raising presentation rate.

---

## 7. M0-5 measurement procedure

The capability matrix above is derived from source reading. It must be confirmed against what SSSV's display lists *actually emit*. This requires the desktop build.

### 7.1 Instrument

1. Build the desktop target per [baseline-desktop.md](../baseline-desktop.md).
2. Add opcode counting at the GBI dispatch point in the pinned RT64 (`src/gbi/`), or at the `send_dl` boundary for task-level counts. Prefer the GBI dispatch point: it distinguishes S2DEX commands that appear *inside* F3DEX lists from those in separate tasks.
3. Count separately for `FEATURE_RT64_TAGGING` **off** and **on** — the delta is the extended-GBI surface.
4. Emit a histogram as TSV: `opcode, mnemonic, count, first_seen_frame`.

### 7.2 Capture

Record a fixed, reproducible route covering:

- title / launcher
- one full level (traversal + combat)
- a possession sequence
- at least one cutscene
- a pause/menu screen
- a save-screen transition

Save reference frames as PNG at native resolution, one per scene, with the frame index in the filename.

### 7.3 Decide

> **Resolved 2026-12-10.** The original decision table here asked whether S2DEX arrives as separate RSP tasks or interleaved inside F3DEX lists. That question is moot: **SSSV issues no graphics RSP tasks at all.** `main.cpp:643–652` maps only `M_AUDTASK → aspMain` and returns `nullptr` otherwise. Every F3DEX and S2DEX display list is interpreted directly by RT64's GBI HLE — there is no microcode task to switch.
>
> Two consequences:
> 1. **M3 is simpler.** No microcode-switching machinery is needed.
> 2. **The GLideN64 oracle is weaker than assumed.** It would have to interpret the same display lists from scratch rather than act as an independent reference for task boundaries.

The remaining decisions the histogram can still inform:

| Finding | Consequence |
|---|---|
| Opcodes appear that neither renderer implements | Scope addition; escalate before M1 |
| `FEATURE_RT64_TAGGING` on/off produces identical histograms | Tagging code is dead in practice; simplify |
| S2DEX command *mix* inside F3DEX lists | Confirms single-pass interpretation is required; rules out a separate 2D draw stage |

### 7.4 Deliverable

Fill in this table and attach the TSV + PNGs outside the repo (they are ROM-derived — see [licensing/position.md §3](../licensing/position.md)).

| Opcode | Mnemonic | Tagging off | Tagging on | Notes |
|---|---|---|---|---|
| | | | | |

---

## 8. Known unknowns

| # | Unknown | Status |
|---|---|---|
| 1 | Does SSSV issue S2DEX as separate tasks or interleaved? | ✅ **RESOLVED** — no graphics RSP tasks exist; all lists go to RT64's HLE (`main.cpp:643–652`) |
| 2 | Which `G_OBJ_*_R` / `G_BG_*` variants actually appear? | Open — M02 opcode histogram |
| 3 | SSSV RDRAM size (4 MB vs 8 MB) | ✅ **RESOLVED** — **8 MB** (`recomp.cpp:523` `osMemSize = 8*1024*1024`; `main.cpp:414` masks `0x7FFFFF`) |
| 4 | Does `plume_deko3d` cover every RT64 RHI call, including storage-image formats? | Open — M03/M05 |
| 5 | Does the `.nro` fit the applet-mode memory budget, or must it require title mode? | Open — M04 |
| 6 | RT64 raster shader variant count on deko3d | ✅ **REVISED** — bounded uber set, not an explosion. See [shader-variants.md](shader-variants.md) |
