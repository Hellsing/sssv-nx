# Dependency lock â€” sssv-nx

- **Status:** M0-2 record
- **Date:** 2026-12-10

Every pin below was resolved by cloning the repository and reading the actual git object, not by trusting a README. Each entry carries a verification command so the table can be re-checked without redoing the investigation.

> **Provenance note.** These values were captured during the M0 research pass. They are recorded, not yet re-verified in this working tree (which is empty). Run Â§6 before treating any line as authoritative.

---

## 1. SSSV_Recomp (the upstream project)

| Item | Value |
|---|---|
| Repository | `https://github.com/Cellenseres/SSSV_Recomp` |
| Pinned commit | `a4dbfe40e205bd804c76db62227e94f6d5858a9b` |
| License | **none present** â€” see [licensing/position.md](licensing/position.md) |
| ROM hash | `0x912A068AADB0D0C5` â€” **XXH3-64** (`xxhsum -H3`) over the normalized, 4-byte-padded `.z64`. Not SHA-256, not CRC64 |
| Byte order | z64 (`80 37 12 40`). The runtime normalizes `.v64`/`.n64`; **N64Recomp does not** |
| Internal name | Runtime constant `SILICON VALLEY`; the verified US 1.0 header at `0x20` reads `Silicon Valley`. The name is checked only when the hash fails (`recomp.cpp:393â€“400`) |
| Game id | `sssv.n64.us.1.0` |
| Save type | `Eep4k` |

---

## 2. Submodule pins (authoritative â€” from `git ls-tree HEAD:lib`)

| Path | Pinned commit | `.gitmodules` URL | URL correct? |
|---|---|---|---|
| `lib/N64ModernRuntime` | `ca568b6ad79b9029d14077f0c3ffa757727c5559` | `N64Recomp/N64ModernRuntime` (branch `main`) | âœ… |
| `lib/RecompFrontend` | `b3b7ebb4ec1a8a763c0191486f1b3329f9499a48` | `N64Recomp/RecompFrontend` | âœ… |
| `lib/rt64` | `9166076c81de25c45b6f87eda32c83a4e627d0b2` | `rt64/rt64` | âš ï¸ **wrong repo** â€” Â§3 |
| `SSSVRecompSyms` | `4334fb5bf4e3f1d7ce40cbd0e94f7753c2b9fc93` | `Cellenseres/SSSVRecompSyms.git` (branch `main`) | âœ… |
| `lib/CellenseresSDK` | in-tree, not a gitlink | â€” | âœ… |

`lib/CellenseresSDK` is a launcher-only library (3D launcher, cgltf, launcher music, ~2,233 LOC). It is **not needed** by the Switch port.

### 2.1 Local patches applied to the pinned runtime

The pins above are unchanged. The Switch build compiles the pinned
`N64ModernRuntime` checkout with five recorded project patches (the sibling
checkout is the build source; the patches are the authoritative diff):

| Patch | SHA-256 | Scope |
|---|---|---|
| `docs/m03/patches/0001-n64modernruntime-switch-guards.patch` | `0D573EDB842E170AED99A13035240932B4CA53811DEF7AECF372D0AD155FEC72` | `WindowHandle`, POSIX semaphore branch, `_Exit` |
| `docs/m03/patches/0002-n64modernruntime-switch-rdram.patch` | `39EBEB1CE84FFFF31A10352C68BA30B3FC0BE53C1F1159FE4BA56FAEC032A825` | Horizon RDRAM allocation, `mem_size` (64 MiB under `__SWITCH__`), thread hooks, renderer-failure join guards |
| `docs/m03/patches/0003-n64recomp-switch-weak-functions.patch` | `386F094D90B547D0CAC2DDD0F03EAFCE30FCA2B7F06B0ADABB2D14551D4C76E6` | `RECOMP_FUNC` weak on `__SWITCH__` so recompiled patch functions can interpose on the base functions (applies inside the nested `N64Recomp` tool copy; its headers are used, the tool is not built) |
| `docs/m03/patches/0004-n64modernruntime-switch-save-finalize.patch` | `4BAAA03980C48D119B7B99F25CC10EE26C5073969AD7018FD3F90E65D040BE6F` | `__SWITCH__` save/config finalization by rename rotation (`copy_file` `EEXIST` from libnx zero `st_dev`/`st_ino`; `fchmod` `ENOSYS` second), expected temp/primary size, last-valid-backup preservation, short-read fallback, write/flush/close propagation, saving-thread shutdown drain; desktop branch unchanged. See [`m03/t06/persistence.md`](m03/t06/persistence.md) |
| `docs/m03/patches/0006-n64modernruntime-switch-transition-trace.patch` | `E1FE0DF2238801D1A61B689750BF0D5925596F663F572FD363F25C13ECBCD5FA` | Bounded, in-memory, I/O-free read-only trace of message queues, SI round trip, graphics task boundaries, overlay PI DMA and raw guest state. Inert unless the application calls `sssvnx_trace_arm`; default off (`--trace-transition=on`). Applied after `0001`/`0002`/`0004`/`0005`; that combination reproduces the checkout byte-for-byte. See [`m04/transition-trace.md`](m04/transition-trace.md) |
| `docs/m03/patches/0005-n64modernruntime-switch-screen-update-skip.patch` | `893B18A5E29EDE6F41FE64C113C213438E30089285C9DCA06BD15E4A44C14CBC` | `ScreenUpdateAction` backlog counters plus the reference stale-update skip (MegaMan64Recomp-NX `3970135` behavior); **skip default off**, `--perf-screen-skip=on` is the A/B candidate. No `SpTaskAction`, VI/AI message or SP/DP completion is skipped. See [`m04/performance.md`](m04/performance.md) |

RT64 staging for the game build uses the pinned `9166076` plus the
**production** patch set in `switch/experiments/rt64-frame/patches-production/`:
`0001-rt64-switch-platform.patch`
(`c640ba59b97e8bb022bd8cfc83b62a564b50b5415ecc3d0b95ee236e2f78b8b5`),
`0002-rt64-switch-queue-wait-counters.patch`
(`e66d9e837c1cbdab7306b2377162bb4f20fd391b3c7c7ed70a3b3f4d382d8901`) and
`0003-rt64-nested-timing.patch`
(`11187d8342c2f2a90d4191cf38e21aefee7b84ae72957439b31b34cc7e1dae3f`) and
`0004-rt64-single-pass-candidate.patch`
(`37DAB9899D2F682DCCB9E9E9CDB0175A1ACF8AF60C1A9F2649636602C67B6675`), applied
by `tools/m03/t05b/stage_rt64.py`. The current experiment tree is
`out/rt64-frame-sp/src`. **Correction (2026-12-13):** that tree's
`.sssvnx-stage.json` (and the frozen copy in
`out/frozen/m04-sp-20261213/host/rt64-stage.json`) records
`0004 = e7ec9f3e…`, which is stale. Re-staging the pin with the four tracked
patches reproduces the tree byte-for-byte, and both the tracked and frozen
`0004` files hash `37DAB989…`, so the effective code identity of artifact
`C07DF972…` is the `37DAB989` patch. The earlier tested trees remain frozen
evidence:
`out/rt64-frame-dl1/src` (artifact `563E9D6D...`, patches 0001-0003) and
`out/rt64-frame-perf/src` (artifact `A7F2568D...`, patches 0001+0002).
`patches-production/README.md` records the tree-level equivalence of the
reconstructed 0001 to that frozen build.

`switch/experiments/rt64-frame/patches/` is the **historical T05b/T05c probe
set** (it injects `t05b_probe.h` calls under `__SWITCH__`). It is retained for
the probe targets but is **not composable for the game build**: its 0001
removes the context required by 0002. Do not use it as the production staging
input.

Patch 0002 only adds `steady_clock` accumulators around the two existing barrier
spin loops and two `extern "C"` exchange functions; it changes no ordering or
synchronization. Patch 0003 adds read-and-reset nested timing slots and one
timestamp query pool; it changes no rendering, ordering, synchronization or
resource lifetime. Patch 0004 wraps the pinned
`ENABLE_HIGH_RESOLUTION_RENDERER` macro in `#ifndef` (upstream default `1`
unchanged), adds a one-shot run-time selection that is only accepted before the
workload/present threads start, guards the RDRAM present path against an empty
storage buffer, and adds measurement-only counters for the secondary scene
render, idle submissions, presents and raster shader selection. It changes no
rendering unless the candidate is explicitly selected. See
[`m04/performance-dl1.md`](m04/performance-dl1.md) and
[`m04/single-pass.md`](m04/single-pass.md).

`0002` is required for T06; `0004` is required for T06 persistence (save
finalization). `0005` is a measured-candidate correction only: it must not be
enabled in production until the `[perf]` pending counter shows a real backlog
on hardware. See
[`m03/t06/rdram-allocation.md`](m03/t06/rdram-allocation.md) and
[`m03/t06/persistence.md`](m03/t06/persistence.md). The desktop
behaviour is unchanged: every new branch is either `__SWITCH__`-only or a
`joinable()` guard that is true on desktop.

---

## 3. The RT64 fork â€” the pin that does not exist upstream

`lib/rt64` is pinned to `9166076`, which is **HEAD of `Cellenseres/rt64`**, despite `.gitmodules` naming `rt64/rt64`.

Verified relationship:

```
merge-base(9166076, rt64/rt64 main) = 6dc3d4d9
pinned fork is 5 commits AHEAD of that base:
  9166076  Add RGBA32 upload support to texture cache
  c1edd13  Add rt64_gbi_s2d.cpp to CMake sources
  810f49f  Clean up Sprite2D and S2DEX rendering
  e792fcb  Add full-replacement sprite hashing
  7624780  add S2DEX sprite/object support and fix prim depth normalization

upstream rt64/rt64 main is 24 commits ahead of the base in total
```

`git merge-base --is-ancestor 9166076 d9817c68` exits **1** â€” the pinned commit is *not* on upstream `main`. Upstream `d9817c68` carries its own, **different** `src/gbi/rt64_gbi_s2dex.cpp` + `rt64_gbi_s2dex2.cpp`.

**Consequence:** fetching `9166076` from `rt64/rt64` currently succeeds only because GitHub shares objects across the fork network. That is an accident of hosting, not a guarantee. The lock must point at `Cellenseres/rt64`.

**Action (M02, D-9):** use a **local URL override** in the disposable sibling checkout â€” do not edit `.gitmodules`:

```bash
git -C SSSV-upstream submodule init
git -C SSSV-upstream config submodule.lib/rt64.url https://github.com/Cellenseres/rt64
git -C SSSV-upstream submodule update --init --recursive
```

This keeps the upstream tree clean and ADR 0001's "upstream tree untouched" literally true.
The governance repo is not modified. Do not send this upstream without discussing intent first.

---

## 4. Tools and toolchains

| Component | Pin | License | Notes |
|---|---|---|---|
| `N64Recomp` (tool) | `81213c1831fab2521a6a5459c67b63437d67e253` | MIT | Built from a **dedicated clone** at `C:\tools\sssv-m02\n64recomp`; submodules ELFIO `ad8b641f`, fmt `407c905e`, rabbitizer `e0d80030`, sljit `f6326087`, tomlplusplus `1f7884e5` |
| `N64ModernRuntime` nested tool copy | `2b6f0568` | GPL-3.0 | A gitlink **inside** `N64ModernRuntime` (`lib/N64ModernRuntime/N64Recomp`), not a submodule of the N64Recomp tool. **Do not build it** |
| MIPS patch compiler | libdragon prebuilt `gcc-toolchain-mips64-win64.zip` | â€” | **Not** devkitPro. 103,193,777 bytes; SHA-256 `bd201c35afee4aceb9d2a80c6dc9d25eb2a4d426b1b26ef38e33881641b4d1d0`. No MSYS2 needed on Windows. Flags in `patches/Makefile` |
| Switch toolchain | devkitA64 `r30-1` â€” GCC `16.1.0-1`, binutils `2.46.0-1`, newlib `4.6.0.20260123-4`, rules `1.1.1-1` | GPL-3.0 (GCC runtime exception) | Installed 2026-12-10 at `C:\devkitPro`. Windows-level `DEVKITPRO=/opt/devkitpro` (MSYS path) |
| `libnx` | `4.12.0-1` | ISC | Installed 2026-12-10 via `switch-dev`. Upstream `LICENSE.md` is the ISC text (corrected 2026-12-10; this row said MIT) |
| `switch-tools` | `1.13.1-1` | â€” | `elf2nro`, `nxlink`, `nacptool`; `nx_create_nro` no longer exists |
| `switch-sdl2` | `2.28.5` | zlib | Only needed if a Strategy-A fallback is built â€” **not installed** |
| `switch-mesa` | `20.1.0` | MIT | Only needed if a Strategy-A fallback is built â€” **not installed** |
| `deko3d` | `0.5.0-1` | zlib | Required for Strategy B. Installed 2026-12-10 as a `switch-dev` group member, ahead of M03 |
| `uam` | `1.1.0-2` | â€” | Shader compiler; `switch-dev` group member, installed 2026-12-10 |
| `switch-cmake` / `devkita64-cmake` | `1.5.2-1` / `1.1.3-1` | â€” | CMake toolchain files only; no Windows CMake installed |
| `make` (MSYS2) | `4.4.1-3` | GPL-3.0 | GNU Make inside `C:\devkitPro\msys2\usr\bin`; **not** on the global PATH |
| `msys2-runtime` | `3.6.12-1` | â€” | Bundled MSYS2, updated 2026-12-10 |
| CMake | â‰¥ **3.20** (upstream and N64Recomp `cmake_minimum_required`) | â€” | VS **18** BuildTools bundles `4.3.1-msvc1` at `â€¦\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`; not on PATH. MSYS2 also carries `4.5.1-1` |
| Ninja | current stable | â€” | VS 18 BuildTools bundles `1.13.2` at `â€¦\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe`; not on PATH |
| `clang-cl` | VS 18 component | â€” | Upstream Windows CI's compiler. **Absent at M02 opening**; install approved 2026-12-10 |

`SDL2_VERSION` default in CI is `2.30.3` for the *desktop* build. That is a different number from the devkitPro `switch-sdl2` 2.28.5 and should not be mixed up.

Switch package versions above were recorded 2026-12-10 from `pacman -Q` inside `C:\devkitPro\msys2`; the full archive is `out/dkp-packages.txt` (173 packages). The installer version 3.0.3 is unrelated to package versions. Re-confirmed at M01-T07: `pacman -Q | sort` is identical to that archive and `pacman -Qu` = 0.

---

## 5. Reference repositories â€” usable vs. not

| Repository | Resolved commit | License | Verdict |
|---|---|---|---|
| `Cellenseres/SSSV_Recomp` | `a4dbfe4` | **none** | Private investigation only |
| `mkst/sssv` | `e02cd903909083ad03d18253f7c7c4b37f4b7e4d` (`master`, 2026-12-11) | **CC0-1.0** | Reference only (matching decompilation; US 1.0 symbols/struct offsets). No decomp code is copied into the artifact |
| `Cellenseres/rt64` | `9166076` | MIT | âœ… Use this pin |
| `rt64/rt64` | `d9817c68` | MIT | âš ï¸ Different S2DEX â€” do not substitute |
| `N64Recomp/N64ModernRuntime` | `ca568b6` | GPL-3.0 | âœ… Copyleft |
| `N64Recomp/N64Recomp` | CI pin `81213c18` | MIT | âœ… |
| `gonetz/GLideN64` | `a04081ad` | **GPL-2.0-only** | âŒ Conflicts with GPL-3.0 |
| `Trinalord777/DK64Recomp-NX` | `c8d12fe2` (`nx`) | GPL-3.0 | âš ï¸ Patterns yes, code is copyleft |
| `adumah/MegaMan64Recomp-NX` | `3970135e` | GPL-3.0 | âš ï¸ Same |
| `DomazinUS/RaceWave46-Switch` | `81ff926f` | none | âŒ **README only, no source** |
| `1weell/RaceWave46-Switch` | `d55ef4b9691529d694fe7357a4e8508e1b4e204e` (branch `switch-port`) | repo `LICENSE`/`COPYING` present; not copied | âœ… **Behavior reference only.** The empty `send_dummy_workload` behavior was adopted with a source pointer; no RaceWave code or binary is copied or linked |
| `paulodiasred/BM64Switch` | `41ae3937a72963cc666fb9661bf82d9d7efe88a6` | no root licence file at this pin; lineage not established | **Behavior reference only** for M04 native input (Runtime callback integration, host controller state, button/axis patterns). No BM64 code, SDL2 or frontend is copied/linked |
| `Kenix3/libultraship` | not pinned | MIT (LICENSE read 2026-12-12) | **Deferred** renderer/host-component reference; not a dependency |
| `HarbourMasters/libultraship-switch` | not pinned | not audited | **Deferred** Switch host reference; not a dependency |
| `PalindromicBreadLoaf/libultraship-switch` | not pinned | not audited | **Deferred** Switch host reference; not a dependency |
| `MintCarasique/libultraship-nx` | not pinned | not audited | **Deferred** Fast3D/deko3d reference; not a dependency |
| `MintCarasique/Shipwright-NX` | not pinned | not audited | **Deferred** build/reference only; not a dependency |
| `devkitPro/pacman-packages` | â€” | MIT / zlib | âœ… Package source of truth |
| `ChanseyIsTheBest/sa2-nx` | `56ecc20d` | GPL-3.0 repo, **MIT** for `plume_deko3d*` | âœ… The deko3d enabler |
| `masterspike52/reNut` | `fd58b995` | **no license file** | âŒ Do not reuse |

### 5.1 The `plume_deko3d` source of truth

`sa2-nx/app/thirdparty/plume/`:

```
plume_deko3d.h
plume_deko3d.cpp
plume_deko3d_commands.cpp
plume_deko3d_region.h
```

Header credit: *"plume deko3d back end (banjo-nx, 2026-10-17) â€¦ MIT, as plume. deko3d is zlib (fincs, devkitPro); the shaders are compiled by uam."* `sa2-nx/THIRD_PARTY_NOTICES.md` confirms the MIT grant for `plume_deko3d*`. Tag these files explicitly when vendoring; do not inherit the repository's GPL-3.0 label wholesale.

---

## 6. Verification recipe

Run from a clean directory. Every check is read-only.

```bash
# 1. Upstream project and submodule gitlinks
git clone https://github.com/Cellenseres/SSSV_Recomp.git
cd SSSV_Recomp
git rev-parse HEAD                      # expect a4dbfe40e205bd804c76db62227e94f6d5858a9b
git ls-tree HEAD lib/                   # expect the four gitlinks in Â§2
git ls-tree HEAD SSSVRecompSyms

# 2. License state (expect the promptfont licence only)
git ls-files | grep -iE '(^|/)(license|licence|copying)' || echo "NO ROOT LICENSE"

# 3. Fork divergence
git clone https://github.com/Cellenseres/rt64.git ../rt64-fork
git -C ../rt64-fork rev-parse 9166076c81de25c45b6f87eda32c83a4e627d0b2
git -C ../rt64-fork log --oneline 6dc3d4d9..9166076   # expect the 5 commits above

git clone https://github.com/rt64/rt64.git ../rt64-upstream
git -C ../rt64-upstream merge-base --is-ancestor 9166076c81de25c45b6f87eda32c83a4e627d0b2 origin/main
echo "exit=$?"                          # expect exit=1 (NOT an ancestor)

# 4. Claims that should come back empty
git clone https://github.com/DomazinUS/RaceWave46-Switch.git ../racewave
git -C ../racewave ls-files             # expect exactly: README.md

# 5. RECOMP_FUNC_WEAK absence at the runtime pin
git clone https://github.com/N64Recomp/N64ModernRuntime.git ../runtime
git -C ../runtime checkout ca568b6ad79b9029d14077f0c3ffa757727c5559
git -C ../runtime grep -n RECOMP_FUNC_WEAK || echo "ABSENT (expected)"
```

If any check disagrees with this document, **the document is wrong** â€” correct it before building on it.

### 6.1 Verification record â€” 2026-12-10

Executed against fresh clones under `%TEMP%\sssv-research`. Every claim in Â§2â€“Â§5 above was independently re-checked.

| # | Check | Result |
|---|---|---|
| 1 | `git rev-parse HEAD` upstream | âœ… `a4dbfe40e205bd804c76db62227e94f6d5858a9b` |
| 2 | `git ls-tree HEAD lib/` | âœ… all four gitlinks match Â§2 digit-for-digit |
| 3 | `.gitmodules` `lib/rt64` URL | âœ… reads `rt64/rt64` â€” **wrong**, as Â§3 states |
| 4 | `merge-base --is-ancestor 9166076 origin/main` | âœ… exit 1 â€” **not** an ancestor |
| 5 | Root license present? | âœ… none; only `assets/promptfont/LICENSE.txt` |
| 6 | `RECOMP_FUNC_WEAK` at `ca568b6` | âœ… absent (`git grep` exit 1) |
| 7 | `patches/Makefile` flags | âœ… confirmed verbatim, incl. `-DRT64_EXTENDED_OPCODE=0x64` |
| 8 | `BUILDING.md` exists? | âœ… absent, while `README.md` links it |
| 9 | `patches/sssv_rt64_tagging.h` gates every `gEX*` | âœ… confirmed |

**Ephemerality warning:** the clones live in `%TEMP%` and will be cleared. This record is a snapshot, not a permanent artifact. Re-run Â§6 before relying on any pin after a machine reset or disk cleanup. The recipe is cheap â€” read-only clones, no build.

**Conclusion:** Â§2â€“Â§5 are accurate as of this date, with the Â§4 tool-state corrections applied at M02.

### 6.2 ROM verification â€” 2026-12-10

```powershell
& 'C:\tools\sssv-m02\xxhsum\xxhsum.exe' -H3 'rom\SpaceStation Silicon Valley (USA).z64'
```

```text
\XXH3_912a068aadb0d0c5  ...\rom\SpaceStation Silicon Valley (USA).z64
exit=0
```

Magic `80 37 12 40`; 8,388,608 bytes; `% 4 = 0`. The runtime re-checks the same hash via
`select_rom` (`librecomp/src/recomp.cpp:360â€“411`). N64Recomp performs **no** normalization, so
codegen must consume this `.z64` directly.

---

## 7. Known-missing files in upstream (do not treat as local breakage)

| Referenced by | Missing | Effect |
|---|---|---|
| `README.md` | `BUILDING.md` | Official build docs absent; CI YAML is the only source of truth |
| `CMakeLists.txt` | `tools/verify_sssv_hook_callsites.py`, `tools/analyze_sssv_hook_clusters.py` | Those targets are dead |
| `sssv.us.yaml` | `symbol_addrs.us.txt`, `src.us`, `tools/splat_ext` | Vestigial splat config (4,468 lines). The build uses `sssv.us.toml` |

---

## 8. Open items

- [ ] Re-run Â§6 and sign off
- [ ] Repoint `.gitmodules` `lib/rt64` to `Cellenseres/rt64` (our fork only)
- [ ] Confirm `RecompFrontend` license state â€” no root license file was found
- [ ] Confirm `SSSVRecompSyms` redistribution terms
- [x] Exact devkitPro package set recorded from `pacman -Q` at M01-T03 (`out/dkp-packages.txt`, 173 packages)

---

## 9. NVK driver dependencies (M03-T05)

### 9.1 Option P â€” prebuilt bring-up probe (acquired, verified, untracked)

| Item | Value |
|---|---|
| Repository | `https://github.com/jhuz0/nvk-switch` |
| Release | `nvk-switch-mesa-25.0.7-r1` |
| Asset | `nvk-switch-25.0.7.tar.xz`, 3,091,612 B |
| Published and measured SHA-256 | `4AB244F982DC078AAFF8C58640D7CF8A0F3AB43BBF2DAADFD00C02FBF352AF86` â€” **match** |
| `lib/libvulkan.a` | 27,235,516 B; `FF65A74B46FE749F6BE73EAC3C8968D70E312C7646F815F26B69F4AA35737D26` â€” **match** |
| Headers | Vulkan 1.3 `VK_HEADER_VERSION 305`; `include/vulkan` complete except the packaging gap below |
| Local location | `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1\` (untracked) |
| Licence | MIT packaging + Mesa MIT + nxvk MIT + expat MIT; `NOTICE.md` is authoritative |
| Role | **Probe only.** Not a production dependency |
| Verification | `Get-FileHash â€¦ -Algorithm SHA256` on the tarball and `lib/libvulkan.a`; both were run on 2026-12-11 and matched |

**Packaging gap (verified):** the tarball omits `include/vk_video/`, while its own
`vulkan_core.h` includes `vk_video/vulkan_video_codec_h264std.h` unconditionally. A version-matched
overlay is staged at `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1-compat\include\vk_video\`, copied from
the pinned `nxvk` 25.0.7 source tree `96e6e7bb05bdd9ca2fb6055b730e7ce36ed3e03d`. The tarball's
`vulkan_core.h` and that tree's copy are line-for-line identical (21,298 lines; SHA-256 differs
only because of line endings). No new dependency was acquired.

### 9.2 Option A â€” production-candidate source build (pinned, not built)

| Item | Value |
|---|---|
| Repository | `https://github.com/danfromtico/mesa-switch` |
| Commit | `4a04094393d9e0521cf30c377086e339767c3a0f` (Mesa 26.3.1) |
| Licence | MIT |
| Local source checkout | `C:\tools\sssv-m03\nvk-research\mesa-switch-4a04094\` (untracked) |
| Build status | **BLOCKED ON APPROVAL** â€” exact prerequisites in [`m03/t05/option-a-requirements.md`](m03/t05/option-a-requirements.md) |
| Role | Production candidate, conditional on V01-V05 |

The commit is a full 40-character hash; the repository publishes no tags or release assets. The
local checkout is shallow (`--depth 1`) and is identified by `git rev-parse HEAD`.

---

## 10. Native source route (M04A, 2026-12-13)

ADR 0004 / D-73 makes the native source route the production path. Every pin
below is verified by `switch/native/pins.cmake` at configure time
(`git rev-parse HEAD` must equal the pin, otherwise configure fails). The
checkouts are **out-of-tree** and never committed.

### 10.1 Production pins

| Item | Value |
|---|---|
| Game source | `mkst/sssv` `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` (`master`, PR #170 "Migrate more animal data"), CC0-1.0 (`LICENSE.md`); previously `2a51ff684623632a15e9282d8e977eb4584fee41` (PR #169) |
| Previous behaviour reference | `mkst/sssv` `e02cd903909083ad03d18253f7c7c4b37f4b7e4d` (two commits behind: `e02cd90 Fixup GCC build`, `1ed404c Fix 3x hardcoded gsDPLoadTextureBlock addresses`) |
| Switch host (libultraship-nx library fork) | `Hellsing/libultraship-nx` `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` (branch `switch`, Session 67 commits, 2026-12-22; published on `origin/switch`), MIT (`LICENSE`); forked from `MintCarasique/libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` |
| Build/startup reference | `MintCarasique/Shipwright-NX` `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`; no root licence file found at the pin - reference only, no code copied |
| Display-list/framebuffer reference | `paulodiasred/BM64Switch` `41ae3937a72963cc666fb9661bf82d9d7efe88a6`; no root licence at the pin - reference only |
| Behaviour reference (optional improvements only) | `ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort` `7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`; no root licence at the pin; it is a fork of `SSSV_Recomp` (recompilation), **not** a source port |
| Local checkouts | `C:\Users\laris\OneDrive\Dokumente\sssv-native\{sssv,libultraship-nx-fork,libultraship-nx,shipwright,pcport}` (untracked). SDK fork checkout: origin `Hellsing/libultraship-nx`, upstream `MintCarasique/libultraship-nx`, branch `switch`, clean at the pin. `libultraship-nx` remains the unmodified upstream reference checkout. |

`mkst/sssv` carries the original game C plus its own copy of the SGI SDK
headers and a MIPS `lib/libultra_rom.a`. The ARM64 link cannot use that
archive; all libultra services come from libultraship, libnx or project code.

### 10.2 Toolchain state

| Item | Value |
|---|---|
| Compiler | devkitA64 GCC `16.1.0-1`, binutils `2.46.0-1`, newlib `4.6.0.20260123-4` (unchanged) |
| Platform identity | **legacy** `switch/toolchain.cmake` states `CMAKE_SYSTEM_NAME Generic`; **native** `switch/toolchain-nintendo-switch.cmake` states `NintendoSwitch` (libultraship gates its Switch code on it) |
| Platform module | `switch/cmake/Platform/NintendoSwitch.cmake` (project). devkitPro's module injects `-ftls-model=local-exec` into the link line, which libnx 4.12's `switch.ld` rejects on a PIE link |
| `-specs` | stated exactly once, in each executable's link options. Passing it twice duplicates the link script and produces `.tls.align LMA overlaps .text` |
| NRO packaging | `nacptool` + `elf2nro` from `C:\devkitPro\tools\bin` (unchanged) |

### 10.3 Switch portlibs needed by libultraship-nx

**Installed 2026-12-13 with owner approval** and re-verified this session:
`switch-sdl2 2.28.5-4`, `switch-sdl2_net 2.0.1-3`, `switch-zlib 1.3.1-1`,
`switch-libpng 1.6.48-1`, `switch-glad 0.1.27-1`, plus `switch-mesa 20.1.0-5`
and `switch-libdrm_nouveau 1.0.1-2` as dependencies. Already present:
`deko3d 0.5.0-1`, `uam 1.1.0-2`, `libzstd 1.6.0-1`. Record
`out/dkp-packages.txt` from `pacman -Q` at the next provenance update.

libultraship's CMake fetches ImGui, spdlog, tinyxml2, libzip, nlohmann_json,
stb, prism, monocypher and ThreadPool itself.

**ImGui pin and patch (historical workaround retired in session 40).**
`common.cmake` still declares `GIT_TAG v1.91.9b-docking` with no override; the
fetched tree is exactly `4806a1924ff6181180bf5e4b8b79ab4394118875`. The
canonical patch blob is
`DBFC9D146C849A594C444BC4244F23DD631806BCC2AB79762AA8631E7458BFA8`
(5033 B, LF only). The former consumer-side CRLF workaround (staging ImGui in
`out/native/deps/imgui-staged` with `stage_imgui.py` and overriding
`FETCHCONTENT_SOURCE_DIR_IMGUI`) was retired with the session-40 migration.
The SDK fork now owns `.gitattributes`, `cmake/dependencies/git-patch.cmake`
and `cmake/dependencies/normalize_patch.py`, which apply canonical patches
from a build-owned LF-normalized copy without destructive resets and fail
closed on dirty conflicts.

**Data segments.** `switch/native/tools/stage_game_data.py` reproduces the
decomp extraction (splat 0.40.1 + spimdisasm 1.40.3, two passes with
`fixup_tlut.py`) from the ROM, whose XXH3-64 is `912a068aadb0d0c5`
(8,388,608 B). Output: 1,857 `src.us/data/inc/*.inc.c`, gitignored in the
out-of-tree checkout, which stays tracked-clean.

**Measured boundary.** 579 of 637 data segments embed `(u32)&symbol` inside
static `Gfx` initializers, which is not a constant for a 64-bit PIE. They are
the N05 display-list address-token work; the native link measures the count at
configure time and fails closed.

**SDK-owned Switch compatibility (session 40).** The former consumer-side
workarounds now live in the SDK fork (`cmake/switch_compat.cmake`,
`cmake/compat/annex_k.h`, `cmake/dependencies/switch.cmake`,
`cmake/dependencies/git-patch.cmake`, `cmake/dependencies/normalize_patch.py`,
`.gitattributes`, `src/CMakeLists.txt`): portlibs/libnx include and link roots,
POSIX/GNU feature macros, Annex K shim for libzip, Horizon
`clonefile`/`FICLONERANGE` overrides, safe LF-deterministic canonical patch
application without destructive resets, `__SWITCH__` guard for `FileDropMgr`
`dlfcn` usage, SDL2 parent include propagation, GLAD/nx linkage and prism PIC.
SSSV-NX no longer stages libultraship or ImGui or applies SDK patches.
`_getentropy_r` in `platform_switch.c` (libnx `randomGet`) remains
project-owned platform glue. Details: `docs/nintendo-switch.md` in
`..\sssv-native\libultraship-nx-fork`.

### 10.3a SDK fork migration (2026-12-16)

- SDK repository: `https://github.com/Hellsing/libultraship-nx` (branch `switch`).
- Upstream base: `MintCarasique/libultraship-nx` `switch` at
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`.
- SSSV-NX pinned libultraship-nx library commit: `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279`
  (Session 67, 2026-12-22; three commits on top of Session 57's
  `43bca98634e93f7f4ef7eddec4be12f70d74f0a2`; **Session 68 verification
  (2026-12-22): publicly available on `origin/switch`, `git ls-remote`
  returned `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279 refs/heads/switch`**;
  the Session 67 records that described them as local/unpushed are preserved as
  dated history. Supersedes Session 52's
  `8a9928f666ac3870a3ac85aac17803d6c5d91188`, Session 50's
  `4a206097f7d34e0fa3835b95f32d5d7f3df4102e`, Session 49's
  `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3`, Session 47's
  `fabbab44c59175cb0a6aa9c754c2fdacd960dee7`, Session 45's
  `9e3f42d407e8b87376260bbbe08443dd7e9a7807`, and earlier pins retained in
  the history below; adds four Session 57 commits
  `76f3b3de`, `60c86992`, `51816d64`, `43bca986` for safe SDK ownership,
  deadzone/config/archive/log semantics and controller sign fixes; published
  by normal fast-forward `8a9928f6..43bca986` to existing `origin/switch`;
  evidence `out/native/evidence/session57/`).
  Session 40 fresh clone at `ebc73baf` had verified SDK tools 21 OK and
  render semantics 370/0
  (`out/native/evidence/session40/fresh-clone*.txt`).
- Fork commit series (oldest to newest, 62 commits; items 60-62 were the
  Session 67 local commits and are now published on `origin/switch` (verified
  in Session 68: remote `refs/heads/switch` = `7ec3ebdd`), items 1-59 are on
  `origin/switch`; items 1-27 are retained below, 28-29 are the Session 45
  diagnostics commits `e055a68b`/`9e3f42d4`, 30-33 are the Session 47
  texture-cache coherence commits `ba546bc8`, `18f49237`, `58657074`,
  `fabbab44` documented in the Session 47 note, 34-41 are the Session 49
  zero-mask TMEM/cache-geometry commits documented in the Session 49 note,
  42-50 are the Session 50 line-stride/import-dimension/cache-key/CI-scale/
  raw-palette commits documented in the Session 50 note, 51-55 are the
  Session 52 task-default/viewport-Z/clip-Z commits documented in the Session
  52 note, and 56-59 are the Session 57 controller/config/archive/log commits
  documented in the Session 57 note):
  1. `386cb9e3ffd5629d00ff1766181300d622c9d31f` UAM private symbol/COMDAT isolation.
  2. `1b737a56c3fe57d870672e80449690d60585dee3` OpenGL template LF normalization.
  3. `95273da2fbc06430cc5bacb535db545bc9d0cd1c` Fast3D prim-depth/alpha corrections.
  4. `e48720dd427958e37d0bf575692b492514177a01` generic optional renderer diagnostics.
  5. `c8c7cd7bbe75a63a054ee6c30e596839ae8809e8` generic Switch build/dependency compatibility.
  6. `fdf072d62a78189cb9f0ce64b853252b0805b232` standalone SDK regression suite/docs/minimal consumer.
  7. `ad84bf648740424c1d9a254ad49aaee419015ea1` SDL2/devkitPro link-root propagation.
  8. `f62622cb14d4baf44e5987ca599a5407d0e5c095` extract pure combiner generation for host tests.
  9. `03bb19bb922b2a666cf499cd9d38f803a1386760` RED: first-cycle alpha preservation regression.
  10. `a18373b47db6e09298ebe1744fad805e144ce330` GREEN: preserve cycle-0 alpha for 2-cycle alpha compare.
  11. `d47afe45045faa82f6d24a1ccf2aaca78bb6caea` RED: two-cycle alpha-reference template regression.
  12. `d401a5b8c28a4469b295b2ae0c2aaf8ff893b742` GREEN: compare threshold against captured cycle-0 alpha.
  13. `a3e0f4bb8b4f6a375f8ee69a49fc7f1200e11f63` RED: alpha-dither and OpenGL uniform regressions.
  14. `31a98782275187aba210d01ecd72656a5d522515` GREEN: random-threshold alpha dither + OpenGL per-draw uniforms.
  15. `f760ea1160e3abf5710a0e0f9b031d9ed225580a` RED: coverage/alpha-compare separation regressions.
  16. `d4198518b3d7fce4612ea1ffcf4703b240c11d72` GREEN: separate alpha compare from coverage and GPU blending.
  17. `2b11a199116f614c30364819f1f2ea3313f3a618` RED: disabled-diagnostics API and PUBLIC definition regressions.
  18. `894fb788ead0eb632c1d86f80a2d870b9e8802bf` GREEN: inert OFF diagnostics API + PUBLIC option propagation.
  19. `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` docs/portable SDK test build path.
  20. `c11a2ab29c076daed20b1b7efb57a29e0869c972` RED: failing SHADE_ALPHA and slot-aware COMBINED_ALPHA regressions.
  21. `9e7aba6586cd26a54949114861cf8e0aa43be4fc` GREEN: support SHADE_ALPHA and slot-aware COMBINED_ALPHA combiner inputs.
  22. `b0f86fb526548548690f141411bfdcc197e42e1a` refactor: extract TMEM texture resolution for host tests.
  23. `0ec5f53112d9a1d9f4de60d059f4a7d04d261852` RED: failing TMEM region and RGBA16 mip import regressions.
  24. `e9852f062c68ee5f16ca8f281dac2083eb696766` GREEN: resolve textures from bound TMEM load regions.
  25. `b3e00a6dc37a6fa5861a963efbd6c1b7abe680ce` refactor: extract texture tri sizing and make resolved sources non-owning.
  26. `acaf6011082875168fe3de0e93a4d5b92f014802` RED: failing review follow-up texture regressions.
  27. `5be0f54ff0262243c18caa8a28a9c7942873549c` GREEN: address TMEM texture import review findings.
  34. `4699185afb2ba2f81565606165bbc000a62c6193` test(fast3d): reproduce zero-mask interior I8 TMEM collapse.
  35. `8cd24d926b57e4042b86206af9377b9914c3bb34` fix(fast3d): resolve zero-mask interior TMEM tiles from tile coordinates.
  36. `e2d045633ba281650605968b60f5823d0074f2fc` test(fast3d): require interior tile geometry in texture cache identity.
  37. `df7347561d22959209700d9bbf90cc054cbc1531` fix(fast3d): include interior tile geometry in texture cache key.
  38. `87f2bcf10842c3d21b20fcd447c78612c438c6cf` fix(fast3d): scope zero-mask interior line check to interior views.
  39. `e1f7c91f6a5cc637559eb9bfb908a27fa8d5e981` test(fast3d): harden zero-mask TMEM and cache geometry regressions.
  40. `6d5d6a79fe2181cf72b3648576e7facfcafc67a0` fix(fast3d): harden TMEM coordinate helper and cache layout wiring.
  41. `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` test(fast3d): address Session 49 review findings.
  42. `1329e33c89756c4a84022056147afc547666d30a` test(fast3d): reproduce stale tile coords dropping I4 TEXEL1.
  43. `2558a1f98cec91ece81e6924f2725c964a50aed0` fix(fast3d): use TMEM line stride for stale zero-mask interior tile coords.
  44. `cb802acc7f29be5a1b5291c4ee9ced8bd3d4b5fb` test(fast3d): require import/tri clamp-trim dimension parity.
  45. `a08d76ab0bef3e36a863a4d0410ecf90ea0a167c` fix(fast3d): share clamp-trim dimensions across importers and tri sizing.
  46. `1aad2220481811de34e6095c752f634e5856d0eb` test(fast3d): cover trim-dependent import planning and cache identity.
  47. `b3da6bb409997a262cc2057f092781c6a1f444e3` fix(fast3d): plan import dimensions for cache identity and trim parity.
  48. `d14fb6c2739503586408e5aa93132aac4daada45` fix(fast3d): include planned dimensions for raw palette cache keys.
  49. `c2bf14eab88427cd30dc0488399936d4a40b47b1` test(fast3d): require guarded CI horizontal scale helper.
  50. `4a206097f7d34e0fa3835b95f32d5d7f3df4102e` fix(fast3d): guard CI line scaling and scope raw palette key override.
  51. `1e0c83f7b22be675c91960995da18aebb0ba4c6f` test(fast3d): require graphic-task default RDP state and viewport Z mapping.
  52. `b1462b43d10670aaf5136450ba37465f01dea453` fix(fast3d): reset RDP task defaults and apply N64 viewport Z mapping.
  53. `9eb8535cf76b98cbd16d4b7ee7f67ea3617cdb6c` test(fast3d): harden task-default and viewport-depth contracts.
  54. `b5cc38e8a5760de94687833f7f20acc250168d99` test(fast3d): require finite clip Z for tiny w.
  55. `8a9928f666ac3870a3ac85aac17803d6c5d91188` fix(fast3d): avoid clip-Z division and share vertex depth selection.
  56. `76f3b3de3098b52dba735864df75801bd9c18ed0` fix(controller,config,archive): safe SDK ownership and deadzone semantics.
  57. `60c86992095ae42002398f4a0e99b8f3c5dc8cbf` fix(context): include spdlog null sink header.
  58. `51816d64e3b2058e4e49ad6040bc8d0d511a6e09` fix(config,context,archive): refuse invalid config replacement and unknown log files.
  59. `43bca98634e93f7f4ef7eddec4be12f70d74f0a2` fix(controller,config,context): correct diagonal sign source and empty-log/quarantine recovery.
  60. `a08b002ac3db495aee972a6a3414cc44d3e501ff` test(fast3d): add red fog and wide texrect helper regression (published on `origin/switch`; local at Session 67).
  61. `1734c147eb4fae484db1ae2054b38b2a54dcd41f` fix(fast3d): guard behind-eye fog and decode wide texrect tile (published on `origin/switch`; local at Session 67).
  62. `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` fix(fast3d): add bounded scissor compression and fix wide texrect macro (published on `origin/switch`; local at Session 67).
- SSSV-NX consumes the fork directly from a clean checkout verified by
  `switch/native/pins.cmake`; the pin check rejects staged/unstaged changes
  and untracked non-ignored files, no patch application or source-tree staging
  occurs, and no consumer modifies SDK sources. Generic tests live in the SDK
  (`tests/README.md`); SSSV-NX retains consumer integration tests
  (`test_sdk_consumer.py`, `test_snapshot_contract.py`,
  `test_uam_isolation.py` link-level baseline negative controls).
- Final-pin verification (2026-12-16): SDK tools 21 OK (2 optional skips);
  render diagnostics 17/0 + OFF no-symbol/inert-API PASS; render semantics
  370/0 + legacy control 7/0; standalone Switch build and minimal consumer
  `lus_switch_minimal.elf` link PASS. SSSV-NX production candidate
  `out/native/build-m04a-sdkfinal-s42` (`sssv-nx-20261216-s42-sdkfinal`)
  NRO `0F798824D2C53E32B6DD0684F9FB3763D479BE50318738F8689E64E9FFD34C0B`
  (13,544,715 B), ELF `7E540D0ED22CD3EBAB2CC429FDF0C7E4472AB419014A298E3DC68817FAB7177A`
  (33,897,144 B), map `8920339D4450FC740962186E40AEE503F2CE317835787985D937E5F0F641958D`
  (16,479,441 B), NACP `DDAD6FCA...5ED88`; link/UAM/artifact audits PASS,
  `nm -u` 0, production ELF diagnostic markers absent; diagnostic candidate
  `out/native/build-m04a-diag-sdkfinal-s42` (`...-s42-sdkfinal-diag`) built
  with SDK symbols/stage markers present and artifact audit PASS. Hardware
  bounded run `nxlink-20261216-s42-sdkfinal` PASS, 6,386 presented frames/
  0 failed, six sceneVerified captures, clean exit, non-restarting restore
  (uptime continuous 201,558 -> 201,691 s). Details under
  `out/native/evidence/session40/`.
- Session 41 (2026-12-17): no dependency pin changed (SDK fork remains
  `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec`; `mkst/sssv` remains
  `1ed404c386dba09450502b96b631643e343b09e3`). Review-hardened fresh production
  candidate `out/native/build-m04a-fbsync-prod-s41-r2` (build ID
  `sssv-nx-20261217-s41-fbsync-prod-r2`, fresh stage `sssv-fbsync-prod-s41-r2`)
  NRO `54011D79197A0FE67F8929521D078958C3253F2117446EBD9C71183CC8F9A45E`
  (13,552,907 B), ELF
  `37323E2160B2CAECB9E2F945A94E03BAA2FC3AD70E3DE3B25AC826B2196EB3AD`
  (34,484,040 B), map
  `8680B91A8F395642BE273BBBC5E8A8C59F8705D20155A72F2AE37342507B20D9`,
  NACP `DDAD6FCA...5ED88`; link audit PASS bytes=16304117; UAM isolation
  PASS 13/0 (trace markers absent); artifact audit PASS errors=0
  nro_bytes=13552907 mapped=0x116f000 rela=638 relr=984/32739; `nm -u`
  empty. Diagnostic counterpart `out/native/build-m04a-fbsync-s41-r2` (NRO
  `53A2820FF5B8684C37CA17E1EE02E0BA6FE97417209AB83B5BB640D13F7AF153`,
  link bytes=16345573, UAM 13/0 trace present, artifact errors=0
  nro_bytes=13597963 mapped=0x117b000 rela=638 relr=984/32745, `nm -u`
  empty). One bounded non-restarting hardware run
  `nxlink-20261217-s41-fbsync-int-r2` validated interactive START (`PLUS`
  tap, raw pad `0x1000`, state 3->10, pending=1, overlay2 frame1152) with
  `SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=65913
  fnv=8B326B8A` (line 775 between ready and transition), 6,382 presented/0
  failed frames, `fb_cpu=coherent fb_sync_ok=1 fb_sync_fail=0`, clean exit,
  sceneVerified `post_start` capture 180,641 B `EA1A3942...73E5` (BANK
  SELECT), and non-restarting restore (uptime continuous 226,310 ->
  226,446 s). Evidence: `out/native/evidence/session41/`, raw run
  `out/hil/runs/nxlink-20261217-s41-fbsync-int-r2/`.
- Session 44 (2026-12-17): SDK fork pin advanced
  `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` ->
  `5be0f54ff0262243c18caa8a28a9c7942873549c` (branch `switch`, 8 commits:
  T1 combiner `c11a2ab2`/`9e7aba65`, T2 TMEM/mip import
  `b0f86fb5`/`0ec5f531`/`e9852f06`, T2 review fixes
  `b3e00a6d`/`acaf6011`/`5be0f54f`) and the verified SSSV-NX pin in
  `switch/native/pins.cmake` updated to match. Push to existing
  `origin/switch` was a normal fast-forward (`ebc73baf..5be0f54f`, with an
  intermediate `e9852f06` publication before the T2 review-fix commits;
  all verified by `git ls-remote`); no new remote, no force-push, no history
  rewrite. Provenance/licence unchanged: the fork descends from
  `MintCarasique/libultraship-nx` `switch` at `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`
  and carries the upstream MIT `LICENSE` (`Copyright (c) 2022 kenix3`) with
  no new dependency, vendored code or game-specific identifier; all 33 fork
  commits (through Session 47) are source-only and consumed from a clean
  out-of-tree checkout with no patches. Fresh remote clone at
  `out/native/evidence/session44/T5-fresh-clone/sdk-fork` verified HEAD =
  `5be0f54ff0262243c18caa8a28a9c7942873549c` clean and passed the SDK host
  suites: render semantics 479/0 + legacy control 7/0, render diagnostics
  17/0 + 1/0 + OFF variant PASS, texture import 246/0 + legacy negative
  control 3/0, tools 24 OK (2 optional skips). SSSV-NX consumer pin/clean
  tests and baseline native Python suite re-run; details and exact outputs in
  `out/native/evidence/session44/T5-pin.md` and `T5-fresh-clone/`.


- Session 45 (2026-12-17): libultraship-nx library fork pin advanced
  `5be0f54ff0262243c18caa8a28a9c7942873549c` ->
  `9e3f42d407e8b87376260bbbe08443dd7e9a7807` (branch `switch`, 2 commits:
  `e055a68b` test RED -> `9e3f42d4` feat GREEN generic renderer counters /
  dropped-trace accounting / late-stage hooks) and the SSSV-NX pin in
  `switch/native/pins.cmake` updated to match. Push to existing `origin/switch`
  was a normal fast-forward (`5be0f54f..9e3f42d4`, verified by `git ls-remote`);
  no new remote, no force-push, no history rewrite. Provenance/licence unchanged:
  fork descends from `MintCarasique/libultraship-nx` `switch` at
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` with MIT `LICENSE`; no new
  dependency, vendored code or game-specific identifier. Fresh clone at
  `out/native/evidence/session45/T5-fresh-clone/sdk-fork` verified HEAD =
  `9e3f42d407e8b87376260bbbe08443dd7e9a7807` clean and passed render diagnostics
  36/0 + OFF variant PASS, render semantics 479/0 + legacy 7/0, texture import
  246/0 + legacy negative control 3/0, tools 24 OK (2 optional skips). Consumer
  `test_sdk_consumer` 5 OK; Session 45 diagnostic/production candidates built,
  audited (UAM isolation 13/0, artifact errors=0, `nm -u` empty; production
  diagnostic markers absent) and recorded in `out/native/evidence/session45/T3-tdd.md`.
- Session 47 (2026-12-17): libultraship-nx library fork pin advanced
  `9e3f42d407e8b87376260bbbe08443dd7e9a7807` ->
  `fabbab44c59175cb0a6aa9c754c2fdacd960dee7` (branch `switch`, 4 commits:
  `ba546bc8` refactor extraction of `include/fast/texture_cache.h`,
  `18f49237` RED host regression reproducing stale same-address reuse across
  chunked/LOADTILE offsets, `58657074` GREEN range invalidation for opcode
  `0x34` with `w0 & 0xFFFFFF` length and `gsSPInvalidateTexCacheRange`, and
  `fabbab44` docs). Consumer staging uses six fail-closed range-invalidation
  anchors (five broadcast-image unpacks at `D_80302E88+0x3A000` plus the title
  logo unpack at `+0x50000`, covered by `[0x3A000, 0x62000)`), with a
  producer-to-cache host regression including the 0x16000 logo-alias key.
  Normal fast-forward push to existing `origin/switch`
  (`9e3f42d4..fabbab44`, verified by `git ls-remote`); no new remote, no
  force-push, no history rewrite. Provenance/licence unchanged: fork descends
  from `MintCarasique/libultraship-nx` `switch` at
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` with MIT `LICENSE`; no new
  dependency, vendored code, or game-specific identifier. Host verification:
  texture cache 76/0, texture import 246/0 + legacy control 3/0, render
  diagnostics 36/0 + OFF variant PASS, render semantics 479/0 + legacy 7/0,
  tools 24 OK (2 optional skips), standalone Switch library build rc=0 and
  minimal consumer `lus_switch_minimal.elf` link rc=0; SSSV consumes the
  clean fork checkout at the updated pin (`test_sdk_consumer` 5 OK).
- Session 49 (2026-12-18): libultraship-nx library fork pin advanced
  `fabbab44c59175cb0a6aa9c754c2fdacd960dee7` ->
  `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` (branch `switch`, 8 commits:
  `4699185a` test RED zero-mask interior I8 TMEM collapse, `8cd24d92`
  resolve zero-mask interior TMEM tiles from tile coordinates, `e2d04563`
  test require interior tile geometry in cache identity, `df734756` include
  interior tile geometry in cache key, `87f2bcf1` scope zero-mask interior
  line check to interior views, `e1f7c91f` test harden zero-mask TMEM and
  cache geometry regressions, `6d5d6a79` harden TMEM coordinate helper and
  cache layout wiring, `f7e98b77` test address Session 49 review findings)
  and the SSSV-NX pin in `switch/native/pins.cmake` updated to match. Normal
  fast-forward push to existing `origin/switch` (`fabbab44..f7e98b77`,
  verified by `git ls-remote`); no new remote, no force-push, no history
  rewrite. Provenance/licence unchanged: fork descends from
  `MintCarasique/libultraship-nx` `switch` at
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` and keeps the upstream MIT
  `LICENSE`; no new dependency, vendored code, or game-specific identifier.
  Fork total is 41 commits through Session 49. Fresh clone
  `https://github.com/Hellsing/libultraship-nx.git` branch `switch` at
  `out/native/evidence/session49/fresh-clone/sdk-fork` verified HEAD =
  `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` clean, ancestor `90af8e5` true,
  `LICENSE` SHA-256
  `3CA080653574082E8C543E5F2D1943DECB6A7ADA7C5D2ACF7D6C8FD86C05C64B`, and
  all fresh-clone host suites PASS: texture import 492/0 + legacy 3/0,
  texture cache 76/0, render diagnostics 36/0 + 1/0 + OFF PASS, render
  semantics 479/0 + legacy 7/0, tools 25 OK (2 optional skips). SDK host
  final: standalone Switch library build rc=0; minimal consumer link rc=0,
  ELF SHA-256
  `A8753B40F9335A6FCB570B222AA98F0F3903FA803AD3B79477311C1750F9A318`;
  TDD RED against unchanged `fabbab44` `FAIL checks=411 failures=52`, GREEN
  `PASS checks=492 failures=0` + `NEGATIVE_CONTROL: PASS checks=3 failures=0`
  (strict ASan+UBSan; all four SDK host runners now
  `-fno-sanitize-recover=undefined` +
  `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`). SSSV-NX consumer
  `test_sdk_consumer.py` 5 OK; native Python **214 OK**; HIL **261 OK**;
  self-check **37/37**; hygiene PASS; intro news-cache producer positive
  `PASS checks=16 failures=0` / legacy control `FAIL checks=16 failures=6`
  (`LEGACY_PRODUCER_CONTROL detected`); no SSSV C++ source changed; MSVC
  all-suite refresh NOT PERFORMED (pin/SDK header-only change verified by
  devkitA64 full candidate build + Python/consumer tests). Candidate
  `out/native/build-m04a-s49-tmem` NRO
  `DC581709333FE9FFEF1CA5BAA237A4A0798D1EA03617F9BBD5DD40D75E5860FA`
  (13,585,675 B) passed artifact (errors=0 mapped=0x1178000 rela=638
  relr=984/32737), link (bytes=16,325,945), UAM 13/0 trace absent and
  `nm -u` empty; hardware run `nxlink-20261218-s49-intro-tmem-r1` PASS
  observerComplete 20/20, final GFX 5777/0, non-restarting restore (+127 s
  continuous), with agent-observed screenshots showing bright dotted circular
  I8 billboard sprites in previously pure-black particle regions (named-human
  N08 NOT VERIFIED; S47-V02 remains open). Details/evidence:
  `out/native/evidence/session49/`.
- Session 50 (2026-12-18): libultraship-nx library fork pin advanced
  `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` ->
  `4a206097f7d34e0fa3835b95f32d5d7f3df4102e` (branch `switch`, 9 commits:
  `1329e33c` test RED stale tile coords dropping I4 TEXEL1, `2558a1f9` use
  TMEM line stride for stale zero-mask interior tile coords, `cb802acc` test
  clamp-trim dimension parity, `a08d76ab` share clamp-trim dimensions across
  importers/tri sizing, `1aad2220` test trim-dependent import planning/cache
  identity, `b3da6bb4` plan import dimensions for cache identity/trim parity,
  `d14fb6c2` include planned dimensions for raw palette cache keys, `c2bf14ea`
  test guarded CI horizontal scale helper, `4a206097` guard CI line scaling
  and scope raw palette key override) and the SSSV-NX pin in
  `switch/native/pins.cmake` updated to match. Normal fast-forward push to
  existing `origin/switch` (`f7e98b77..4a206097`, verified by
  `git ls-remote`); no new remote, no force-push, no history rewrite.
  Provenance/licence unchanged: fork descends from
  `MintCarasique/libultraship-nx` `switch` at
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` and keeps the upstream MIT
  `LICENSE`; no new dependency, vendored code, or game-specific identifier.
  Fork total is 50 commits through Session 50. Fresh clone
  `https://github.com/Hellsing/libultraship-nx.git` branch `switch` at
  `out/native/evidence/session50/fresh-clone/sdk-fork` verified HEAD =
  `4a206097f7d34e0fa3835b95f32d5d7f3df4102e` clean, ancestor `90af8e5` true,
  `LICENSE` SHA-256
  `3CA080653574082E8C543E5F2D1943DECB6A7ADA7C5D2ACF7D6C8FD86C05C64B`, and
  all fresh-clone host suites PASS: texture import 705/0 + negative 3/0,
  texture cache 76/0, render diagnostics 36/0 + 1/0 + OFF PASS, render
  semantics 479/0 + legacy 7/0, tools 26 OK (2 optional skips). SDK host
  final: standalone Switch library build rc=0; minimal consumer link rc=0,
  ELF SHA-256
  `A8753B40F9335A6FCB570B222AA98F0F3903FA803AD3B79477311C1750F9A318`;
  TDD RED/GREEN cycles `1329e33c`→`2558a1f9` (import host `FAIL checks=571
  failures=53` → `PASS checks=647 failures=0`), `cb802acc`→`a08d76ab`
  (compile/contract RED → 664/0), `1aad2220`→`b3da6bb4` (compile/contract
  RED → 697/0), `c2bf14ea`→`4a206097` (compile RED
  `n64_scale_ci_line_bytes` → `PASS checks=705 failures=0` +
  `NEGATIVE_CONTROL: PASS checks=3 failures=0`). SSSV-NX consumer
  `test_sdk_consumer.py` 5 OK; native Python **218 OK**; HIL **262 OK**;
  self-check **37/37**; hygiene PASS; Dan host `PASS checks=4734 failures=0`
  (legacy pinned control `FAIL checks=4734 failures=12`); scene-observe host
  141/0; rig staging 4/4; scene staging 8/8; HIL intro observer 13/13.
  Candidate `out/native/build-m04a-s50-final` NRO
  `830729CFA5B380340C08EF87C37728CE7EC97D46E7CCDCEC0A54A9F4919489D5`
  (13,589,771 B) passed artifact (errors=0 mapped=0x1179000 rela=638
  relr=984/32737), link (bytes=16,325,998), UAM 13/0 trace absent and
  `nm -u` empty; hardware run `nxlink-20261218-s50-final-r1` PASS
  observerComplete 20/20, final GFX 5778/0, 0 tile-1 missing-TMEM warnings,
  non-restarting restore (+128 s continuous), host-confirmed +
  agent-observed white translucent field, smooth id20 dust and tinted id35
  particles (named-human N08 NOT VERIFIED; R77 residuals record SDK
  raw-palette/HD-CI8-trim/masked-path edges). Details/evidence:
  `out/native/evidence/session50/`.
- Session 52 (2026-12-18): libultraship-nx library fork pin advanced
  `4a206097f7d34e0fa3835b95f32d5d7f3df4102e` ->
  `8a9928f666ac3870a3ac85aac17803d6c5d91188` (branch `switch`, 5 commits:
  `1e0c83f7` test RED task-default RDP state and viewport Z mapping,
  `b1462b43` fix reset RDP task defaults and apply N64 viewport Z mapping,
  `9eb8535c` test harden task-default/viewport-depth contracts, `b5cc38e8`
  test RED finite clip Z for tiny w, `8a9928f6` fix avoid clip-Z division
  and share `n64_vertex_clip_z` rect/triangle depth selection) and the
  SSSV-NX pin in `switch/native/pins.cmake` updated to match. Normal
  fast-forward push to existing `origin/switch`
  (`4a206097..8a9928f6`, verified by `git ls-remote`); no new remote, no
  force-push, no history rewrite. Provenance/licence unchanged: fork
  descends from `MintCarasique/libultraship-nx` `switch` at
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` and keeps the upstream MIT
  `LICENSE`; no new dependency, vendored code, or game-specific identifier.
  Fork total is 55 commits through Session 52. Fresh clone
  `https://github.com/Hellsing/libultraship-nx.git` branch `switch` at
  `out/native/evidence/session52/fresh-clone/sdk-fork` verified HEAD =
  `8a9928f666ac3870a3ac85aac17803d6c5d91188` clean, ancestor `90af8e5` true,
  `LICENSE` SHA-256
  `3CA080653574082E8C543E5F2D1943DECB6A7ADA7C5D2ACF7D6C8FD86C05C64B`, and
  all fresh-clone host suites PASS: contract 14 OK, tools 27 OK (2 optional
  skips), render diagnostics 36/0 + 1/0 + OFF PASS, render semantics 560/0 +
  negative control 7/0, texture import 705/0 + negative 3/0, texture cache
  76/0. Session 52 TDD RED/GREEN: contract RED
  `sdk-contract-red.log` (missing task-default helpers) -> 14 OK; semantics
  RED `sdk-clipz-red.log` (`FAIL checks=557 failures=1` tiny-w non-finite)
  -> `PASS checks=560 failures=0` + negative 7/0. SDK standalone Switch
  library build `FINAL_BUILD_EXIT=0` (`libultraship.a` SHA-256
  `BC6DF213350DB7A1480F8403E380E229133C821F9793356FE93CDE82924B9A43`);
  minimal consumer link `FINAL_BUILD_EXIT=0`, ELF SHA-256
  `A8753B40F9335A6FCB570B222AA98F0F3903FA803AD3B79477311C1750F9A318`.
  SSSV-NX consumer `test_sdk_consumer.py` 5 OK; native Python **218 OK**;
  HIL **262 OK**; self-check **37/37**; hygiene PASS; 22 core native C++
  host suites + builder suites (Dan 4734/0, legacy 4734/12; scene-observe
  141/0; sheep 74/0, legacy 74/20; GU 62/0+178/0+29/0; Sprite2D expansion/
  depth `sprite2d_path_test` 246/0; lookat/level/overlay2/framebuffer etc.)
  PASS. Candidate `out/native/build-m04a-s52-final` NRO
  `D7310C7D55F8089F29C000C6A976741BA12BDCAC5FE69E1D96285F51CFA04F97`
  (13,589,771 B), ELF
  `872A501D83986670EA1B9321658DFBFFF6A81C85E23BAE4D5EDBA52A6D41DCF3`
  (34,641,224 B), map
  `FAA4AB1BFA62F7089972C7BD01496223387285E515591CB11288567A08B7654E`
  (16,516,517 B) passed artifact (errors=0 mapped=0x1179000 rela=638
  relr=984/32737), link (bytes=16,326,045), UAM 13/0 trace absent and
  `nm -u` empty; hardware intro run `nxlink-20261218-s52-intro-r1` PASS
  observerComplete 20/20, empty input, isolated save, final GFX 5777/0,
  non-restarting restore (+126 s continuous). Details/evidence:
  `out/native/evidence/session52/`; residuals in `docs/RISKS.md` R79.

### 10.4 Verification commands used 2026-12-13

```
git ls-remote https://github.com/mkst/sssv.git            # HEAD = 1ed404c...
git ls-remote https://github.com/MintCarasique/libultraship-nx.git  # switch = 90af8e5...
cmake -S switch -B out/native/build-fresh-20261213 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=<abs>/switch/toolchain-nintendo-switch.cmake \
  -DSSSVNX_BUILD_GAME=OFF -DSSSVNX_NATIVE_LUS=OFF
cmake --build out/native/build-fresh-20261213
```

Result: 153 steps, 0 errors, 144 game objects, `AUDIT phase=platform result=PASS`.
Full record: [`m04a/native-source-route.md`](m04a/native-source-route.md).

### 10.5 N04/N05 source staging (2026-12-13, session 3)

No dependency pin changed. `switch/native/tools/stage_game_sources.py` is a
new build-owned transform, not an external dependency. It verifies the pin
(`git rev-parse HEAD` + tracked-clean) before writing
`out/native/staged/sssv`, copies the 72-file include tree, patches nine code
files, and tokenizes 2,181 address operands across all 637 generated data
segments. Measured output:

```
SSSV_NATIVE_STAGE pin=1ed404c386dba09450502b96b631643e343b09e3
  data_files=637 replacements=2181 include_files=75
```

Evidence this session: 637/637 staged data files and 9/9 staged code files pass
an AArch64 `-fsyntax-only` compile; the translator host proof is 44/44 and the
scheduler oracle is 26/26. The regular link reaches the final linker and has
169 unresolved symbols: 32 `img_*` assets, 56 AL audio/synthesis symbols, 81
`*_SegmentRomStart/End` offsets, **0** others. No ELF/NRO or native audit is
claimed. Full record: [`m04a/native-source-route.md`](m04a/native-source-route.md)
§12.

### 10.6 N04/N05/N06 closure (2026-12-13, session 4)

No dependency pin changed. Both pins were re-verified clean
(`mkst/sssv` `1ed404c...`, `libultraship-nx` `90af8e5...`). New build-owned
inputs, all derived locally from the verified cartridge image:

| Input | Identity |
|---|---|
| ROM | 8,388,608 B, XXH3-64 `912a068aadb0d0c5`, SHA-256 `B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473` (enforced by `gen_rom_segments.py --expected-sha256`) |
| Segment table | `out/native/staged/sssv/rom/sssvnx_rom_segments.s`, 686 absolute symbols for 343 segments; 20 published `symbol_addrs` values cross-checked (0 mismatches) |
| Image assets | `out/native/staged/sssv/assets/`, 332 arrays (176 raw + 102 RNC + 54 TLUT), 941,261 B; raw arrays byte-identical to the ROM, RNC headers/sizes validated, ELF `.rodata` 332/332 match |
| Expected ROM header | `sssvnx_rom_expected.h` (CRC1/CRC2, trimmed name, country) |

Build/audit: `AUDIT phase=native result=PASS`, `nm -u` = 0, NRO
`F0698BBB6967A259B69CFEA6B6983BD0A12EB07003E6FF6C6F85DDFEA85F36DC`.
The pinned checkout remains tracked-clean; every generated byte stays under
`out/` (gitignored). Host proofs: 44/44 translator, 26/26 scheduler, 11/11 ROM
identity. No external dependency was added.

### 10.3b Session 57 SDK fork pin (2026-12-20)

The libultraship-nx library fork pin advanced
`8a9928f666ac3870a3ac85aac17803d6c5d91188` ->
`43bca98634e93f7f4ef7eddec4be12f70d74f0a2` (branch `switch`, four commits):

1. `76f3b3de3098b52dba735864df75801bd9c18ed0` `fix(controller,config,archive): safe SDK ownership and deadzone semantics` - `ControllerStick` zero/NaN/zero-deadzone guard, 100% clamp and `SetDeadzone(percent, bool saveToConfig=true)`;
   `ControlDeck::SetPumpEventsOnWrite(false)` lets the application own the single
   `SDL_PumpEvents()` call; `Config.cpp` unique temp/backup atomic save, backup
   validation/recovery, non-regular refusal; read-only `ZIP_CHECKCONS` O2rArchive
   opens and bulk `WriteFiles`; deferred/empty ResourceManager initialization and
   always-runnable worker pool; safe logging sink setup.
2. `60c86992095ae42002398f4a0e99b8f3c5dc8cbf` `fix(context): include spdlog null sink header`.
3. `51816d64e3b2058e4e49ad6040bc8d0d511a6e09` `fix(config,context,archive): refuse invalid config replacement and unknown log files` - Config save refuses invalid regular targets and reload preserves non-JSON-shaped primaries/backups; Context requires owned log/rotation format; O2rArchive discards failed-close handles.
4. `43bca98634e93f7f4ef7eddec4be12f70d74f0a2` `fix(controller,config,context): correct diagonal sign source and empty-log/quarantine recovery` - ControllerStick diagonal uses `uy` magnitude; zero-byte logs safely reusable; JSON-shaped unreadable config primaries quarantined under unique `.invalid.*` preserving bytes.

Published by normal fast-forward `8a9928f6..43bca986` to existing
`origin/switch`; no new remote, no force-push, no history rewrite. Provenance
and licence unchanged: fork descends from `MintCarasique/libultraship-nx`
`switch` at `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` and keeps the upstream
MIT `LICENSE`; no new dependency, vendored code or game-specific identifier.
Fork total is 59 commits. Verification: SDK `tests/run_config_save_host_test.py`
**30/0** (real `Config.cpp` + host stubs: unique temp/backup siblings never
clobber user files, crash/failed-read recovery, invalid backup untouched,
non-regular refusal, invalid target refusal, non-JSON primary/backups untouched,
JSON-shaped quarantine recovery, unrelated settings preserved); SDK
`tests/tools` **27 OK (2 optional skips)**; SSSV-NX `test_sdk_consumer.py`
**5 OK** (pin clean, direct consumption, no patches/staging); O2R SDK reader
**11/0**; ControllerStick host **53/0**; GUI, controller, archive and config
host proofs listed in `switch/native/tests/README.md` Session 57 note.

### 10.3c mkst/sssv PR #169 pin update (2026-12-21)

`mkst/sssv` advanced `1ed404c386dba09450502b96b631643e343b09e3` ->
`2a51ff684623632a15e9282d8e977eb4584fee41` (direct child; PR #169 "Add more
AVOID_UB guards", 10 files, +115/-4). The external checkout is clean at the
target; `switch/native/pins.cmake` and the native build script pass current pin
values explicitly so stale CMake cache entries cannot override updated defaults.
Production defines keep `AVOID_UB` unconditional and `BUGFIX` off. Staging
tests and the Cmd61/Dan/PR #169 safety host regressions pass, including the
fresh-save script-slot endpoints, Dan MODELVIEW stack balance with the BUGFIX
pop inactive, collision-grid guard, tail/trail matrix guards, fog/water/effect
limits, level navigation and title termination. `THIRD_PARTY_NOTICES.txt` and
`sssv_embedded_notices.h` carry the new pin. The audio-enabled linked native
build passed link/UAM/payload/provenance audits and `audit_artifact.py
--profile full-native` with `nm -u` empty. Final local development build
`out/native/build-s63-pin` (`sssv-nx-dev-mods`): NRO 13,100,698 B SHA-256
`C70F5544F3DC4F6CFFE438AED79E2EB26AD47EFC1FC3EA578EEC7CD39453C4D2`; link PASS
`bytes=16129056`, UAM 13/0, payload 28/29/192/0/0, provenance issues=0,
full-native PASS `errors=0 mapped=0x1374000 rela=645 relr=1188/39887`. Bounded
non-restarting D-79 hardware run `nxlink-20261221-s63-mods-r1` passed
startup/intro/title and R3 `cat=MODS` navigation on that exact NRO (console not
restarted; no release/tag/push). SDK pin unchanged at
`43bca98634e93f7f4ef7eddec4be12f70d74f0a2`.

### 10.3d Session 67 pin update and verification (2026-12-22)

- **mkst/sssv:** `2a51ff684623632a15e9282d8e977eb4584fee41` -> `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` (direct child on `master`, PR #170 "Migrate more animal data"). The out-of-tree checkout is detached at the target and tracked-clean; ignored generated asm/assets remain out-of-tree. `switch/native/pins.cmake` and `build_native.ps1` carry the new pin; PR #170 moves animal stats/poses/independent data into pinned C/headers, removing obsolete generated 7C6F90/animal/pose/Gorilla units and the superseded Dan BUGFIX pop. Runtime descriptors are 3323 (`independent=17`, `particles=4`, typed 25), golden digest `B591A01E708B0456`, ZIP 3325 v2.
- **SDK fork:** `43bca98634e93f7f4ef7eddec4be12f70d74f0a2` -> `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` with three Session 67 commits `a08b002a`, `1734c147`, `7ec3ebdd` (branch `switch`, checkout clean). These fix behind-eye vertex fog (`Fast::n64_fog_factor`), wide-texture-rectangle tile/sign decoding (`Fast::n64_decode_wide_texrect` + debugger), opt-in bounded-original scissor compression, and the SDK `gSPWideTextureRectangle` sequential packet offsets. **Session 68 remote verification (2026-12-22):** `git ls-remote https://github.com/Hellsing/libultraship-nx.git refs/heads/switch` returns `7ec3ebdd... refs/heads/switch` and the GitHub API resolves the commit publicly; the Session 67 note that described these three commits as local/unpushed is preserved as dated history.
- **Verification (§6/§10 pin record):** `git -C ..\sssv-native\sssv rev-parse HEAD` = `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` with clean `git status --short`; `git -C ..\sssv-native\libultraship-nx-fork rev-parse HEAD` = `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` with clean `git status --short`. Build `out/native/build-s67-final` logged both pins `(clean)` (`build-s67-final.log:25-26`). SDK host verification: `tests/run_fast_helpers_host_test.py` PASS, `tests.tools.test_sdk_contracts` 15 OK, `tests/run_render_semantics_host_test.py` 560/0 + negative control 7/0. Project host: Python 301 OK (1 xxhash skip), runtime assets 127/0 digest `B591A01E708B0456`/ZIP 3325, gfx translate 239/0 ASan/UBSan, f3dex 25/0, widescreen 32/0, world rect 19/0, scene observe 182/0, Dan 4734/0. Artifact: NRO `1EB59B1AFA01E1FBD00FA879555AE7393278505A85C4D82B16CF9E763D17DEBE` (13,194,906 B), ELF `D005CC552A432A82817D3A01A63F3BD006BEDDEB75C69051AB5DA6C1B2018760`, map `33E34FC11AE08E9CBDD8BF437C4648C1791FD2FD83C3F2312434F6D5153707DB`; link/UAM 13/0/payload 14-15-192-0-0/audio provenance PASS, full-native audit PASS errors=0 mapped=0x138a000 rela=645 relr_entries=1177 relr_targets=39542, `nm -u` 0. Bounded non-restarting D-79 hardware `nxlink-20261222-s67-intro-r1` PASS startup/intro/title on exact NRO (0 input, 5714 frames, HD 0x1F 91 loaded, isolated save, current owner config readback preserved `5C887F09...AB802`, no restart).
