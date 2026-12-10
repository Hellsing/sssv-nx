# ADR 0002 — Plume interface strategy for the Switch renderer

- **Status:** **Proposed** — awaiting the project owner (M03-D1). **Not accepted.**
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
- **uam must be vendored** (T05), which is a larger scope than "run `uam.exe`" and carries an
  unresolved license-notice question (§Provenance).
- **Runtime semantics remain unproven.** Compilation says nothing about frame-in-flight
  resource reuse; that is M05's job.

### Neutral / open

- `RenderCommandSemaphore` is ignored by the deko3d backend, and `RenderSwapChain::wait()` is
  empty. Both are plausibly correct for deko3d's ordered queues, but neither is verified.
- The `select()`/hlslpp collision in `rt64_hlsl.h` is independent of this decision and must be
  patched either way.

---

## Provenance and licensing

MIT (plume, `plume_deko3d`, RT64), zlib (deko3d, uam's own files), MIT (uam `mesa-imported/`).
All compatible with the GPL-3.0 runtime. No GPL-2.0-only code. GLideN64 stays excluded.

**Unresolved:** `plume_deko3d.h`'s header comment claims "SwitchWakerHD's patches MPL-2.0",
while the vendored uam tree documents zlib + MIT and contains no MPL marker. Resolve before
vendoring uam; the shipped notice must be accurate.

---

## Revisit triggers

1. M05 shows a default-bodied superset method is exercised in a way static reading missed →
   evaluate Strategy C.
2. Upstream plume changes a declaration RT64 depends on, making the vendored superset stale.
3. The uam license audit returns a term incompatible with GPL-3.0 distribution (would reopen
   the entire renderer choice, not just this ADR).
4. ADR 0001's own revisit triggers fire.

---

## Acceptance

**This ADR is Proposed.** M03-D1 is owned by the user. Per the project's governance, an
architectural decision is not accepted by an agent, and ADR 0001's recorded decision, context
and alternatives are not rewritten — this document records a changed *implementation
assumption* under that decision, not a replacement of it.
