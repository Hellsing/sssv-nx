# Licensing position — sssv-nx

- **Status:** M0-3 record. **Blocking gate for M8.**
- **Date:** 2026-12-10

This document records the license facts as found, the resulting distribution policy, and the permission request that must be filed before any public artifact exists.

---

## 1. Summary

Two findings determine everything else:

1. **`SSSV_Recomp` has no license.** No `LICENSE`, `LICENCE`, or `COPYING` file exists anywhere in the tree at `a4dbfe4`; the only licence file present is `assets/promptfont/LICENSE.txt`, which covers a bundled font. Under default copyright, **no rights are granted** — not to copy, not to modify, not to distribute. A derivative Switch port is therefore undocumented in its legality until the maintainer says otherwise.

2. **GLideN64 is GPL-2.0-only and cannot ship in one binary with the GPL-3.0 runtime.** This is independent of finding 1. DK64Recomp-NX states the same incompatibility in its own `README.md:391`. The existence of that project is not evidence of legal compatibility; it is evidence that an undistributable build was produced.

**Therefore: the source repository may be public under the limited scope in §4 (owner decision D-14), but nothing ships — no binary, no release, no CI artifact — until §5 is answered in writing.**

---

## 2. Component license table

| Component | License | Combined-binary consequence |
|---|---|---|
| `SSSV_Recomp` | **none** | **No permission to copy, modify, or distribute.** Blocks public release entirely |
| `SSSVRecompSyms` | unknown — verify | Symbol names; redistribution terms unconfirmed |
| `RecompFrontend` | unknown - no root licence found | **Binding for the T05b adapter** (`switch/experiments/rt64-frame/src/runtime_adapter.cpp` is adapted from its `rt64_render_context.cpp`). Local experimental use only; public push/release requires an owner/licence decision or a clean-room rewrite |
| `N64ModernRuntime` / `librecomp` / `ultramodern` | **GPL-3.0** (`COPYING`) | Copyleft: derivative must be GPL-3.0, with source offer |
| `N64Recomp` (tool) | MIT | ✅ |
| `RT64` — `Cellenseres` fork `9166076` | MIT (`LICENSE`) | ✅ |
| `plume` + `plume_deko3d` | **MIT** | ✅ Explicitly MIT despite the GPL-3.0 host repo |
| `deko3d` | zlib | ✅ |
| `libnx` | **ISC** (`LICENSE.md`) | ✅ |
| `SDL2` | zlib | ✅ If used |
| Mesa (devkitPro `switch-mesa` 20.1.0) | MIT | ✅ If used |
| `sse2neon` | MIT | ✅ |
| Ares-derived `rsp_vu_impl.hpp` | permissive ISC-like | ✅ |
| **GLideN64** | **GPL-2.0-only** | ❌ **Incompatible with GPL-3.0 in one binary** |
| `reNut` | **no license file** | ❌ Do not reuse any code |
| `RaceWave46-Switch` (DomazinUS) | none | ❌ README only; no renderer source |
| `RaceWave46-Switch` (1weell, `switch-port`) | **GPL-3.0-only** | ⚠️ Source exists; reference only — do not copy into this currently-unlicensed tree |

### 2.1 Why the GPL-2 / GPL-3 conflict is fatal and not a technicality

GPL-2.0-only and GPL-3.0 are mutually incompatible: a single binary containing both has no license under which it can be conveyed. There is no "mere aggregation" defence when GLideN64 is linked into the same executable as the runtime. Making GLideN64 GPL-3.0-compatible would require the consent of every GLideN64 copyright holder, which is not obtainable in practice.

**Consequence:** any Strategy-A build is a private diagnostic artifact. It may exist on your own hardware and must not be distributed in any form — no binary, no release, no CI artifact, no screenshot build.

---

## 3. ROM data — absolute prohibition

Regardless of how the source licensing question resolves:

- The `.nro` **must never contain ROM data, extracted assets, or ROM-derived artifacts.**
- Generated code (`RecompiledFuncs/`, `RecompiledPatches/`, `patches.bin`) is derived from the ROM. Treat it as tainted: it may be built locally from a user-supplied ROM and **must not be committed or distributed**. Upstream already gitignores these paths; keep that.
- The user must supply their own `SILICON VALLEY` US 1.0 ROM (hash `0x912A068AADB0D0C5`) at runtime.
- Diagnostics logs must not embed asset bytes.
- **Withdrawn 2026-12-10 (D-15).** `docs/m02/opcode-histogram.{csv,md}` — aggregate MIPS opcode
  frequencies, 77 rows — were published as "generated from the verified US 1.0 ROM". Aggregate
  counts carrying no code, addresses or assets are very unlikely to form a protectable portion of
  the ROM, but they *are* ROM-derived, and §4 prohibits ROM-derived data in the public tree. The
  files were removed rather than carve an exception into a boundary that is easier to keep
  absolute. The generator `tools/m02/opcode_histogram.py` stays: it is original code and produces
  output that is gitignored.

---

## 4. Distribution position (effective immediately)

| Activity | Status |
|---|---|
| Private local research build | **Permitted** — this is the current scope |
| Private, non-distributed GLideN64 diagnostic build | **Permitted** — never shared |
| Public source repository | **Permitted** (owner decision D-14, 2026-12-10) — limited to original docs, tooling, the Switch stub, and patches against GPL-3.0 runtime code. No `SSSV_Recomp` source, no generated code, no ROM-derived data. Live at `Hellsing/sssv-nx` |
| Public binary / `.nro` release | **PROHIBITED** pending §5 |
| CI artifacts, screenshots of a build, uploaded logs | **PROHIBITED** pending §5 |
| Any redistribution of modified `SSSV_Recomp` source | **PROHIBITED** pending §5 |

This does not block M0–M7. It blocks M8 (binary shipping).

### 4.1 State as found, 2026-12-10

The public repository was discovered already live at `Hellsing/sssv-nx`, `origin/main = 42e8913`,
with `origin` configured and upstream tracking set. The owner chose to keep it public and to
scope the policy rather than remove it. Content audit of `42e8913`:

- No `.z64` in any commit; top level is `docs/`, `rom/README.md`, `switch/`, `tools/`.
- `switch/` and `tools/` are original code written for this project, with one
  recorded exception: the T05b Runtime adapter
  (`switch/experiments/rt64-frame/src/runtime_adapter.cpp`) and its T06
  production-side copy (`switch/game/src/runtime_adapter.{h,cpp}`) are adapted
  from `RecompFrontend`'s `recompui/src/renderer/rt64_render_context.cpp`,
  whose root licence is unrecorded. They are local experimental code; **do not
  push them publicly** until the owner records a licence decision or the
  adapter is rewritten clean-room against the GPL-3.0 Runtime interface and the
  MIT RT64 API.
- Six upstream-derived artifacts, all recorded patches:
  `docs/m03/patches/0001-n64modernruntime-switch-guards.patch` (3,170 B) against
  **`N64ModernRuntime`, GPL-3.0**;
  `docs/m03/patches/0002-n64modernruntime-switch-rdram.patch` against the same
  runtime (Horizon RDRAM allocation and safety guards);
  `docs/m03/patches/0003-n64recomp-switch-weak-functions.patch` against the
  nested **`N64Recomp`, GPL-3.0** header copy;
  `docs/m03/patches/0004-n64modernruntime-switch-save-finalize.patch` against
  the same runtime (Horizon save finalization by rename rotation);
  `docs/m03/patches/0005-n64modernruntime-switch-screen-update-skip.patch`
  against the same runtime (ScreenUpdateAction backlog counters and the opt-in
  reference stale-update skip); and
  `docs/m02/0001-sdl-m-prefetch-clang22.patch` (1,246 B) against **SDL2 2.26.3
  headers, zlib**. All are distributable under their upstream terms; headers
  carry the dated modification notices.
- No releases exist; GitHub detects no licence, which is correct: no licence has been granted for
  the original project material yet.

### 4.2 Notice obligations — closed 2026-12-10

The audit at M03-T04 found that the repo conveyed modified GPL-3.0 and zlib code without the
notices those licences require. Corrected as follows:

| Obligation | Instrument |
|---|---|
| GPL-3.0 §4/§6 — recipients receive the licence text | [`LICENSES/GPL-3.0.txt`](../../LICENSES/GPL-3.0.txt) |
| GPL-3.0 §5(a) — prominent modification notice with date | Headers of `docs/m03/patches/0001-n64modernruntime-switch-guards.patch`, `0002-n64modernruntime-switch-rdram.patch`, `0003-n64recomp-switch-weak-functions.patch`, `0004-n64modernruntime-switch-save-finalize.patch` and `0005-n64modernruntime-switch-screen-update-skip.patch` |
| zlib clause 2 — altered versions plainly marked | Headers of both patch files |
| zlib clause 3 — notice not removed | [`LICENSES/Zlib.txt`](../../LICENSES/Zlib.txt), reproduced verbatim |
| Component-level accuracy | [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) |

`LICENSES/MPL-2.0.txt` and `LICENSES/MIT.txt` are carried ahead of the T05 vendoring; no MPL-2.0
or MIT-licensed third-party source is in the tree today.

### 4.3 Vendoring gate — 2026-12-10

M03-T05 measured the components it would have vendored and **stopped before vendoring any of them**
([`m03/t05/integration-gate.md`](../m03/t05/integration-gate.md)). Two licence facts were corrected
from first-hand reading:

- `plume_deko3d*` **is** MIT, granted at repository level by `sa2-nx/THIRD_PARTY_NOTICES.md:29`. The
  individual `.cpp` files carry no per-file header, so the vendored tree must ship the upstream
  notice rather than rely on the files.
- `uam/LICENSE` **does** contain both the zlib and the Mesa-MIT texts; only the **MPL-2.0** text is
  absent, and this repository already carries it. The earlier "no licence text" wording was true of
  MPL only.

**Open, not blocking:** `uam_api.*`, `generated/` and `tools/` are sa2-nx's own files and sit
ambiguously between `uam/LICENSE` (zlib, "all files not in `mesa-imported/`") and
`sa2-nx/THIRD_PARTY_NOTICES.md:22` (GPL-3.0 for `app/`). Both outcomes are GPL-3.0-compatible and
both licence texts are carried here, so this is a notice-accuracy question to settle before
vendoring, not a distribution risk. See [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) §2.1.

Earlier licence clarification would still reduce the risk of completing a technically successful but
non-distributable port. That remains a recommendation for the owner, **not** authorisation to send
the §5 request.

This is an engineering compliance record, not legal advice.

The prohibition on `SSSV_Recomp` **code** is what keeps this compliant. That boundary must not
erode: do not commit files from `..\SSSV-upstream` other than as GPL-3.0 runtime patches.

---

## 5. Permission request — draft

Send to the `Cellenseres` maintainer of `SSSV_Recomp`. Keep it short, specific, and easy to answer. Do not bundle it with other asks.

> **Subject:** Permission to publish a Nintendo Switch port derived from SSSV_Recomp
>
> Hi — I've been studying `SSSV_Recomp` and would like to build a Nintendo Switch port (`sssv-nx`) that reuses your recompilation output, symbol tables, patches and the `N64ModernRuntime`, driven by an MIT-licensed renderer on deko3d.
>
> I noticed the repository doesn't currently carry a licence file, so I want to ask rather than assume. Specifically:
>
> 1. May I create a **public fork** containing the Switch-specific build files and platform layer?
> 2. May I **distribute compiled binaries** (`.nro`) that link your GPL-3.0 runtime, with full corresponding source published alongside?
> 3. If you'd prefer a specific licence for `SSSV_Recomp` — MIT, GPL-3.0, or something else — which would you choose? I'll comply with whichever, and can send a PR adding the `LICENSE` file if you tell me which one.
> 4. What are the redistribution terms for `SSSVRecompSyms` and `RecompFrontend`? I couldn't find a licence file in either.
>
> To be clear on scope: the port will contain **no ROM data or extracted assets**; users supply their own copy of the game. Patches remain yours; the Switch platform layer, build system and renderer backend would be mine, offered under whatever terms you prefer.
>
> Happy to keep everything private until you reply either way. Thanks for the recompilation work — it's what makes this possible at all.

Record the reply verbatim in this file under §6. A verbal "sure, go ahead" is not sufficient for the binary-distribution question; ask for the licence name.

---

## 6. Permission reply (to be filled in)

```
Date:
From:
Decision:
Licence granted for source:
Licence granted for binaries:
Conditions:
```

---

## 7. Open questions

| # | Question | Blocks |
|---|---|---|
| 1 | Will `Cellenseres` grant redistribution of modified source **and** binaries? | M8 |
| 2 | Which licence, if any, will `SSSV_Recomp` adopt? | M8 |
| 3 | `RecompFrontend` licence - no root licence file found | **Binding for the T05b Runtime adapter**; local only, public push blocked until resolved |
| 4 | `SSSVRecompSyms` redistribution terms | Any distribution |

---

## 8. Audit checklist (CI, M8)

- [ ] No `LICENSE`-less third-party code copied into the tree
- [ ] No GLideN64 source or binary in any distributed artifact
- [ ] `plume_deko3d*` files carry their MIT notice, not the host repo's GPL-3.0
- [ ] Generated code directories gitignored and absent from release archives
- [ ] No ROM data, asset dumps, or `patches.bin` in the release artifact
- [ ] GPL-3.0 corresponding source published alongside any binary
- [x] Third-party notices file present at the repo root (`THIRD_PARTY_NOTICES.md`, 2026-12-10) — ships with any future artifact
- [x] Licence texts present in `LICENSES/` — GPL-3.0, MIT, Zlib, MPL-2.0, ISC
- [x] Patch files carry dated modification notices (GPL-3.0 §5(a), zlib clause 2)

---

## 9. Native source route boundary (2026-12-13)

ADR 0004 / D-73 changes the production foundation. The licensing position
changes as follows; the ROM prohibition in §3 and the distribution position in
§4 are unchanged.

| Component | Licence at pin | How it is used |
|---|---|---|
| `mkst/sssv` `1ed404c` | **CC0-1.0** (`LICENSE.md`) | Game source compiled locally for ARM64. The checkout stays **out-of-tree** and pinned; no game source is committed. The game itself remains copyrighted; CC0 covers the decompilation project's contribution |
| `MintCarasique/libultraship-nx` `90af8e5` | **MIT** | Switch host (Context, Fast3D/deko3d, ControlDeck, audio, config, ImGui). GPL-compatible and distributable with its notice |
| `Hellsing/libultraship-nx` (`switch` fork; upstream base `90af8e5`) | **MIT** (inherited) | Active Switch SDK host fork consumed at the exact pin in `switch/native/pins.cmake`. Same MIT notice; fork commits published on `origin/switch` (Session 57 pin `43bca986`) |
| `Shipwright-NX` `ac8b23a` | no root licence file found | **Reference only.** No code is copied; the staged-init pattern is re-implemented against the libultraship API |
| `BM64Switch` `41ae393` | no root licence at pin | **Reference only** (display-list/framebuffer behaviour) |
| `SSSV-PCPort` `7a4a7d0` | no root licence; fork of `SSSV_Recomp` | **Behaviour reference only**, and only for optional improvements after vanilla gameplay is stable |
| `mkst/sssv` `lib/libultra_rom.a` | MIPS binary from the SDK | **Not linked** on ARM64. Not distributed |
| `mkst/sssv` `src.us/libultra/audio/csplayer.c` | **SGI proprietary** 1995 notice ("may not be disclosed to third parties, copied or duplicated in any form ... without prior written permission") | Compiled as one source file only by the opt-in `SSSVNX_NATIVE_AUDIO=ON` build from the out-of-tree pinned checkout; **not present in this repository and not distributable**. Audio-enabled candidates are local-only until this unit is replaced clean-room or licensed in writing |
| `assets/logo/sssv-nx-{logo.svg,logo.png,icon.jpg}` | Original project artwork generated deterministically by `tools/brand/make_logo.py` | No Nintendo marks, game sprites or extracted artwork; part of the project's own material |

The GPL-3.0 obligations of §4.2 no longer attach to the production executable
(no GPL runtime is linked there). The legacy Recompile target still links the
GPL-3.0 `N64ModernRuntime`; its notices remain in place for as long as it can
be built. `LICENSES/` and `THIRD_PARTY_NOTICES.md` must gain the libultraship
MIT notice before any binary is distributed.

**Native audio source provenance (Session 57 audit).** The opt-in
`SSSVNX_NATIVE_AUDIO=ON` build compiles the original game's
`src.us/core/audiomgr.c` (game source, out-of-tree) together with project
clean-room `audio_al_*.c` code and exactly one SGI-derived unit:
`src.us/libultra/audio/csplayer.c` from the pinned `mkst/sssv` checkout. Its
header retains the 1995 Silicon Graphics proprietary notice (unpublished
proprietary source; no disclosure/copying without prior written permission;
DFARS restricted-rights legend). A symbol/size inspection of the audio-enabled
candidate ELF shows its functions (`alCSPNew`, `__CSPHandleMIDIMsg`,
`__CSPHandleNextSeqEvent`, `__CSPVoiceHandler`, `__CSPRepostEvent`,
`__CSPPostNextSeqEvent`, `__setUsptFromTempo`, `func_801352E8`,
`func_80135518`; object `text=6104`, `bss=12`) are present only in the
audio-enabled build; the audio-disabled fallback ELF contains none of them.
Independently licensed drop-in alternatives for the 2.0I ALCSPlayer were
searched for and not found: the available N64 audio implementations are either
GPL-2.0 (incompatible with the current distribution position), SGI proprietary
source/headers, or a different API (for example libdragon's audio library is
not 2.0I ALCSPlayer-compatible). The project's own clean-room AL runtime
already covers the synth/player/SFX side; replacing this compressed-sequence
player clean-room (or obtaining written SGI permission) is a prerequisite for
any binary distribution of an audio-enabled build. The audio-disabled fallback
does not include the file. Separately, the 256x256 home-menu icon and logo are
original deterministic project artwork (`tools/brand/make_logo.py`; no
Nintendo marks, game sprites or extracted artwork), verified by
`test_brand_assets.py`.

**ROM-derived data.** The 637 generated data segments, extracted textures and
any `.inc.c` output remain local and gitignored. The decomp checkout's own
`assets/` pipeline output is treated the same way.

**Public source scope (D-14) is unchanged:** original docs, tooling, the Switch
platform/compat code and patches against permissively licensed upstreams. No
game source, no ROM-derived data, no binaries.
