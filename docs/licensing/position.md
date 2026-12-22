# Licensing position — sssv-nx

- **Status:** M0-3 record. **Blocking gate for M8.**
- **Date:** 2026-12-10
- **Update 2026-12-20:** §11 records the owner-confirmed clearance for the public `sssv-nx` v1.0.0 native release. **Update 2026-12-21:** §12 records the owner authorization of the same native distribution scope for the `sssv-nx` v1.0.1 release with the maintainer-supplied artwork and presentation changes. **Update 2026-12-22:** §13 records the owner authorization of the same native distribution scope for the `sssv-nx` v1.1.0 release after owner hardware acceptance of the enhanced HD textures/fonts, widescreen, DMA intro, terrain rendering and Mods behavior. Sections 1–10 are preserved as the historical record for the earlier gates and the unpublished Session 60 preview candidate.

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

## 4. Distribution position (effective immediately; historical pre-v1.0.0 policy)

> Historical policy from 2026-12-10. For the owner-confirmed public v1.0.0 native release, see §11.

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

## 5. Permission request — draft (historical, legacy Recompile target)

> This draft concerned the separate legacy Recompile target and was not sent; it is
> inapplicable to the native v1.0.0 artifact (§10.2) and the owner-confirmed clearance (§11).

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
| `mkst/sssv` `2a51ff6` (pin at §9 date; current `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba`, §13) | **CC0-1.0** (`LICENSE.md`) | Game source compiled locally for ARM64. The checkout stays **out-of-tree** and pinned; no game source is committed. The game itself remains copyrighted; CC0 covers the decompilation project's contribution |
| `MintCarasique/libultraship-nx` `90af8e5` | **MIT** | Switch host (Context, Fast3D/deko3d, ControlDeck, audio, config, ImGui). GPL-compatible and distributable with its notice |
| `Hellsing/libultraship-nx` (`switch` fork; upstream base `90af8e5`) | **MIT** (inherited) | Active Switch SDK host fork consumed at the exact pin in `switch/native/pins.cmake`. Same MIT notice; fork commits published on `origin/switch` (Session 57 pin `43bca986`; current `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279`, §13) |
| `Shipwright-NX` `ac8b23a` | no root licence file found | **Reference only.** No code is copied; the staged-init pattern is re-implemented against the libultraship API |
| `BM64Switch` `41ae393` | no root licence at pin | **Reference only** (display-list/framebuffer behaviour) |
| `SSSV-PCPort` `7a4a7d0` | no root licence; fork of `SSSV_Recomp` | **Behaviour reference only**, and only for optional improvements after vanilla gameplay is stable |
| `mkst/sssv` `lib/libultra_rom.a` | MIPS binary from the SDK | **Not linked** on ARM64. Not distributed |
| `mkst/sssv` `src.us/libultra/audio/csplayer.c` | **SGI proprietary** 1995 notice ("may not be disclosed to third parties, copied or duplicated in any form ... without prior written permission") | **Not compiled, staged or copied by any build/test path in this repository (Session 59); not used to author the replacement.** The out-of-tree pinned checkout still physically carries the file (pin unchanged), but CMake excludes the entire pinned `src.us/libultra/audio/` source directory before classification/staging, rejects a staged `csplayer.c` fail-closed, and the POST_BUILD `audit_audio_provenance.py` audit rejects reintroduction via sources/globs/staging/stale objects/archives/map/ELF/NRO. The earlier Session 57 candidates that compiled it are historical local-only evidence and were not redistributed. |
| `switch/native/src/audio_al_csplayer.c`, `audio_al_seq_common.c`, `audio_al_music_bridge.c`, `compat/sssvnx_al_audio.h` | **MIT** (SPDX-License-Identifier: MIT) | Independently authored project clean-room ALCSPlayer/helper/bridge/narrow AL ABI header implemented in Session 59 from public 2.0I API behavior and black-box host/hardware traces; no SGI source, comments, code or ROM data copied. Source is committed; no binary is released |
| `assets/logo/sssv-nx-{logo.svg,logo.png,icon.jpg}` (historical; replaced 2026-12-21 — see §12) | Original procedural project artwork generated deterministically by the former `tools/brand/make_logo.py` | No Nintendo marks, game sprites or extracted artwork; retained here as the dated attribution. The current 2026-12-21 artwork is maintainer-supplied (`sssv-nx-banner.jpg`, `sssv-nx-icon-source.jpg`, and converted `sssv-nx-icon.jpg`; `tools/brand/make_logo.py` now only converts the supplied square source) |

The GPL-3.0 obligations of §4.2 no longer attach to the production executable
(no GPL runtime is linked there). The legacy Recompile target still links the
GPL-3.0 `N64ModernRuntime`; its notices remain in place for as long as it can
be built. `LICENSES/` and `THIRD_PARTY_NOTICES.md` must gain the libultraship
MIT notice before any binary is distributed.

**Native audio source provenance (Session 57 audit; Session 59 clean-room replacement).** The Session 57 record correctly documented that the then-current opt-in audio build compiled the SGI-derived unit `src.us/libultra/audio/csplayer.c` (1995 proprietary notice) and that a clean-room replacement was a prerequisite for binary distribution. **Session 59 removes that unit from every build/test path and replaces it.** The opt-in native audio route now compiles the original game's `src.us/core/audiomgr.c` (out-of-tree CC0-game source), project clean-room runtime `audio_al_*.c`/`audio_mixer.c`/`audio_ai.c`, and the independently authored MIT-licensed `switch/native/src/audio_al_csplayer.c` (with `audio_al_seq_common.c`, `audio_al_music_bridge.c` and `compat/sssvnx_al_audio.h`). The replacement implementation context never received or used proprietary source: behavior was established from the public 2.0I API/ABI, the project's own host harness and black-box probes against prebuilt old binaries/objects (no disassembly). A separate provenance/build audit subagent reported that an initial broad search incidentally matched a few lines of the out-of-tree file; those lines were not used to write, copy, translate, paraphrase or adapt the implementation. No SGI source, comments, tables or algorithms were copied into this repository. The old SGI file remains only in the out-of-tree pinned checkout; the repository CMake glob/source lists/staging guards and `tools/audit_audio_provenance.py` reject it (including via stale objects/archives/map/ELF/NRO). The audio-enabled ELF now contains the project player/bridge symbols (`alCSPNew`, `sssv_al_csp_reset`, `sssv_al_music_bridge_install`, `audio_al_csplayer.c`) and none of the legacy proprietary symbols (`__CSPHandleMIDIMsg`, `__CSPHandleNextSeqEvent`, `__CSPVoiceHandler`, `__CSPRepostEvent`, `__CSPPostNextSeqEvent`, `__setUsptFromTempo`, `func_801352E8`, `func_80135518`). The audio-disabled fallback still uses `al_stubs.c` (fatal `alCSPNew`, zeroed game-visible beat-phase storage) and contains none of the audio player modules.

**Dependency/header boundary (Session 59).** The old shared runtime header `audio_al_internal.h` pulled pinned `ultra64.h`, `PR/libaudio.h`, `seqp.h` and `cseq.h` with SGI notices; the native runtime/tests now use the project-owned narrow `compat/sssvnx_al_audio.h` plus the width-fixed `compat/PR/ultratypes.h`. `tests/audio_al_abi_compare_host_test.c` compiles both headers separately and compares 316 size/offset/constant entries with zero differences. This is a host LP64/target-compiler layout check, not a legal clearance. The audit's repository-artifact scan uses tracked files (or walks the repo while excluding gitignored `out/` and `rom/`); `out/` holds local-only build/probe/evidence artifacts and is not part of the committed tree. **Remaining open scope, not cleared:** game translation units still include the pinned `include/2.0I` SDK headers (`ultra64.h`, `PR/os.h`, `PR/sched.h`, etc.) and the out-of-tree game source/ROM remain subject to the project position; `switch/native/src/audio_task.c` still includes `<ultra64.h>`/`<PR/sched.h>` for the OScTask M_AUDTASK ABI check (reported by the provenance audit as remaining open scope); `audio_game_host_test.c` compiles the staged original `audiomgr.c` against the pinned public headers, and the SFX coverage host tests include the pinned game `src.us/core/pitch.h` table. The public SGI headers and `libultra_rom.a` are still present in the out-of-tree pinned checkout and are not copied into this repository. The anchored SGI source is no longer in any compilation unit, but this does **not** constitute complete NRO legal clearance: distribution remains prohibited pending the §4/§5 gates, review of the remaining SDK/game header boundary, and named-human review.

**Alternative research (Session 59):** no drop-in permissively licensed 2.0I ALCSPlayer was found: libdragon audio is Unlicense but has a different API and no 2.0I ALCSPlayer; TinySoundFont is MIT but implements a SoundFont API, not 2.0I AL; Shipwright/other N64 projects lack a permissive root license or are incompatible; libultraship-nx is MIT but provides the SDL audio bridge only. Independent implementation was therefore the bounded route. The historical original project artwork/icon note is preserved above; current artwork provenance is recorded in §12.

**ROM-derived data.** The 637 generated data segments, extracted textures and
any `.inc.c` output remain local and gitignored. The decomp checkout's own
`assets/` pipeline output is treated the same way.

**Public source scope (D-14) is unchanged:** original docs, tooling, the Switch
platform/compat code and patches against permissively licensed upstreams. No
game source, no ROM-derived data, no binaries.

---

## 10. Native preview v0.1.0-preview.1 distribution assessment (2026-12-20)

> Historical Session 60 assessment. The material rights items below were resolved by the
> owner-confirmed clearance for the public v1.0.0 native release in §11; the unpublished
> `v0.1.0-preview.1` candidate remains unpublished.

This section records the evidence-based distribution assessment for the first
native preview release preparation. It started from the reviewed main snapshot
`abf38a467f29b42db1d9a048d8e3941cd707966e` (including the owner screenshots and
the Session 59 clean-room audio replacement). The recorded source commit for
the final local NRO is
`b5c6a11107b492a83fc7eedde112358d2e0a1e4e` (the notice-completeness correction;
earlier release-preparation commits were `4483486`, `65426d1`, `2ca9175`,
`e0e3058`, and the initial release-evidence docs commit was `f982071`; the
final documentation commit follows). External pins stayed unchanged and clean:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3` and
`Hellsing/libultraship-nx` (`switch`)
`43bca98634e93f7f4ef7eddec4be12f70d74f0a2`.

### 10.1 What the final NRO contains

- Build: `out/native/release-0.1.0-preview.1` (`SSSVNX_NATIVE_AUDIO=ON`,
  `SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_NATIVE_OVERLAY2_LINKED=ON`,
  `SSSVNX_NATIVE_DIAGNOSTIC=OFF`, `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=OFF`,
  `SSSVNX_NATIVE_RELEASE_VERSION=0.1.0-preview.1`,
  `SSSVNX_NATIVE_BUILD_ID=sssv-nx-0.1.0-preview.1`), final stage
  `out/native/staged/release-0.1.0-preview.1`.
- Artifact identity: `sssv-nx.nro` **13,069,579 B**, SHA-256
  `C2824780C878DE78F02CD7CD13379A262C205E9874C8F69A452265692E061185`;
  matching ELF 35,054,584 B
  `D3F882A4DDE77F9F99FF2ACFEE4858D5C4F6DE3F1332DDB018203C78DF717245`;
  map 16,316,436 B
  `5C2FA6E6F63A6E396D148F14D401CF73D7B9942F351817529FC0C2F9AC455646`;
  NACP 16,384 B
  `519112AC34D09BF517E836EDB50E8B2856083D203DF4B459D1D18585A093B370`
  with title `sssv-nx`, author `Hellsing`, display version `0.1.0-preview.1`;
  embedded 256x256 3-component JPEG icon 15,571 B (unchanged
  `assets/logo/sssv-nx-icon.jpg`).
- **Compiled game code:** the link map contains **170 `libsssvnx_game.a`
  members**: 144 non-`sssvnx_` staged game-source objects (including
  `audiomgr.c`, `main_*.c`, `rnc.c` and other pinned `src.us` code objects)
  plus 26 generated `sssvnx_*` runtime/data support objects (pose, independent,
  particle, Dan, standalone, terminal, runtime and glyph data). These are
  compiled from the pinned `mkst/sssv` game source. The build's runtime payload
  audit passed with 28 skeleton sources, 29 generated objects, 192 ROM-payload
  anchors and **0 hits** in NRO/ELF/object data sections; no ROM image,
  extracted asset payload or local asset archive is embedded. The NRO still
  contains compiled game logic, generated asset metadata descriptors/recipes
  (3,479 descriptors / 1,758,742 B capacity) and game literal data from the
  decompilation.
- **Platform/host code:** original `sssv-nx` project source; pinned
  `Hellsing/libultraship-nx` (MIT) and its linked libraries (ImGui, stb_image,
  libzip, nlohmann/json, tinyxml2, spdlog/fmt, prism, ThreadPool templates,
  uam, deko3d, SDL2, zlib, Mesa EGL/GLAPI, libdrm_nouveau, glad, libnx, newlib,
  GCC runtime). The full notice set is recorded in
  [`THIRD_PARTY_NOTICES.txt`](../../THIRD_PARTY_NOTICES.txt) (169,665 B,
  SHA-256 `7E94612B59C0C1E1EB16DA17E0D08EE29D4A2700677F8BA03F0279786311850B`),
  embedded byte-for-byte in the NRO and exposed in `R3 -> About` (paginated),
  including the complete pinned libultraship-nx MIT notice
  ([`LICENSES/libultraship-nx-MIT.txt`](../../LICENSES/libultraship-nx-MIT.txt)),
  the full `COPYING.NEWLIB` text from the newlib-4.6.0.20260123 source release
  (78,388 B, SHA-256
  `F3AFE48E4BC6ED8466A42E9DACB6BE1D8F9CBF5AAC15CB8E474A5CCDE8B40EF6`,
  mirrored at
  [`LICENSES/newlib-COPYING.NEWLIB.txt`](../../LICENSES/newlib-COPYING.NEWLIB.txt))
  and all other shipped-dependency license texts. The generated embedded header
  is in sync (169,897 B; `gen_embedded_notices.py --check`).
- **Audio:** the audio-enabled route compiles the pinned game
  `src.us/core/audiomgr.c`, project `audio_al_*`/`audio_mixer.c`/`audio_ai.c`,
  and the Session 59 clean-room MIT `audio_al_csplayer.c` /
  `audio_al_seq_common.c` / `audio_al_music_bridge.c` /
  `compat/sssvnx_al_audio.h`; the legacy proprietary pinned audio source is
  absent from every phase (`AUDIO_PROVENANCE: PASS issues=0`, link/map/ELF/NRO
  clean-room marker present, no legacy proprietary symbols).
- **Evidence of absences:** `audit_link --phase native` PASS
  (`bytes=16,128,405`), `audit_uam_isolation` PASS (13/0), payload audit PASS
  (`28/29/192/0/0`), `audit_artifact --profile full-native` PASS `errors=0
  mapped=0x1372000 rela=645 relr_entries=1188 relr_targets=39864` with
  `--expect-nacp-version 0.1.0-preview.1`, and `nm -u` empty. No linked archive
  members, objects or symbol attributions from `N64ModernRuntime`, `librecomp`,
  `ultramodern`, `libultra_rom.a`, RT64, plume, the legacy NVK renderer,
  GLideN64, `SSSV_Recomp`, `RecompFrontend`, `SSSVRecompSyms` or the legacy
  proprietary `csplayer` source are present. Those legacy names occur in the
  NRO/ELF only as prose inside the embedded notice text (and SDL2 contributes
  unrelated Vulkan stub strings/symbols, not the legacy NVK renderer).
- **Path cleanliness:** only the NRO is distribution-clean. GCC
  `-ffile-prefix-map` normalization removed local user-profile/build paths; the
  NRO and ELF contain no `C:/Users/`, `C:\\Users\\`, `laris`, `OneDrive`,
  `Dokumente` or `/Users/` strings, and the NRO contains no `C:/devkitPro`
  string (four upstream `/home/davem/...` assert strings from prebuilt
  newlib/SDL2 remain in the NRO; they are toolchain build paths, not an
  owner/user path). The local ELF retains 20 `C:/devkitPro` toolchain paths and
  SDL2 `SDL_Vulkan` symbols/strings; the local linker map retains 425 absolute
  host user paths (`laris`/`OneDrive`/`Dokumente`) and toolchain paths. ELF,
  map and build logs are local evidence only and are excluded from the release
  package.

### 10.2 Historical `SSSV_Recomp` permission question — inapplicable

The §5–§6 permission request concerns the separate legacy Recompile target:
`Cellenseres/SSSV_Recomp` (no license), `RecompFrontend`, `SSSVRecompSyms`,
`N64ModernRuntime`/librecomp/ultramodern (GPL-3.0), the recompiled
`RecompiledFuncs/`/`patches.bin` outputs and the RT64/plume/NVK legacy renderer.
The native link map and artifact audits confirm that no archive members,
objects or symbol attribution from those legacy components are linked into
this native NRO; their names in the embedded notice prose do not constitute
linked code. Those legacy permission/reply requirements are therefore
**inapplicable to this native NRO**, and no legacy code, recompiled output or
binary was published. This does not waive or resolve the native game/header
rights below.

### 10.3 Materially unresolved rights — publication blocked

1. **Compiled original game code.** `mkst/sssv` `LICENSE.md` is CC0-1.0 and
   covers the decompilation project's contribution. It does not grant rights in
   the original game, which was developed by DMA Design and published by
   Take-Two Interactive and remains copyrighted by its rights holders. The
   NRO embeds 170 `libsssvnx_game.a` archive members (144 staged game-source
   objects plus 26 generated support/data objects) derived from that game
   source. No license or permission from the original game rights holders for
   binary redistribution is on file. The project's own position (above) also
   states that "the game itself remains copyrighted; CC0 covers the
   decompilation project's contribution" and that no complete NRO legal
   clearance is claimed. CC0 on the decompilation contributions and MIT on the
   Session 59 replacement audio player therefore do **not** settle rights in the
   whole binary.
2. **Remaining pinned SGI 2.0I header boundary.** Among the pinned `src.us`
   non-data `.c` files, 148 exist and 146 include `<ultra64.h>` (only
   `core/rnc.c` and the excluded pinned `libultra/audio/csplayer.c` do not);
   among the 144 linked non-`sssvnx_` game objects, 143 include it (`rnc.c` is
   the exception). Native source files that directly include pinned 2.0I
   headers are `abi_game_contract.c`, `audio_task.c`, `controller_compat.c`,
   `eeprom_switch.c`, `gu_compat.c`, `libultra_compat.c`,
   `libultra_native_extra.c` and `sssv_native_gfx_task.c`; all except the
   unpulled `abi_game_contract.c` object appear in the final link map, and
   generated staged `sssvnx_*` runtime/data units (for example
   `sssvnx_runtime_data.c`, `sssvnx_dan_data.c` and the pose/independent/
   particle units) also include `<ultra64.h>` or project headers that include
   it. The headers under pinned `include/2.0I` (`ultra64.h`, `PR/os.h`,
   `PR/sched.h`, `PR/gbi.h`, `PR/libaudio.h`, `PR/gu.h`, etc.) carry explicit
   proprietary notices, e.g. `ultra64.h` says the material contains
   "unpublished proprietary information of Silicon Graphics, Inc." and "may
   not be disclosed to third parties or copied or duplicated in any form ...
   without the prior written consent of Silicon Graphics, Inc."; `os.h`,
   `sched.h` and `libaudio.h` state "This is UNPUBLISHED PROPRIETARY SOURCE
   CODE of Silicon Graphics, Inc.; the contents of this file may not be
   disclosed to third parties, copied or duplicated in any form ... without
   the prior written permission of Silicon Graphics, Inc." The headers
   themselves are not committed to this repository, but compiled macro
   expansions, ABI layouts/type definitions and code from those declarations
   are present in the NRO. In particular `switch/native/src/audio_task.c`
   directly includes `<ultra64.h>` and `<PR/sched.h>` and uses `OSScTask`,
   `M_AUDTASK`, `Acmd` and `A_SPNOOP`; its object is linked in the final NRO
   (`native/libsssvnx_libultra_compat.a(audio_task.c.obj)`) and its symbol
   `sssv_native_audio_task_execute` is present at `0x5a920`. The provenance
   audit explicitly records `remaining_open_scope_headers:
   {"switch/native/src/audio_task.c": ["PR/sched.h","ultra64.h"]}`. The
   Session 59 removal of the pinned proprietary ALCSPlayer source cleared one
   component but did not clear this header boundary. No SGI permission or
   clean-room replacement of this remaining boundary is on file.
3. **Additional notice evidence.** The previously missing pinned libultraship
   MIT notice and the complete newlib `COPYING.NEWLIB` text (plus all other
   shipped-dependency license texts) have been supplied in
   `THIRD_PARTY_NOTICES.txt`, `LICENSES/` and the NRO's About screen (see
   §10.1). `THIRD_PARTY_NOTICES.md` historical notices and `LICENSES/` remain in
   the repository. These notice fixes do not cure the rights issues in items
   1–2. No blanket license is assigned to project material or the original
   game.

### 10.4 Decision and required owner/permission decisions

Because items 1–2 are material unresolved rights, the v0.1.0-preview.1 release
was **prepared and verified locally but not published**:

- no Git tag `v0.1.0-preview.1` was created;
- no GitHub release or draft release was created and no binary/zip/notices
  asset was uploaded;
- the public `README.md` remains a truthful source-only introduction with no
  download claims; the release-ready player README and release notes are kept
  local under `out/release-meta/`;
- the local staged package is `out/release-v0.1.0-preview.1/` containing
  `sssv-nx.nro` (13,069,579 B), `sssv-nx-0.1.0-preview.1.zip` (5,928,828 B,
  SHA-256
  `398B646A91FA66FBF3AD6A93DBA8B90B188B941DBDE763D55E59510C82E8E7B7`,
  containing `switch/sssv-game/sssv-nx.nro` byte-identical to the standalone
  NRO), `THIRD_PARTY_NOTICES.txt` (169,665 B) and `SHA256SUMS`; the notes file
  is outside the asset directory at `out/release-meta/release-notes.md`.
- final host checks passed (native Python 274 OK, HIL offline 290 OK,
  self-check 38/38, hygiene PASS, notices sync OK, GUI functional 131/0 x2 and
  layout 4070/0 x2) and final-artifact hardware validation passed in
  `docs/HIL.md` §11.34 (`r3`/`r4`; on-card SHA matched, title state 3, R3 menu
  through ABOUT in `r3`, clean exit/relaunch, audio failures=0/clipped=0,
  no console restart). The earlier `r1`/`r2` runs in §11.33 used the
  pre-notice-fix NRO and are retained as historical evidence only.

**Missing decisions (not invented, no one contacted):**

1. Written license/permission or documented legal clearance from the original
   game rights holders (DMA Design/Take-Two or their successors) for binary
   redistribution of the compiled game code; or an owner-approved clean-room
   replacement of that code.
2. Written SGI permission for the remaining pinned 2.0I header-derived
   definitions/macros/ABI use (especially `audio_task.c`'s direct
   `ultra64.h`/`PR/sched.h` includes), or owner-approved clean-room
   replacement/removal of that header boundary and a corresponding rebuild.
3. The owner's final legal/distribution authorization based on those
   resolutions. Until then the tag, GitHub release, upload and public download
   links stay withheld. This is an engineering compliance record, not legal
   advice.

---

## 11. Owner-confirmed clearance for the public v1.0.0 release (2026-12-20)

On 2026-12-20 the project owner recorded a scoped decision for the public
`sssv-nx` v1.0.0 native release. The owner confirmed that both issues raised
in Session 60 are cleared for this native release:

1. redistribution of the compiled game code (the pinned `mkst/sssv` game
   source and generated support/data objects linked into the native NRO); and
2. the remaining pinned SGI 2.0I header boundary described in §10.3 item 2.

The owner authorized the public v1.0.0 distribution from `Hellsing/sssv-nx`:
the necessary repository and documentation edits, commits, pushes to the
existing origin, the annotated `v1.0.0` tag, and the release with four assets
(`sssv-nx.nro`, `sssv-nx-1.0.0.zip`, `THIRD_PARTY_NOTICES.txt`,
`SHA256SUMS`). This supersedes the earlier source-only and preview-only
instructions for this release. The decision is recorded as owner-confirmed
clearance; it is not a license grant, not legal advice, and no approving
entity or endorsement is named.

Scope limits preserved: the original ROM, extracted game assets, SDK sources,
personal files and the legacy Recompile target remain outside this
authorization and are not published. The prior `v0.1.0-preview.1` candidate
is not published. All third-party notices and license texts in
`THIRD_PARTY_NOTICES.txt` (embedded in the NRO) and `LICENSES/` remain in
force and ship with the release. The repository continues to exclude ROM
data, extracted assets, binaries, ELF/map/logs and build trees from Git. The
historical record in §§1–10 is preserved; §§4–5 and §10 document the earlier
gates and the unpublished Session 60 candidate.

Release verification and artifact identities are recorded in
[`docs/PROGRESS.md`](../PROGRESS.md) and [`docs/RISKS.md`](../RISKS.md) (R88).

**Release outcome (2026-12-20):** the public GitHub release `v1.0.0`
(`sssv-nx v1.0.0 — First Launch`, ID `490447778`) was published as
public draft=false prerelease=false latest=true with the annotated tag peeled
to build commit `95cd8442f8cf3a82330b732656c3b462e9eece7e`, and four uploaded
assets (`sssv-nx.nro` SHA-256
`3EA3FCCB36840A6BC2F05EFCA783927D5830FD44B9ACE86B22C27F83F4A828E3`,
`sssv-nx-1.0.0.zip` SHA-256
`B71504AE9CB2E389119781E2790A95D14C8E164F6DE167F351ACA9A0DBCD65E0`,
`THIRD_PARTY_NOTICES.txt` SHA-256
`1895B0E377315BC9079FBBE5EB58041202162122E001428619F96B0CFED3A1C2`,
`SHA256SUMS` SHA-256
`D1651B155329F231B53B002083F375B71202748064096C5EBAED5946CBFB0EF9`).
The build audits, host checks, bounded non-restarting Switch validation and
anonymous public download/page verification are recorded in
[`docs/PROGRESS.md`](../PROGRESS.md); no ROM, extracted assets, SDK sources,
personal files or legacy target were published. The v1.0.0 tag, release notes,
assets and record are preserved unchanged.

---

## 12. Owner-authorized v1.0.1 patch release (2026-12-21)

On 2026-12-21 the project owner authorized the same native distribution scope
for the `sssv-nx` v1.0.1 patch release from `Hellsing/sssv-nx`, including the
repository documentation and artwork edits, commits, push to the existing
origin, annotated `v1.0.1` tag, and public GitHub release with the same four
asset names/types (`sssv-nx.nro`, `sssv-nx-1.0.1.zip`,
`THIRD_PARTY_NOTICES.txt`, `SHA256SUMS`). This is the same scoped clearance
recorded for v1.0.0 in §11, not a new license grant, not legal advice, and no
independent legal review or approving entity/endorsement is claimed or
implied.

The v1.0.1 scope keeps the existing code, dependency and data boundaries:
original ROM, extracted game assets, SDK sources, personal files and the legacy
Recompile target remain excluded and are not published; `v0.1.0-preview.1`
remains unpublished; `v1.0.0` and its tag, notes, assets and dated records are
preserved intact.

**Artwork provenance (2026-12-21).** The maintainer supplied two project
artwork attachments: a full banner with the title and the dog and sheep, and a
square dog portrait for the Switch application icon. The transport re-encoded
the attachments to JPEG (banner 2000x667, square source 256x256); the received
bytes are preserved under `assets/logo/` as `sssv-nx-banner.jpg` and
`sssv-nx-icon-source.jpg` and the actual art/dimensions were verified manually.
The approved application icon `assets/logo/sssv-nx-icon.jpg` is a 256x256
baseline three-component 4:4:4 sRGB JPEG converted once from the supplied
square source by `tools/brand/make_logo.py`; the NRO build embeds it directly
and tracks it as a link dependency. The former procedural chevron logo assets
were retired. The artwork is project material supplied by the maintainer; no
license is granted to the original game or to sssv-nx project material, and no
blanket license is assigned.

Release verification and artifact identities are recorded in
[`docs/PROGRESS.md`](../PROGRESS.md) and [`docs/RISKS.md`](../RISKS.md).

**Release outcome (2026-12-21):** the public GitHub release `v1.0.1`
(`sssv-nx v1.0.1`, ID `491242792`) was published as public draft=false
prerelease=false latest=true with the annotated tag `v1.0.1`
(`bef61c26a10064d95b56bde32f3d1d0a1f63ae3c`) peeled to build commit
`df21b19a9d7ffaa8aafa4c73efe50cf41f324ea7`, and four uploaded assets
(`sssv-nx.nro` SHA-256
`59A5480816F53501ED792626CC630EA923B764205A1963C02D63B145AEE062BB`,
`sssv-nx-1.0.1.zip` SHA-256
`01D9C5E3E9F4A693AE5BB87E5FEA656D5ED910B738624705D05625A22FA83FE5`,
`THIRD_PARTY_NOTICES.txt` SHA-256
`6341336F1707B99D6C0D7D1014DCE3FA5046FAD4F3EE815970D1A5A827EE60D8`,
`SHA256SUMS` SHA-256
`AFA97349ABF072D6845CA2640D2791512F4252B750B5283463F314F5D71EC640`).
The build audits, host checks, bounded non-restarting Switch validation and
anonymous public download/page verification are recorded in
[`docs/PROGRESS.md`](../PROGRESS.md); no ROM, extracted assets, SDK sources,
personal files or legacy target were published. The v1.0.0 tag, release notes,
assets and record remain preserved unchanged.

---

## 13. Owner-authorized v1.1.0 release (2026-12-22)

On 2026-12-22 the project owner confirmed that the latest development version
had been personally tested on the owner's Nintendo Switch and accepted the
implemented HD textures, HD fonts, widescreen gameplay, DMA intro correction,
terrain rendering improvements and enhanced Mods behavior for release. This is
recorded as owner-provided hardware acceptance.

The owner authorized preparation and public publication of `sssv-nx` v1.1.0 on
`Hellsing/sssv-nx` under the same native binary distribution scope previously
authorized for v1.0.0 and v1.0.1, including release documentation and metadata
updates, dependency attribution and embedded-notice corrections, release
regression tests, local commits, pushing to the existing `origin`, creating and
pushing the annotated `v1.1.0` tag, creating the public GitHub release,
uploading the four approved release assets, marking v1.1.0 as latest stable,
verifying public downloads, and recording the completed release in existing
project documentation.

This is the same scoped clearance recorded for v1.0.0 and v1.0.1 in §11 and §12,
not a new license grant, not legal advice, and no independent legal review or
approving entity/endorsement is claimed or implied. It does not authorize
distribution of ROMs, extracted game assets, HD artwork, converted texture
packs, proprietary SDK source files, personal data, development binaries, the
legacy target, or any additional third-party license grant.

Pins for this release: `mkst/sssv`
`9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` (PR #170, publicly available) and
`Hellsing/libultraship-nx` `switch` at
`7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` (publicly available on
`origin/switch`; upstream base `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`).
All previous public releases, tags, assets and historical records are preserved;
the v1.0.0 and v1.0.1 tags, release notes, assets and records remain unchanged.

**Release outcome (2026-12-22):** the public GitHub release `v1.1.0`
(`sssv-nx v1.1.0 — Widescreen & HD Textures`, ID `493513571`) was published as public
draft=false prerelease=false latest=true with the annotated tag `v1.1.0`
(`d52d1ef7b1d395b4c758c6f5337f7dbaaf598435`) peeled to build commit
`5574a9cab1ac9e45af9e456e19a3460ea4ad443d`, and four uploaded assets (`sssv-nx.nro` SHA-256
`CB2C74809C8F969DCDB3CCCE7841E1C77A32FF8F5E71679D387B6010F46158B2`, 13,194,906 B; `sssv-nx-1.1.0.zip` SHA-256
`F401B76FA8AA47542726519DAAE6554A1778FAC64715E5CCC6EDB5791B534962`, 5,785,811 B; `THIRD_PARTY_NOTICES.txt` SHA-256
`FB19CC531B8C1449A36C64B664D8BF4791578B25A63D3F7016F88523117988BA`, 171,084 B; `SHA256SUMS` SHA-256
`93A4EDF6819D83034F25D66C1BB288D03092765DAB1197428835670EE184846D`, 252 B). The clean release build/audits, host checks,
v1.0.1-to-v1.1.0 upgrade compatibility, bounded non-restarting hardware smoke
and anonymous public download/page verification are recorded in
[`docs/PROGRESS.md`](../PROGRESS.md) Session 68; the v1.0.0 and v1.0.1 tags,
release notes, assets and records remain unchanged. No ROM, extracted assets,
HD artwork or converted texture packs, SDK sources, personal files or legacy
target were published.
