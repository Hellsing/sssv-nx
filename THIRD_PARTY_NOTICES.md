# Third-party notices — sssv-nx

- **Status:** M0-3 record, created 2026-12-10
- **Applies to:** `https://github.com/Hellsing/sssv-nx` at the commit that adds this file

> **Historical naming note.** The project was formerly named `SSSVRecomp-NX`. Dated
> modification notices and patch bytes below that use that former name are retained
> unchanged as legal/point-in-time records; the current project name is `sssv-nx`.

This repository publishes **original project material**, **five source patches**, and **one
isolated MIT-licensed Vulkan test harness**. It contains no third-party game source tree. Nothing
is copied from `SSSV_Recomp`, and no binary is published.

> **Update 2026-12-22:** this document is the historical notice record. The owner-confirmed public
> `sssv-nx` native releases (v1.0.0, 2026-12-20; v1.0.1, 2026-12-21; v1.1.0, 2026-12-22) are
> authorized in [`docs/licensing/position.md`](docs/licensing/position.md) §11, §12 and §13 and
> ship the current [`THIRD_PARTY_NOTICES.txt`](THIRD_PARTY_NOTICES.txt); see §5 below. The "no
> binary is published" sentence above described the repository when this historical record was
> created (2026-12-10).

License texts are in [`LICENSES/`](LICENSES/).

---

## 1. Third-party material present in this repository

### 1.1 `docs/m03/patches/0001-n64modernruntime-switch-guards.patch`

| Field | Value |
|---|---|
| Upstream | [`N64Recomp/N64ModernRuntime`](https://github.com/N64Recomp/N64ModernRuntime) |
| Pin | `ca568b6ad79b9029d14077f0c3ffa757727c5559` (see [`docs/deps.lock.md`](docs/deps.lock.md) §2) |
| License | **GPL-3.0** — [`LICENSES/GPL-3.0.txt`](LICENSES/GPL-3.0.txt) |
| Copyright | N64ModernRuntime contributors |
| Modified by | SSSVRecomp-NX, **2026-12-10** |
| Change | `__SWITCH__` platform guards in three files, so the runtime compiles for `aarch64-none-elf` |
| Notice | Carried in the patch header, per GPL-3.0 §5(a) |

One hunk modifies `thirdparty/concurrentqueue/lightweightsemaphore.h`, which is **zlib**, not
GPL-3.0:

- Copyright (c) 2015 Jeff Preshing; adapted and extended by Cameron Desrochers.
- The hunk is an altered source version, plainly marked as such in the patch header, per zlib
  clause 2. Text: [`LICENSES/Zlib.txt`](LICENSES/Zlib.txt).

The patch reproduces upstream context lines solely so it can be applied; it conveys no
`SSSV_Recomp` code.

### 1.1a `docs/m03/patches/0002-n64modernruntime-switch-rdram.patch`

| Field | Value |
|---|---|
| Upstream | [`N64Recomp/N64ModernRuntime`](https://github.com/N64Recomp/N64ModernRuntime) |
| Pin | `ca568b6ad79b9029d14077f0c3ffa757727c5559` (see [`docs/deps.lock.md`](docs/deps.lock.md) §2) |
| License | **GPL-3.0** – [`LICENSES/GPL-3.0.txt`](LICENSES/GPL-3.0.txt) |
| Copyright | N64ModernRuntime contributors |
| Modified by | SSSVRecomp-NX, **2026-12-11** |
| Change | Horizon-native RDRAM allocation and `mem_size`, `__SWITCH__` thread hooks, a renderer-initialisation exception path, joinable guards, and a fail-closed stored-ROM load |
| Notice | Carried in the patch header, per GPL-3.0 §5(a) |

### 1.1b `docs/m03/patches/0003-n64recomp-switch-weak-functions.patch`

| Field | Value |
|---|---|
| Upstream | Nested `N64Recomp` tool copy inside N64ModernRuntime, [`N64Recomp/N64Recomp`](https://github.com/N64Recomp/N64Recomp) |
| Pin | `2b6f05688de2abc7d86da5b4a89b84c2c6acbabe` |
| License | **GPL-3.0** – [`LICENSES/GPL-3.0.txt`](LICENSES/GPL-3.0.txt) |
| Copyright | N64Recomp contributors |
| Modified by | SSSVRecomp-NX, **2026-12-11** |
| Change | `RECOMP_FUNC` is weak for GCC on `__SWITCH__` so recompiled patch functions interpose on the base functions; the non-Switch definition is unchanged. Only headers are used; the tool is not built |
| Notice | Carried in the patch header, per GPL-3.0 §5(a) |

### 1.1c `docs/m03/patches/0004-n64modernruntime-switch-save-finalize.patch`

| Field | Value |
|---|---|
| Upstream | [`N64Recomp/N64ModernRuntime`](https://github.com/N64Recomp/N64ModernRuntime) |
| Pin | `ca568b6ad79b9029d14077f0c3ffa757727c5559` (see [`docs/deps.lock.md`](docs/deps.lock.md) §2) |
| License | **GPL-3.0** – [`LICENSES/GPL-3.0.txt`](LICENSES/GPL-3.0.txt) |
| Copyright | N64ModernRuntime contributors |
| Modified by | SSSVRecomp-NX, **2026-12-12** |
| Change | A `__SWITCH__` save/config finalization path that rotates the completed temporary file and the previous primary with Horizon renames instead of `std::filesystem::copy_file` (whose `fchmod` call is ENOSYS in libnx 4.12.0); an optional expected temporary-file size; explicit write/flush/close error propagation; and a saving-thread shutdown drain. The desktop branch and read/backup fallback contract are unchanged |
| Provenance | The rename-rotation pattern was independently established by DK64Recomp-NX, MegaMan64Recomp-NX and BM64Switch; exact revisions and the adopted/rejected parts are recorded in [`docs/m03/t06/persistence.md`](docs/m03/t06/persistence.md) §2. No unrelated Runtime change from those patches is copied |
| Notice | Carried in the patch header, per GPL-3.0 §5(a) |

### 1.1d `switch/native/src/early_boot_diag.c`

| Field | Value |
|---|---|
| Upstream | [`switchbrew/libnx`](https://github.com/switchbrew/libnx) |
| Pin | `v4.12.0` = `7644c9b26099aa2d2145bc72a21ee24190e92085` (see [`docs/deps.lock.md`](docs/deps.lock.md)) |
| License | **ISC** — [`LICENSES/ISC.txt`](LICENSES/ISC.txt) |
| Copyright | Copyright 2017-2018 libnx Authors |
| Modified by | sssv-nx, **2026-12-14** |
| Change | Diagnostic-only strong `__appInit()` observer and `userAppExit()` cleanup adapted from `nx/source/runtime/init.c` in `early_boot_diag.c`, plus the host-testable sequence and failure-result mapping in `early_boot_sequence.c/.h`; preserves libnx service order and failure results, adds an early direct filesystem boot trace before `appletInitialize()`, and balances the extra fs service-guard reference. Compiled only when `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=ON`; the production build continues to use libnx's upstream weak `__appInit()` |
| Notice | Copyright and ISC permission notice reproduced in both file headers; full ISC text in `LICENSES/ISC.txt` |

### 1.2 `docs/m02/0001-sdl-m-prefetch-clang22.patch`

| Field | Value |
|---|---|
| Upstream | SDL 2.26.3 headers, vendored in RT64's `src/contrib/mupen64plus-win32-deps` |
| License | **zlib** — [`LICENSES/Zlib.txt`](LICENSES/Zlib.txt) |
| Copyright | Copyright (C) 1997-2023 Sam Lantinga `<slouken@libsdl.org>` |
| Modified by | SSSVRecomp-NX, **2026-12-10** |
| Change | Guards the `_m_prefetch` workaround to `__clang_major__ < 22` (clang 22 makes it a builtin) |
| Notice | Carried in the patch header, per zlib clause 2 |

### 1.3 `switch/experiments/nvk-smoke/SmokeTest.cpp`

| Field | Value |
|---|---|
| Upstream | [`danfromtico/vulkan-smoke-test-switch`](https://github.com/danfromtico/vulkan-smoke-test-switch) |
| Pin | `a4c8de29cebc972687b0e71d054d631ecb2a82a9` |
| License | **MIT** — exact text at [`LICENSES/MIT-vulkan-smoke-test.txt`](LICENSES/MIT-vulkan-smoke-test.txt) |
| Copyright | Copyright (c) 2026 dantiicu |
| Modified by | SSSVRecomp-NX, **2026-12-10** |
| Change | Added the `sssv_dump_caps()` declaration and call for the V01 device report (`v01_caps.cpp`), and set `VkApplicationInfo.apiVersion` to 1.2 (the RT64/Plume minimum). No other functional change |
| Notice | The complete MIT text and copyright line are reproduced in `LICENSES/MIT-vulkan-smoke-test.txt`; this table records the modification. The file is an isolated feasibility probe, not part of the production build |

`switch/experiments/nvk-smoke/CMakeLists.txt`, `v01_caps.cpp`, `vk_dispatch.h`,
`vk_dispatch.cpp` and `README.md` are original sssv-nx material. No ROM data, game
assets or generated game code is present in that directory.

### 1.4 `switch/experiments/mem-probe/vendor/o1heap/`

| Field | Value |
|---|---|
| Upstream | [`N64Recomp/N64ModernRuntime`](https://github.com/N64Recomp/N64ModernRuntime) |
| Pin | `ca568b6ad79b9029d14077f0c3ffa757727c5559` |
| Path | `thirdparty/o1heap/o1heap/` |
| License | **MIT**, Copyright (c) 2020 Pavel Kirienko — [`LICENSES/MIT.txt`](LICENSES/MIT.txt) |
| Modified by | **No modifications.** Copied verbatim for the isolated memory probe |
| Local identity | `o1heap.c`: upstream/working-copy SHA-256 `3D165D5A…8ED65`, repository blob (LF-normalized) `FE223F15…ED2E8`; `o1heap.h`: upstream/working-copy `6B17FF00…61ACC`, repository blob `1E7C080A…CEBE8`. See `switch/experiments/mem-probe/vendor/o1heap/README.md` |
| Scope | Probe only. The production runtime remains the external pinned dependency and is not vendored |

### 1.5 External NVK driver SDK (not in this repository)

The V01/V02 probe links an external, prebuilt `libvulkan.a`:

| Field | Value |
|---|---|
| Source | `https://github.com/jhuz0/nvk-switch` release `nvk-switch-mesa-25.0.7-r1` |
| Components | Mesa NVK/NIL/NAK (MIT), `PalindromicBreadLoaf/nxvk` Horizon backend (MIT), expat (MIT), packaging scripts (MIT) |
| Published SHA-256 | tarball `4AB244F9…52AF86`; `libvulkan.a` `FF65A74B…737D26` — both verified locally before use |
| In this repo? | **No.** Downloaded to project-local `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1\`, untracked. Only the probe source is published |

The SDK's `NOTICE.md` is the authoritative attribution when the archive is redistributed; this
repository does not redistribute it.

---

### 1.3 T05b RT64 platform patch, corrected decode shader and vendored plume interface

| Field | Value |
|---|---|
| Upstream | RT64 (`Cellenseres` fork) pin `9166076`; plume `51b1ad4`; sa2-nx plume interface `56ecc20d` |
| License | **MIT** — [`switch/thirdparty/plume/LICENSE`](switch/thirdparty/plume/LICENSE) |
| Copyright | Copyright (c) 2024 RT64 Contributors; Copyright (c) 2024 renderbag and contributors |
| Modified by | SSSVRecomp-NX, **2026-12-11** |
| Change | `switch/experiments/rt64-frame/patches/0001-rt64-switch-platform.patch` adds Horizon platform arms (thread names, `VK_NN_vi_surface`, loaderless ICD dispatch, `TRANSFER_SRC` usage, the NVK present-wait capability quirk) plus optional display-list trace guards. `switch/experiments/rt64-frame/shaders/TextureDecodeCS.hlsl` pins the storage image to `rgba8`. |
| Notice | Dated modification headers in the patch and shader; MIT text in the vendored directory |

`switch/thirdparty/plume/plume_render_interface*.h` is the **sa2-nx superset**
interface (`56ecc20d`), not RT64's contrib `51b1ad4` copy. It is present in the
repository for the T05b build only; its MIT licence text ships beside it.

### 1.4 M04 production RT64 patch set

| Field | Value |
|---|---|
| Upstream | RT64 (`Cellenseres` fork) pin `9166076` — MIT |
| Copyright | Copyright (c) 2024 RT64 Contributors |
| Modified by | SSSVRecomp-NX, **2026-12-13** |
| Change | `switch/experiments/rt64-frame/patches-production/0001` is the production-clean Switch platform patch (the probe-free form used by the game build); `0002` is the byte-identical queue-barrier counter patch; `0003` adds read-and-reset nested timing slots and one timestamp query pool; `0004` wraps the pinned `ENABLE_HIGH_RESOLUTION_RENDERER` macro in `#ifndef` with the upstream default unchanged, adds a one-shot pre-thread-start run-time selection of the same code removal, guards the RDRAM present path against an empty storage buffer, and adds measurement-only counters. `0003` and `0004` change no rendering, ordering, synchronization or resource lifetime unless the single-pass candidate is explicitly selected. |
| Notice | Dated modification headers in `0001`, `0003` and `0004`; MIT text is in the pinned RT64 `LICENSE` in the sibling checkout. `patches-production/README.md` records the provenance and staged-tree equivalence. |

## 2. Components linked at build time - not present in this repository

Listed so that the obligations are recorded before vendoring. None of the section 2
components is in the tree today; the pins recorded in this historical table are the
pins at its original date (current pins for the shipping native release are in
[`THIRD_PARTY_NOTICES.txt`](THIRD_PARTY_NOTICES.txt) and
[`docs/licensing/position.md`](docs/licensing/position.md) §13; see also
[`docs/deps.lock.md`](docs/deps.lock.md)).

| Component | Pin | License | Copyright | In this repo? |
|---|---|---|---|---|
| RT64 (`Cellenseres` fork) | `9166076` | MIT | Copyright (c) 2024 RT64 Contributors | No — sibling checkout only |
| `plume` | RT64 contrib `51b1ad4` | MIT | Copyright (c) 2024 renderbag and contributors | No |
| `plume_deko3d`, from `sa2-nx` | `56ecc20d` | **MIT**, despite the host repository being GPL-3.0 | repository-level grant at `sa2-nx/THIRD_PARTY_NOTICES.md:29` (*"its deko3d back end (`plume_deko3d*`) is banjo-nx's, under the same licence"*); the `.cpp` files carry no per-file header | No — **vendoring deferred behind the T05 renderer gate** |
| `deko3d` | devkitPro `0.5.0-1` | zlib | Copyright (C) 2018-2020 fincs | No — devkitPro package |
| `libnx` | `4.12.0-1` | **ISC** | Copyright 2017-2018 libnx Authors | No — devkitPro package |
| `uam` | `sa2-nx` `56ecc20d` | zlib (own files, fincs) + MIT (`mesa-imported/`) + **MPL-2.0** (SwitchWakerHD patches) | `uam/LICENSE` reproduces **both** the zlib and the Mesa-MIT texts; `uam/PATCHES.md:1-9` restates the split. **The MPL-2.0 text is the only one absent** from the uam tree | No — **vendoring deferred behind the T05 renderer gate** |
| SDL2 (`switch-sdl2`) | `2.28.5-4` | zlib | Sam Lantinga and contributors | No — devkitPro portlib package |
| Mesa (`switch-mesa`) | `20.1.0-5` | MIT | Mesa contributors | No — devkitPro portlib package |
| `mkst/sssv` game source | `1ed404c386dba09450502b96b631643e343b09e3` | **CC0-1.0** for the decompilation project's contribution (`LICENSE.md`); the original game remains copyrighted | The game's original authors/rights holders | No — out-of-tree pinned checkout, staged locally at build time |
| `mkst/sssv` `src.us/libultra/audio/csplayer.c` | `1ed404c386dba09450502b96b631643e343b09e3` (path in pinned checkout) | **SGI proprietary** - header: "Copyright 1995, Silicon Graphics, Inc. All Rights Reserved. This is UNPUBLISHED PROPRIETARY SOURCE CODE of Silicon Graphics, Inc.; the contents of this file may not be disclosed to third parties, copied or duplicated in any form, in whole or in part, without the prior written permission of Silicon Graphics, Inc." | Silicon Graphics, Inc. | No - out-of-tree pinned checkout only; **not compiled, staged or copied by any build/test path; not used to author the replacement** (Session 59). CMake excludes the pinned audio source directory and rejects staged `csplayer.c`; POST_BUILD `audit_audio_provenance.py` rejects reintroduction via sources/globs/staging/stale objects/archives/map/ELF/NRO. Retained only in the unchanged out-of-tree pin |

MPL-2.0 is GPL-3.0-compatible through its secondary-license provision (§3.3). The text is
pre-positioned at [`LICENSES/MPL-2.0.txt`](LICENSES/MPL-2.0.txt). **No MPL-2.0 code is in this
repository today.**

**Native-audio provenance note (Session 57 audit; Session 59 clean-room replacement).** Session 57 recorded that the then-current audio candidate compiled the SGI-derived unit `src.us/libultra/audio/csplayer.c`. Session 59 removes it from all build and host-test paths and replaces it with independently authored MIT-licensed project source (SPDX-License-Identifier: MIT): `switch/native/src/audio_al_csplayer.c`, `audio_al_seq_common.c`, `audio_al_music_bridge.c` and the narrow ABI header `switch/native/compat/sssvnx_al_audio.h`. The replacement implementation context did not use proprietary source; behavior was derived from the public 2.0I API/ABI and black-box host/hardware traces (no disassembly). A separate provenance audit subagent disclosed an incidental broad-search match of a few out-of-tree lines, which were not used for the implementation; no SGI source, comments, tables or algorithms were copied into this repository. The pinned `csplayer.c` remains physically only in the out-of-tree pinned checkout at `1ed404c`; it is not a compilation input. CMake glob/source/staging guards and the POST_BUILD provenance audit (`switch/native/tools/audit_audio_provenance.py`) fail closed on reintroduction via globs, staging, stale objects/dependencies, archives, link map or ELF/NRO, and check audio sources/objects for proprietary notices or embedded ROM header data. The old proprietary symbols (`__CSPHandleMIDIMsg`, `__CSPHandleNextSeqEvent`, `__CSPVoiceHandler`, `__CSPRepostEvent`, `__CSPPostNextSeqEvent`, `__setUsptFromTempo`, `func_801352E8`, `func_80135518`) are absent from the new audio-enabled ELF; the fallback remains `al_stubs.c` with fatal `alCSPNew`. **Remaining open scope (not cleared):** the game translation units still include pinned out-of-tree SDK headers (`include/2.0I`, e.g. `ultra64.h`, `PR/os.h`, `PR/sched.h`), `switch/native/src/audio_task.c` still includes `<ultra64.h>`/`<PR/sched.h>` for the OScTask M_AUDTASK ABI check, host game tests compile the staged original `audiomgr.c` against pinned public headers and the SFX tests include pinned game `src.us/core/pitch.h`. No complete NRO legal clearance is claimed; the §4/§5 distribution gates and no-binaries/no-release policy remain binding, and named-human audio/visual review is still pending. **Historical Session 59 note (superseded for the public v1.0.0 native release on 2026-12-20 by owner-confirmed clearance in `docs/licensing/position.md` §11; retained as record).**

### 2.1 Open licence question — resolve before vendoring uam

`uam_api.h`, `uam_api.cpp`, `generated/`, `tools/generate.sh` and `test/` are **sa2-nx's own files**
inside `app/thirdparty/uam`, not upstream devkitPro uam. Two upstream statements overlap for them:

- `uam/LICENSE` covers *"all files not included in `mesa-imported/`"* — zlib;
- `sa2-nx/THIRD_PARTY_NOTICES.md:22` says *"the rest of this repository (`app/`, `tools/`, `docs/`) is
  GPL-3.0"*.

This is an ambiguity of scope, not a licensing conflict: both zlib and GPL-3.0 are compatible with the
GPL-3.0 runtime, and [`LICENSES/Zlib.txt`](LICENSES/Zlib.txt) and `GPL-3.0.txt` are both carried.
The vendored tree must state the correct licence per file group once the question is settled. **No
uam source is in this repository today**, so nothing depends on the answer yet.

---

## 3. Excluded material

| Component | License | Why it is excluded |
|---|---|---|
| `SSSV_Recomp` source | **none present** — no rights granted | No code from it is copied or published; only patches against the GPL-3.0 runtime |
| **GLideN64** | **GPL-2.0-only** | Incompatible with the GPL-3.0 runtime in one binary; never linked, never vendored |
| `reNut` | no license file | Do not reuse any code |

---

## 4. Original project material

The contents of `docs/`, `tools/`, `switch/` and the top-level files, excluding the two patches in
§1, are original work of the sssv-nx project. **No license is granted for them at this
time.** GitHub reporting "no license" is accurate.

Choosing a project-wide license later does not relicense any component in §1 or §2; their terms
stay with their copyright holders.

---

## 5. Native binary notice addendum (updated 2026-12-22)

This section records the native `sssv-nx.nro` notice set for the public
v1.0.0, v1.0.1 and v1.1.0 releases without rewriting the historical records
above. The current native notice pins are `mkst/sssv`
`9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` and `Hellsing/libultraship-nx`
`7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` (see `THIRD_PARTY_NOTICES.txt`).

- [`THIRD_PARTY_NOTICES.txt`](THIRD_PARTY_NOTICES.txt) is the current
  companion notice file for the native NRO. It is embedded in the NRO (available
  through `R3 -> About`, paginated) and generated into
  `switch/native/src/sssv_embedded_notices.h` by
  `switch/native/tools/gen_embedded_notices.py`.
- The complete MIT notice from the pinned `Hellsing/libultraship-nx` LICENSE is
  reproduced in [`LICENSES/libultraship-nx-MIT.txt`](LICENSES/libultraship-nx-MIT.txt)
  and in `THIRD_PARTY_NOTICES.txt`; the Fast3D renderer's MIT notice, libnx ISC,
  deko3d/SDL2/zlib/tinyxml2 zlib, libzip BSD-3-Clause, Mesa/glad/libdrm/
  ImGui/stb/nlohmann_json/spdlog/fmt/prism/ThreadPool MIT, uam zlib+Mesa MIT+
  MPL-2.0 modifications, newlib and GCC Runtime Library Exception texts are
  recorded there with the actual shipped dependency pins.
- **Owner-confirmed clearance for the public v1.0.0 release (2026-12-20).** The
  project owner confirmed that both recorded issues for the native release —
  redistribution of the compiled game code and the remaining pinned SGI 2.0I
  header boundary — are cleared for this native release, and authorized the
  public `sssv-nx` v1.0.0 distribution from `Hellsing/sssv-nx`. This is an
  owner-confirmed clearance record, not a license grant or legal advice; scope
  limits (no ROM, extracted assets, SDK sources, personal files or legacy
  target) remain. The historical record above and the unpublished preview
  candidate are preserved. The native NRO contains compiled game code from
  `mkst/sssv` (CC0 covers the decompilation project's contribution; the
  original game remains copyrighted) and code compiled against pinned
  out-of-tree SGI 2.0I headers, including `switch/native/src/audio_task.c`. The
  historical `SSSV_Recomp` permission question applies to the separate legacy
  Recompile target, not to this native artifact (no `SSSV_Recomp`,
  `RecompFrontend`, `SSSVRecompSyms`, `N64ModernRuntime`, RT64, plume,
  NVK/Vulkan, GLideN64 or MIPS `libultra_rom.a` is linked). See
  [`docs/licensing/position.md`](docs/licensing/position.md) §11.
- **Owner-authorized v1.0.1 release (2026-12-21).** The project owner
  authorized the same native distribution scope for the `sssv-nx` v1.0.1
  release, with updated maintainer-supplied artwork under `assets/logo/` and
  presentation changes, keeping the existing code, dependency and data
  boundaries. The v1.0.0 record is preserved. See
  [`docs/licensing/position.md`](docs/licensing/position.md) §12.
- **Owner-authorized v1.1.0 release (2026-12-22).** After owner-provided
  hardware acceptance of the enhanced HD textures/fonts, widescreen, DMA intro,
  terrain rendering and Mods behavior, the project owner authorized the same
  native distribution scope for the `sssv-nx` v1.1.0 release with the current
  dependency pins above and the same four asset names. The v1.0.0 and v1.0.1
  records are preserved. See [`docs/licensing/position.md`](docs/licensing/position.md) §13.
- No blanket license is assigned to project material; `THIRD_PARTY_NOTICES.txt`
  ships with the v1.0.0, v1.0.1 and v1.1.0 releases and its complete license
  texts are embedded in the NRO.
