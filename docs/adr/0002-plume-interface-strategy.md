# ADR 0002 — Plume interface strategy for the Switch renderer

- **Status:** **Accepted** — M03-D1, decided by the project owner on 2026-12-10. Revised the
  same day after the independent T04 audit; the decision, context and alternatives are unchanged,
  the evidence sections are corrected. See [§Revision record](#revision-record).
- **Date:** 2026-12-10
- **Deciders:** project owner (decision required)
- **Supersedes:** nothing. **Amends the implementation assumptions of** [ADR 0001](0001-target-architecture.md) §Decision row "Graphics RHI"; its decision, context and alternatives are left untouched.
- **Related:** [M03-T04 spike](../m03/t04/interface-spike.md) · [deps.lock.md](../deps.lock.md) · [M03 milestone](../milestones/M03-arm64-stub.md)

---

## Context

ADR 0001 selected "`plume` + `plume_deko3d` (MIT, from the `sa2-nx` lineage)" as the graphics
RHI, and recorded as a consequence that "`plume_deko3d` is third-party MIT code of unknown
maturity; full coverage of RT64's RHI calls is unverified", with a revisit trigger:
"M3 shows `plume_deko3d` cannot cover RT64's RHI surface without invasive changes."

M03-T04 was opened to resolve how the two join. Three strategies were proposed:

- **A** — adapt `plume_deko3d` to RT64's `plume_render_interface.h`.
- **B** — migrate RT64 to the sa2-nx plume interface.
- **C** — a compatibility adapter between both interfaces.

A was the initial hypothesis and was **not** treated as predetermined.

### What measurement established

1. **RT64's plume interface cannot compile for Switch at all.** Its
   `plume_render_interface_types.h` ends platform detection with
   `static_assert(false, "RenderWindow was not defined for this platform.")` and has no
   `__SWITCH__` branch. Probe P01: exit 1 on an otherwise clean translation unit. Strategy A
   as worded — "keep the RT64 pin untouched, adapt the backend" — is therefore **not a
   reachable state**; the interface header changes under every strategy.

2. **The two interfaces are not divergent forks; one is a strict superset.**
   `plume_render_interface.h` +70/−0, `types.h` +63/−7 (all additive or in-place guard
   rewrites), `builders.h` +5/−0. 123 → 128 virtual declarations (**+5, −0**); 263 → 273 enum
   members (0 removed); 80 → 81 structs (0 removed); **0 of 115 shared virtuals changed
   signature**. All five added virtuals carry default bodies; `queryResults(uint32_t)` is an
   overload, and `queryResults()` remains a pure virtual.

3. **RT64 compiles against the superset with zero interface diagnostics.** Nine renderer
   translation units under devkitA64: the superset never adds an error, and the errors present
   only under RT64's interface are exactly the `RenderWindow` cascade. Under the superset, no
   diagnostic in any unit names plume.

4. **`plume_deko3d` compiles only against the superset.** Against RT64's interface: exit 1,
   26 diagnostics, **18 distinct missing entities**. Against the superset: exit 0, twice.

5. **RT64 reaches 94 of 115 interface virtuals.** 21 are unreachable — 10 raytracing, 4
   capture/root-descriptor, and presentation/vsync helpers. Those are not Switch requirements.

6. **`plume_deko3d` is mature, not a stub.** 7,750 lines, 20 interface classes, 129 format
   mappings, 11/11 descriptor range types, real barriers with cache invalidation, real readback
   with explicit cache maintenance, real fences.

7. **The shader path needs uam as a library, not `uam.exe`.** `uam_api.h` is absent from
   devkitPro; the uam source must be vendored. This closes T05's "try `uam.exe` first" option.

### Correction after the T04 audit (same day, 2026-12-10)

The probe that produced items 3–4 passed only `-D__SWITCH__ -DRT_ENABLED=0`, while RT64's own
`CMakeLists.txt:296-297` applies `HLSL_CPU` and `FFX_GCC` to the whole `rt64` target. Without
`HLSL_CPU`, `rt64_hlsl.h:7` selects the fallback branch, so the reported residual was a probe
configuration artifact. Re-running the same nine units under the real defines:

| Unit | T04 flags | With `-DHLSL_CPU -DFFX_GCC` |
|---|---:|---:|
| `rt64_render_target.cpp` | 90 | 0 |
| `rt64_texture_cache.cpp` | 271 | 2 |
| `rt64_vertex_processor.cpp` | 214 | 0 |
| `rt64_projection_processor.cpp` | 301 | 0 |
| `rt64_vi_renderer.cpp` | 10 | 0 |
| the four remaining units | 0 | 0 |
| **Total** | **886** | **2** |

So: 99.8 % of the residual was configuration, `select()` is not reached under RT64's real
defines, and **no `select()` patch is required**. The interface verdict is unaffected — both probe
flavours used identical flags, so the delta cancels the configuration.

The nine-unit sample also hid RT64's actual Switch blockers. A sweep of **86 of the 221** source
units (`contrib/` and `gui/` excluded) under the correct defines leaves **50 clean, 36 failing**,
in these families:

| Root cause | Units | Evidence |
|---|---:|---|
| `SDL.h: No such file or directory` | 30 | `hle/rt64_application_window.h:15-19` — unconditional after only `_WIN32`/`__APPLE__` guards |
| `static_assert(false, "Unimplemented")` | 1 | `common/rt64_thread.cpp:51, 65` |
| `char8_t` → `std::string` | 2 | `common/rt64_filesystem_directory.h:29,88`; `common/rt64_replacement_database.cpp:152,157` |
| `zstd.h` | 1 | `common/rt64_filesystem_zip.cpp:8` |
| texture hasher (desktop tool) | 1 | 20 errors; not an MVP dependency |

The SDL2 group contains every `gbi/` file (`rt64_gbi_s2dex.cpp`, `rt64_gbi_f3dex.cpp`,
`rt64_gbi_extended.cpp`, `rt64_gbi_s2d.cpp`) — the S2DEX/F3DEX capability ADR 0001 selected
RT64 for — plus `rt64_interpreter.cpp`, `rt64_state.cpp`, `rt64_rdp.cpp` and
`rt64_present_queue.cpp`. None was in the nine-unit sample.

**The interface claim stands exactly as measured. "RT64 compiles for Switch" was never
established, and is not true today.** §Consequences records what follows.

### Weighted comparison (from the spike, §9)

| Strategy | Weighted score | Note |
|---|---:|---|
| A — port backend to RT64 interface | 2.60 | must invent 18 existing entities; permanently forked backend |
| **B — adopt sa2-nx interface** | **4.55** | **0 changed signatures; 0 interface diagnostics** |
| C — compatibility shim | 3.40 | nothing to translate; strict indirection cost |

Scores are 1–5 against the weights T04 specified; licensing is a hard gate that all three pass.
Confidence: high for the compile-level findings, **low** for runtime semantics (no execution).

---

## Decision

**Adopt the sa2-nx plume interface as the single interface both RT64 and `plume_deko3d` are
compiled against, substituting it at include-path precedence inside `switch/` — and leave the
upstream tree, including the `lib/rt64` submodule, byte-for-byte unmodified.**

Concretely:

| Layer | Choice |
|---|---|
| Interface | sa2-nx `plume_render_interface{,_types,_builders}.h` (MIT), vendored at sa2-nx `56ecc20d` |
| Backend | sa2-nx `plume_deko3d` (4 MIT files), vendored unmodified |
| RT64 | pin `9166076` unchanged; compiled from the upstream tree against the vendored headers |
| Substitution | `-I switch/thirdparty/plume` ordered before `<rt64>/src/contrib/plume` |
| Desktop build | unaffected — never sees the vendored headers |
| Dependencies | no pin changes |
| Shader compiler | vendored uam static library (T05), after a file-level license audit |

**Scope of "unmodified" (clarified 2026-12-10).** The interface substitution never edits the
upstream tree: it is include-path precedence applied from `switch/`. RT64 nevertheless needs its
own platform enablement — the SDL2 window include, thread name/priority, and the `char8_t` sites
of §Correction. Those are carried as **recorded patch files against the MIT pin**, applied to the
sibling checkout exactly as `docs/m03/patches/0001-n64modernruntime-switch-guards.patch` already
is. The tree stays unmodified at rest; no ad-hoc edit is made in it. The earlier "byte-for-byte"
wording described the interface change and was read as a blanket guarantee it does not provide.

---

## Alternatives considered

### A. Port `plume_deko3d` to RT64's interface — **rejected**

Rejected on three independent grounds, any one sufficient:

- **It does not achieve its own goal.** RT64's interface cannot compile for Switch (P01), so
  the header must be edited regardless. "Leave the RT64 pin untouched" is unattainable.
- **It re-derives work that exists.** The 18 entities it must add (P03) are already written,
  correct and compiling in the sa2-nx interface. Re-typing them is transcription, not design,
  and each becomes a divergence point.
- **It forfeits capability and upstream.** Fitting deko3d into the smaller interface means
  discarding dynamic descriptor offsets, stencil reference and partial query results, and the
  forked backend can never take an upstream fix.

### C. Compatibility adapter between both interfaces — **rejected**

A shim exists to translate between differing signatures. Measurement finds **no differing
signatures**: 0 of 115 shared virtuals differ, and the 5 additions carry default bodies that
already behave correctly (four are overridden by the backend; `savePipelineCache` is
Vulkan-only). A shim would add an indirection layer, a second lifetime model and a second
place to be wrong, to isolate a difference that does not exist.

**Retained as:** the fallback if M05 shows a default-bodied method is exercised in a way
static reading missed.

### D. Modify RT64's plume submodule in place — **rejected**

Would work technically, but it dirties the upstream tree, contradicts ADR 0001's "upstream
tree untouched", and couples the M02 desktop build to the Switch experiment. Include-path
precedence achieves the same substitution with a deletion-only rollback.

---

## Consequences

### Positive

- **Zero RT64 source changes** for the interface; measured, not asserted (P02b).
- **Upstream tree stays clean.** Rollback is deleting a directory, not reverting a submodule.
- **Desktop build cannot regress** through this change — it compiles against its own plume.
- **No capability is stubbed.** The backend implements every interface class, including the
  superset additions RT64 does not itself require.
- **A correction to the milestone's premise:** the interfaces were described as "differing
  forks". They are a superset relation. That makes the integration materially smaller than the
  T01 reconnaissance implied.

### Negative

- The vendored header set differs from the `51b1ad4` plume pin. This is a real, contained
  divergence: if upstream plume changes an RT64-relevant declaration, the vendored copy must be
  refreshed deliberately, not automatically.
- The port now depends on the sa2-nx lineage for interface evolution.
- **uam must be vendored** (T05), which is a larger scope than "run `uam.exe`". The
  license-notice question is resolved in §Provenance.
- **RT64 needs three small platform fixes plus one dependency decision before it links at all**
  (SDL2 window include, thread name/priority, `char8_t` sites; `zstd` for the zip filesystem).
  "Zero RT64 source changes" is true of the interface and false of the build; the patches are
  recorded, not invented at build time.
- **Runtime semantics remain unproven.** Compilation says nothing about frame-in-flight
  resource reuse; that is M05's job.

### Neutral / open

- `RenderCommandSemaphore` is ignored by the deko3d backend, and `RenderSwapChain::wait()` is
  empty. **Both are now explained, statically, not by observation.** The backend has one queue:
  `createCommandQueue` (`plume_deko3d.cpp:3338-3340`) only wraps the type tag, and every
  submission goes to `device->queue`, so submission order already serialises what semaphores order
  in Vulkan (`plume_deko3d_commands.cpp:2384-2386`). RT64 gates the wait on a capability —
  `rt64_present_queue.cpp:445`, called at `:397-399` — and the backend's capability block sets
  only `shaderFormat` and `deviceNames`, so `presentWait` keeps its default `false`
  (`plume_render_interface_types.h:1790-1791`). The empty `wait()` is dead code on this backend.
  Runtime confirmation still belongs to M05.
- The `select()`/hlslpp collision was an artifact of probing without `HLSL_CPU`: under RT64's real
  defines the fallback branch is not compiled. **No patch is required.** See §Correction.
- `plume_deko3d` carries another project's workarounds inline (`// port 166`, `// port 167`,
  `// sasrt-nx`, `// banjo-nx`, `device->checkGuards()`, `collectRetired()`). Vendoring it accepts
  that history as a long-term maintenance liability. No alternative backend exists.
- The uam patch set is asserted MPL-2.0 with **no MPL license text anywhere in the upstream
  tree**; the per-file markers (`SwitchWakerHD patch N`) are present, the text is not. The
  licence is recorded; the text is carried in `LICENSES/MPL-2.0.txt` and ships with the vendored
  tree at T05.

---

## Provenance and licensing

MIT (plume, `plume_deko3d`, RT64), zlib (deko3d, uam's own files), MIT (uam `mesa-imported/`),
ISC (libnx).
All compatible with the GPL-3.0 runtime. No GPL-2.0-only code. GLideN64 stays excluded.

**Resolved 2026-12-10.** The MPL claim attaches to **uam**, not to plume. `plume_deko3d.h:3-4`
reads: "deko3d is zlib (fincs, devkitPro); the shaders are compiled by uam (thirdparty/uam: zlib,
Mesa's files MIT, SwitchWakerHD's patches MPL-2.0)". `sa2-nx/THIRD_PARTY_NOTICES.md:30` and
`uam/PATCHES.md:1,9` say the same, and every upstream change is marked `SwitchWakerHD patch N`.

The label is therefore documented; the MPL-2.0 **text** is absent from the uam tree. MPL-2.0 is
GPL-3.0-compatible through its secondary-licence provision (§3.3). At T05 the vendored tree must
reproduce the per-file markers and ship `LICENSES/MPL-2.0.txt`, which this repository now carries.

---

## Revisit triggers

1. M05 shows a default-bodied superset method is exercised in a way static reading missed →
   evaluate Strategy C.
2. Upstream plume changes a declaration RT64 depends on, making the vendored superset stale.
3. The uam license audit returns a term incompatible with GPL-3.0 distribution (would reopen
   the entire renderer choice, not just this ADR).
4. ADR 0001's own revisit triggers fire.
5. T05's full RT64 matrix finds a defect family beyond the three recorded in §Correction.

---

## Acceptance

**Accepted by the project owner on 2026-12-10 (M03-D1).** The decision, context and alternatives
are as proposed; what changed on acceptance day is the evidence around them. ADR 0001's recorded
decision is not rewritten — this document records a changed *implementation assumption* under it.

### Revision record

| # | Correction | Evidence |
|---|---|---|
| 1 | The 886-diagnostic residual was 99.8 % probe configuration; the probe omitted RT64's own `HLSL_CPU`/`FFX_GCC` | `tools/m03/t04/probe_compile.ps1:52` vs `lib/rt64/CMakeLists.txt:296-297`; `rt64_hlsl.h:7`; 886 → 2 |
| 2 | The `select()` patch is **not required**; dropped from T05 | same |
| 3 | RT64's real blockers: SDL2/window (30 units, incl. every `gbi/` file), thread `static_assert`, `char8_t`, `zstd` | 86-unit sweep — 50 clean, 36 failing |
| 4 | uam MPL question resolved: the claim attaches to uam, the text is absent, MPL is GPL-3.0-compatible | `plume_deko3d.h:3-4`; `uam/PATCHES.md:1,9` |
| 5 | `presentWait`/`displayTiming` defaults are at `:1790-1791`, not `:1846-1847` | `plume_render_interface_types.h` |
| 6 | `RenderCommandSemaphore` / `wait()` explained by construction | `plume_deko3d.cpp:3338-3340`; `rt64_present_queue.cpp:397-399,445` |

Correction 1–3 come from a single-reviewer audit. No independent specialist agent ran
(`experimental.subagent_depth` is 1, and the session was itself a subagent). The figures are
reproducible from the recorded commands; that is a weaker substitute for corroboration, and is
not claimed to be one.

**T05 gains one acceptance criterion:** a full RT64 compile matrix under the correct defines,
every residual classified, measured before any patch set is frozen.
