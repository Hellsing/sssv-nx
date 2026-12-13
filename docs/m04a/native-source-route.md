# Native source route - migration record (M04A)

- **Date:** 2026-12-13
- **Decision:** [ADR 0004](../adr/0004-native-source-port.md), owner directive
  D-73.
- **Milestone:** [M04A](../milestones/M04A-native-source-route.md)
- **State:** N01/N02 host-complete; N03 blocked on an owner-authorized devkitPro
  package install; N04 in progress; N05-N08 pending.

This file records what was measured, not what is planned. Every number below
comes from a command in this session; the command is quoted next to it.

---

## 1. Recompile reference checkpoint (verified, preserved)

| Check | Command | Result |
|---|---|---|
| Local HEAD | `git rev-parse HEAD` | `ccc64fbd58ba6324c85919a82f56008e5df567c0` |
| Worktree | `git status --short` | empty (clean) |
| Named commits | `git show -s --format='%H %s' aaf73c9 1ab3351 ccc64fb` | present; investigation start `4d31746e32101837a673b764fad8567c650214ea` |
| Frozen trace set | hash every entry of `out/frozen/m04-sp-trace-20261213/SHA256SUMS.txt` | 29 entries, **0 mismatches** |
| Frozen drain set | same for `out/frozen/m04-sp-drain-20261213/SHA256SUMS.txt` | 20 entries, **0 mismatches** |
| Generated code restored | `RecompiledFuncs/funcs_0.c` at `0x8012A484` | `MEM_H(0X2EBC, ctx->r1) = 0;` - baseline store, no local correction |
| Baseline artifact | frozen manifest | NRO `7659E1FA24FFC264F4E7D37783A1FC1929A9AA58AC38DE1CC6A98128F7B00692`, ELF `94A4E54276E1DF54782F50584759AEDB3E44417ADEE2B87014BA58ED94E1B166`, map `4058F7AD7A6437B9C3473DA795DE2FE9D87B8AEBF80F90013C317F9218A9073E` |
| Corrected diagnostic | frozen manifest | NRO `F738106C724734FF6DB28818565B152A5BE318E8DF90FBA6B3871BDFCE7B7254`, ELF `24138F9138F817DD6C13BE4FA14E7AD9C54CD40773A64D3CFC943A9E39DA2464`, map `71F021050DE0EEED514F6B0854DBF968F250FA920EDAC3CDA9618E673FC219CA` |

The Recompile checkpoint is preserved, not rebuilt by default. It remains the
regression oracle for N06.

## 2. Native pins and licences

| Component | Pin | Licence at pin | Role |
|---|---|---|---|
| `mkst/sssv` | `1ed404c386dba09450502b96b631643e343b09e3` | CC0-1.0 (`LICENSE.md`) | **Production game source**, out-of-tree |
| `mkst/sssv` previous reference | `e02cd903909083ad03d18253f7c7c4b37f4b7e4d` | CC0-1.0 | Behaviour reference used by M04 |
| `MintCarasique/libultraship-nx` | `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` (`switch`) | MIT (`LICENSE`) | **Production Switch host** |
| `MintCarasique/Shipwright-NX` | `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac` | no root licence file found | Build/startup/teardown **reference only** |
| `paulodiasred/BM64Switch` | `41ae3937a72963cc666fb9661bf82d9d7efe88a6` | no root licence at pin (recorded 2026-12-12) | Display-list / GPU-framebuffer **reference only** |
| `ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort` | `7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9` | no root licence file found; fork of `SSSV_Recomp` | Behaviour reference only; **not a source port** |

Pin verification is performed at configure time by
`switch/native/pins.cmake` (`git rev-parse HEAD` must equal the pin, otherwise
configure fails). The 1ed404c vs e02cd90 difference is two commits:

```
1ed404c Fix 3x hardcoded gsDPLoadTextureBlock addresses
e02cd90 Fixup GCC build (#168)
d2690ef Manual approval for PRs
```

A licence consequence that matters: the decomp's `lib/libultra_rom.a` is a
**MIPS binary** and cannot participate in the ARM64 link. All libultra services
must come from source (libultraship, libnx or project code).

## 3. Compile measurement

### 3.1 Command

```
aarch64-none-elf-gcc -fsyntax-only -w -x c -std=gnu17 \
  -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE \
  -D__SWITCH__ -D_LANGUAGE_C -D_FINALROM -DF3DEX_GBI -DWIN32 -DSSSV \
  -DNDEBUG -DVERSION_US -DNON_MATCHING -DAVOID_UB \
  -Wno-error=incompatible-pointer-types -Wno-error=int-conversion \
  -Wno-error=implicit-function-declaration -Wno-error=implicit-int \
  -I switch/native/compat -I <sssv> -I <sssv>/include \
  -I <sssv>/include/2.0I -I <sssv>/include/2.0 \
  -I <sssv>/src.us -I <sssv>/src.us/libultra/audio <file>
```

### 3.2 Result

| Class | Files | Result |
|---|---|---|
| Generated data segments (`src.us/data/`) | 637 | Not attempted; 573 include ROM-derived `.inc.c` from the asset pipeline (N04) |
| AL audio consumers (`core/audiomgr.c`, `libultra/audio/csplayer.c`) | 2 | Deferred to N07 (synthesis source gap) |
| Game code | 146 | **144 compile**; 2 fail on the address model |
| **Total** | **785** | |

The only header the game needs replaced is `PR/ultratypes.h`: the SGI header
types `u32`/`s32` as `unsigned long`/`long` (64-bit on AArch64). The project
replacement keeps the names and signedness with fixed-width types. Everything
else - `ultra64.h`, `PR/os.h`, `PR/gbi.h`, `PR/sched.h`, the game headers - is
the pinned checkout's own, which keeps the display-list macros and struct
layouts exactly as the original build.

GCC 16 promotes several historical type mismatches to errors. They are demoted
(`-Wno-error=...`), not hidden; the build log keeps the warnings. The decomp's
own Makefile compiles with `-Wno-int-conversion` for the same reason.

### 3.3 The two failures (address-model evidence)

```
overlay1_6384F0.c:970: error: passing argument 1 of 'func_8013328C'
  makes pointer from integer without a cast
overlay2_78E970.c:17: error: initialization of 'int' from 's32 *'
  makes integer from pointer without a cast
```

Both store a pointer in a 32-bit field, which was harmless on the N64 and is
not on AArch64. This is the N04 boundary: game-visible memory must live in a
32-bit arena (or carry an explicit arena base), and these two sites must be
expressed in that model. They are **not** fixed with a cast.

## 4. libultra surface

SSSV calls 37 `os*` entry points. libultraship-nx at pin `90af8e5` provides 24
of them. The project implements the remaining 13 in
`switch/native/src/libultra_compat.c`, compiled as C against the game's SDK
headers so the call ABI matches:

`osInitialize`, `osContSetCh`, `osCreateScheduler`, `osCreateThread`,
`osDpSetStatus`, `osLogEvent`, `osPfsInit`, `osScAddClient`, `osScGetCmdQ`,
`osSetThreadPri`, `osStartThread`, `osSyncPrintf`, `osVirtualToPhysical`.

Two boundary decisions are recorded in `switch/native/compat/README.md`:

- `osVirtualToPhysical()` **fail-closed**: a host pointer above 4 GiB logs and
  exits instead of truncating. Display lists and segment pointers are 32-bit;
  silent truncation would corrupt the frame with no diagnosis.
- `PR/os.h` re-declares `bcopy`/`bcmp`/`bzero` with `int` sizes, which collides
  with newlib. `switch/native/compat/PR/os.h` renames the IDO declarations
  before including the original header; nothing in the platform calls them.

## 5. Build and link audit

### 5.1 Toolchain defect found and fixed

The existing `switch/toolchain.cmake` states `CMAKE_SYSTEM_NAME Generic`.
libultraship gates its Switch code on `NintendoSwitch`, so the native route
uses `switch/toolchain-nintendo-switch.cmake` plus
`switch/cmake/Platform/NintendoSwitch.cmake`. Two failures were measured and
fixed while wiring it:

1. `-specs=switch.specs` in both `CMAKE_EXE_LINKER_FLAGS_INIT` and the target's
   link options makes ld read the specs twice and duplicate the link script:
   `section .tls.align LMA overlaps section .text`. Fixed by stating the specs
   once, in the target.
2. devkitPro's platform module injects `-ftls-model=local-exec` into the link
   line; libnx 4.12's `switch.ld` rejects it on a PIE link. The project platform
   module omits it (the existing accepted Recompile build never used it).

### 5.2 Fresh-directory build (platform checkpoint)

```
cmake -S switch -B out/native/build-fresh-20261213 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=<abs>/switch/toolchain-nintendo-switch.cmake \
  -DSSSVNX_BUILD_GAME=OFF -DSSSVNX_NATIVE_LUS=OFF
cmake --build out/native/build-fresh-20261213
```

Result: `153` build steps, 0 errors, 144 game objects archived, audit line:

```
AUDIT phase=platform result=PASS map=sssvnx-native.map bytes=465401
```

Artifact identity:

| Item | SHA-256 |
|---|---|
| `sssvnx-native.nro` | `98B1DA95AFF02220D9C44FCDEEA9DBA43B78C25BEE269026B6114743A89E5920` |
| `sssvnx-native.elf` | `F8D0DDE9459E838C8884C3046AB5D7A1E83C233FD2314E587D144985C657BF04` |
| `sssvnx-native.map` | `BF31C662F21A24FA64E023CFDC1D8B16910A0CC81BE783863B9F2134AF75B577` |
| `sssvnx-native.nacp` | `C8C7E21B54E7403E553DB19F34BBA26108CFC2D3BE7BF3BBF9FA8157E6CBC73F` |

This image is a **platform checkpoint**: it initializes Horizon, opens nxlink,
logs the pinned identities, holds a bounded run and exits cleanly. A PASS requires
the explicit --platform-checkpoint argument; without it the image reports
SSSV_NATIVE_RESULT FAIL reason=not-wired frames=0. It does not
link the game (`SSSVNX_NATIVE_LINK_GAME=OFF`) and does not initialize
libultraship. Console execution is **NOT PERFORMED**.

### 5.3 Link guard

`switch/native/tools/audit_link.py` is a POST_BUILD step over the GNU ld map.
It fails the build if the executable contains `RecompiledFuncs`,
`RecompiledPatches`, `librecomp`, `ultramodern`, `N64ModernRuntime`, `rt64`,
`plume`, `nvk`, `libultra_rom` or `patches.bin`. In `native` phase it also
requires game objects (`/src.us/`), `libultraship`, `fast3d` and `deko3d`.
Platform phase passes today; native phase is wired but has nothing to audit
until N04 links the game.

### 5.4 Blocked: libultraship platform target

```
cmake ... -DSSSVNX_NATIVE_LUS=ON
CMake Error at .../libultraship-nx/cmake/dependencies/switch.cmake:5 (find_package):
  Could not find a package configuration file provided by "SDL2" ...
```

`C:\devkitPro\portlibs\switch` contains only `bin`: no `switch-sdl2` (and no
other portlibs). Installing devkitPro packages is an approval-gated,
system-wide action. The exact request is in §8.

## 6. Platform responsibility map

| Responsibility | libultraship-nx API | SSSV binding | Status |
|---|---|---|---|
| Engine context | `Ship::Context::CreateUninitializedInstance`, staged `Init*` | `sssv_native_lus_init()` | Written, **not compiled** (N03 gate) |
| Horizon lifecycle/window | `Fast::Fast3dWindow`, SDL2 window backend | one window, docked/handheld from the OS | Not compiled |
| Rendering | Fast3D, `gfx_deko3d` backend | game F3DEX display lists | Not compiled; GBI translation pending (N05) |
| Input | `LUS::ControlDeck` | Plus = N64 Start, Minus+ZR exit (legacy D-53) | Written as an empty deck; binding pending |
| Audio | libultraship PCM output (SDL) | original sequencer + synthesis | Blocked on synthesis source (N07) |
| Config/CVars | `Context::InitConfiguration/InitConsoleVariables` | isolated `sssv-native.json` | Written, not compiled |
| Shader compiler/cache | uam + DKSH cache (inside Fast3D) | automatic | Not compiled |
| File APIs | `Context::LocateFileAcrossAppDirs`, SDL filesystem | ROM/assets under `sdmc:/switch/sssv/` | Pending |
| ImGui | libultraship console/GUI | optional debug UI only | Not compiled |
| ResourceManager | archive/resource loading | SSSV ROM assets (N04 pipeline) | Pending; contract not yet proven to fit |
| Frame ownership | Fast3D task submission | N06 design | Pending |

## 7. What the legacy route still owns

RT64, plume, NVK, N64ModernRuntime, the RT64 patch set and the generated game
code stay as the **legacy** build (`-DSSSVNX_BUILD_GAME=ON`). They are excluded
from `all` so the default build is the native route. The frozen M04 evidence is
the regression oracle for N06 and is not rebuilt by default.

## 8. The one owner action required now

`libultraship-nx`'s Switch build needs devkitPro portlibs that are not
installed. The smallest set to attempt N03 is:

```
dkp-pacman -S switch-sdl2 switch-sdl2_net switch-zlib switch-libpng switch-glad
```

(`switch-mesa` may be needed for the SDL OpenGL fallback; `uam` and `deko3d`
are already installed.) Installing packages is approval-gated. Until then N03
cannot be compiled or run, and N05/N07/N08 stay blocked behind it.

## 9. Next actions

1. Owner decides on the `switch-sdl2` installation (§8).
2. N04: build the address model (32-bit arena / explicit base), the two
   pointer-in-s32 sites, and the 637 generated data segments from the user's
   ROM; then link the game and switch the audit to `phase=native`.
3. N03: compile and boot `lus_platform.cpp`, verify Full-Memory startup and
   `SYSTEM_DEFAULT` performance mode before the first console run.
4. N05: per-command F3DEX/Sprite2D verification and the title/Level 1
   checkpoint through the production target.

## 10. Independent code review and disposition (2026-12-13)

The new route code was reviewed read-only by the `cpp-reviewer` specialist.
Findings acted on before the recorded build:

| Severity | Finding | Disposition |
|---|---|---|
| CRITICAL | `osVirtualToPhysical` would collide with libultraship's `os_vm.cpp` definition, and the 64-bit variant would silently truncate | libultraship's copy is renamed (`osVirtualToPhysical=lus_osVirtualToPhysical`) so the project's fail-closed 32-bit implementation is the only strong symbol. Verified at configure level; **not link-tested until N03** |
| HIGH | N64 priority 0..255 was clamped, collapsing all threads to one libnx priority | scaled into 0x2C..0x3F |
| HIGH | thread table mutated without synchronization | libnx `Mutex` around lookup/insert/priority |
| HIGH | a build with no game linked still printed `RESULT PASS` | `frames_run` is counted; a PASS now requires frames > 0, or the explicit `--platform-checkpoint` opt-in used by the platform image |
| MEDIUM | audit `phase=native` required libultraship even when `LUS=OFF` | audit takes `--with-lus`; native-without-lus requires only game objects |
| MEDIUM | pin check accepted a dirty checkout and only warned on missing git | `git status --porcelain --untracked-files=no` must be empty; missing git is fatal |
| MEDIUM | `platform_switch.c` forwarded a caller format string | fixed to `%s: %s` |
| MEDIUM | `appletExit()` skipped clean shutdown | shutdown runs first |
| MEDIUM | map audit matched `/src.us/` with forward slashes only; `patches.bin` is dead | separators normalized, dead token removed. Symbol-level ELF scanning is still **not implemented**; the guard is map-text only |
| LOW | `include/2.0` is a file, not a directory | removed from the include list |
| LOW | thread stack/handle leak | recorded as a follow-up; the native game loop must own thread shutdown |
| LOW | `-Wall` was not applied although the comment claimed warnings stay visible | `-Wall` added to the game target |

The reviewer's `-idirafter` finding was investigated: removing the pair breaks
the compat translation unit (`__gnuc_va_list` from newlib's `stdio.h`), so the
pair stays. CMake's flag form for it is accepted as long as the build remains
green; the exact emitted form should be re-checked if CMake is upgraded.

Two findings remain open and are recorded rather than papered over: ELF-level
symbol scanning in the audit, and thread handle lifetime.
