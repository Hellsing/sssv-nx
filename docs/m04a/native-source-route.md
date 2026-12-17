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
| Input | `LUS::ControlDeck` + native exit poll | Plus = N64 Start, Minus+ZR exit (legacy D-53) | ControlDeck remains default-mapped; session 42 adds native 20-poll Minus+ZR user exit before each frame input pump and strips N64 R while the chord is held (A/Start preserved); `docs/HIL.md` §5.3 |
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

## 11. N03 completion and N04 boundary (2026-12-13, session 2)

Baseline: HEAD `28ddc50`, clean tree. Pins re-verified clean:
`mkst/sssv` `1ed404c`, `libultraship-nx` `90af8e5`. The owner-authorized
portlibs are present (`switch-sdl2 2.28.5-4`, `switch-sdl2_net 2.0.1-3`,
`switch-zlib 1.3.1-1`, `switch-libpng 1.6.48-1`, `switch-glad 0.1.27-1`,
`switch-mesa 20.1.0-5`, `switch-libdrm_nouveau 1.0.1-2`, `deko3d 0.5.0-1`,
`uam 1.1.0-2`), so N03 is no longer blocked on authorization.

### 11.1 The ImGui patch: actual Windows cause

`libultraship-nx` has no `.gitattributes`, so the host's global
`core.autocrlf=true` (`file:C:/Program Files/Git/etc/gitconfig`) materialises
its patch as CRLF in the worktree:

| Object | Bytes | CR/LF | SHA-256 |
|---|---|---|---|
| Git blob `HEAD:cmake/dependencies/patches/imgui-fixes-and-config.patch` (`git cat-file blob`) | 5033 | 0 / 112 | `DBFC9D146C849A594C444BC4244F23DD631806BCC2AB79762AA8631E7458BFA8` |
| Worktree file | 5145 | 112 / 112 | `9F3F01B0F197AA761A84D9D49F26ABCB052283049AC5E8F88A563581ADA96E80` |

`git ls-files --eol` reports the patch as `i/lf w/crlf attr/` (no attribute).
The fetched ImGui tree is exactly the pin
`4806a1924ff6181180bf5e4b8b79ab4394118875` (`v1.91.9b-docking`; `common.cmake`
states `GIT_TAG v1.91.9b-docking`, no override) and its four patch targets are
`i/lf w/lf attr/text`, because ImGui's own `.gitattributes` declares
`* text=auto` / `*.cpp text` / `*.h text` / `*.txt text`.

`git apply` matches context bytes exactly, so the CRLF patch fails against LF
targets. Captured with stderr (the CMake helper hides it with `ERROR_QUIET`):

```
git apply --check            -> exit 1: patch failed: backends/imgui_impl_metal.mm:18
                                          backends/imgui_impl_sdl2.cpp:845
                                          docs/CHANGELOG.txt:355
                                          imconfig.h:110
git apply --reverse --check  -> exit 1: same four files
git apply --check <canonical LF blob>                -> exit 0
git apply --check --ignore-whitespace <CRLF worktree> -> exit 0
```

The last two lines prove EOL alone is the difference. The independent host test
was right: a CRLF patch against LF targets is the failure. `git-patch.cmake`
then runs `git reset --hard` on the reused checkout before failing again, which
is why the reused FetchContent tree could never recover.

**Repair (build-scoped, both pins preserved).**
`switch/native/tools/stage_imgui.py` reads the canonical bytes out of the Git
object database (immune to worktree conversion), verifies the published
SHA-256, checks out ImGui at the pinned commit in a build-owned directory,
applies the patch explicitly, and verifies the result (reverse check, exactly
four modified files, content markers). `switch/native/CMakeLists.txt` then sets
`FETCHCONTENT_SOURCE_DIR_IMGUI`, so libultraship never runs its own patch step.
The script never resets a dirty tree, refuses a pin mismatch or tracked
modification in libultraship, and is idempotent (`staged tree already carries
the canonical patch`). Manifest: `out/native/deps/imgui-staged/manifest.json`.

### 11.2 Toolchain environment

CMake/Ninja are not on the default PATH (they live under the Visual Studio 18
BuildTools CMake extensions), and the default PATH has **no `sh` or `awk`** and
an Embarcadero `grep`. `switch/native/tools/build_native.ps1` composes, for the
configure and Ninja processes:

```
C:\Program Files\Git\cmd                  (Git for Windows; MSYS2 git reports
                                           every CRLF file as modified)
<VS BuildTools>\...\CMake\CMake\bin
<VS BuildTools>\...\CMake\Ninja
C:\devkitPro\msys2\usr\bin                (GNU sh/awk/grep)
C:\devkitPro\tools\bin
C:\devkitPro\devkitA64\bin
```

Resolved and recorded: `sh -> C:\devkitPro\msys2\usr\bin\sh.exe`
(GNU bash 5.3.20), `awk -> ...\awk.exe` (GNU Awk 5.4.2),
`grep -> ...\grep.exe` (GNU grep 3.12). CMake fails configure with
`SSSVNX_REQUIRE_MSYS2_TOOLS` if they do not resolve there.

### 11.3 uam symbol isolation verified

libultraship's `switch.cmake` pipeline (`ld -r --whole-archive`, `nm | awk |
grep | awk`, `objcopy --redefine-syms`) ran as generated, no quoting fix was
needed:

| Check | Result |
|---|---|
| `uam_all.o` / `uam_local.o` | 5,136,536 / 5,154,472 B |
| `uam_rename.txt` | 3,578 entries, 317,086 B |
| renamed private symbols in `uam_private` | 3,578 (`uamp_*`) |
| public `uam::` API retained | 3 (`init`, `compile`, `shutdown`) |
| defined globals neither renamed nor `uam::` | **0** |

### 11.4 Defects found and fixed while bringing libultraship up

| Defect | Effect | Fix |
|---|---|---|
| `__SWITCH__` was never defined for the dependency subtree | libultraship's whole Switch port compiled out: `gfx_deko3d.cpp` empty, `Fast3dWindow` would not select deko3d | `add_compile_definitions(__SWITCH__)` in `switch/CMakeLists.txt` |
| `switch-sdl2` headers resolve `<SDL2/SDL.h>`, but `SDL2::SDL2` only contributes `<prefix>/include/SDL2` | libultraship would not compile | directory-scoped `include_directories(<portlibs>/include)` |
| `interpreter.cpp` includes `<dlfcn.h>` unconditionally | no such header on Horizon | existing `switch/compat/dlfcn.h`; extended with `Dl_info`/`dladdr` (fail closed) |
| `src/fast/Fast3dWindow.cpp` needs `<deko3d.h>` | not found | directory-scoped `<libnx>/include`, plus `<libnx>/lib` link path |
| prism's `CMakeLists.txt` does `set(CMAKE_CXX_FLAGS "-Wno-narrowing")`, dropping `-fPIE` | non-PIC const data emitted relative relocations into `.rodata`; libnx `-z text` failed with "read-only segment has dynamic relocations" | `POSITION_INDEPENDENT_CODE ON` for the `prism` target |
| `imgui_impl_opengl3.cpp` and `Fast3dWindow.cpp` reference glad | undefined `glad_gl*` | link `switch-glad` (`libglad.a`) |
| `lus_platform.cpp` included `<switch.h>` before libultraship | `s64`/`u64` typedef conflict (`int64_t` vs `long long`) | removed the unused libnx include |
| libzip -> newlib `arc4random` -> `getentropy` -> `_getentropy_r` | undefined reference | `_getentropy_r` added in `platform_switch.c` using libnx `randomGet` |
| `osSetThreadPri` called `threadGetHandle(Thread*)`, which libnx does not have, with a `Handle*` | implicit declaration; priority never applied | `slot->handle.handle`; `threadGetCurHandle()` for `NULL` (thread1.c:65 idles itself); result checked |
| thread handle/stack lifetime undocumented | leak on re-create; unsafe close | re-create fails closed; `sssv_native_threads_shutdown()` closes only threads that signalled completion within 250 ms |
| link audit matched `nvk` inside deko3d's legitimate `NvKind` | false failure | boundary-aware patterns for `rt64`/`plume`/`nvk`; long tokens unchanged |

### 11.5 N03 proof

```
switch/native/tools/build_native.ps1 -Fresh -NoBuild -BuildDir out/native/build-n03 \
  -Seed <existing imgui clone>
switch/native/tools/build_native.ps1 -NoConfigure -BuildDir out/native/build-n03
switch/native/tools/build_native.ps1              -BuildDir out/native/build-n03   # reconfigure + build, same dir
```

Fresh configure from an empty directory: 100.6 s, `Configuring done`,
`Generating done`. Full build in a second empty directory
(`out/native/build-n03-final`): **627 steps, 0 errors**, including libultraship
+ ImGui + SDL2 + glad + deko3d + uam + libzip + spdlog + prism + monocypher +
`lus_platform.cpp`; `AUDIT phase=platform result=PASS`. Reconfigure and rebuild
in the same directory: `AUDIT phase=platform result=PASS`, exit 0.

Authoritative artifacts (final fresh directory):

| Artifact | SHA-256 |
|---|---|
| `sssvnx-native.nro` | `9E573D22C4398188E48F5973BD0889D4062B3EA56230CF8AC5E10129B2C37A7E` |
| `sssvnx-native.elf` | `4105334D39F21CE2870EFACEC38CA70769BBE2722CA6658086190DF568867FBB` |

The earlier `out/native/build-n03` directory (NRO
`9F06CF1193DE9FF34175DF59E36987B15561441B7200FB38B12F17DF9D3CBC51`, ELF
`0E9CC2004D8D994466EB69F6BA75D54C4616C853D54F143317D9B482D9BB7024`, map
`385EE5875C9DE9CCE2A70DF7FDEEC324F54B895EB5363A57A23921631796BA7C`, NACP
`C8C7E21B54E7403E553DB19F34BBA26108CFC2D3BE7BF3BBF9FA8157E6CBC73F`) was built
from the same sources through an incremental reconfigure; it differs only by the
embedded build-directory paths.

ELF: `ELF64`, `DYN (Position-Independent Executable)`, `Machine: AArch64`.
Symbols present: `Fast::GfxRenderingAPIDeko3d::*`, `uam::init(bool)`,
`uam::compile(uam::Stage, char const*)`, `sssv_native_lus_init/shutdown`,
`Ship::Context::CreateUninitializedInstance/InitConfiguration/InitControlDeck`.
`osVirtualToPhysical` has no reference in the platform image, so the
single-binding check is deferred to the native-phase link (it is asserted by
construction via `-DosVirtualToPhysical=lus_osVirtualToPhysical` on
libultraship).

### 11.6 N04: measured state

**Data pipeline (reproducible).** `switch/native/tools/stage_game_data.py`
verifies the ROM (8,388,608 B, XXH3-64 `912a068aadb0d0c5`), stages
`baserom.us.z64` in the out-of-tree checkout, runs splat `0.40.1` /
spimdisasm `1.40.3` twice with `fixup_tlut.py` between (the decomp Makefile's
exact sequence), and confirms the pinned checkout stays tracked-clean. Result:
**1,857** `src.us/data/inc/*.inc.c` fragments. The venv is project-local
(`out/native/tools/venv-splat310`); `pygfxd` has no wheel for Python 3.15, so
3.10 is used.

**Game code.** 146 code files: 144 compile, `entrypoint.c` is the only MIPS
assembly (`#pragma GLOBAL_ASM` of the N64 IPL entry) and is replaced by
`switch/native/src/game_glue.cpp`, which calls the game's real boot
`func_80125950` (`osInitialize` -> `clear_framebuffer` -> `init2`).

**The N05 boundary, measured.** Of 637 data segments, **579 embed
`(u32)&symbol` inside static `Gfx` initializers** (`gsSPDisplayList`,
`gsSPVertex`, `gsDPLoadTextureBlock`, ...). On a 64-bit PIE that is not a
constant, so they cannot compile, and the truncated host pointer is not the
original N64 VRAM address either. This is the display-list address-token and
translation work (N05), not a cast. `SSSVNX_NATIVE_LINK_GAME=ON` now measures
this at configure time and **fails closed**:

```
-- SSSV native: 579 of 637 data segments carry N64 display-list address tokens (N05)
CMake Error: SSSVNX_NATIVE_LINK_GAME=ON cannot complete yet: 579 of 637 ...
```

**The two pointer-in-s32 translation units, traced.**

* `overlay2_78E970.c:17` `s32 D_803B5764_7C6E14[1] = {D_803B5750_7C6E00};`
  is a 32-bit **N64 address token** table. Its only consumer is
  `empty_8037D32C_78E9DC` (`overlay2_6A6500.c:260`), an empty stub; the value is
  never dereferenced. The correct fixed-width initializer is the constant VRAM
  token (`0x803B5750`), which the symbol name already encodes.
* `overlay1_6384F0.c:970` `func_8013328C(0x2C23, ...)`: `func_8013328C` takes
  `void *object`, passes it to `get_sound_by_object_and_id(s32 arg0)`
  (`audiomgr.c:903`), which compares it with `Sound.object`, an `s32` at
  offset `0x28` (`structs.h:1080`). `newSnd.object = object;`
  (`audiomgr.c:1277`) truncates. The value is an **opaque audio-source
  identity token**, never a dereferenceable pointer. Pointer callers
  (`kangaroo.c`, `rabbit.c`, `sfx.c`) pass object addresses through the same
  boundary.

Both resolutions need the explicit token type and a source edit at the
boundary. The pinned checkout must stay clean, so this is the same
disposable-staged-copy mechanism used for ImGui; it is designed but **not yet
implemented**. No cast was papered over and no data was silently dropped.

**Scheduler gap (N05).** libultraship does not provide `osCreateScheduler`,
`osScAddClient`, `osScGetCmdQ` or `osSpTaskStartGo`; the project stub returns an
empty queue, so thread 6 has no retrace/work messages and no graphics task is
submitted. This is the next hard boundary after the display-list tokens.

### 11.7 Not performed

* No hardware run. The regular build does not yet produce a runnable game
  (N05 display-list tokens + scheduler), so the HIL path in the task is not
  reachable. Status: **NOT PERFORMED**, blocker N05.
* `osVirtualToPhysical` single-binding check: **NOT PERFORMED** (no reference in
  the platform image; deferred to the native-phase link).
* N06 frame ownership: the frozen Recompile oracle is unchanged and the native
  design is not yet exercised. **NOT PERFORMED**.

## 12. N04 asset/ROM closure, audio boundary, graphics hook (2026-12-13, session 4)

**Verified starting state.** HEAD `3dc0784f1ce26d8035eecad51a5b7192e1de70ec`, tree clean
before this session's edits. Both pins re-verified by `switch/native/pins.cmake` at
every configure: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3` and
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, both tracked-clean.
The frozen Recompile oracle sets (`out/frozen/m04-sp-trace-20261213`, 29 entries;
`out/frozen/m04-sp-drain-20261213`, 20 entries) still verify with 0 mismatches and
the generated game code still carries the baseline `D_80152EBC = 0` store. The
previous link log (`out/native/build-n05/build-log13.txt`) has exactly 169 unique
undefined symbols: 32 `img_*`, 56 AL, 81 `*_SegmentRomStart/End`, zero others.

### 12.1 ROM identity, enforced at build and boot

| Property | Value |
|---|---|
| Size | 8,388,608 B |
| XXH3-64 | `912a068aadb0d0c5` |
| SHA-256 | `B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473` |
| Header CRC1/CRC2 | read from the image and emitted into `sssvnx_rom_expected.h` |
| Name / country | `Silicon Valley` (space-padded), `E` (US) |

`gen_rom_segments.py --expected-sha256` now fails configure on any other image; a
negative run with an all-zero expected hash rejects the real ROM, so the gate is
not a recorded constant only. At runtime `rom_loader.c` re-checks size, the
big-endian PI magic, the header CRC1/CRC2, the trimmed image name and the country
code, and refuses to boot without them. The 32-byte read at offset `0x20` is
compared against the ROM bytes; the disassembly of `read_rom_header` shows the
`osRecvMesg` completion slot is 8 bytes and the header check is the tail call.

`rom_identity_test.exe` (host, MSVC) repeats the same predicates against the local
ROM: **RESULT: PASS checks=11 failures=0** (`ROM name: 'Silicon Valley' (14 bytes
trimmed, expected 14)`). This is the test that caught the previous
space-padded-vs-trimmed comparison, which would have rejected the real cartridge.

### 12.2 ROM layout: 343 segments, 686 absolute symbols

`gen_rom_segments.py` parses `sssv.us.yaml` and `sssv.us.ld` (the ld supplies the
authoritative symbol spelling and order), validates every range against the ROM,
and cross-checks all published values in `symbol_addrs.us.txt` (**20 checked, 0
mismatches**). Output: 343 segments, 686 `_<name>SegmentRomStart/End` absolute
symbols. All 81 names the old link needed are produced.

The values and the relocations were verified in the actual PIE:

* `_fontsSegmentRomStart = 0x12A390`, `_fontsSegmentRomEnd = 0x12EDC0`; the ELF GOT
  holds `90 a3 12 00 00 00 00 00` and `c0 ed 12 00 00 00 00 00` at the slots
  `font_init` loads, so the game receives the original offsets.
* The symbols are `SHN_ABS`; `readelf -r` contains no relocation against any of
  them (they are resolved at static link time).
* `font_init` passes `x0=0x12A390`, `x1=scratch`, `x2=0x4A30` to `dma_read`.

### 12.3 Assets: 332 arrays, byte-checked against the ROM

`gen_game_assets.py` materializes every non-mipmap image object the linker script
names (the current link references 32; the full set keeps future pulled objects
linkable):

| Kind | Count | Validation |
|---|---|---|
| raw (`rgba16`/`i8`/`i4`/`ia16`/`ci4`/`ci8`) | 176 | `image_converter.py` output is **byte-identical to the ROM slice** |
| RNC (`*.rgba16.rnc` etc.) | 102 | signature/method, compressed length fits the gap, header decoded size equals the declared w*h*bpp/8 |
| palettes (`*_pal`) | 54 | gap-exact big-endian TLUT slices, even length, <= 2048 B |
| total | 332 | 941,261 B |

The generated `.rodata.sssvnx_assets` was dumped from the ELF and compared to the
staged blobs: **332/332 match, 0 mismatches, 16-byte aligned**. All 218 `img_*`
identifiers referenced by the pinned C are now defined (the yaml dict form
`{ name: img/eyes, type: ci4, ... }` and the palette objects were previously
dropped silently; both are parsed now).

**RNC on LP64.** The staged `pp.h` types `ULONG` as 32 bits with a
`_Static_assert(sizeof(ULONG) == 4)`. The header offsets are therefore ID 0-2,
method 3, uncompressed size 4, compressed size 8, reserved 12-17, data 18;
`UnpackRNC` reads the sizes through member addresses, and the generator parses the
same offsets. No `sizeof(rncfile)` is used.

### 12.4 DMA boundary and the receive ABI

* `core/dma.c` is staged: the completion is received into `OSMesg mesg` (the
  original four-byte `s32` is only exact where a message word is 32 bits).
  Disassembly shows the receive slot at `sp+0x38` in a 64-byte frame.
* `osPiStartDma` treats `devAddr`/`nbytes` as unsigned cartridge offsets, checks
  the range with overflow-safe arithmetic, copies the ROM bytes unchanged, and
  posts **exactly one** completion on both success and failure (`mq == NULL`
  posts nothing). A failed read zeroes the destination, logs, and increments a
  sticky counter.
* `sssv_native_game_run_frame` fails the run when that counter is non-zero, so a
  rejected read cannot silently feed zeroed segments to the game.

### 12.5 Audio: N07 deferred, gAudioInitialized stays 0

The staged `core/thread6.c` no longer calls `initialise_audio`; it logs
`SSSV_NATIVE audio=disabled reason=n07-deferred`. Every game-facing audio entry
point guards on `gAudioInitialized` (verified in `audiomgr.c`): the unguarded
paths (`func_8013364C`, `play_sound_by_slot`, `func_8013328C`) only pass NULL
state to the no-op AL stubs. `al_stubs.c` uses the exact SDK signatures, including
the library-internal `__` functions from `seqp.h`/`cseq.h` (the previous
`u8`/`s32` mismatches were corrected against those headers). Initialisation and
synthesis stubs abort visibly if called; runtime no-ops return safe values.
`--gc-sections` removed 44 of the 56 stub definitions and the whole inactive AL
closure; 12 runtime no-ops remain. No PCM output exists on this route.

### 12.6 Graphics hook

`sssv_native_gfx_submit_task` (worker) converts the game's `OSScTask`, translates
the 8-byte GBI1 stream to 16-byte `F3DGfx` packets, and hands one job to the main
thread, which owns the Horizon window. The worker blocks until the main thread
reports the consumer result; only then is the task's done message posted. A
failure returns non-zero, the worker does not retire the task, and the run ends
with a named reason instead of advancing.

Fixed against the independent review before the final build:

| Finding | Fix |
|---|---|
| opcode pre-scan read the low byte of `w0` | `w0 >> 24`, the interpreter's own extraction |
| `is_s2dex_ucode` was null, so every `G_LOAD_UCODE` failed translation | classifier compares the text pointer with the game's S2DEX identifiers |
| `K0_TO_PHYS` still masked host pointers to 29 bits | staged `R4300.h` interns the full pointer as a token |
| dict-form images and palettes never generated | yaml `name` normalized to `path`; 54 TLUTs generated |
| a not-ready window returned success without executing | bounded retry, then failure; a frame is retired only after `DrawAndRunGraphicsCommands` returns true |
| pending job at shutdown could block the worker forever | `sssv_native_gfx_job_abort` before renderer teardown |
| two producers could overwrite one result | explicit producer guard |
| idle frames never pumped window events | `HandleEvents()` on pump timeout |

The opcode scan reports the first unsupported command. F3DEX unknown commands are
recorded and execution continues (the interpreter drops only that command); S2DEX
is **fail-closed** with the exact opcode because the pinned Fast3D tree has no
`SPRITE2D_BASE/SCALEFLIP/DRAW` handlers.

**CPU-visible framebuffer: not implemented.** Fast3D owns the presented surface;
the game's RDRAM framebuffer (`gFramebuffer[0/1]`) is not written back, so the
transition `memcpy` and any CPU pixel read are unsupported. This is logged once as
`SSSV_NATIVE_GFX fb_cpu=unavailable owner=fast3d` and is not claimed as rendered.

### 12.7 Build and audit

Fresh directory `out/native/build-n05g`, configured and built with the recorded
`switch/native/tools/build_native.ps1 -LinkGame` path (PATH composition unchanged):

```
SSSV_NATIVE_ROM_SEGMENTS segments=343 assets=3510 images=332 published_checked=20
SSSV_NATIVE_ASSETS raw=176 rnc=102 palette=54 bytes=941261
AUDIT phase=native result=PASS
```

| Artifact | SHA-256 | Bytes |
|---|---|---|
| `sssvnx-native.nro` | `F0698BBB6967A259B69CFEA6B6983BD0A12EB07003E6FF6C6F85DDFEA85F36DC` | 12,296,248 |
| `sssvnx-native.elf` | `6791F70F08ADBC454965BC4013453BA900C75FCF8D0E57227237FB074D47BB36` | 26,318,376 |
| `sssvnx-native.map` | `9BEF352B64A8EC4DA9C7C5C29FD75A072B4CA5DD99A8CEB37589E322F71995EB` | 14,655,004 |

ELF: `ELF64`, `DYN (Position-Independent Executable)`, `Machine: AArch64`. `nm -u`
reports **0** undefined symbols; 332 `R img_*` and 686 `A _...SegmentRom...`
symbols; one strong `osVirtualToPhysical` and one `osPiStartDma`. The map contains
the game archive members (`thread6.c.obj`, `main_1050.c.obj`,
`submit_graphics_task`, `read_rom_header`), libultraship's `Fast3dWindow` /
`gfx_deko3d`, and `uam`; the audit finds no Recompile, RT64, plume, NVK or MIPS
libultra content.

Host proofs re-run: `gfx_translate_test` **44/44**, `sched_core_test` **26/26**
(includes the delayed completion and the retrace-only drain with a frame
outstanding), `rom_identity_test` **11/11**.

### 12.8 Independent review disposition

Two independent ECC agents reviewed the boundaries (build/link and
ROM/audio/graphics). Their actionable findings were all applied before the final
build except those listed as open. Notable ones:

* The ROM image-name comparison was length-limited against the padded literal and
  would have rejected the real ROM; fixed with a trimmed-length comparison and
  proven by `rom_identity_test`.
* The expected ROM hash was recorded but not enforced; SHA-256 is now enforced at
  configure (`--expected-sha256`).
* `K0_TO_PHYS`, the dict-form assets, the opcode byte and the ucode classifier
  were real defects; all fixed.
* Open: a `--whole-archive` audit would expose the 44 image symbols that the
  static archive currently hides for unpulled level/animal objects (all are now
  generated, so the next level link should resolve them); `SEGMENT_OFFSET` still
  masks an unregistered host pointer instead of failing; the stage directory is
  shared between build trees and is wiped on configure.

### 12.9 Hardware: bounded runs attempted; launch/logging boundary

The authorized HIL path was exercised with the existing exclusive lock and native
nxlink. The receiver was made ready from Sphaira (UDP discovery replied
`626f6f746e78` = `bootnx`). Raw records are preserved under `out/hil/runs/`:

| Run | Artifact | Outcome |
|---|---|---|
| `m04a-native-20261213-1` | `2C05EAE8...` | Compressed upload completed: 5,650,130 B of 12,279,864 = **46.01 %**, 481 blocks; `starting server`, `server active`; no app bytes; runner timeout 180 s; on-card hash matched. Launch unconfirmed. The earlier "NRO predated `nxlinkStdio`" sentence is **withdrawn**: `platform_switch.c` already called `socketInitializeDefault()`/`nxlinkStdio()` in the first native-route commit (`36a884c`). The `2C05...` artifact is not preserved, so its exact logging build cannot be re-inspected. |
| `m04a-native-20261213-2` | `F0698BBB...` | `Connection to <configured-switch-address> failed`; stdout empty; 2.3 s; no upload; on-card remained `2C05...`; `failureCategory=connect_failed`. This is a pre-upload connection failure, not a transfer stall. |
| `m04a-native-20261213-3` | `F0698BBB...` | Compressed upload completed: 5,653,737 B of 12,296,248 = **45.98 %**, 483 blocks; `starting server`, `server active`; no app bytes; runner timeout 300 s; on-card hash matched. This build had a duplicate `socketInitializeDefault()`/`nxlinkStdio()` in `native_main.cpp.obj` as well as `platform_switch.c.obj` (`aarch64-none-elf-nm -u`), so it is not the same logging build as the later sprite2d artifact. Launch unconfirmed. |

The sender's final percentage is **compressed bytes / original file size**,
printed after the deflate/send loop has consumed the whole file (switch-tools
`src/nxlink.c` at `22756068...`, `sendNROFile`). It is not a transfer-completion
percentage. The ~46 % values are consistent with a complete send; a fixed
5.65 MB transfer limit is not supported and is **retired**. `starting server` is
printed only after the receiver's post-rename acknowledgement and the argument
send succeed; `server active ...` is printed only after `bind`/`listen` succeed.
The observed wait is the host log listener waiting for the application
connection. The local runner records that wait as `failureCategory=timeout`; that
is the runner outcome, not a diagnosis.

After the last run Sphaira was not closed cleanly; the black screen / `0xe0ce`
capture failures that followed are that console state (owner clarification) and
are **not** app-failure evidence. The console was returned to HOME, Sphaira left
suspended, input cleared; the netloader was not verified ready at the end of that
session.

**No game boot, frame, image or progression is claimed for these runs.** The
runtime is **NOT PERFORMED** for them. The ROM's presence on the SD card is also
unverified from these runs (the app would report it in its first log line). The
next step was to restore the receiver and make one bounded attempt with the
sprite2d artifact; that is recorded in §14.5 and §15.

### 12.10 Not performed / open

* First original-game frame on hardware: **NOT PERFORMED** (deployment stall).
* S2DEX sprite executor: open; the hook fails closed with the exact opcode.
* CPU-visible RGBA5551 framebuffer write-back: open (Fast3D surface only).
* N07 synthesis/PCM: deferred; audio is disabled for this run.
* Level/overlay path: `objects.c` token conversion is staged and idempotent, but
  no level has been executed.
* `--whole-archive` link audit for the 785-member game archive: not performed.

## 13. Corrective integration pass (2026-12-13, session 5)

**Verified starting state.** HEAD `3bff27d7c535af69a6a33585cde399755a5c41f5`,
tree clean before this pass. Pins re-verified at configure:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3` and
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, both tracked-clean.
The legacy Recompile/RT64 artifact and both frozen evidence sets were not
modified. No architecture decision changed: ADR 0004 and the M04A native-source
route remain the production path.

### 13.1 ABI measurements with devkitA64

The reviewed findings were re-measured with the real target compiler
(`aarch64-none-elf-gcc 16.1.0`) and each target's actual include order and
defines. Each array below is one `sizeof()`; sizes come from
`aarch64-none-elf-nm -S` on the object.

| Type / expression | Before | After | Requirement |
|---|---:|---:|---|
| `sizeof(Gfx)` | **16** | **8** | one N64 GBI1 packet |
| `sizeof(Gsetcolor)` / `color` | **16** / **8** | **8** / **4** | one packet; colour at +4 |
| `sizeof(TexRect)` | **32** | **16** | two packets |
| `sizeof(Mtx)` game target | 64 | 64 | 4x4 s15.16 |
| `sizeof(Mtx)` libultra compat target | **128** | **64** | same ABI as the game |
| `sizeof(OSContPad)` game | 6 | 6 | N64 pad |
| `sizeof(OSScTask)` | 160 | 160 | LP64 task |
| `FrameContext.tasks[0]` | **120** | **160** | one full task per slot |
| task slot stride | **120** | **160** | no overlap |
| `offsetof(FrameContext, dl)` | **0x5A0** | **0x780** | after all 12 slots |

Root causes, each fixed at its source:

1. Staged `PR/gbi.h` still typed `Gsetcolor.color` and the four `TexRect`
   words as `unsigned long`. On LP64 that made the game's `Gfx` union 16 bytes
   while `gfx_translate.cpp` steps by 8. `gDPPipeSync` + `gSPEndDisplayList`
   therefore decoded as `E7 00 B8`. The staging transform now types both as
   32-bit.
2. `FrameContext` stored `struct031 tasks[12]` (120 bytes on LP64) while the
   game writes a 160-byte `OSScTask` through it. The stage now uses
   `u8 tasks[12][0xA0]` and `abi_game_contract.c` asserts the exact equality.
3. The libultra compatibility target searched the pinned SDK before the staged
   SDK, so `gu_compat.c` saw a 128-byte `Mtx` while the game saw 64. The staged
   headers are now the first `-idirafter` dirs for that target. CMake
   de-duplicates identical options, so each `-idirafter` is emitted as a
   `SHELL:` pair; the raw compile line shows four distinct pairs.

`switch/native/src/abi_game_contract.c` is compiled into both `sssvnx_game` and
`sssvnx_libultra_compat`. The representative devkitA64 check is:

```powershell
& C:\devkitPro\devkitA64\bin\aarch64-none-elf-gcc.exe `
  -D__SWITCH__ -D_FINALROM -DF3DEX_GBI ... `
  <game include order: compat, staged include, staged 2.0I, pinned ...> `
  -c switch/native/src/abi_game_contract.c
# pre-fix: static assertion failed: "Gfx must be the 8-byte N64 GBI1 packet",
#          "Gsetcolor must be one 8-byte packet",
#          "TexRect must be two 8-byte packets",
#          "FrameContext task storage must be exactly one OSScTask"
# compat target additionally: "Mtx must be the N64 s15.16 4x4 matrix (64 bytes)"
# post-fix: rc=0 in both targets
```

The pre-fix compile failed with exactly those assertions; the post-fix compile
passes in both.

### 13.2 Failure verdict and DMA observation

* `native_main.cpp` now computes one `SssvRunFacts` and calls the pure
  `sssv_run_verdict()`. A non-zero `sssv_native_game_run_frame()` records
  `game-run-frame` and cannot produce PASS.
* `run_state.c` is one sticky, mutex-protected first-failure record shared by
  ROM, DMA, graphics, scheduler and the main loop. The reason is copied before
  shutdown and re-read after shutdown; a teardown failure changes the final
  verdict, and the first reason is printed as `SSSV_NATIVE_FIRST_FAILURE`.
* `dma_contract.c` is the new portable PI contract. Every request posts
  **exactly one** completion, including a rejection; a rejected read zeroes the
  destination and increments a counter that `sssv_native_game_run_frame()`
  observes. The old private `s_dma_failures` is gone.
* The run loop uses a monotonic deadline and a stall watchdog
  (`--stall-seconds`, default 20). A run with zero `run_frame` calls, zero
  presented frames, an early exit, or a stall after the first frame is FAIL.
  `--platform-checkpoint` is the only way to get `PLATFORM_ONLY`, and it never
  reports `PASS`.
* Logging has one owner: `platform_init()` opens the socket and nxlink; the
  duplicate calls in `main()` were removed. `RUN_ID` is printed after logging
  exists.

### 13.3 Task, completion and controller storage

* Staged `submit_graphics_task` takes `uintptr_t data_ptr` and `void *msg`;
  the prototype, definition, call and receive path all carry the full pointer.
  `OSScTask.msg` is asserted to be pointer-width.
* The task slot is exactly 160 bytes; `sssv_native_gfx_task.c` asserts the
  `OSScTask` size, one-task slot, non-overlapping stride and `FrameContext.dl`
  position.
* The queue send result is checked in `submit_graphics_task` and in the
  scheduler worker. A full queue or a missing completion pointer records a
  failure and stops the run instead of silently losing the done message.
* The shared translation arena is protected by
  `sssv_native_gfx_job_wait_idle()`: the worker waits until the renderer has
  released the previous job before translating the next list. Two
  double-buffered frame contexts can otherwise submit a second task while the
  first display list is still owned by Fast3D.
* Controller input now has an explicit typed bridge:
  `controller_bridge.cpp` owns the 20-byte LUS `OSContPad[4]`, drains SDL on the
  renderer owner thread, and publishes four 6-byte `SssvPadInput` snapshots.
  `controller_compat.c` implements the game-ABI `osContInit`,
  `osContStartReadData` and `osContGetReadData`; the LUS copies of those three
  symbols are renamed in the CMake target. The game's 24-byte pad array can no
  longer receive an 80-byte write.

### 13.4 Scheduler drain and shutdown

* The staged `func_8012A400` now calls `sssv_native_transition_drain()`.
  It consumes up to four client messages, stops on a done, and calls the same
  `u16` counter rule the host test exercises. It no longer zeroes
  `D_80152EBC` with a frame in flight.
* `thread6` case 1 and case 2 use `sssv_sched_counter_submit` /
  `sssv_sched_counter_done`. The helpers clamp at 0/0xFFFF and record
  underflow/overflow instead of wrapping.
* `native_main` shutdown order is: abort the pending graphics job, stop and
  join the scheduler retrace/worker threads, stop the guest threads, destroy
  libultraship, then exit the platform. A thread that does not join in the
  bounded window is reported.

### 13.5 Rendering, byte order and overlays

* `gfx_translate.cpp` now accepts a `classify_ucode`, `is_big_endian` and
  `accept_opcode` callback. `accept_opcode` is called for every emitted
  command, **including nested lists**, so an unsupported opcode fails at its
  exact source offset instead of being dropped by the interpreter. The
  renderer-side pre-scan was removed. The acceptance table mirrors the pinned
  `f3dexHandlers` + `rdpHandlers` sets and is static, so the guest worker does
  not read the interpreter's mutable ucode index while the renderer runs.
* `Sprite2D` (`gspSprite2D_*`) is now a distinct microcode from `S2DEX`
  (`gspS2DEX_fifo_*`). Both fail closed at the `G_LOAD_UCODE` with a distinct
  name. The pinned Fast3D F3DEX handler has no
  `G_SPRITE2D_BASE/SCALEFLIP/DRAW` entries, and its S2DEX table uses F3DEX2
  opcode numbers while this game emits GBI1.
* ROM-loaded segment buffers (`gfxdlist`, `gfxanim`, `gfxspecific`) are
  registered as big-endian. The translator reads their lists as BE, swaps
  scalar words once, and copies/swaps BE `Vtx`, `Mtx` and viewport operands
  into the arena. A host list may still reference a BE operand and vice versa.
  The `E7 ... B8` fixture now translates to exactly `E7 B8`.
* Overlay dispatch is explicit: ID 1 selects the menu/attract entry, ID 0
  selects gameplay. The mapping is host-tested across 1 -> 0 -> 1.
* **Overlay 2 is not linked by default.** Referencing
  `func_80294E50_6A6500` pulls an incomplete overlay-2 data closure
  (`D_803B...`, `D_803A...` symbols the decomp declares but does not define).
  `SSSVNX_NATIVE_OVERLAY2_LINKED` defaults OFF; when the game selects overlay 0
  the dispatcher records `overlay2-not-linked` and returns. This is a truthful
  blocker, not a silent fallback to overlay 1.

### 13.6 Build and verification evidence

Fresh directory `out/native/build-m04a-fix`, built through
`switch/native/tools/build_native.ps1 -LinkGame`:

```
SSSVNX_BUILD_NATIVE=ON
SSSVNX_NATIVE_LUS=ON
SSSVNX_NATIVE_LINK_GAME=ON
SSSVNX_BUILD_GAME=OFF
SSSVNX_NATIVE_OVERLAY2_LINKED=OFF
AUDIT phase=native result=PASS map=sssvnx-native.map bytes=14,522,390
```

| Artifact | SHA-256 | Bytes |
|---|---|---:|
| `sssvnx-native.nro` | `940E487FC7E222CCDD2AD704FAA012A90056F9BFE49B3CAE815DCDDFB231115F` | 12,304,440 |
| `sssvnx-native.elf` | `D847B1AADC71B1D62701BB510E3E5B3D8C9FEE95C42E0FC70E0DEF026CEE83F5` | 26,769,200 |

ELF: `ELF64`, `DYN (Position-Independent Executable)`, `Machine: AArch64`.
`nm -u` reports **0** undefined symbols. The ELF contains
`sssv_native_game_boot`, `sssv_native_game_run_frame`,
`sssv_native_gfx_submit_task`, `sssv_native_overlay_frame`,
`sssv_native_scheduler_shutdown`, `sssv_native_input_pump`,
`sssvnx_gfx_register_be_range`, `sssvnx_gfx_is_big_endian`,
`sssv_native_dma_failures` and `sssv_native_gfx_classify_ucode`.
`func_80294E50_6384F0` is linked; `func_80294E50_6A6500` is intentionally
absent under the default overlay-2 gate. The map has no Recompile, RT64,
plume, NVK driver or MIPS libultra content.

Host regressions (MSVC x64, same source as the target):

```
gfx_translate_test    RESULT: PASS checks=67 failures=0
sched_core_test       RESULT: PASS checks=38 failures=0
run_verdict_test      RESULT: PASS checks=19 failures=0
dma_contract_test     RESULT: PASS checks=32 failures=0
overlay_dispatch_test RESULT: PASS checks=4  failures=0
f3dex_accept_test    RESULT: PASS checks=22 failures=0
```

The legacy N64ModernRuntime gate was verified independently: with
`SSSVNX_BUILD_GAME=OFF`, `SSSVNX_BUILD_NATIVE=OFF` and a deliberately
nonexistent `SSSVNX_N64_RUNTIME`, configure succeeds and reports the variable
unused. The frozen legacy target with `SSSVNX_BUILD_GAME=ON` still requires its
full staged RT64/shader arguments; that configuration was not re-run here.
A legacy reproduction must also pass `-DSSSVNX_BUILD_NATIVE=OFF`, because the
native route defaults ON and would otherwise require the out-of-tree pins.

### 13.7 Hardware and remaining blockers

**Hardware: NOT PERFORMED.** No NRO was transferred or launched in this pass.
The earlier ~5.65 MB reading was later shown to be a compressed-size percentage,
not a transfer limit; see §12.9. The new artifact is 12,304,440 bytes. The
receiver path's actual behavior is recorded in §12.9 and §14.5.

Open, in priority order:

1. **Sprite2D executor/translation.** Overlay 1 uses
   `init_sprite2d_render` + `draw_sprite` on the title/attract path. With the
   new fail-closed rule the first sprite frame records
   `gfx-translate` and the run ends instead of presenting a partial frame.
2. **Overlay-2 data closure.** The gameplay entry cannot be linked until the
   missing overlay-2 data symbols have definitions; the gate stays OFF and
   `overlay2-not-linked` is the runtime verdict if gameplay is entered.
3. **BE texture/font and unregistered structured buffers.** Display lists and
   `Vtx`/`Mtx`/`Vp` operands inside `gfxdlist`, `gfxanim` and `gfxspecific` are
   handled. ROM-backed texture/font bytes are copied unchanged, and any
   ROM-derived structured buffer copied elsewhere is still treated as host
   order. Both remain unverified (R42).
4. **CPU-visible RGBA5551 framebuffer.** deko3d's
   `ReadFramebufferToCPU` exists, but the interpreter exposes no game-frame
   accessor and the readback is an internal-resolution copy, not a 320x240
   downsample. `fb_cpu=unavailable` remains truthful. `game_frames` counts
   Fast3D-executed/presented frames, not content-verified pixels.
5. **Hardware acceptance.** Boot, first presented frame, input and overlay
   progression are all unverified on the physical console.

### 13.8 Next action

Implement Sprite2D as a translator expansion to standard F3DEX/RDP commands
(texture load + scaled/flipped textured rectangle), host-test it against the
overlay-1 sprite shape, then rebuild and run one bounded title-only session
through the authorized nxlink path. Do not attempt a gameplay run until the
overlay-2 data closure is defined.

---

## 14. Sprite2D expansion and the first title-screen build (2026-12-13, session 6)

**Verified starting state.** HEAD `3305d5b1d2d0931a52ead8d68f99db5297cd961f`,
tree clean before this pass; the corrective commits `a3e5fbd` and `92f0f2d`
are preserved. Pins re-verified clean at configure: `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` and `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`. ADR 0004, the legacy
Recompile/RT64 artifact and both frozen evidence sets are unchanged.

### 14.1 The two reproduced gaps

The host fixture `switch/native/tests/sprite2d_producer.c` compiles the staged
2.0I GBI macros (the same headers the game target compiles) and emits into a
synthetic list. Fed to the production translator with the real static
`AcceptF3dexOpcode` table:

| Producer | Emitted bytes | Reviewed failure |
|---|---|---|
| `gSPTextureRectangle` + `gSPEndDisplayList` | `E4 B4 B3 B8` | `G_SCALAR opcode 0xB3 is not supported ... offset=0x10` |
| `gSPScisTextureRectangle` + end | `E4 B4 B3 B8` | same |
| `gSPTextureRectangleFlip` + end | `E5 B4 B3 B8` | same |
| Sprite2D BASE/SCALEFLIP/DRAW + end | `09 BE BD B8` | `Sprite2D microcode is not supported by the pinned GBI1 Fast3D handler` |
| F3DEX `gSPCullDisplayList`/`gSPPopMatrix` | `BE ... BD ...` | forwarded, proving the collision |

The staged macro evaluates `pkt` once per internal use, so the real
`gSPTextureRectangle(p++, ...)` sender advances three packets. The pinned
interpreter (`src/fast/interpreter.cpp:4475` `gfx_tex_rect_and_flip_handler_rdp`)
reads the next two packets as payload; the translator was treating the third
packet's `B3` byte as a command. `sizeof(uSprite)` and the BASE DMA length are
both **32** on LP64.

### 14.2 What was implemented

* **Three-packet TEXRECT unit.** `E4`/`E5` reads the next two packets from the
  same source list, requires `G_RDPHALF_1` then `G_RDPHALF_2` (with the list's
  byte order), and emits all three as a unit. Only the command is offered to
  the acceptance table. Standalone `B3` stays rejected; `B4 AF` remains the
  consumed ucode-load pair; `E4 B4 AF` is a malformed unit. Truncated, malformed
  and nested units fail at the exact offset.
* **Separate source microcode state.** `Context.microcode` is F3DEX or Sprite2D,
  inherited by nested lists and changed only by a classified `G_LOAD_UCODE`.
  S2DEX and unknown ucodes fail closed; the boolean classifier fallback was
  removed (an unclassified load cannot silently become F3DEX). The output is
  always F3DEX/RDP: no `09`/`BE`/`BD` is ever emitted. Under F3DEX the same bytes
  remain `G_CULLDL`/`G_POPMTX` and `09` is rejected as unsupported; under
  Sprite2D they are `BASE`/`SCALEFLIP`/`DRAW`. Task-level Sprite2D is accepted
  (`gfx_submit.cpp` no longer rejects it) and the initial mode is passed to the
  translator. F3DEX -> Sprite2D -> F3DEX, repeated loads, nested switches, a
  Sprite2D-ending list and segment-based descriptors are host-tested.
* **Descriptor contract.** BASE requires the native 32-byte LP64 `uSprite`
  (length field == 32), a resolvable token, a non-null even source-image host
  pointer (`Fast3D` reads `w1 & 1` as a segmented address), a runtime descriptor
  (a ROM-backed big-endian range is rejected), an image pointer above
  `0x0FFFFFFF` (the renderer rejects lower addresses unless they are a module
  mapping), a stride >= width, in-range subimage offsets, and exactly RGBA16 or
  I8 with a null TLUT. The 32 bytes are copied at BASE time. The compat header
  stages a 32-byte copy into a 512-slot ring when the game emits BASE, so the
  guest worker reads a stable snapshot instead of the live `sprites[]` array
  that the game thread resets and rewrites every frame; this closes the
  torn-descriptor/over-read window. A 10-texel packed row (the EUR 10x12
  copyright sprite) is accepted for multi-row bands; a one-row band with a
  non-64-bit-aligned row fails closed because the importer falls back to the
  word-rounded render line. `abi_game_contract.c` asserts
  `sizeof(uSprite)==32`, `sizeof(uSprite_t)==32` and every field offset in both
  targets.
* **DRAW expansion.** One DRAW becomes bounded `G_SETTIMG` + `G_SETTILE` (load
  tile 7 at tmem 0) + `G_LOADTILE` + `G_SETTILE` (render tile 0) +
  `G_SETTILESIZE` + `G_TEXRECT`/payload units. The scale is the encoded s5.10
  value; the position is signed 10.2; stride and subimage offsets select the
  source rows/columns; X and Y flips are independent negative `dsdx`/`dtdy`
  (never `TEXRECTFLIP`, whose interpreter path also exchanges the axes). The
  bands are screen-space, share exact edges, include up to two guard rows for
  Y-scaled/off-scanline sprites, and each load is at most 4 KiB. The current
  `G_SETSCISSOR` is tracked and the destination is clipped to it and to the
  12-bit unsigned range Fast3D reads; a fully clipped draw emits no rectangle.
  The surrounding scissor, filter, prim/env colour, alpha, depth source, render
  mode and primitive depth are preserved by the ordinary stream.
* **Memory and diagnostics.** Every emitted packet (including TEXRECT payloads)
  is checked against the 1 MiB arena together with nested copies, big-endian
  operands, alignment and the 0xDD header. A failure restores `*arena_used` and
  returns no list. `TranslatedList` now reports `sprite_draws`,
  `sprite_rectangles`, `output_packets` and `arena_peak_words`; `gfx_submit`
  prints `SSSV_NATIVE_GFX_SPRITE_LIST` per sprite-bearing task and
  `SSSV_NATIVE_GFX_SPRITE_PRESENTED` only after Fast3D executed and presented
  the frame, plus aggregate totals in `SSSV_NATIVE_GFX_REPORT`.
* **Threading unchanged.** The translator still runs on the guest scheduler
  worker; Fast3D/deko3d execute only on the renderer owner. `wait_idle`, the
  single completion after execution, shutdown and the sticky verdict are
  unchanged. The descriptor is copied at translation; the image bytes are read
  by Fast3D from the game's asset buffer and are not converted (RGBA16 is the
  cartridge's big-endian byte stream; I8 is bytewise).

### 14.3 Host proof

The new `sprite2d_path_test` uses the real staged producers, synthetic
descriptors/images and the production translator:

```
RESULT: PASS checks=68  failures=0     # gfx_translate_test
RESULT: PASS checks=200 failures=0     # sprite2d_path_test
RESULT: PASS checks=38  failures=0     # sched_core_test
RESULT: PASS checks=19  failures=0     # run_verdict_test
RESULT: PASS checks=32  failures=0     # dma_contract_test
RESULT: PASS checks=4   failures=0     # overlay_dispatch_test
RESULT: PASS checks=22  failures=0     # f3dex_accept_test
```

The sprite proof covers exact emitted fields (SETTIMG width-1, tile 7/0 at
tmem 0, LOADTILE/SETTILESIZE ranges, TEXRECT coordinates and deltas), 320x240 at
1:1 (38 six-row bands, exact scissored tiling, 3,840 B loads), 160x128 scaled to
320x241 (13 guard-row bands, fractional top clip `ult=135`), 256x128 scaled to
256x126 at (32,32) (22 bands, top guard row `ult=32`), I8, one-row sprites, a
2x shrinking flipped sprite, repeated draws (a load before every rectangle), a
rewritten descriptor, two descriptors in one list, a segmented descriptor,
malformed/truncated/nested units, standalone B3, the F3DEX/Sprite2D/CULLDL
matrix, invalid scales/flips/descriptors, the `draw_chunked_image` regression,
and arena exhaustion with restore. No raw `09`/`BE`/`BD` reaches the output.

The pinned `ImportTextureRgba16` byte order is mirrored with known colours
(`F8 01` -> red/alpha, `07 C1` -> green/alpha); the host cannot execute the
interpreter, so this is a source-derived oracle. `aarch64-none-elf-gcc` with the
game's real flags compiled a probe that asserts `sizeof(uSprite)==32` and emits
`mov w0, #0x20` for the BASE length.

### 14.4 Build

Fresh directory `out/native/build-m04a-sprite2d` through
`switch/native/tools/build_native.ps1 -LinkGame`, 1,290 initial build steps; the descriptor-staging rebuild completed 792 steps:

```
SSSVNX_BUILD_NATIVE=ON
SSSVNX_NATIVE_LUS=ON
SSSVNX_NATIVE_LINK_GAME=ON
SSSVNX_BUILD_GAME=OFF
SSSVNX_NATIVE_OVERLAY2_LINKED=OFF
AUDIT phase=native result=PASS map=sssvnx-native.map bytes=14524397
nm -u = 0
```

| Artifact | SHA-256 | Bytes |
|---|---|---:|
| `sssvnx-native.nro` | `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE` | 12,312,632 |
| `sssvnx-native.elf` | `CDBEFA39003E7AACBD369A227DF54A7DAA89CE7D1E1E00191EC80A3EAFDBC1FE` | 26,816,208 |
| `sssvnx-native.map` | `9908BE5DF0AA0C9E95CDE7FE20045550C0E4EEE1EF78712359D1BA581153F62C` | 14,688,430 |

ELF64/DYN/AArch64. `nm` finds `draw_sprite`, `init_sprite2d_render`,
`init_sprite2d_render_zdepth`, `guSprite2DInit`, `func_8012A400`,
`sssv_native_gfx_submit_task`, `sssvnx_sprite_stage`, `sssv_native_gfx_report`,
`sssv_native_gfx_classify_ucode`, `sssv_native_overlay_frame` and
`sssv_native_game_boot`. `abi_game_contract.c` compiled into both
`sssvnx_game` and `sssvnx_libultra_compat`. Overlay 1 is linked; overlay 2 is
intentionally absent (`overlay2-not-linked`).

### 14.5 Hardware

**One bounded title-only session attempted; host transfer complete, no application log.**

Run `m04a-sprite2d-20261213-1`, artifact `300EDE65...5EBE` (the exact NRO
above), native nxlink with live logging, `--seconds=240 --stall-seconds=30`,
exclusive lock, no input plan, 300 s bounded runner. The sender completed the
compressed upload (`5,660,625` compressed bytes = **45.97 %** of `12,312,632`;
482 blocks), received the receiver's post-rename acknowledgement, sent the
arguments, and printed `starting server` / `server active ...`. It then waited
in its log listener until the 300.3 s runner bound expired; nxlink exited 1.
There was no `RUN_ID`, no `RESULT` and no application log. The runner recorded
`failureCategory=timeout`, `inputCleared=true`, `processLeaked=false`; the
post-exit capture is the HOME menu with Sphaira selected.

The on-card SHA-256 check **matched the full local artifact**:
`300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE`. The file
is complete on the card. The observed wait is the host log listener, not an
incomplete upload and not a proven Sphaira launch failure. The earlier sentence
"Sphaira never launched it" is **withdrawn** for this run: the post-exit HOME
image is not launch evidence because the runner may tap HOME after a failed
capture. A later bounded run (§15) observed the app launch, so the launch path
works at least once; the failure then moved to the app's pre-marker/black-screen
path. No boot, frame, title, input or clean-exit result is claimed for this run.

Recovery: `switch_netloader_restore` failed (the first attempt returned a silent
discovery and `ok:false`; the second returned `0xe0ce`,
`foreground-unverified`); `switch_recover` then used the authorized HTTP power
restart. The console booted back (status at uptime 62 s) and then slept at HOME;
a physical wake and a Sphaira launch were required to restore the netloader.
The receiver restore was **NOT PERFORMED** at that point; the lock is released
and input was cleared. No further nxlink attempt was made in that session. The
console was later restored physically and used for the one run in §15.

Evidence: `out/hil/runs/m04a-sprite2d-20261213-1/` (`result.json`,
`nxlink.stdout.log`, `post-exit-214923.jpg`). The post-exit image has
SHA-256 `639D6E81...E28C7`, 1280x720, 2,426 distinct colours; it records the
post-exit HOME state only.

### 14.6 Remaining blockers

1. Overlay-2 data closure (gameplay entry) remains unlinked.
2. Hardware boot/first presented frame/title visibility/input/clean exit are
   **NOT PERFORMED** for the 2026-12-13 run: the host transfer completed but no
   application log arrived (§14.5). The 2026-12-14 run did launch but stayed on
   a black screen (§15). No application result is claimed.
3. The CPU-visible framebuffer remains unavailable.
4. Only a **one-row** band with a non-64-bit-aligned row is rejected (the
   importer falls back to the word-rounded render line). Multi-row packed rows,
   including the 10-wide EUR copyright sprite, are accepted. The US title
   sprites are 160/256/320 wide.
5. Image content lifetime is a game-asset invariant. The descriptor is staged
   into the 512-slot ring, but the image bytes are read by Fast3D from the
   game's fixed-size asset buffer; the translator cannot know the allocation
   size. A deliberate in-place unpack at a transition can still change the
   visible content for a frame.
6. The console was restored physically after the 2026-12-13 recovery and used
   for the one bounded run in §15; the receiver was restored to HOME + Sphaira
   afterwards. Do not repeat the deployment without a new reviewed diagnostic
   artifact and a new explicit plan. A sleeping panel still needs a physical
   wake; the harness cannot perform it.

## 15. Title-only hardware run: the app launches to a black screen (2026-12-14, session 7)

**Starting state.** HEAD `1bcdb44` (Sprite2D in `9c0217a`); the reviewed tree
was preserved. No source, pin, executable or harness change was made for this
session. The frozen artifact is `out/native/build-m04a-sprite2d/`; nothing was
rebuilt or substituted.

### 15.1 Artifact identity (verified against §14.4)

| Artifact | Path | SHA-256 | Bytes |
|---|---|---|---:|
| `sssvnx-native.nro` | `out/native/build-m04a-sprite2d/sssvnx-native.nro` | `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE` | 12,312,632 |
| `sssvnx-native.elf` | `out/native/build-m04a-sprite2d/native/sssvnx-native.elf` | `CDBEFA39003E7AACBD369A227DF54A7DAA89CE7D1E1E00191EC80A3EAFDBC1FE` | 26,816,208 |
| `sssvnx-native.map` | `out/native/build-m04a-sprite2d/sssvnx-native.map` | `9908BE5DF0AA0C9E95CDE7FE20045550C0E4EEE1EF78712359D1BA581153F62C` | 14,688,430 |

The ELF is the build-tree copy under `native/`; the build root contains the
packaged NRO and map. All three hashes match §14.4 exactly. The build cache
records `SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`,
`SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
`SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`.

**Tooling.** devkitPro `switch-tools 1.13.1-1`; the installed sender is
`C:\devkitPro\tools\bin\nxlink.exe`, 97,280 B, SHA-256
`B34E19000017F387D117A6A72328166E1DF3D939C36DF06C395C5778DCE0C263`, build
date 2024-10-23. It has no version resource; `--help` matches the upstream
option set. Sphaira is the HATS 2026-11-17 pack; sys-autopilot is the separate
1.6.0 sysmodule. Do not conflate the two.

### 15.2 Preflight

`python tools/hil/switch_hil.py self-check` returned **30/30 PASS**.
`auth-check` returned unauthenticated **401** and authenticated **200**
(`authEnforced=true`). Status: FW 22.5.0, Atmosphère 1.12.2,
sys-autopilot 1.6.0, battery 86 %, uptime 43,864 s; no reboot. The host log port
28771 was free, `out/hil/state/device.lock` was absent, and the configured host
was set. The run carries no save path or `--save-*` option; the HIL write
allowlist rejects the production save. The screenshot guard's one-shot UDP
discovery replied positively; the owner confirmed Sphaira visible with NXLink
enabled. No raw TCP probe, forced capture or input plan was used.

### 15.3 The one bounded run

Run `m04a-title-20261214-110509`, the frozen NRO, native nxlink with `-s`,
`--args "--seconds=240 --stall-seconds=30 --run-id=m04a-title-20261214-110509"`,
a 300 s host bound and the exclusive device lock. Actual argv (address redacted
as `<configured-switch-address>`):

```
nxlink -a <configured-switch-address> -s \
  -p /switch/sssvnx-game/sssvnx-native.nro \
  out/native/build-m04a-sprite2d/sssvnx-native.nro \
  --args "--seconds=240 --stall-seconds=30 --run-id=m04a-title-20261214-110509"
```

No input, no gameplay, overlay 2 disabled.

Complete raw stdout:

```
Sending /switch/sssvnx-game/sssvnx-native.nro, 12312632 bytes
5660625 sent (45.97%), 482 blocks
starting server
server active ...
```

stderr was empty. Result: timeout at 300,168 ms, nxlink exit 1,
`processLeaked=false`, `failureCategory=timeout`, `inputCleared=true`, on-card
SHA-256 `300EDE65...5EBE` equal to local. The post-exit capture failed with
`0xe0ce` (`capture failed`); the runner records that check as failed, and it is
treated as **NOT PERFORMED** for visual evidence because the capture service
could not capture the foreground app. It is not proof of sleep.

**Owner observation (named human evidence).** The NRO launched; the screen
stayed black; the app was still active after the 300 s host timeout and the
console was not asleep. The owner then closed the still-active app physically
and restored HOME + Sphaira with NXLink enabled. No title, intro or frame was
observed. There is no image because `0xe0ce` blocked capture.

### 15.4 Last confirmed steps

| Layer | Confirmed | Not confirmed |
|---|---|---|
| Host sender | complete compressed send (5,660,625 B / 12,312,632 = **45.97 %**, 482 blocks); receiver post-rename ack received; args sent; listener bound (`server active`) | whether Sphaira's `nro_verify` passed; whether `nro_launch` was called; whether the args were consumed |
| Console | NRO launched and became the foreground app (owner observation); black screen persisted; app still active after 300 s; no crash report for this run | the exact blocking call; whether `socketInitializeDefault()`/`nxlinkStdio()` failed or the app blocked before or after them |
| Application log | none; no `SSSV_NATIVE_BOOT`, `RUN_ID`, `HOLD_START`, `SSSV_NATIVE_GAME linked=yes`, `SSSV_NATIVE_VERDICT`, `RESULT`, `APP_EXIT=clean`, or sprite markers | attribution: failed log connection versus early hang; missing markers alone cannot distinguish them |
| Rendering | screen stayed black (owner observation); no `SSSV_NATIVE_GFX_SPRITE_PRESENTED` marker | whether any frame was presented; title visibility |

The app did not complete the bounded run or exit on its own. The
`--seconds=240` deadline is checked between `sssv_native_game_run_frame()`
calls; a blocking call inside initialization or the first frame can prevent it
from firing. The last confirmed app-side step is therefore "launched, no log
output, no completed frame"; it is neither "Sphaira failed to launch" nor "the
game ran".

### 15.5 Verdict and cleanup

`timeout` / **FAIL**. No `SSSV_NATIVE_VERDICT`, no `RESULT: PASS`, no
`APP_EXIT=clean`, no `SSSV_NATIVE_GFX_SPRITE_LIST`/`PRESENTED`, no title and no
confirmed presented frame. The app was closed physically; that is not an
application clean exit. Crash reports: the latest `/atmosphere/crash_reports/`
entry is 2026-12-11; no report was found for this run. The fatal-report listing
was attempted and failed with a connection reset; recorded **NOT PERFORMED**. Receiver restored: UDP discovery
ready (`bootnx`), no `nxlink` process, no device lock, input cleared. No second
run was made.

### 15.6 Corrected diagnosis

1. The 5.65 MB transfer-limit theory is **retired**. 45.97 % is compressed size
   divided by original size, printed after a complete send. The host reached
   `server active` in every attempt that connected; the wait was its log
   listener.
2. The previous "Sphaira never launched it" sentence is not supported by the
   old evidence and is **false for this run**: the owner observed the NRO
   launch. The old post-exit HOME image is not launch evidence because the
   runner may tap HOME after a failed capture.
3. The local runner's `timeout` is its own bound; it does not identify the
   console-side cause. The runner only treats `Sending ...` as readiness and
   does not parse `starting server`/`server active`
   (`tools/hil/nxlink_runner.py`); the raw stdout is the better record.
4. The earlier §12.9 table had runs 2 and 3 swapped. Run 2 was a 2.3 s connect
   failure, not a 300 s stall; run 3 carried the duplicate `nxlinkStdio` build.
   The previous comparison to the sprite2d build was therefore confounded.
5. The app's logging setup is unchecked (`platform_switch.c`);
   `SSSV_NATIVE_BOOT` is printed after `nxlinkStdio()`, and there is no durable
   pre-logging marker. The new observation proves launch, so the missing marker
   is either a logging failure or an early hang, not proof of "not launched".
6. No frame or title is confirmed; no intro, input or gameplay is claimed. The
   next work is host-side localization, not another hardware attempt.
7. An independent read-only ECC reviewer (`silent-failure-hunter`) assessed the
   four run directories and the source. It confirmed the compressed-percentage
   interpretation, identified the run 2/3 mapping error and the duplicate
   logging call in the `F069...` build, and marked "Sphaira never launched" as
   unproven for the earlier runs.

### 15.7 Next action

**One action only:** localize the launched app's pre-first-marker black-screen
hang on the host. Audit `sssv_native_gfx_job_init`, `sssv_native_platform_init`
(`socketInitializeDefault`/`nxlinkStdio`), `sssv_native_lus_init` and the first
`sssv_native_game_run_frame`; prepare a durable pre-logging marker or SD log
only in a new reviewed artifact. Do not repeat the deployment or attempt
gameplay until that artifact is reviewed.

## 16. N08 startup diagnostics, logging lifecycle and diagnostic artifact (2026-12-14, session 9)

**Starting state.** HEAD `97edab86a356536515ebee46b93b53f38797f2d6`, clean tree.
Pins re-verified clean at configure: `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`; Shipwright-NX reference
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`. Frozen title artifact re-hashed
unchanged (`300EDE65...5EBE` / `CDBEFA39...C1FE` / `9908BE5D...F62C`). No
source/pin/executable change to the legacy Recompile/RT64 oracle or overlay 2;
N07 audio remains deferred. **This pass was strictly host-side; no NRO was
deployed or launched.** Full record:
[`startup-diagnostics.md`](startup-diagnostics.md).

### 16.1 Verified blind spots and startup analysis

- `platform_switch.c` called `socketInitializeDefault()`/`nxlinkStdio()` with
  unchecked returns and printed `SSSV_NATIVE_BOOT` only afterwards; shutdown
  called `socketExit()` unconditionally and never closed a successful nxlink
  fd. Combined with no durable pre-logging marker, failed logging and an early
  hang were indistinguishable.
- `native_main.cpp` deadline starts after platform/libultraship/game boot and
  is checked only between `sssv_native_game_run_frame()` calls; the stall
  watchdog is only checked there after `game_frames > 0`. Blocking calls in
  `sssv_native_lus_init` (notably window/SDL/deko3d/shader-compiler), game boot
  or the first `RenderJob` defeat it; the 300 s host HIL bound is the external
  safety boundary. No forced termination/GPU cancellation/watchdog silo was
  added.
- The native target compiled without `SSSVNX_BUILD_ID`/pin definitions, so the
  frozen artifact reports `build=m04a-native-bringup`, pins `unknown/unknown`.
  The diagnostic target now defines and validates them.
- Upstream sources verified at pinned/installed revisions: libnx `v4.12.0`
  (`7644c9b26099aa2d2145bc72a21ee24190e92085`) startup/`userAppInit`/BSD/nxlink/
  applet/condvar; `switch-tools 1.13.1` nxlink upload semantics (compressed-size
  ratio printed after send; Sphaira supplies `_NXLINK_`); libultraship-nx
  `90af8e5` Context/Fast3dWindow/deko3d/SwitchImpl/Audio; Shipwright-NX
  `ac8b23a` InitOTR order (reference only, no code copied). Ranked hypotheses
  H1–H8 and required discriminating checkpoints are recorded in
  [`startup-diagnostics.md`](startup-diagnostics.md) §2–§4.

### 16.2 Implemented diagnostics and logging lifecycle

- Portable allocation-free `startup_diag.{h,c}` with fixed SD path
  `/switch/sssvnx-game/native-diag.log`; Switch sink in `platform_switch.c`
  uses direct libnx `fsOpenSdCardFileSystem`/`fsFs*`/`fsFileWrite(...,
  FsWriteOption_Flush)`/`armGetSystemTick` and is initialized in weak libnx
  **`userAppInit()`** after `fsInitialize`/`fsdevMountSdmc`/`__libnx_init_cwd`
  and before `.init_array` constructors. Header records schema/build/run/path;
  58 ordered checkpoints + sanitized notes; records bounded to 256 / 64 KiB;
  new run truncates stale content; open/write/limit failure is sticky,
  `sssv_diag_unavailable()` is true, and final verdict is recomputed after all
  fallible writes and before any `RESULT`/`APP_EXIT` output. No diagnostic
  writes occur after result output. Chronological first-failure ordering
  (`diag_first`) is tracked across diagnostics and run_state without blocking
  boot/frames.
- Checkpoints cover `PREMAIN`, main/arg/run-state/ROM/GFX-job init, platform
  init and auto-sleep/socket/nxlink enter-return values, every libultraship
  `Init*` step enter/return, game boot/ROM/entry, first run-frame/pump/job/
  draw-enter/reject/draw-failed and `FIRST_GRAPHICS_PRESENT` (recorded only
  after `DrawAndRunGraphicsCommands` returns true, i.e. after deko3d
  `dkQueueSubmitCommands`+`dkQueuePresentImage`+`dkQueueFlush`), precheck/
  verdict/shutdown/LUS shutdown, plus bounded notes.
- `platform_logging.{h,c}` + `platform_switch.c`: one logging owner (no
  `Ship::Switch::Init(PreInitPhase)`); exact raw `Result` for auto-sleep and
  socket init and fd/errno for `nxlinkStdio` (errno normalized to 0 on
  success); close owned nxlink fd before `socketExit()`; failed socket init
  skips nxlink and never calls `socketExit()`; nxlink failure after socket
  success releases the socket once; auto-sleep restored only if acquired;
  malformed repeat init preserves live ownership; shutdown idempotent and
  performs no diagnostic writes. **Decision:** continue startup when nxlink is
  unavailable (logging failure is recorded and is not classified as a
  game-rendering failure; durable diagnostics and verdict remain independent).
- Build identity: CMake validates `BuildId` (`[A-Za-z0-9._-]{1,64}`) and both
  40-hex pins; effective ID computed per configure; `build_native.ps1` always
  passes effective ID and validates `-BuildId`; fixed non-macro diagnostic path
  with runtime exact-path check; stdout/ROM path/log argument sanitization;
  shared validated `--run-id` parser used for header, notes, `RUN_ID` and
  `HOLD_START`. Diagnostic NACP `SSSV-NX (native diag)` / `0.1.0-m04a-diag`.
  HIL adds exact read-only `READ_FILES` entry for the diag log and write-denies
  it; game dir remains non-listable, ROM/save denied; offline suite 48 tests.

### 16.3 Host tests, build and review

TDD RED commit `bec4097`; GREEN host suite (MSVC x64, commands in
`switch/native/tests/README.md`): `gfx_translate` 68/0, `sprite2d_path`
200/0, `sched_core` 38/0, `run_verdict` 35/0, `dma_contract` 32/0,
`overlay_dispatch` 4/0, `f3dex_accept` 22/0, `startup_diag` 91/0,
`platform_logging` 61/0. HIL `python -m unittest discover -s tools/hil -p
"test_*.py"` 48 tests OK; self-check 30/30 PASS.

Fresh diagnostic build `out/native/build-m04a-diag` with
`-LinkGame -Diagnostic -BuildId m04a-diag-20261214`:
`SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`, `SSSVNX_NATIVE_LINK_GAME=ON`,
`SSSVNX_BUILD_GAME=OFF`, `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`,
`SSSVNX_NATIVE_DIAGNOSTIC=ON`; `AUDIT phase=native result=PASS map bytes
14541717`; `nm -u` = 0; ELF64 DYN AArch64; `userAppInit` occurs after
`fsInitialize`/`fsdevMountSdmc`/`__libnx_init_cwd` in `__appInit`; embedded
build/pin strings and diagnostic symbols verified; forbidden tokens
(Recompile/N64ModernRuntime/RT64/plume/NVK/Vulkan/MIPS libultra/GLideN64)
absent.

| Diagnostic artifact | SHA-256 | Bytes |
|---|---|---:|
| `out/native/build-m04a-diag/sssvnx-native.nro` | `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF` | 12,324,920 |
| `native/sssvnx-native.elf` | `CD8A8A510ED98A77E933828BB7A3629A518DAD5251BC7C2E4E64EF8EE9E6A366` | 26,896,864 |
| `sssvnx-native.map` | `B6CB40DDE181A0576AB388FAFE085A809198013C4AB8F9E28E1034CD1872B63A` | 14,705,997 |
| `sssvnx-native.nacp` | `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242` | 16,384 |

Fresh-context ECC reviews (`cpp-reviewer`, `security-reviewer`,
`code-reviewer`) found late-write false-PASS risk, build-ID cache/injection,
fail-open uninitialized/invalid configuration, stale nxlink errno, malformed
repeat init ownership loss, first-failure chronology, partial LUS cleanup,
sanitization/run-id consistency and test documentation gaps; all were fixed and
affected tests and the build rerun.

### 16.4 Boundary and next action

**Hardware: NOT PERFORMED.** No deployment, launch, title claim, frame claim or
gameplay attempt occurred; the frozen title artifact is untouched. The next
action is one bounded title-only hardware diagnostic run of the reviewed
artifact per [`startup-diagnostics.md`](startup-diagnostics.md) §10, then
classification of `/switch/sssvnx-game/native-diag.log`. N08 and M04A remain
open.

## 17. Diagnostic hardware run: no durable startup header persisted (2026-12-14, session 10)

**Starting state.** HEAD `72240cddf9845856b19c8786e0832bc592432d81`, clean;
pins verified clean (`mkst/sssv` `1ed404c...`, `libultraship-nx` `90af8e5...`,
`Shipwright-NX` reference `ac8b23a...`); diagnostic artifact hashes/sizes and
frozen title artifact hashes re-verified unchanged; no rebuild. Full record,
evidence hashes, hypothesis classifications and upstream table:
[`startup-diagnostics.md`](startup-diagnostics.md) §13.

**Preflight.** `switch_hil.py self-check` **30/30 PASS**; HIL unittest **48
tests OK**; `auth-check` 401/200; `ready --timeout 180` returned in 61 ms with
`canTransfer=true`/`netloader-ready` (FW 22.5.0, AMS 1.12.2, battery 62 %,
charging); lock absent, no nxlink process, port 28771 free. Nine native host
suites were re-run: all PASS, **551 checks total** (68/200/38/35/32/4/22/91/61);
the session-9 handoff's 1,181 aggregate was an arithmetic/reference error, not
omitted suites, and affected docs were corrected (`switch/native/tests/README.md`).
The prepared command with `--ensure` after `ready` was rejected at
`ensureNetloader` (`no_netloader` / `screen-unverified`, run
`m04a-diag-20261214-143821-j0z1`, 1.464 s, no transfer/launch) because `--ensure`
re-probes the consumed one-shot UDP discovery reply. That failed pre-deployment
attempt is preserved; the HIL procedure was corrected (`HIL.md` §11.2/§11.3):
after `canTransfer=true`, omit `--ensure`.

**The one bounded run.** `m04a-diag-20261214-143846-l2wk` on diagnostic NRO
`1CA4790D...FC2BF` (build `m04a-diag-20261214`), native nxlink to
`/switch/sssvnx-game/sssvnx-native-diag.nro`, args
`--seconds=240 --stall-seconds=30 --run-id=m04a-diag-20261214-143846-l2wk`,
host bound 300 s, no input plan. Complete send:
`5669484 sent (46.00%), 482 blocks`; `starting server` / `server active ...`;
stderr empty; on-card SHA-256 matched local. No live `RUN_ID`/`RESULT`/
`APP_EXIT`; nxlink timed out at 300,773.57 ms (exit 1, PID 19612 terminated,
`processLeaked=false`). Pre-run, immediate post-run and archived 13:58:57Z
rechecks of `/switch/sssvnx-game/native-diag.log` returned HTTP 404 `no such
file or directory`; the durable file never existed (not tail truncation: the
locally built sys-autopilot 1.6.0 source
`out/hil/build/sys-autopilot-1.6.0/source/common/files.c:312-315` returns 404
only when `stat` fails). Therefore no header, schema, run ID, sequence,
checkpoint or verdict was persisted. During recovery, every screenshot attempt
returned `0xe0ce` / `HTTP 500 capture failed` before a HOME escape; after 6 s
unavailable, automatic recovery performed an authorized HTTP power restart
(`acknowledged=true`, `bootPolls=97`, 69,729 ms), unlocked HOME, relaunched
Sphaira and restored `netloader-ready`/`canTransfer=true` with
`inputCleared=true`. Post-run CLI `clear` returned `{"ok": true}`; status
healthy (FW 22.5.0, AMS 1.12.2, battery 66 % charging in the archived check);
lock absent; no nxlink process; port free; archived
`out/hil/runs/m04a-diag-20261214-143846-l2wk/post-run-checks.txt` 7,235 B
SHA-256 `BE424ED69B698DE1FDDF80CA19907C0CF06883C1BDDD5D948F8685E7B9C39ED3`.
Crash/fatal/fatal_error listings contained no entry newer than 2026-12-11
(max mtime `1796973392`); no new report. No owner observation or in-app
screenshot for this run; `0xe0ce` is capture unavailable, not proof of sleep,
foreground app identity or black display content.

**Boundary and source correction.** Execution did not complete successful
durable diagnostic file creation in `userAppInit()`: either libnx `__appInit`
stopped before `userAppInit` (including the newly identified `__nx_win_init`
from `libnx.a(default_window.o)`, called immediately before `userAppInit`, and
the unbounded Application focus/AM-busy wait in `_appletInitialize`) or
`fsOpenSdCardFileSystem`/`fsFsCreateFile` failed or blocked inside
`userAppInit` (no file, sticky failure, app may continue). A successful
`fsFsCreateFile` would leave an existing (empty/partial) file even if
`fsFsOpenFile`/`fsFileWrite`/flush later failed, so the `stat` 404 rules those
later steps out. A launch/chainload failure is weakly possible; `0xe0ce`
capture failures plus no crash are consistent with execution but not proof of
identity or black content. All later H2–H6 subsystem hypotheses are **NOT
TESTABLE** from this run; H1 is **WEAKENED** as sole explanation; H7/pre-header,
H9 diagnostic-open failure, H10 applet focus wait, H11 `__nx_win_init` and H12
launch failure are classified in
[`startup-diagnostics.md`](startup-diagnostics.md) §13.6. No frame, title,
graphics job, present marker, input or gameplay is claimed. N08 remains open;
the frozen title artifact and legacy Recompile/RT64 evidence are untouched.

**Next action (one).** Build and review a new diagnostic artifact (new build ID)
with durable pre-`userAppInit` markers in a **distinct non-truncated bounded
stage file** (e.g. `/switch/sssvnx-game/native-boot.log`, with exact read-only
HIL allowlist and write-deny tests) at the earliest legal filesystem point in
`__appInit`, bracketing `appletInitialize`/`__nx_win_init`, capturing each init
`Result` and `diag_sink_open` Results (with a `sdmc:` devoptab fallback and
duplicate-guard verification), then run one bounded hardware diagnostic run; do
not retry or rebuild the session-10 artifact. Details and falsifiable
predictions: `startup-diagnostics.md` §13.8. No push; local changes docs only.

## 18. Session 11 - append contract fix, early `__appInit` observer, no durable boot file (2026-12-14)

**Baseline.** HEAD `1c6ba255d9bdcbba16258850e97a6eec7974ab82`, clean worktree;
pins clean (`mkst/sssv` `1ed404c...`, `libultraship-nx` `90af8e5...`,
Shipwright-NX `ac8b23a...`, libnx inspected v4.12.0 `7644c9b...`); frozen
session-10 diagnostic and frozen title artifact sets verified unchanged.

**Source fixes and design.** Horizon requires `FsOpenMode_Append` to extend a
zero-length file; `FsOpenMode_Write` alone returns `0x307202`. The direct FS
store (`platform_diag_store.c/.h`, `platform_diag_store_switch.c`) now creates
size 0 and opens with `Write|Append` (mode `0x6`), retains raw 32-bit Results
per operation, uses exact tracked offsets with `FsWriteOption_Flush`, and closes
idempotently. Host TDD RED `platform_diag_store_test` `66/14` (13 append defects
after harness assertion correction) -> GREEN `66/0`; compiled ELF shows
`#0x6`. Added `boot_diag.c/.h` (`SSSV-BOOT-DIAG v1` at fixed
`/switch/sssvnx-game/native-boot.log`, 256 records/65,536 bytes/32 pending,
bounded two open attempts, stale delete/create, sticky failures),
`early_boot_sequence.c/.h` (host-testable libnx v4.12.0 `__appInit` order and
abort result mapping; ISC notice added), and diagnostic-only strong
`__appInit`/`userAppExit` binding in `early_boot_diag.c` (early extra
`fsInitialize` paired with one balancing `fsExit`; boot store closed in
`userAppExit`; no early devoptab fallback). `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC`
is default OFF and requires `SSSVNX_NATIVE_DIAGNOSTIC=ON`; normal build keeps
libnx weak `__appInit`. `native_args.c/.h` extracts strict argument parsing and
`native_main.cpp` emits `MAIN_ENTER` only in the early diagnostic build.
`platform_switch.c` routes the native-diag sink through the corrected store and
observes raw backend events without per-record boot-trace flooding.

**HIL hardening.** Exact `/switch/sssvnx-game/native-boot.log` read allowlist;
write deny for both diagnostic logs with FAT case/trailing-dot/space alias
canonicalization; per-component ROM read alias denial and isolated-save-only
writes; strict `--seconds` validation; raw diagnostic capture before recovery
with stale identity checks. HIL tests **56 OK**, self-check **31/31 PASS**;
review findings fixed. Native host suites: **14 suites, 850 checks, 0
failures** (68/200/38/35/32/4/22/91/61/66/104/76/17/36).

**Artifact and control.** Committed code `d7093ed865dde5a0b5d1c214543b76c73dee4c2b`.
Final early artifact `out/native/build-m04a-bootdiag` (build
`m04a-bootdiag-20261214`): NRO
`59108D5F9722068C36DD4F9DC2C36E46675F6D8814A7ACFAA571762BB775E987`
12,337,208 B; ELF
`44232F1B7AFFE69FB5BC60BFAD42CB7840FA5F66C9DBA243EF9733E7326FE704`
26,990,576 B; map
`273EA2FC673B571ACA1834B09A438A1DFE7CFCAB8CDB25B70DAE2A749C12169F`
14,735,764 B; NACP
`A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378`
16,384 B; `AUDIT phase=native result=PASS`, `nm -u`=0; strong `__appInit`
`0x20720`/`userAppExit` `0x20830`; weak `__libnx_init` calls project
`__appInit`; `__appExit` calls project `userAppExit`; store mode `#0x6`;
manifest `DIAGNOSTIC_MANIFEST.txt` 4,320 B SHA-256
`740DBC109223CC584F86701FD633A47F317A3A3405B11E8C1787CB6973BB9FC5`.
Normal option-OFF control `out/native/build-m04a-bootdiag-offcheck` has weak
`__appInit` `0x2c7f0`, no early observer/boot symbols and no
`SSSV-BOOT-DIAG v1`/`native-boot.log` strings.

**Preflight incident and owner stop.** `ready --timeout 180` at 14:38:33Z
returned `ok=false`, `canTransfer=false`, `screen=unknown`,
`state=screen-unverified`, `probe=silent` in 1.489 s. The agent wrongly
escalated to `reboot --confirm`; `recovery-20261214-143840-5uqe` restarted in
58.1 s and restored HOME/Sphaira/netloader (`inputCleared=true`). The owner
explicitly prohibited further restarts (D-79; `AGENTS.md`, `HIL.md` §11.2).
No restart occurred after 14:39:34Z (status uptime 412 s at 14:46:11Z).

**Single bounded launch (owner ordered testing after the incident).** To obey
no-restart, the nxlink runner used `restore=False`/`post_capture=False`,
`ensure=False`, no input and no readiness re-probe. Run
`m04a-bootdiag-20261214-1441`: remote
`/switch/sssvnx-game/sssvnx-native-bootdiag.nro`, args `--seconds=240
--stall-seconds=30`, 300 s host bound, 14:40:40Z-14:45:41Z. Send
`5675550 B (46.00%), 484 blocks`; `starting server` / `server active ...`;
on-card SHA matched `59108D5F...E987`; no live `RUN_ID`/`RESULT`/`APP_EXIT`;
timeout 300,046 ms, exit 1, PID 8320 not leaked; stderr empty.
`/switch/sssvnx-game/native-boot.log` HTTP 404 baseline and post-run;
`/switch/sssvnx-game/native-diag.log` HTTP 404 post-run: **no accessible
diagnostic file established**. `result.json` 4,209 B SHA-256
`9AEA049A3908938B7FD15C8850CE9F723E342453CC9B96FA9A46DF2189B817EE`.
Read-only post checks at 14:46:11Z: FW 22.5.0/AMS 1.12.2, battery 74 %
charging, controller attached, uptime 412 s; crash reports 44/fatal_reports 1
newest mtime `1796973392` (2026-12-11), fatal_errors 0 (no new report);
screenshot HTTP 500 `0xe0ce capture failed`. Post-run recovery NOT PERFORMED by
design (no restart/HOME/input/restore). No frame, title, graphics, input or
gameplay claim.

**Boundary.** The early strong `__appInit` observer creates `native-boot.log`
before `appletInitialize`; no accessible file means the early boot sink never
achieved durable attach. Stop/failure is at or before successful
`fsFsCreateFile` in early `__appInit`: pre-`__appInit` launch/loader failure or
hang, `smInitialize`/early `fsInitialize` failure or block, or early SD
delete/create/open failure or block; later applet/`__nx_win_init`/`userAppInit`
hang remains possible only if early attach failed. The append-mode fix was not
exercised end-to-end on hardware because no file was created; proof remains
host tests and ELF `#0x6`. H2-H6 not testable; N08 remains open.

**Next action (one).** Host-only, no restart without fresh explicit owner
instruction: verify on-card launch/chainload path with non-restarting evidence
and design a reviewed mechanism to emit durable evidence before/without
`fsFsCreateFile`/`fsp-srv`. Do not repeat session-10/11 runs or rebuild frozen
artifacts. See `startup-diagnostics.md` §14.11.

---

## 19. Session 12 - binary audit, runtime symbol-provider defect and startup isolation (2026-12-14, host-only)

**Baseline.** HEAD `101483e63cbdb8bd8e51fe1c02ccdba2c41f5881`, clean tree;
pins clean (`mkst/sssv` `1ed404c...`, `libultraship-nx` `90af8e5...`,
Shipwright-NX reference `ac8b23a...`, libnx inspected v4.12.0 `7644c9b...`);
frozen session-10/session-11/title/legacy artifact sets verified unchanged.
**No console interaction, deployment, recovery, input or restart occurred.**

**Binary audit.** The session-11 NRO (`59108D5F...E987`) passes the pinned
libnx v4.12.0/nx-hbloader v2.4.5 loader contract: NRO0 magic; mod_offset 0xF0;
page-aligned segments text `(0,0x82F000)`, rodata `(0x82F000,0x317000)`, data
`(0xB46000,0x7A000)`; header size 0xBC0000; file size 12,337,208 with ASET/NACP
tail; BSS 0x3B9000; mapped image 0xF79000 (16,224,256 B); MOD0 self-relative
dynamic/BSS/EH fields valid; LNY0 GOT `0xB9F2C8..0xBA7640`, LNY1 RELRO
`0xB46000..0xBA8000`; 3 PT_LOAD ELF DYN AArch64; dynamic has no DT_NEEDED and
only null/section dynsym entries; `.rela.dyn` 74 inert `R_AARCH64_NONE`;
`.relr.dyn` 805 entries decoding to 30,902 aligned targets inside writable
memory (initial addends 0x1B80..0xF79000); BSS clear calls libc `memset`
(0x808F40, pure NEON/DC-ZVA, no early calls/TLS/heap); `nm -u`=0.
Largest static objects include `g_arena` 1 MiB, `D_80302E88` 710,008 B,
`gFrameContext` 496,224 B, `gfxdlist` 320,000 B, `gFramebuffer` 307,200 B,
`D_80100000` 262,144 B, ImGui font data 155,711 B `.rodata`, `gfxanim`
95,520 B, `fontbuffer` 57,008 B; image assets are read-only `.rodata`,
generated data segments writable `.data`.

**Confirmed defect.** The decomp's `src.us/core/string.c`
(`libsssvnx_game.a(string.c.obj)`) defined strong `strcat/strcpy/strncpy/strcmp/
rand` with IDO signatures and became the final providers in session-10,
session-11 and frozen-title ELFs (map/witness in
`out/native/evidence/session12-audit/`). libnx v4.12.0 `argvSetup()` expects
standard C `strncpy` returning `dst`; the game implementation leaves
`x0=dst+len`, advances argstorage by `2*len+1`, overwrites the
`__system_argv` pointer array, and leaves `argv[0]`/`argv[1]` as garbage
pointers for the session-11 args. Strong `__appInit` calls
`sssv_diag_parse_run_id(__system_argc, __system_argv, ...)` before boot-log
init/open and dereferences `argv[0]`; frozen title `main` dereferences
`argv[1]` before platform init. This is a concrete earlier failure than the
session-10/11 assumed `fsFsCreateFile` boundary; hardware confirmation is
pending (session 12 host-only).

**Correction.** `switch/native/CMakeLists.txt` renames the game copies to
`sssvnx_game_strcat/strcpy/strncpy/strcmp/rand`; `audit_link.py` now rejects
project archives as providers of critical C-runtime symbols. Corrected
artifact `out/native/build-m04a-symfix` (build ID `m04a-symfix-20261214`, same
diagnostic options): NRO
`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD` 12,337,208 B;
ELF `58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`
26,990,936 B; map
`32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`
14,742,249 B; NACP `A319F8C6...B378` 16,384 B. `AUDIT phase=native result=PASS`,
`nm -u`=0, `strncpy`/`strcmp`/`strcpy`/`strcat`/`rand` resolve to `libc.a`,
`argvSetup` calls libc `strncpy` (0x818900).

**New tooling/control/HIL.** Added read-only `audit_artifact.py` (20 synthetic
+ actual tests), minimal libnx-only C0 control
`out/native/build-m04a-control-c0` NRO
`10E23A47EE014CAB639F7BBA0585807DF435E4AFE2F72D79D89E1F939B0B5490`
182,469 B (weak libnx `__appInit`, no game/LUS/SDL/deko3d/Fast3D/Mesa/ROM;
42 core checks; bounded 5-attempt nxlink connect; protocol markers; clean
return), and D-79 fail-closed HIL enforcement (automatic recovery never
restarts; unreadable/unknown screens never authorize; timeout/restore defaults
non-restarting; manual restart requires separate `owner_authorized`; reboot NRO
blocked in generic nxlink/deploy/run-test; 71 HIL tests OK, self-check 31/31;
owner follow-up records close-app allowed for hung NRO). Full audit tables,
differential matrix C0-C5, link-only feasibility and the single recommended
next experiment are in [`startup-isolation.md`](startup-isolation.md).

---

## 20. Session 13 - hardware validation of the symbol-provider correction and ROM-open boundary (2026-12-14)

**Baseline.** HEAD `ee7363bbef48daa2f758277b754bff62ac837a4e`, clean worktree;
pins unchanged (mkst/sssv `1ed404c...`, libultraship-nx `90af8e5...`; libnx
4.12.0-1; Shipwright-NX reference `ac8b23a...`). The reviewed corrected
artifact `out/native/build-m04a-symfix` was re-hashed byte-identical to its
session-12 manifest and not rebuilt: NRO
`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`
12,337,208 B; ELF `58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`
26,990,936 B; map
`32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`
14,742,249 B; NACP `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378`
16,384 B; manifest `959F4921F11202D631FF4340ECAF7B92E7F8F54D8BC22271D06169850F4AEE53`
5,163 B. `audit_artifact.py --profile full-native --expect-build-id
m04a-symfix-20261214` PASS errors=0; `audit_link.py --phase native` PASS;
undefined symbols 0; mapped 0xF79000; RELA 74 `R_AARCH64_NONE`; RELR 805
entries / 30,902 targets. The frozen session-11 artifact still fails the
validator and link audit with the original five runtime-provider conflicts
(`rand`/`strcat`/`strcmp`/`strcpy`/`strncpy` from
`native/libsssvnx_game.a(string.c.obj)`).

**Host gates.** 15 native C++ suites total **892 checks, 0 failures**
(68/200/38/35/32/4/22/91/61/66/104/76/17/36/42); Python validator tests 21 OK;
HIL offline suite 71 tests OK; HIL self-check 31/31 PASS; all exit 0. Frozen
session-11/10/title/legacy artifacts and C0 control re-hashed unchanged.

**Independent re-verification.** The cpp-reviewer disassembled pre-fix
`argvSetup` (`0x2d2b0`) and its two call sites (`0x2d4f0`, `0x2d59c` -> game
`strncpy` `0x124a20`): game `strncpy` leaves `x0=dst+len`, the caller uses
`x0` as the stored argv pointer and next cursor (stride `2*len+1`), and the
string area overlaps the argv pointer array at `B+H`. A compiled-loop model
reproduced the recorded session-11 values exactly; for the session-13 Sphaira
argv layout pre-fix `argv[0]` became wild ASCII `0x000030333d73646e` while
`argv[1..4]` pointed at NULs. `nxlinkSetup` (called at `0x2d4a4` before
`__appInit`) read valid `argv[4]`, saw length 0 != 16, stored `argv[5]=NULL`
and returned with `__nxlink_host` zero; it did not fault for this layout.
The earliest invalid dereference was pre-fix `ssvv_diag_parse_run_id`
(`0x1b358`) on corrupted `argv[0]`, before `sssv_boot_diag_init` and file
open. In the corrected ELF `argvSetup` calls libc `strncpy` `0x818900`
(returns original `dst`); all five symbols resolve to `libc.a`; renamed
`sssvnx_game_*` helpers are compile-target wide and currently GC-discarded
(only `bzero_sssv`/`memset_bytes`/`memcpy_sssv` retained from `string.c.obj`).
Future game callers of `rand` remain bound to the preserved game
`sssvnx_game_rand` (not libc RNG) if/when linked; overlay 2 still does not
link. The staged game `strcpy` pointer-loop object disassembly is
`strb [x0],#1; ldrb [x1,#1]!; strb wzr,[x0]; ret` (equivalent semantics for
NUL-terminated game inputs). The security-reviewer independently verified
D-79 fail-closed readiness/restore, manual-restart separation, non-restarting
close-app, generic reboot-NRO rejection, and that the planned CLI procedure
has no restart-capable path; no blockers.

**Console preflight (non-restarting).** FW 22.5.0, Atmosphère 1.12.2,
sys-autopilot 1.6.0, battery 90 % (not charging), controller unattached,
uptime 5403 s; auth-check 401 unauthenticated / 200 authenticated; host port
28771 free; device lock absent; no existing `native-boot.log` or
`native-diag.log` (HTTP 404 pre-run). A non-force screenshot advisory UDP probe
received a positive Sphaira reply and consumed the one-shot discovery reply;
`ready --no-reboot --timeout 180` then observed a silent UDP probe but
returned in 1,035 ms with `ok=true`, `canTransfer=true`,
`state=sphaira-visible`, `screen=sphaira` (verified screenshot), no
input/navigation, `restartAuthorized=false`, uptime 5423 s. The previous
session's NRO was not foreground; `close-app` was not needed or invoked.

**Single hardware run `m04a-symfix-20261214-170952-1`.** Executed once on
2026-12-14 (started 16:09:52Z, completed 16:09:57Z) with `nxlink-run`:
remote `/switch/sssvnx-game/sssvnx-native-symfix.nro`, effective args
`--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-170952-1`
(runner appended the run ID once), `--log-path
/switch/sssvnx-game/native-boot.log`, host timeout 90 s, `--no-restore`, no
input plan, no ROM/save transfer. Local/on-card SHA-256 matched
`9B64D9F4...0498BD`. nxlink output: `Sending ... 12337208 bytes`,
`5676072 sent (46.01%), 484 blocks`, `starting server`, `server active ...`,
application markers, `exiting ...`; stderr `socket error 0x0 on poll`;
nxlink exit 0, `timedOut=false`, `processLeaked=false`, elapsed 4,592.41 ms,
`failureCategory=ok`; host verdict FAIL (app `RESULT: FAIL` and exact
`APP_EXIT=clean` only printed on the PASS path; application printed
`SSSV_NATIVE_APP_EXIT status=clean`). Live markers: `SSSV_NATIVE_BOOT
route=native-source build=m04a-symfix-20261214`, `SSSV_NATIVE_PINS`,
`SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssv/rom.z64 assets=sdmc:/switch/sssv/data`,
`SSSV_NATIVE_LOGGING status=connected socket_rc=0x00000000 nxlink_fd=3
errno=0 auto_sleep_rc=0x00000000`, `SSSV_NATIVE_DIAG status=ok
path=/switch/sssvnx-game/native-diag.log`, `SSSV_NATIVE_DIAG_BACKEND
open_rc=0x00000000 first_failure_rc=0x00000000 first_failure_op=0`,
`RUN_ID=m04a-symfix-20261214-170952-1`, `SSSV_NATIVE_ENGINE
libultraship=on`, SDL controller-mapping warning (non-fatal),
`SSSV_NATIVE_ENGINE context=ready backend=deko3d`, `SSSV_NATIVE_GAME
linked=yes`, `SSSV_NATIVE_ROM_REJECT reason=open
path=sdmc:/switch/sssv/rom.z64`, `SSSV_NATIVE_GAME boot=rom-rejected: open`,
zero graphics report, `SSSV_NATIVE_GAME_REPORT failures=3 first=rom-open
dma=0 rom=1`, `SSSV_NATIVE_PRECHECK FAIL reason=rom-open`, `SSSV_NATIVE_VERDICT
FAIL reason=rom-open`, `SSSV_NATIVE_RESULT FAIL`, `RESULT: FAIL`,
`SSSV_NATIVE_FIRST_FAILURE rom-open`, `SSSV_NATIVE_APP_EXIT status=clean`.

**Durable diagnostics.** `native-diag.log` was captured fresh: 3,126 B,
SHA-256 `5DE4F91AE4B39097B095A13217FEB4DFC203EE8CDDAC6BE23847C06B190F0CA2`,
header `SSSV-DIAG v1` / `BUILD=m04a-symfix-20261214` /
`RUN=m04a-symfix-20261214-170952-1` /
`PATH=/switch/sssvnx-game/native-diag.log`; 55 records `#0..#54`, monotonic
sequence and ticks (span 12,755,943), trailing newline, no partial record.
Trace: `PREMAIN` -> `MAIN_ENTER` (ARGV0 correct sdmc path) ->
`RUN_STATE_RESET` -> `ROM_PATH` -> `GFX_JOB_INIT` -> `PLATFORM_INIT`
(auto-sleep, socket, nxlink fd 3) -> `APPLET_TYPE=0`,`OP_MODE=0` ->
`LUS_INIT_ENTER` -> all nine LUS steps `RETURN value=1` (success) ->
`LUS_INIT_RETURN value=0` (success) -> `GAME_BOOT_ENTER` ->
`GAME_ROM_ENTER` -> `GAME_ROM_RETURN value=-1 extra=1` ->
`ROM_PROBLEM=open` -> `GAME_BOOT_RETURN value=1` -> `PRECHECK value=0` ->
`SHUTDOWN_ENTER` -> `LUS_SHUTDOWN_RETURN value=0` -> `SHUTDOWN_RETURN
value=0` -> `VERDICT value=0` (`FAIL`). `GAME_ENTRY_ENTER` and all graphics/
frame checkpoints are absent because boot failed closed at ROM open.
`native-boot.log` remained HTTP 404 pre-run, post-run and on manual re-read;
the early observer ran (the trace includes `PREMAIN` from `userAppInit`,
called inside the strong `__appInit` sequence), but the boot sink did not
persist; failure events are RAM-buffered when no sink attaches, so the exact
open Result is unobserved. This is a diagnostic-channel gap separate from the
proven live/native-diag execution.

**Post-run.** Crash/fatal listings newest entry remains 2026-12-11T07:16:32Z
(no new report). Post-run screenshot failed (`ConnectionResetError`, then
HTTP 500 `0xe0ce capture failed`); final foreground is not screen-verified.
Final UDP netloader probe was silent; continuous uptime 5452 s -> 5794 s
(pre-run 5403 s; no restart, no reset); device lock released; port 28771
free; no owned nxlink process; `inputCleared=true`. `--no-restore`
intentionally skipped netloader restoration; no close-app/restart was
performed. Raw evidence preserved in
`out/hil/runs/m04a-symfix-20261214-170952-1/` (`result.json` 4,327 B
`50EF2864CD855F3ABCDC77244084664417409BD94170A63B517B1330AC71CB3F`;
`nxlink.stdout.log` 1,787 B
`49B123178199FBAC4442A589A4F5F9517D02592EB878A0C206C95047B71AEC63`;
`nxlink.stderr.log` 26 B
`B2CF22C8B53F1D41222A72A5B608ED0EA0157162E85DFFF9698B5A5865607BFC`;
`native-diag.log` 3,126 B `5DE4F91A...F0CA2`).

**Conclusion.** The symbol-provider correction is hardware-validated: the
same full-game-linked image that previously produced no live or durable
evidence now reaches `main`, platform init, all libultraship `Init*` steps and
game boot with complete fresh traces. Historical missing-diagnostics/black
startup is now strongly attributable to the pre-`__appInit` argv corruption
(mechanics confirmed from compiled instructions; the old faulting instruction
was not directly observed). The new first blocker is localized to the ROM
loader: `fopen("sdmc:/switch/sssv/rom.z64","rb")` returned NULL
(`ROM_PROBLEM=open`); size/header/CRC/name/country checks were not evaluated.
`GAME_ENTRY_ENTER` was not reached; no graphics job, display list, draw,
present, frame, title, gameplay or audio synthesis was observed. The
`SSSV_NATIVE_ENGINE context=ready backend=deko3d` line is a project marker
after successful `Init*` calls, not a runtime backend query; individual early
libnx Results (including `fsdevMountSdmc`) are not durably observed because
`native-boot.log` did not persist. The established verified ROM uploader
`tools/hil/upload_game_data.py` targets `/switch/sssvnx-game/rom.z64`
(verified on-card by T06 hardware log `out/hil/runs/t06-game6-20261211-2220/boot-log.json`),
whereas the native default is `sdmc:/switch/sssv/rom.z64`; ROM presence at the
native path had never been verified. This path discrepancy is the leading
hypothesis for `fopen` failure, not proven cause: a silent `fsdevMountSdmc()`
failure also yields `fopen("sdmc:...") == NULL` with no FS call, and the early
mount Result was unobserved. No ROM upload occurred this session.

## 21. Session 14 - ROM-path hypothesis hardware-confirmed, original game entry reached, next compatibility defect localized and candidate built (2026-12-14)

**Result.** Session 14 tested the leading ROM-path hypothesis with one bounded
run of the unchanged reviewed symfix artifact
`out/native/build-m04a-symfix/sssvnx-native.nro` (build
`m04a-symfix-20261214`, NRO SHA-256
`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`,
re-hashed byte-identical; symfix ELF/map/NACP/manifest unchanged). The
read-only metadata check and the single run established three facts:
1. The verified US 1.0 ROM is present on the card at the established uploader
   destination `/switch/sssvnx-game/rom.z64` with exact identity.
2. The unchanged artifact with explicit
   `--rom=sdmc:/switch/sssvnx-game/rom.z64` loaded and validated that ROM,
   resolving session 13's `ROM_PROBLEM=open` failure as a configuration/path
   mismatch, not an `sdmc:` mount failure.
3. The original SSSV boot chain `func_80125950` then ran `osInitialize`,
   `clear_framebuffer`, and `init2`, and stopped at the first thread creation:
   `threadCreate id=1 rc=0xe001` (Kernel `InvalidPriority`) and threadStart
   `rc=0xe401` (`InvalidHandle`). This is a confirmed native libultra thread
   compatibility defect, not a ROM or renderer failure.

**Host verification and metadata-only ROM identity.** Baseline HEAD
`c39de91531722907eaf09fa87034c050eba1e8dd`, clean tree; pins verified
(mkst/sssv `1ed404c386dba09450502b96b631643e343b09e3`, libultraship-nx
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`; nx-hbloader reference
`82b95122c5ae8dc059bf23893ba7623c72c86773`; libnx installed 4.12.0-1 /
upstream `7644c9b26099aa2d2145bc72a21ee24190e92085`). Local ROM
`rom/SpaceStation Silicon Valley (USA).z64`: 8,388,608 B, XXH3-64
`912a068aadb0d0c5`, SHA-256
`B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`.
Under the exclusive device lock at 2026-12-14T17:26:34Z,
`SwitchClient.hash_file("/switch/sssvnx-game/rom.z64", expected=<local sha>)`
called `GET /files/hash?path=...` and returned
`hash=b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473`,
`size=8388608` (identity matched; metadata only, no ROM content transferred).
The deployed sys-autopilot HTTP endpoint ignores the `expected` parameter and
returns `hash` (not `sha256`); the comparison was done locally against the
verified response. Pre-flight `auth-check` returned 401 unauthenticated / 200
authenticated, version 1.6.0; `status` FW 22.5.0, Atmosphère 1.12.2, battery
76 % not charging, controller unattached, port 28771 free, device lock
absent. `ready --no-reboot --timeout 180` returned in 69 ms `ok=true`,
`ready=true`, `canTransfer=true`, `state=netloader-ready`,
`restartAuthorized=false`, no input/navigation, uptime 10,048 s.

**Pre-run logs and correction of session-13 boot-log interpretation.** The
session-13 `native-diag.log` remained 3,126 B SHA
`5DE4F91A...F0CA2`. `native-boot.log` was now readable (2,740 B SHA
`4EF3F11B287202E71F36CBE76519AA5158EBBC1C528F80BEB60CC19D471E4301`,
header `BUILD=m04a-symfix-20261214` / `RUN=m04a-symfix-20261214-170952-1`)
and contained the complete session-13 early trace `#0..#43`, including
`EARLY_FS_INIT_RETURN value=0`, `BOOT_SINK_OPEN_RETURN value=0`,
`SD_MOUNT_RETURN value=0`, `DIAG_FLUSH_RETURN value=0 extra=3126`. This
supersedes session 13's "HTTP 404 at retrieval" statement as a capture-timing
gap: the boot file became readable later. Both pre-run logs were preserved
under `out/hil/evidence/session14-preflight/` (boot 2,740 B `4EF3F11B...4301`;
diag 3,126 B `5DE4F91A...F0CA2`). `SD_MOUNT_RETURN value=0` directly records
successful `fsdevMountSdmc()`; combined with the metadata match and the
successful run below, `sdmc:` mount failure is ruled out for these artifacts.

**Single bounded hardware run `m04a-rompath-20261214-1727-1`.** Executed once
on 2026-12-14 (started 17:26:57Z, completed 17:28:03Z) with `nxlink-run`:
unchanged symfix NRO, remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, on-card SHA matched local
`9B64D9F4...0498BD`, effective arguments
`--seconds=60 --stall-seconds=30 --rom=sdmc:/switch/sssvnx-game/rom.z64
--run-id=m04a-rompath-20261214-1727-1` (runner appended run ID once), host
timeout 90 s, `--no-restore`, no input plan, no ROM/save transfer. nxlink
exit 0, elapsed 65,109.54 ms, `timedOut=false`, `processLeaked=false`,
`inputCleared=true`; stderr `socket error 0x0 on poll`. Live output:
`SSSV_NATIVE_BOOT route=native-source build=m04a-symfix-20261214`,
`SSSV_NATIVE_PINS`, `SSSV_NATIVE_LIMITS
rom=sdmc:/switch/sssvnx-game/rom.z64 assets=sdmc:/switch/sssv/data`,
`SSSV_NATIVE_LOGGING status=connected socket_rc=0x00000000 nxlink_fd=3
errno=0 auto_sleep_rc=0x00000000`, `SSSV_NATIVE_DIAG status=ok
path=/switch/sssvnx-game/native-diag.log`, `SSSV_NATIVE_DIAG_BACKEND
open_rc=0x00000000 first_failure_rc=0x00000000 first_failure_op=0`,
`RUN_ID=m04a-rompath-20261214-1727-1`, `SSSV_NATIVE_ENGINE libultraship=on`,
non-fatal SDL controllerdb warning, `SSSV_NATIVE_ENGINE context=ready
backend=deko3d`, `SSSV_NATIVE_GAME linked=yes`,
**`SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E
crc=BFE23884/EF48EAAF`**, `SSSV_NATIVE_GAME boot=func_80125950
entrypoint=native: sdmc:/switch/sssvnx-game/rom.z64`,
`SSSV_NATIVE_LIBULTRA osInitialize`, **`SSSV_NATIVE_FATAL threadCreate id=1
rc=0xe001`**, **`SSSV_NATIVE_FATAL threadStart rc=0xe401`**,
`HOLD_START=m04a-rompath-20261214-1727-1`, `SSSV_NATIVE_PROGRESS` elapsed
10/20/30/40/50 s frames 997/1995/2993/3991/4989 game_frames=0,
`SSSV_NATIVE_GFX_REPORT accepted=0 translated=0 executed=0 presented=0
dropped=0 rejected=0 frames=0 fb_cpu=untested failed=0 reason= sprite_frames=0
sprite_draws=0 sprite_rects=0 rects_max=0 arena_peak=0`,
`SSSV_NATIVE_TOKENS dynamic=0 static=60 symbols=267 big_endian=3
next=0x20000000 low_pointers=0`, `SSSV_NATIVE_GAME_REPORT failures=0
first=none dma=0 rom=0`, `SSSV_NATIVE_PRECHECK FAIL reason=no-game-frame
frames_run=5986 game_frames=0 dma=0 rom=0`, `SSSV_NATIVE_VERDICT FAIL
reason=no-game-frame frames_run=5986 game_frames=0 dma=0 rom=0`,
`SSSV_NATIVE_RESULT FAIL`, `RESULT: FAIL`, `SSSV_NATIVE_FIRST_FAILURE
no-game-frame`, `SSSV_NATIVE_APP_EXIT status=clean`. The host runner
`app_exit_clean` check is false only because native_main prints exact
`APP_EXIT=clean` on its PASS path; the application printed explicit clean exit
and nxlink exited 0 without timeout/hang.

**Fresh durable traces.** Captured `native-diag.log`: 3,491 B SHA
`89D8656060D512DEE82CAE489FD4AAC5713F256C39F129A7E775219FA5769031`,
header exact BUILD=`m04a-symfix-20261214`/RUN=`m04a-rompath-20261214-1727-1`/
PATH=/switch/sssvnx-game/native-diag.log, 61 records `#0..#60` monotonic,
final newline no partial. Key sequence: `#6 NOTE
ROM_PATH=sdmc:/switch/sssvnx-game/rom.z64`, `#7 ROM_PATH_SET value=0`,
`#41 GAME_BOOT_ENTER`, `#42 GAME_ROM_ENTER`, **`#43 GAME_ROM_RETURN value=0
extra=0`**, `#44 NOTE ROM_PROBLEM=ok`, **`#45 GAME_ENTRY_ENTER`**, **`#46
GAME_ENTRY_RETURN value=0`**, **`#47 GAME_BOOT_RETURN value=0`**, `#48
FIRST_GAME_FRAME_ENTER`, `#49 FIRST_GFX_PUMP_ENTER`, `#50
FIRST_GFX_PUMP_RETURN value=0`, `#51 FIRST_GAME_FRAME_RETURN value=0`, `#52
PRECHECK value=0` (`SSSV_RUN_FAIL`), `#53 NOTE PRECHECK_REASON=no-game-frame`,
`#54 SHUTDOWN_ENTER`, `#55 LUS_SHUTDOWN_ENTER`, `#56
LUS_SHUTDOWN_RETURN value=0`, `#57 SHUTDOWN_RETURN value=0`, `#58 NOTE
VERDICT_NAME=FAIL`, `#59 NOTE FIRST_FAILURE=no-game-frame`, `#60 VERDICT
value=0`. `native-boot.log` returned HTTP 404 in the runner's immediate
capture (same delayed-visibility behavior) and was later read successfully
under the device lock: 2,737 B SHA
`97FDD5D75AF3672A27A3D14685089E5CA63CD864ACD09C6A0BCAF5453512EA79`,
header BUILD=`m04a-symfix-20261214`/RUN=`m04a-rompath-20261214-1727-1`, 44
records `#0..#43`, including `SD_MOUNT_RETURN value=0`,
`DIAG_FILE_DELETE_RETURN value=0`, `DIAG_FILE_CREATE_ENTER`/`DIAG_FILE_CREATE_RETURN` value=0, `DIAG_FILE_OPEN_ENTER` value=6, `DIAG_FILE_OPEN_RETURN` value=0,
`DIAG_FLUSH_RETURN value=0 extra=3491`; preserved in the run directory.

**New blocker and root cause.** `sssv_native_game_boot` reached
`func_80125950`; `osInitialize` printed its marker; `init2` called
`osCreateThread(&gThread1, 1, thread1, ..., prio=10)`. libnx `threadCreate`
passed priority `map_priority(10)` through `svcCreateThread`; Atmosphere
`KService::CreateThread` returned `0xE001` = `MAKERESULT(Module_Kernel, 112
InvalidPriority)`. The failed create left no valid handle, so `osStartThread`
called `threadStart` on an invalid handle and got `0xE401` =
`InvalidHandle(114)`. `map_priority` used
`0x2C + ((255-p)*19)/256`, so N64 priorities 0-12 (including the game's
8/9/10 and `OS_PRIORITY_IDLE`) all mapped to `0x3E`. The pinned nx-hbloader
NPDM (`hbl.json`, reference v2.4.5) sets `main_thread_priority=44 (0x2C)` and
kernel flags `highest_thread_priority=59 (0x3B)` / `lowest_thread_priority=28
(0x1C)`; Atmosphere `CreateThread`/`SetThreadPriority` enforce
`process.CheckThreadPriority(priority)` (bit in priority mask) and return
`InvalidPriority` otherwise. libultraship's deko3d `ShaderCompiler::Start`
successfully uses `0x3B`, consistent with the mask. Because thread1 never
existed, thread6/7/9, `read_rom_header` DMA, scheduler threads, controllers,
EEPROM, overlay1, and graphics task production never ran; main pump ran 5,986
iterations (`FIRST_GAME_FRAME_*`, `FIRST_GFX_PUMP_*` value 0, but
`game_frames=0`), then cleanly reported FAIL `no-game-frame`. This is the
first confirmed original-game compatibility defect after ROM load.

**Permanent corrections (host, TDD `7596bb3` -> `797e2d5`).**
- ROM path: `sssvnx_rom.h` defines one authoritative
  `SSSVNX_ROM_DEFAULT_PATH "sdmc:/switch/sssvnx-game/rom.z64"` and
  `SSSVNX_ROM_PATH_MAX 256`; `native_main.cpp` and `rom_loader.c` both use it
  (no duplicate hardcoded defaults); `--rom=` override preserved;
  `sssv_native_rom_set_path` now returns int and copies only via
  `sssv_copy_bounded_path()` (reject NULL/empty/overlong with destination
  unchanged, never truncate); invalid override marks sticky
  `rom-path-invalid` and skips game boot rather than falling back silently;
  effective path is recorded (`ROM_PATH` note and `ROM_PATH_SET` return value). Raw path metadata response/recheck is archived at `out/hil/evidence/session14-preflight/rom-hash.json` (recheck 17:54:39Z identical hash/size); pinned hbl.json priority evidence at `out/hil/evidence/session14-preflight/nx-hbloader-82b95122-hbl.json` (SHA-256 `1EFEF8EDB477E36AC9D1F60F53D7EFCB03E0220276AAEB61CB67FA4C59EF4EBA`).
- Thread priority: new `native_policy.{h,c}` implements
  `sssv_map_n64_priority` within `0x1C..0x3B`, monotonic (higher N64 = lower
  numeric = higher scheduling priority): 0 -> 0x3B, 8 -> 0x3A, 9/10 -> 0x39,
  20 -> 0x38, 255 -> 0x1C; `libultra_compat.c::map_priority` delegates to it.
  `osCreateThread` clears a failed slot and records sticky `thread-create`;
  `osStartThread` unknown/start failure records `thread-start` and returns
  after `appletExit()`.
- Asset path: `options.asset_dir` (`sdmc:/switch/sssv/data`) is consumed only
  by `platform_switch.c` to print `SSSV_NATIVE_LIMITS`; no code opens/stats/
  scans it. Actual title/first-frame assets are compiled into
  `sssvnx_game_assets.s`/`sssvnx_asset_symbols.c` plus verified ROM-backed
  DMA; no asset-path defect is established and no asset pipeline was added.
- Tests: `native_policy_test.cpp` added to README; RED before implementation
  281 checks / 12 failures; GREEN 537 checks / 0 failures. Full host
  regression after change: 16 native suites **1,429 checks / 0 failures**,
  validator 21 tests OK, HIL offline 71 tests OK, self-check 31/31.

**New candidate (built, independently reviewed, NOT deployed).**
`out/native/build-m04a-rompath`, build `m04a-rompath-20261214`, source commits
`7596bb3`+`797e2d5` on base `c39de915`, configured
`SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`,
`SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
`SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`, `SSSVNX_NATIVE_DIAGNOSTIC=ON`,
`SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=ON`. Artifacts:
NRO `F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF`
12,337,208 B; ELF
`4CA4875A781EC02C8725D2DD06EF6AB1AAA7274BA3570D2D47C6E58A9A66D338`
26,992,264 B; map
`3B932E04EA73C872A4DBB5E198C996E63FEA63060EA9CEAA3E3E5ED76416BFED`
14,744,597 B; NACP `A319F8C6...B378` 16,384 B; manifest
`84E5FF64156F2673EBD2D4FC29E130215C89422403B36E987A82BAA59134B3A0`
5,171 B (`out/native/build-m04a-rompath/DIAGNOSTIC_MANIFEST.txt`).
`audit_artifact.py --profile full-native --expect-build-id
m04a-rompath-20261214` PASS errors=0; `audit_link.py --phase native` PASS
bytes=14579825; `nm -u` 0; disassembly confirms
`sssv_map_n64_priority` computes `59 - ceil(p*31/255)`; ELF contains new
default literal and no old `sdmc:/switch/sssv/rom.z64` literal; asset literal
preserved. Candidate not deployed; no hardware claim for it.

**Post-run and legacy oracle.** Post-run status uptime 10,143 -> 10,892 ->
10,908 s continuous (no restart); no new crash/fatal (newest 2026-12-11T07:16:32Z);
device lock released; port 28771 free; no nxlink process; input cleared; no
close-app; `--no-restore` skipped netloader restore. One read-only post-run
screenshot succeeded: `post-run-174111-318818.jpg` 156,536 B SHA
`FEC8B46DF89306F0FFD13523F87C409856133620017D7EA4F69DD414FD4C71D7`, 1280x720,
HOME menu with Sphaira tile selected (visual observation; not game content).
Frozen legacy Recompile oracle NRO
`7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` was not
modified or re-run; its historical title path remains the oracle reference.
Raw run evidence: `out/hil/runs/m04a-rompath-20261214-1727-1/` (`result.json`
4,228 B SHA `0C9700BA...C689F5D5`; `nxlink.stdout.log` 2,338 B SHA
`79B78295...B66B1E`; `nxlink.stderr.log` 26 B SHA
`B2CF22C8...607BFC`; `native-diag.log` 3,491 B SHA `89D86560...69031`;
`native-boot.log` 2,737 B SHA `97FDD5D7...2EA79`; post-run screenshot).
Independent ECC reviews and handoff: `out/handoffs/session-14-supervisor-handoff.txt`.

**Next action (one).** Run one bounded hardware experiment of the new
reviewed candidate `out/native/build-m04a-rompath/sssvnx-native.nro`
(`F83568B8...F41DF`, build `m04a-rompath-20261214`, unchanged, no `--rom`
override, `--seconds=60 --stall-seconds=30`, `--no-restore`, timeout 90 s)
after non-restarting readiness; expect ROM load/game entry and successful
thread1/6/7/9 creation/start, header DMA, scheduler, controller/EEPROM,
overlay 1, then first graphics task/frame or next exact blocker. Never restart
without fresh explicit owner instruction; do not deploy any other artifact
before this one.

## 22. Session 15 - priority/default-ROM candidate hardware-validated through overlay 1; main-loop hang localized and main-thread ControlDeck fix candidate built (2026-12-14)

**Result.** One bounded run of the unchanged reviewed candidate
`out/native/build-m04a-rompath` (build `m04a-rompath-20261214`, NRO
`F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF`,
12,337,208 B; ELF `4CA4875A...66D338`; map `3B932E04...16BFED`; NACP
`A319F8C6...B378`; manifest `84E5FF64...B3A0`) was made **without any
`--rom=` override** (`m04a-rompath-20261214-1836-1`). It established:
1. The permanent compiled default `sdmc:/switch/sssvnx-game/rom.z64` works on
   hardware: `SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley
   country=E crc=BFE23884/EF48EAAF`; no path override was supplied.
2. The session-14 Horizon priority defect is resolved: no
   `SSSV_NATIVE_FATAL threadCreate`/`threadStart` occurred, and the original
   game threads executed through `osInitialize`, ROM header DMA, scheduler
   creation, controllers/EEPROM reset and overlay 1 load.
3. A new blocker follows: after `SSSV_NATIVE overlay=1 linked=native` no
   further live output arrived; the main thread completed its first pump
   (`FIRST_GFX_PUMP_RETURN value=0`, `FIRST_GAME_FRAME_RETURN value=0`) then
   stopped before the 10 s progress heartbeat and produced no graphics task.
   The host timed out at 90,193.94 ms; the application did not exit.
4. A source race on the executed normal boot path in the project's controller
   bridge (guest `osContInit` calling LUS `ControlDeck::Init` while main called
   `WriteToPad`/`ReadToOSContPad`) was confirmed and corrected in TDD; it is
   the leading explanation for the hang (exact stalled point not directly
   observed; new markers will confirm). A new separately identified candidate
   `out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`) was built
   and audited, **NOT DEPLOYED** (supersedes the preserved pre-hardening
   `out/native/build-m04a-inputfix`).

**Reconciliation and host gates.** Starting HEAD
`0d6a9e2cf27f2cc5ad57853c45f39fa348e480eb`, clean. Pins clean:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`; nx-hbloader
reference `82b95122c5ae8dc059bf23893ba7623c72c86773`; libnx installed
4.12.0-1 (upstream `7644c9b26099aa2d2145bc72a21ee24190e92085`). Candidate
hashes matched the manifest; `audit_artifact.py --profile full-native
--expect-build-id m04a-rompath-20261214` PASS errors=0 (nro_bytes 12,337,208,
mapped 0x00F79000, rela 74, relr_entries 805, relr_targets 30,902);
`audit_link.py --phase native` PASS bytes=14,579,825; `nm -u` 0. ELF
contained `m04a-rompath-20261214` and the new default ROM string, no old
`sdmc:/switch/sssv/rom.z64` literal; disassembly confirmed
`sssv_map_n64_priority` used at `osCreateThread`, `osCreateScheduler` and
`osSetThreadPri`. Pre-change host gates: 16 native suites **1,429/0**;
`rom_identity_test` 11/0 (separate); validator 21 tests OK; HIL offline 71
tests OK; HIL self-check 31/31 PASS. Frozen rompath/symfix/session-11/
session-10/title/legacy/C0 artifacts re-hashed unchanged.

**Preflight and run `m04a-rompath-20261214-1836-1`.** Auth-check 401/200;
status FW 22.5.0, Atmosphère 1.12.2, sys-autopilot 1.6.0, battery 65 %,
uptime 13,430 s; device lock absent; port 28771 free. Metadata-only ROM hash
under exclusive lock via `SwitchClient.hash_file`:
`{"algorithm":"sha256","hash":"b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473","path":"/switch/sssvnx-game/rom.z64","size":8388608}`
matched local `B125BF0D...BA473`/8,388,608 and XXH3 `912a068aadb0d0c5`
(no ROM content returned/transferred). `ready --no-reboot --timeout 180` at
18:35:34Z: `ok=true`, `canTransfer=true`, `state=netloader-ready`,
`restartAuthorized=false`, uptime 14,174 s, no input/navigation. After
positive readiness the single run was launched without `--ensure`/re-probe:
remote `/switch/sssvnx-game/sssvnx-native-rompath.nro`, fresh run ID, exact
`--sha256 F83568B8...F41DF`, args
`--seconds=60 --stall-seconds=30` (runner appended run ID once; no `--rom`),
`--log-path /switch/sssvnx-game/native-diag.log`, timeout 90 s,
`--no-restore`, no input/ROM/save transfer. On-card SHA matched local.
Started 18:35:39Z; nxlink upload `5676066 sent (46.01%), 484 blocks`,
`starting server`/`server active`. Host timed out after 90,193.94 ms
(`timedOut=true`, nxlink exit 1, `processLeaked=false`, `inputCleared=true`,
`failureCategory=timeout`); no `RESULT`/`APP_EXIT`/`SSSV_NATIVE_APP_EXIT`
line. `nxlink.stderr.log` empty; `nxlink.stdout.log` 1,882 B SHA
`49012EB033599A0059CC95E7E5ABC7FD6834B54117D69343E3E9527E6B61896C`.

**Live output (all significant markers).**
```
SSSV_NATIVE_BOOT route=native-source build=m04a-rompath-20261214
SSSV_NATIVE_PINS sssv=1ed404c386dba09450502b96b631643e343b09e3 lus=90af8e5d52e0999048d5a24256c2d242e5a3a4bc
SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssvnx-game/rom.z64 assets=sdmc:/switch/sssv/data
SSSV_NATIVE_LOGGING status=connected socket_rc=0x00000000 nxlink_fd=3 errno=0 auto_sleep_rc=0x00000000
SSSV_NATIVE_DIAG status=ok path=/switch/sssvnx-game/native-diag.log
SSSV_NATIVE_DIAG_BACKEND open_rc=0x00000000 first_failure_rc=0x00000000 first_failure_op=0
RUN_ID=m04a-rompath-20261214-1836-1
SSSV_NATIVE_ENGINE libultraship=on
[2026-12-14 19:35:47.453] ... [warning] Failed to add SDL game controller mappings from "./gamecontrollerdb.txt" (Invalid RWops)
SSSV_NATIVE_ENGINE context=ready backend=deko3d
SSSV_NATIVE_GAME linked=yes
SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E crc=BFE23884/EF48EAAF
SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native: sdmc:/switch/sssvnx-game/rom.z64
SSSV_NATIVE_LIBULTRA osInitialize
SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32 name=Silicon Valley       country=E region=US
HOLD_START=m04a-rompath-20261214-1836-1
SSSV_NATIVE_LIBULTRA osCreateScheduler cmdq=8 retrace=16.666ms
SSSV_NATIVE audio=disabled reason=n07-deferred
SSSV_NATIVE_SCHED client=0 clients=1
[2026-12-14 19:35:47.894] ... [error] Could not open "./sssv-native.json.tmp" to save config
reset all data - 3
reset all data - 2
reset all data - 1
reset all data - 0
SSSV_NATIVE_OVERLAY load=1 state=linked entry=1
SSSV_NATIVE overlay=1 linked=native
```
No `threadCreate`/`threadStart` fatal; no `SSSV_NATIVE_WARN osSetThreadPri`
(and thread6 ran after thread1 lowered itself, proving the idle priority
change took effect on the single-core cooperative schedule); no
`SSSV_NATIVE_GFX`/`GFX_TASK`/`GFX_REPORT`; no `SSSV_NATIVE_PROGRESS` lines
(10 s cadence); no final report/verdict.

**Diagnostic traces.** Immediate runner capture returned HTTP 404 for both
logs, and early manual delayed reads also 404. A later delayed read under
`hil.device_lock` succeeded and the raw files were preserved:
`native-diag.log` 3,021 B SHA
`537238BC4FA89682064769E0B27834230814D0E5E0BA66B6499EB862E0769D84`
(`BUILD=m04a-rompath-20261214`, `RUN=m04a-rompath-20261214-1836-1`, exact
PATH, 52 records `#0..#51`, monotonic); `native-boot.log` 2,624 B SHA
`34FD7F5DA9514C678C82B467D3A7D2D9E5970A2449E49D4E6F0C6E9DB704240E`
(`BUILD`/`RUN` exact, 42 records `#0..#41`, `EARLY_FS_INIT_RETURN=0`,
`SD_MOUNT_RETURN=0`, `CWD_INIT_RETURN=0`, `DIAG_HEADER_WRITE_RETURN=0
extra=115`, ends `MAIN_ENTER`; the shutdown flush record is absent because
the app did not exit). Full raw traces are in
[`startup-diagnostics.md`](startup-diagnostics.md) §18, raw files in
`out/hil/runs/m04a-rompath-20261214-1836-1/` (plus `.final-delayed`
duplicates); the initial 404 remains recorded in `result.json`.

**Analysis.** The diag trace shows `#48 FIRST_GAME_FRAME_ENTER` (tick
272,945,808,418), `#49 FIRST_GFX_PUMP_ENTER` (272,945,897,543),
`#50 FIRST_GFX_PUMP_RETURN value=0` (272,947,467,043), `#51
FIRST_GAME_FRAME_RETURN value=0` (272,948,245,646) and no further record.
The first pump returned (`FIRST_GFX_PUMP_RETURN=0` means no job was consumed
within the 2 ms wait, not graphics execution; the tick delta
272,947,467,043 - 272,945,897,543 = 1,569,500 ticks at 19.2 MHz = 81.745 ms,
and `FIRST_GAME_FRAME_ENTER` -> `RETURN` spanned 2,437,228 ticks = 126.94 ms).
The app then stopped in subsequent main-loop iterations before the 10 s
progress print. Thread6 had completed
`init_controllers`, EEPROM reset and overlay 1 load around this period; the LUS
config-save error came from `Controller::AddDefaultMappings` inside
`ControlDeck::Init` running on guest thread6 during `osContInit`. In the
pinned libultraship code `ControlDeck::Init` mutates Controller mapping maps
and `ConsoleVariables::SetInteger/SetString` (no mutex) while `WriteToOSContPad`
reads those maps and `ConsoleVariables::GetInteger` from main on every pump.
All threads are created with libnx `cpuid=-2`, which Atmosphere resolves to
the process ideal core (0), so the higher-priority main thread (0x2C)
preempts thread6 (0x39) at arbitrary instructions every pump wake. The
resulting concurrent unordered_map mutation/read or libc-lock priority
inversion is a confirmed source defect on the executed path; the observed
stop is consistent with it and it is the leading explanation, but exclusive
causality is not hardware-proven (no crash/stack exists, and libultraship's
exception handler can loop without a fatal report). The next candidate's
thread/scheduler/overlay markers are intended to confirm or refute it.

**Upstream/reference verification (pinned).** N64 manual:
`osCreateThread`/`osStartThread`/`osSetThreadPri`
(`ultra64.ca/.../n64man/os/osSetThreadPri.htm`; `OS_PRIORITY_IDLE=0`,
`OS_PRIORITY_APPMAX=127`, larger = more important; `t==NULL` changes the
calling thread). Pinned `os.h` constants include PI manager 150, SIMGR 140,
VIMGR 254, MAX 255; SSSV uses thread1/6=10, thread7=8, thread9=9, scheduler=20
(audio 12 deferred). Mapper `59 - ceil(p*31/255)` keeps all values in
`0x1C..0x3B`; preserves non-strict order (9 and 10/12 collapse to `0x39`)
with scheduler 20 (`0x38`) above game threads, thread7 (`0x3A`) below
thread6/1, idle 0 uniquely lowest (`0x3B`). Atmosphere `CreateThread` maps
`cpuid -2` to the process ideal core and permits only the NPDM mask
(`hbl.json`: main 0x2C, highest 59, lowest 28); on cores 0–2 only priority
59 (`0x3B`) is preemptive/time-sliced, other equal priorities are cooperative.
Thus thread1's `osSetThreadPri(NULL, IDLE)` must succeed; absence of the
warning and continued thread6 execution confirm it did. libnx v4.12.0
`appletExit()` is the applet service-guard cleanup and returns; several
project failure paths assumed it terminated and have been fixed where they
were wrong. LUS `os_eeprom.cpp` uses `./default.sav` relative to cwd
(`__libnx_init_cwd` chdirs to the NRO directory), so the inferred expected path
is `/switch/sssvnx-game/default.sav`; path/file creation was not directly
observed, and `Config::Save` failed to open its relative temp file in this run
— EEPROM write success is therefore not claimed and the native save path
remains a future persistence item.

**Focused host correction (TDD).** RED test added in commit `012a6c2`
(`controller_bridge_test` + fake LUS headers): link failed because
`sssv_native_input_preinit` was undefined (compile-time RED). Fix commit
`d40e7d3`: `controller_bridge.{h,cpp}` adds main-thread
`sssv_native_input_preinit` (calls `ControlDeck::Init` once, caches connected
mask, publishes neutral snapshot, idempotent) and changes
`sssv_native_input_init` (guest `osContInit`) to fail closed before preinit
and otherwise return only the cached mask with no LUS access; `pump` no-ops
before preinit and reuses the cached mask. `game_glue.cpp` calls preinit once
on main before token/ROM/`func_80125950`, records/returns nonzero when
`sssv_run_state_failed()` is set after `func_80125950`, and prints a first
pump live marker. `libultra_compat.c` adds missing returns after
`appletExit()` in thread-table/priority error paths, sticky
thread-create/thread-priority/scheduler-create/scheduler-start failures,
checks both scheduler `threadStart` results before setting
`g_schedulerStarted`, and adds targeted live markers (`SSSV_NATIVE_THREAD
create/start/setprio`, `SSSV_NATIVE_SCHED threads=started/retrace=enter/
retrace=first/worker=enter`, `SSSV_NATIVE_OVERLAY_FRAME enter/return`).
`platform_switch.c` comment about `appletExit` corrected. Hardening commit
`8393c2c` makes preinit failure fail closed (`input-preinit`) in
`game_glue.cpp`, adds partial scheduler create/start cleanup (close unstarted
threads or stop/join retrace), adds the remaining `appletExit()` returns in
`osScAddClient`/`gfx_token.c` with sticky token-table failures, and adds
no-deck fail-closed preinit test coverage. GREEN/HARDENED:
`controller_bridge_test` 25 checks / 0 failures; full 17-suite host aggregate
**1,454 checks / 0 failures**; `rom_identity_test` 11/0; validator 21 tests
OK; HIL offline 71 tests OK; self-check 31/31 PASS.

**New candidate (built, audited, NOT DEPLOYED).**
`out/native/build-m04a-inputfix2`, build `m04a-inputfix2-20261214`, source
commits `012a6c2` + `d40e7d3` + `8393c2c` on base `0d6a9e2`; same configure flags with
`SSSVNX_NATIVE_BUILD_ID=m04a-inputfix2-20261214` and
`SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`; build command
`pwsh switch/native/tools/build_native.ps1 -BuildDir out/native/build-m04a-inputfix2 -Fresh -LinkGame -Diagnostic -EarlyBootDiagnostic -BuildId m04a-inputfix2-20261214 -Jobs 8`
(log `out/native/build-m04a-inputfix2-build.log` SHA
`73F82D3A...9E20C3`). Artifacts:
NRO `9345B401A553A995542B5852CED3FED036BE78F3E97F251C16679F25DE222046`
12,341,304 B; ELF
`1BAFEB7AE55522F28B12208AAD8F641236B2BDF18A51711CD05E1A20541E16F4`
27,001,168 B; map
`BE8AA554B0B016C4CA5B23F4A9A7E20848FDA768AD20B782AD71D158241CD373`
14,746,238 B; NACP `A319F8C6...B378`; manifest
`7DFAA3AA4C81C38CE3FDDF8C441CA3F7B92383E59D4040FBE307B2A08DA6C42C`
6,247 B. `audit_artifact.py --profile full-native --expect-build-id
m04a-inputfix2-20261214` PASS errors=0 (mapped 0x00F7A000, rela 74,
relr_entries 805, relr_targets 30,902); `audit_link.py --phase native` PASS
bytes=14,581,445; `nm -u` 0. Disassembly confirms
`sssv_native_game_boot` calls `sssv_native_input_preinit` at entry before
token/ROM/`func_80125950` and the new markers are present. **Not deployed.**

**Post-run and console state.** No new crash/fatal report (newest remains
`2026-12-11T07:16:32Z`); screenshot attempt HTTP 500 `0xe0ce`; one
non-restarting `close-app` attempt
(`recovery-20261214-183835-d1s2`) observed unavailable frames/transport
errors, sent one HOME escape, then failed closed `state=screen-unverified`,
`ok=false`, `restartAuthorized=false`, `inputCleared=true`.
Authenticated sys-autopilot remained reachable; raw snapshots show uptime
13,430 s (preflight `status.json`) -> 14,174 s (ready) -> 14,277 s (post-run
`status.json`) -> 14,356 s (close-app result) -> 15,703 s at 19:01:05Z
(`final-status.json`); battery 65->57 %; final controllerAttached true
(virtual/HOME observation; not a physical-pad claim); `final-observation.json`
records device lock absent, port 28771 free, no nxlink process;
`final-crash-reports.json`/`final-fatal-reports.json` newest mtime 1796973392
= `2026-12-11T07:16:32Z` (no new report); no restart; console left untouched
after the failed close-app. **Final foreground is screen-unverified.** Raw run
evidence `out/hil/runs/m04a-rompath-20261214-1836-1/`: `result.json` 4,078 B
SHA `A819DEDC66C5F50BC9EC7793F4A9F951077A336DBEB0FB9314E01DE6FB4662BE`;
`nxlink.stdout.log` 1,882 B `49012EB0...1896C`; `nxlink.stderr.log` 0 B
`E3B0...B855`; `native-diag.log` 3,021 B `537238BC...769D84`;
`native-boot.log` 2,624 B `34FD7F5D...240E`; `post-run-status.json` 272 B
`CD12CE6F...09DE`; plus `final-status.json`, `final-observation.json`,
`final-crash-reports.json`, `final-fatal-reports.json`, `delayed-read-attempts.txt`.

**Legacy oracle comparison.** Legacy logs show `entrypoint` -> controller
connected -> `TITLE_OVERLAY cur=1 ov=1` -> `STAGE: first-send-dl` (first
F3DEX task, size 224, ucode detection hit). Native this session reached the
staged `overlay=1 linked=native` wrapper return, but overlay-1 entry/execution
and `SSSV_NATIVE_GFX_TASK` were never observed; the first semantic divergence
is therefore the post-first-pump main-loop hang before thread7/overlay-1 frame
production and task hand-off. No visual/title claim is made.

**Next action (one).** First establish whether the console foreground is
safely usable without restarting (`screen-unverified` after one HOME escape;
non-restarting checks only; stop/report if not). If readiness is positive,
run one bounded hardware experiment of `out/native/build-m04a-inputfix2`
(`9345B401...222046`, build `m04a-inputfix2-20261214`, unchanged, no
`--rom=`, `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`)
and follow the new markers to the first graphics task/frame or next exact
blocker. Never restart without fresh explicit owner instruction. Full
evidence and independent review: `out/handoffs/session-15-supervisor-handoff.txt`.

## 23. Session 16 - inputfix2 validated through overlay-1 frame entry; little-endian language-text defect fixed and next candidate built (2026-12-14)

**Result.** One bounded run of the unchanged reviewed candidate
`out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`, NRO
`9345B401...222046`, 12,341,304 B; ELF `1BAFEB7A...1E16F4`; map
`BE8AA554...1CD373`; manifest `7DFAA3AA...A6C42C`) was made as
`m04a-inputfix2-20261214-1934-1` with no `--rom=` override, remote
`/switch/sssvnx-game/sssvnx-native-inputfix2.nro`, args
`--seconds=60 --stall-seconds=30` + runner run ID once, timeout 90 s,
`--no-restore`, no input/ROM/save transfer; on-card SHA matched local. The
session-15 main-thread ControlDeck fix is hardware-validated: live
`SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F` appeared before ROM
load and the LUS config-save error was absent. Explicit startup markers show
THREAD create/start id=1/6/7/9, `setprio=0x3b`, SCHED retrace/worker entry,
`retrace=first clients=0` (expected before client registration; later
delivery proven by overlay entry), `threads=started prio=0x38`,
`osCreateScheduler cmdq=8 retrace=16.666ms`, audio skip, `client=0
clients=1`, `SSSV_NATIVE_OVERLAY load=1 state=linked entry=1`,
`SSSV_NATIVE overlay=1 linked=native`, **`SSSV_NATIVE_OVERLAY_FRAME enter
id=1`**, and `SSSV_NATIVE_PUMP first_rc=0`. Then output stopped: no
`OVERLAY_FRAME return id=1`, no thread6/thread7 handshake, no graphics task/
frame, no 10 s `SSSV_NATIVE_PROGRESS`, no RESULT/exit. nxlink timed out at
90,170.68 ms (exit 1, `timedOut=true`, `processLeaked=false`,
`inputCleared=true`, `failureCategory=timeout`); no new crash/fatal report
(newest 2026-12-11T07:16:32Z). `retrace=first clients=0` is expected and not a
failure; `connected=0x0F` reflects LUS's four configured controller objects,
not physical pad presence.

**Preflight, logs and recovery.** Starting HEAD `0f85fdbaf2df0601f5ce3eef7c017f57c615359f`
clean; pins and frozen artifacts unchanged; reviewed candidate hashes matched
manifest; host baseline 17 suites 1,454/0, `rom_identity_test` 11/0, validator
21, HIL offline 71, self-check 31/31. Preflight auth 401/200; FW 22.5.0 /
Atmosphère 1.12.2 / sys-autopilot 1.6.0, battery 50 %; ready 17,637 s (19:33:17Z), status-before 17,643 s (19:33:23Z);
read-only `--force-sphaira` screenshot classified `sphaira`; lock absent/port
28771 free; metadata-only ROM hash under lock matched local `b125bf0d...ba473`
/8,388,608; session-15 baseline logs matched; newest crash/fatal mtime
1796973392. `ready --no-reboot --timeout 180` at 19:33:17Z returned `ok=true`,
`canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`,
`restartAuthorized=false`, uptime 17,637 s; run launched without re-probe.
Runner capture and four delayed reads returned HTTP 404 for both
`native-diag.log` and `native-boot.log` while the hung app stayed foreground.
After the verified **non-restarting `close-app`** succeeded
(`recovery-20261214-194245-xk91`: two unavailable frames, one HOME,
active frame, X, dialog frame, A, verified HOME frame 156,726 B SHA
`D03B60FB...45BF5`; `state=closed`, `ok=true`, input cleared, no restart), a
lock-protected delayed read at 19:42:56Z recovered both logs with exact
BUILD/RUN: `native-diag.log` 3,029 B SHA
`1D40D87A...AB4C` (52 records ends `FIRST_GAME_FRAME_RETURN value=0`),
`native-boot.log` 2,628 B SHA `E07AB92E...5CA9` (42 records ends
`MAIN_ENTER`). Raw run evidence in
`out/hil/runs/m04a-inputfix2-20261214-1934-1/`; preflight in
`out/hil/evidence/session16-preflight/`; full traces in
[`startup-diagnostics.md`](startup-diagnostics.md) §19 and the handoff.
Uptime chain continuous: ready 17,637 s (19:33:17Z) -> status-before
17,643 s (19:33:23Z) -> post-run 17,789 s -> close-app 18,205 s -> final
18,445 s at 19:46:45Z (battery 47 %,
lock absent/port free/nxlink gone, no restart, no ROM/save transfer).

**Confirmed source defect reachable from the entered overlay-1 frame path (title_init/font_init/language-load execution not directly observed in inputfix2) and host fix (TDD).** Pinned
`core/fontinit.c` writes the 18,992-byte fonts RNC into
`D_8022E3F0.scratch` (14,000 B union inside 28,700-byte `LanguageData`),
overwriting `messages[]`/`data[]`; then `func_802950B8_638758` calls
`load_level_text_data(gEepromGlobal.language, 33, ...)` (US forces
`LANG_ENGLISH=2`). Pinned `main_78F0.c` reads the decompressed big-endian
header with `((s32*)src2)[language]`; on AArch64 LE bytes `00 00 04 28` read
as `0x28040000` instead of `1064`, causing a wild 12,000-byte copy; the
message count/lengths/s16 words are big-endian too. Stale `messages[]` from
font RNC then feeds `COPY_MESSAGE` via `get_message_address_by_id`, risking
wild BSS corruption. Host RNC probe (`out/native/evidence/session16-analysis/`,
pinned `core/rnc.c`, staged `pp.h`) confirmed fonts/RNC streams result 0 and
lang34 uncompressed 8,000 B, header offsets `[48,56,1064,2040,3128,4136,
5216,5832,6904]`, language 2 = 20 messages (928 B, all EOM 30000; offsets
14=666, 16=712). Implementation commits `5b98086` (RED host
`text_compat_test`: unresolved `sssv_native_decode_language` LNK2019/LNK1120)
and `bab8d86` (GREEN 61/0): new `switch/native/src/text_compat.c` +
`switch/native/compat/sssvnx_text.h` decode BE32 header, byteswap the
12,000-byte BE16 block into host order, preserve the original `dst+copied`
layout, validate language/buffer/count/length/range/EOM and fail closed with
cleared offsets + EOM-only data; `stage_game_sources.py` copies the header and
patches staged `main_78F0.c` to check `UnpackRNC`, call the helper and report
sticky `text-*` failure (`sssv_native_text_fail` in `game_glue.cpp`). A host
probe on actual decompressed lang34 output returned 20 messages,
offset14=666/offset16=712, data14=352/EOM, data16=339/EOM PASS. New targeted
live markers cover overlay1 frame/title_init enter-return (guarded one-time) and per-call font_init/lang stages and
main `SSSV_NATIVE_PUMP call=2..3 enter/rc` plus idle=1..3 enter/events_done/
input_done/return to localize the missing main heartbeat and any second-stage
stall.

**New candidate (built/audited, NOT DEPLOYED).**
`out/native/build-m04a-textfix`, build `m04a-textfix-20261214`, source
commits `5b98086` + `bab8d86` on base `0f85fdb`; same flags
(`SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`; build log SHA
`E0643B3145B9554F238BB1800650485B52F0DD8C75C5839F14A2E6288AE2842E`).
Artifacts: NRO
`04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`
12,345,400 B; ELF
`EC17CFDBFA9185EFEEEC62FD37277BCE237D8A5421856944795C046C524E884D`
27,020,872 B; map
`400EFC19169FB10D089D4B4FDF1CC638F15122D8AFD68B342B4AA6D13409A583`
14,749,854 B; NACP `A319F8C6...B378`; manifest
`57A4BDA2FB386AE0D72E779B656A2C9733E9884CD9775C091064D16B991AAA50`
8,074 B. `audit_artifact.py --profile full-native --expect-build-id
m04a-textfix-20261214` PASS errors=0 (nro_bytes=12345400, mapped=0x00F7B000,
rela 74, relr_entries 805, relr_targets 30,902); `audit_link.py --phase
native` PASS bytes=14,585,013; `nm -u` 0; disassembly confirms helper call
and fail fallback in `load_level_text_data`. Host final: 18 suites
**1,515/0** (plus `text_compat_test` 61), `rom_identity_test` 11/0, validator
21, HIL offline 71, self-check 31/31. **Not deployed; no second hardware
launch.** N08 remains OPEN; no first native frame/title claim.

**Next action (one).** First establish non-restarting readiness (console is on
HOME after verified close-app; `ready --no-reboot --timeout 180`, never
restart under D-79; if safe readiness fails, stop/report). If positive
(`canTransfer=true`, no re-probe), run exactly one bounded hardware experiment
of the fresh-context-reviewed (NON-BLOCKING; R47/R48/R49 recorded)
`out/native/build-m04a-textfix/sssvnx-native.nro`
(`04F3E6B3...18BFD`, build `m04a-textfix-20261214`, unchanged, no `--rom=`,
`--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, remote
`/switch/sssvnx-game/sssvnx-native-textfix.nro`, fresh unique run ID) to test
the language-text fix and follow `SSSV_NATIVE_TEXT`/`TRACE`/`PUMP`/`GFX`
markers to the first genuine graphics task/frame or next exact blocker; claim
no frame/title without hardware evidence.

## 24. Session 17 - language-text fix validated through title init and first F3DEX task; first-draw blocker localized; diagnostic candidate built (2026-12-14)

**Result.** One bounded run of the unchanged reviewed candidate
`out/native/build-m04a-textfix` (`m04a-textfix-20261214`, NRO
`04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`,
12,345,400 B; ELF `EC17CFDB...E884D`; map `400EFC19...9A583`; manifest
`57A4BDA2...AAA50`) was made as `m04a-textfix-20261214-2023-1` after
non-restarting readiness, with no `--rom=` override, remote
`/switch/sssvnx-game/sssvnx-native-textfix.nro`, args
`--seconds=60 --stall-seconds=30` + runner run ID once, timeout 90 s,
`--no-restore`, no input/ROM/save transfer; on-card SHA matched local. The
session-16 language-text endian fix is **hardware-validated**: the live
markers completed the full overlay-1/title-init/font/lang path
(`SSSV_NATIVE_TRACE overlay1_frame enter/pre_title/done`,
`title_init enter/font_enter/font_init dma_enter/dma_done/rnc_rc=0/font_done/
images_done/lang_done/copy_enter/done/return`, `SSSV_NATIVE_TEXT language=2
messages=20`, `SSSV_NATIVE_OVERLAY_FRAME return id=1`). The main pump returned
`first_rc=0`, accepted and translated the first genuine F3DEX graphics task
(`SSSV_NATIVE_GFX ucode=f3dex bytes=208 flags=0x63`,
`GFX_TASK seq=1 microcode=f3dex bytes=208 packets=28 used_words=98
sprite_draws=0 sprite_rects=0 arena_peak=98`), and entered the first
`DrawAndRunGraphicsCommands` on pump call=2. Then two warnings appeared and
output stopped: `ImportTexture: null texture address for tile 0 (both TMEM
slots empty)` from `Interpreter::Run`, followed by `deko3d:
shaders/deko3d/default.shader.glsl not in the archives, using the built-in
template` from `GfxRenderingAPIDeko3d` shader creation (`BuildShader` ->
`LoadTemplate` inside `LookupOrCreateShaderProgram`). There was no
`PUMP call=2 rc`, `FIRST_GRAPHICS_PRESENT`, 10 s `SSSV_NATIVE_PROGRESS`,
`RESULT`, or `APP_EXIT`; nxlink timed out at 90,167.58 ms (exit 1,
`timedOut=true`, `processLeaked=false`, `inputCleared=true`,
`failureCategory=timeout`). No new crash/fatal report was created. No frame or
title rendered is claimed; the first task has `sprite_draws=0`, so Sprite2D
on-console execution remains unobserved. The blocker is inside the first
draw before presentation; with this artifact's release logger at `warn` and
no inner stage markers, prism template processing, the unbounded
`ShaderCompiler::Get` wait for the single uam worker
(`uam::init(true)`/`uam::compile`), and later draw/EndDraw/EndFrame/present
cannot be distinguished.

**Preflight, logs and recovery.** Starting HEAD
`77c9d18acf83710c256b825e9ea735da4e4438fd` clean; pins/frozen artifacts
unchanged; reviewed candidate hashes matched manifest. Host baseline 18
native suites 1,515/0, `rom_identity_test` 11/0, validator 21, HIL offline 71,
self-check 31/31. Preflight auth 401/200; FW 22.5.0 / Atmosphère 1.12.2 /
sys-autopilot 1.6.0, battery 40 %; uptime 20,451 s
(`auth-status.json` 20:20:11Z) / 20,458 s (`status-before.json`); read-only
screenshot `session17-preflight-202011-288307.jpg` 156,295 B SHA
`804839F9...41BE3`; lock absent/port 28771 free; metadata-only ROM hash under
lock matched local `b125bf0d...ba473`/8,388,608; baseline logs matched
session 16; newest crash/fatal mtime 1796973392. `ready --no-reboot --timeout
180` returned `ok=true`, `canTransfer=true`, `state=netloader-ready`, reply
`626f6f746e78`, `restartAuthorized=false`, input cleared, uptime 20,483 s.
The run launched without re-probe (`out/hil/evidence/session17-preflight/`).
Runner capture and pre-close delayed read at 20:22:54Z returned HTTP 404 for
both logs. After the verified **non-restarting `close-app`** succeeded
(`recovery-20261214-202257-lftl`: two unavailable/`TransientError` frames,
HOME, active frame, X, dialog frame, A, verified HOME frame 156,921 B SHA
`FA79050C...F4A4F`; `state=closed`, `ok=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 20,617 s), a lock-protected delayed read at
20:23:04Z recovered both logs with exact BUILD/RUN: `native-diag.log` 3,148 B
SHA `048C8ADBE54A118B76C8E1CA9ECB9BF2A3FDB3A5C1F09C957B0239F71991AC77`
(54 records `#0..#53`, ends `FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56`) and
`native-boot.log` 2,624 B SHA
`BE623269ED78DAE935E7FEF62CD8A4C49E6313A1F00BBBE7978B1231BC342E89`
(42 records `#0..#41`, ends `MAIN_ENTER`). Raw evidence in
`out/hil/runs/m04a-textfix-20261214-2023-1/`; full live/diagnostic traces in
[`startup-diagnostics.md`](startup-diagnostics.md) §20 and the session handoff.
Uptime chain continuous: 20,451 -> 20,458 -> 20,483 -> 20,617 -> 20,721 s;
final status battery 41 %, charging true, controllerAttached true virtual/HOME
observation; lock absent/port free/nxlink gone; no new crash/fatal; console
left on HOME; netloader restoration NOT PERFORMED; no restart, no ROM/save
transfer, legacy save untouched. No `reset all data` lines appeared
(consistent with readable prior native EEPROM state/magic, inferred; HIL did
not stat/read saves; R48 open).

**Post-run diagnostic instrumentation (TDD).** Confirmed source defect from
session 16 fixed; next blocker is inside the one-call pinned
`Fast3dWindow::DrawAndRunGraphicsCommands` with release LUS logging suppressed
at `warn`. Commits `563a55c` (RED: `startup_diag_test` FAIL checks=91
failures=2 expecting 59 checkpoints; `gfx_draw_stages_test` compile C1083
missing header) and `92de3ef` (GREEN): new project header
`switch/native/src/gfx_draw_stages.h` mirrors the six public draw stages in
exact pinned order with entry/return trace callbacks; diagnostic builds
(`SSSVNX_NATIVE_DIAGNOSTIC=1`, CMake-defined when option ON) use it in
`gfx_submit.cpp` to emit one-shot `SSSV_NATIVE_GFX_STAGE <name>` stdout lines
and 12 durable `FIRST_GRAPHICS_STAGE value=<stage> extra=<sequence>` records
for only the first draw, while production builds keep calling the pinned
method directly. `lus_platform.cpp` diagnostic builds call
`InitLogging(spdlog::level::info, spdlog::level::info)` and print
`SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`, exposing pinned deko3d
INFO milestones (`deko3d: renderer initialized`, `uam ready`, `compiled ...
shader in ... ms`); production keeps `warn`. Host final: 19 native suites
**1,520/0** (adds `gfx_draw_stages_test` 5; `startup_diag_test` 91),
`rom_identity_test` 11/0, validator 21, HIL offline 71, self-check 31/31.
New candidate `out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`,
source `563a55c`+`92de3ef` on base `77c9d18`): NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`
12,345,400 B; ELF
`A3E540CED176C9E30063E29372B60B13AF23FFF417B9FD82758584CB749E36D3`
27,556,368 B; map
`D56CB0E0636402E7549623988FC520DD149B2139DFE7EF48EE9CB1F419EBEB5D`
14,750,172 B; NACP `A319F8C6...B378`; manifest
`BD8B27D9B62CA774DC8D60784120FD55C95D9292ACA9F5450CB8D20513B4BCEB`
8,564 B; build log SHA `6C41017A...BED1B0F`; `audit_artifact.py --profile
full-native --expect-build-id m04a-drawtrace-20261214` PASS errors=0
(`nro_bytes=12345400 mapped=0xf7b000 rela=74 relr_entries=805
relr_targets=30903`); `audit_link.py --phase native` PASS bytes=14,585,325;
`nm -u` 0; disassembly shows info-level InitLogging args and marker strings.
**Not deployed; no second hardware launch in session 17.** N08 remains OPEN;
R47/R48/R49 remain OPEN, payload-boundary limitation unchanged, R50 added.

**Next action (one).** Establish non-restarting readiness (console on HOME
after verified close-app; never restart under D-79), then run exactly one
bounded experiment of the unchanged candidate
`out/native/build-m04a-drawtrace/sssvnx-native.nro`
(`591F161A...8072`, build `m04a-drawtrace-20261214`) with `--seconds=60
--stall-seconds=30`, timeout 90 s, `--no-restore`, no `--rom=`, fresh unique
run ID, to expose the first-draw stage and deko3d INFO milestones and
localize the hang; preserve raw/delayed logs and claim no frame/title without
hardware content evidence.

---

## 25. Session 18 - first-draw diagnostic run narrows the stall to `Interpreter::Run`; staged shader-worker trace candidate built (2026-12-14)

**Baseline.** Starting HEAD
`f721e8cc9eb1468e5695e1b5342bf72592897de8` clean; pins clean
(`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright reference
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`). Reviewed
`out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`) matched its
manifest byte-for-byte: NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`
12,345,400 B; ELF `A3E540CE...E36D3` 27,556,368 B; map `D56CB0E0...BEB5D`
14,750,172 B; NACP `A319F8C6...B378`; manifest `BD8B27D9...BCEB` 8,564 B.
Full-native artifact audit PASS errors=0 (`mapped=0xf7b000`, rela 74, relr
entries 805, targets 30,903); link audit PASS bytes=14,585,325; `nm -u` 0.
Frozen artifacts remained unchanged. Preflight host gates: 19 suites
1,520/0, `rom_identity_test` 11/0, validator 21 OK, HIL offline 71 OK,
self-check 31/31. Initial UAM global-symbol linkage audit passed (3,578
renamed private symbols, 3 public `uam::` definitions, no undefined Mesa/GLSL
symbols in `uam_local.o`; Shipwright reference pins the same libultraship
commit), but the deeper post-run COMDAT audit found the defect documented
below; the tested drawtrace artifact retains it, while the new staged
candidate corrects it.

**Save-isolation deployment.** Because `os_eeprom.cpp` uses cwd-relative
`./default.sav` and existing `/switch/sssvnx-game/default.sav` was not
explicitly designated disposable, the unchanged artifact was deployed to
`/switch/sssvnx-hil/sssvnx-native-drawtrace.nro` (approved isolated project
directory) rather than the game directory; fixed diagnostic logs remained
absolute `/switch/sssvnx-game/native-{diag,boot}.log`. Live ARGV0 and LUS
archive log confirmed cwd `/switch/sssvnx-hil/`; reset lines reflected fresh
isolated EEPROM state. Existing native/legacy saves untouched; R48 remains
open for normal game-dir deployment.

**Preflight and single run.** Auth 401/200; FW 22.5.0 / AMS 1.12.2 /
sys-autopilot 1.6.0, battery 67 %, uptime 24,773 s; screenshot 156,910 B
`3AA0F957...BE4B`; lock absent/port 28771 free/no nxlink; metadata-only ROM
hash under lock matched local `B125BF0D...BA473`/8,388,608; baseline logs
matched session 17; newest crash/fatal mtime 1796973392. `ready --no-reboot
--timeout 180` at 21:32:47Z returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, reply `626f6f746e78`, `restartAuthorized=false`,
`inputCleared=true`, uptime 24,807 s. One run
`m04a-drawtrace-20261214-2133-1` (on-card SHA matched local `591F161A...8072`,
args `--seconds=60 --stall-seconds=30` + run ID once, timeout 90 s,
`--no-restore`, no input/ROM/save) started 21:33:04Z, timed out 21:34:35Z at
90,195.09 ms (exit 1, `timedOut=true`, `processLeaked=false`,
`inputCleared=true`, failure `timeout`, no RESULT/APP_EXIT). Live output:
`SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`; `deko3d: renderer
initialized`; **`deko3d: uam ready`** at 22:33:12.637; swapchain 1280x720;
title/language path completed (`SSSV_NATIVE_TEXT language=2 messages=20`,
`OVERLAY_FRAME return id=1`); first F3DEX task `GFX_TASK seq=1 bytes=208
packets=28 used_words=98 sprite_draws=0`; `PUMP call=2 enter`; stage markers
`mouse_start_enter/return`, `gui_start_enter/return`,
`interp_start_enter/return`, `interp_run_enter`; ImportTexture null-tile and
default-template warnings at 22:33:16.221; then nothing (no compiled shader
line, no `interp_run_return`, no present/progress). No crash/fatal.

**Delayed logs and cleanup.** Immediate and pre-close delayed read
(21:34:48Z) were HTTP 404. Verified non-restarting `close-app`
(`recovery-20261214-213454-k4k6`) succeeded (two unavailable frames, HOME,
active frame, X, dialog, A, verified HOME frame 156,973 B
`C8882329...B3BB`; state=closed, inputCleared=true, uptime 24,934 s).
Post-close lock-protected read at 21:35:02Z recovered `native-diag.log`
3,568 B `F058BFE4...CB57` (61 records, ends
`FIRST_GRAPHICS_STAGE value=6 extra=0` = `interp_run_enter`) and
`native-boot.log` 2,628 B `77934F90...AE43` (42 records, ends `MAIN_ENTER`),
exact BUILD/RUN. Non-restarting `netloader --restore`
(`recovery-20261214-213526-r3fu`) verified HOME, tapped A, returned
`state=netloader-ready`, `canTransfer=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 24,966 s. Final snapshot before restore: uptime
24,954 s, battery 68 %, charging true, lock absent/port free/nxlink gone; no
new crash/fatal/fatal_errors (newest mtime 1796973392). Uptime continuous
24,773 -> 24,807 -> 24,934 -> 24,954 -> 24,966 s; no restart; console left
verified netloader-ready/Sphaira.

**Interpretation.** The shader worker did start and complete
`uam::init(true)` (`uam::ready` line proves execution beyond unchecked
`threadStart`), and the first task reached `CreateProgram` -> `BuildShader` ->
`LoadTemplate` fallback inside `Interpreter::Run`. The stall is between
template warning and first compile-result log (prism load/process, cache
lookup/queue, worker wake/scheduling, UAM compile, result publication/receipt
remain indistinguishable). The first task contained zero Sprite2D draws, so
Sprite2D hardware execution remains unvalidated; no frame/title claimed.
Legacy oracle task size (224 B historical vs 208 B native) was not altered or
forced; equivalence is not claimed.

**Confirmed UAM linkage defect.** The deep UAM preflight found pinned
`switch.cmake` generated `uam_rename.txt` from `nm --defined-only -g`,
omitting 52 local COMDAT group signatures (`_ZN...D5Ev`); 39 collide with
loaded `libEGL.a` members, causing linker to keep libEGL groups and drop 123
UAM destructor symbols, zeroing virtual-destructor slots in 34 UAM vtables.
A concrete zero-call exists in `uamp__ZN7nv50_ir8FunctionD1Ev` (`delete
domTree`) on the `nv50_ir_generate_code` cleanup path. The defect is in the
pinned rename pipeline, not just the current artifact; whether it caused the
drawtrace hang is unproven (no crash report; compile path must be traced).

**Focused implementation / new candidate (not deployed).** Added
`switch/native/patches/lus-native-shader-trace.patch` (15,018 B LF, SHA
`C563EC38C0FB196B9CD968E788978A5DF513758529053F142D5F803E8C9E547D`) and
`switch/native/tools/stage_lus.py`; CMake stages a disposable LF clone of
pinned libultraship at `out/native/deps/lus-staged/libultraship-src` for
diagnostic builds only and defines `SSSVNX_NATIVE_SHADER_TRACE=1` on the
libultraship target. Patch (a) fixes the rename pipeline to use `nm
--defined-only` plus uppercase-global or `n` local COMDAT signatures
(3,578 -> 3,630 renamed symbols; all 696 `.group` signatures prefixed
`uamp_`; public `uam::init/compile/shutdown` preserved; staged file SHA
`675ACBEE...797C`), and (b) adds bounded compile-time-gated stderr trace markers (worker
create/start/entry, uam init return, prism build/template/load/process, shader
get/cache lookup/hit/miss/job queue/wait/receive/cache write, worker job
received, UAM compile enter/return, result publish, DKSH load/program valid,
first game draw, first-frame GPU acquire/submit/present); no timeouts, SD
writes, threads, or shader replacement; production compiles markers out and
uses pinned clean source. TDD RED `9f92533` -> GREEN `fb046d0` (trace patch;
`test_lus_stage.py` 5 tests OK) and RED `86aec9a` -> GREEN `2477401` (COMDAT
rename fix; 8 tests OK). New candidate `out/native/build-m04a-shadertrace`
(`m04a-shadertrace-20261214`) built and audited: NRO `7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D` 12,357,688 B; ELF `254A9A45F37B007A9D9DC1A16459D615B2E05BED3E260A2FF30F319BB192A152` 27,575,248 B; map `A239B44B21DA765C24380F7A71A4B42671D243A995CF45685589C057BBC65210` 14,770,913 B; NACP `A319F8C6...B378`; manifest `1B8D9223903F5A056E340D02B2D0A28B082C32AFCF3F3F3076C9635124576A18` 5,931 B; build log SHA `8357934504EF9C93980BC2C5AABE76CE45023CFCA1172728B091CD79E245A7D5` 190,593,126 B; full-native artifact audit PASS errors=0 (`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805 relr_targets=30978`); link audit PASS bytes=14605873; `nm -u` 0; 42 `SSSV_NATIVE_SHADER_TRACE` format strings in NRO; UAM rename list 3,630 lines (52 `D5Ev`), 696/696 `.group` signatures prefixed `uamp_`, 3 public `uam::` symbols, new ELF 2 remaining zero vtable slots are pre-existing inline empty abstract base slots (`Value`/`CodeEmitter` in original `uam_all.o`), DominatorTree D1/D2/D0 and vtable slots restored; **not deployed**; no second
hardware launch in session 18.

**Next action (one).** Non-restarting readiness (`ready --no-reboot --timeout
180`; never restart under D-79), then exactly one bounded hardware experiment
of the unchanged `out/native/build-m04a-shadertrace/sssvnx-native.nro` from
isolated `/switch/sssvnx-hil/` with args `--seconds=60 --stall-seconds=30`,
`--log-path /switch/sssvnx-game/native-diag.log`, timeout 90 s,
`--no-restore`; use the last `SSSV_NATIVE_SHADER_TRACE` line to identify the
exact inner blocker before any shader-compiler correction. R47/R48/R49/R50
remain open.

---

## 26. Session 19 - first F3DEX task completes compile/draw/present; residual timeout after `PUMP idle=3`; UAM isolation split from tracing and production staging fixed (2026-12-15)

**Baseline.** Starting HEAD
`c85311a4c67661d819495f1ab32b4294d048bac9` clean; pins clean
(`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright reference
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`; Shipwright pins the same
libultraship submodule commit and therefore the same pinned rename rule; its
local submodule checkout is uninitialized so no Shipwright link map was built).
Frozen `out/native/build-m04a-shadertrace` NRO/ELF/map/manifest re-hashed
unchanged (`7A500461...0C9D`, `254A9A45...A152`, `A239B44B...5210`,
`1B8D9223...6A18`). Host baseline 19 native C++ suites 1,520/0,
`rom_identity_test` 11/0, validator/audit tests 21 OK, HIL offline 71 OK,
self-check 31/31.

**Binary comparison and COMDAT audit.** Using devkitA64
`aarch64-none-elf-{readelf,nm,objdump}`:
- `build-m04a-drawtrace` / `build-m04a-drawtrace-prodcheck`:
  `uam_rename.txt` 3,578 lines; `uam_local.o` 696 COMDAT groups, 644 `uamp_`
  and 52 unprefixed local `_ZN...D5Ev` signatures; 39 of the 52 collide with
  the 485 linked `libEGL.a` members (20 members; full archive 42/52 in 22
  members; the three non-linked signatures are in unlinked
  `codegen_nv50_ir_emit_nv50.cpp.o` / `...gk110.cpp.o`). Linker map discards
  UAM's duplicate groups. Old ELF has `uamp__ZTVN7nv50_ir13DominatorTreeE`
  slots +0x10/+0x18 both zero and no `uamp__...DominatorTreeD0/D1/D2`;
  `uamp__ZN7nv50_ir8FunctionD1Ev` performs `delete domTree` through the
  virtual deleting-destructor slot (`ldr x1,[x0]; ldr x1,[x1,#8]; blr x1`)
  with x1 = 0, i.e. a branch to address 0 (not a libEGL call). Source path:
  `nv50_ir_generate_code` (`extern/uam/mesa-imported/codegen/nv50_ir.cpp`)
  -> `delete prog` -> `Program::~Program` -> `Function::~Function`
  (`nv50_ir_bb.cpp:51-56`) -> virtual `delete domTree` (`Graph*` with virtual
  `~Graph`; `DominatorTree` inline empty destructor in `nv50_ir_ssa.cpp`).
- `build-m04a-shadertrace`: `uam_rename.txt` 3,630 lines (52 `D5Ev`);
  `uam_local.o` 696/696 groups prefixed; linked ELF
  `uamp__ZTVN7nv50_ir13DominatorTreeE` at `0xb9a968` has +0x10 =
  `0x6b9c60` (UAM D1/D2) and +0x18 = `0x6b9c80` (UAM D0);
  `uamp__ZN7nv50_ir8FunctionD1Ev` at `0x640190`.
- Old `switch.cmake` rename filter `nm --defined-only -g` omitted all local
  `n` signatures; new filter covers defined external symbols (including GNU
  unique lowercase `u`/`v`/`w`) union `readelf --section-groups` private
  signatures, excluding public `^_ZN3uam`.
- Production defect confirmed: `switch/native/CMakeLists.txt` had
  `SSSVNX_STAGE_LUS` default OFF and forced ON only for
  `SSSVNX_NATIVE_DIAGNOSTIC`; `uam_local.o` from the diagnostic-OFF
  `prodcheck` build matched the old 52-signature/zero-slot state. New
  `stage_lus.py` separates mandatory isolation from diagnostic-only trace and
  defaults to separate `lus-staged-prod` / `lus-staged-diag` directories;
  `audit_uam_isolation.py` runs as a POST_BUILD real-object gate.

**Single hardware run.** `ready --no-reboot --timeout 180` at 10:11:28Z
returned `ok=true`, `canTransfer=true`, `state=netloader-ready`, reply
`626f6f746e78`, `restartAuthorized=false`, uptime 70,327 s, battery 95 %.
Unchanged `out/native/build-m04a-shadertrace/sssvnx-native.nro` ran once as
`nxlink-20261215-101135-6sda`, remote
`/switch/sssvnx-hil/sssvnx-native-shadertrace.nro`, on-card SHA matched,
args `--seconds=60 --stall-seconds=30` + generated run ID,
`--log-path /switch/sssvnx-game/native-diag.log`, timeout 90 s,
`--no-restore`, no input/ROM/save. It timed out after 90,294.55 ms (nxlink
exit 1, `processLeaked=false`, `inputCleared=true`, no RESULT/APP_EXIT, no
new crash/fatal). Live trace ordered: `worker_create_result rc=0x0`,
`worker_start_result rc=0x0`/`worker_entry`, `uam_init_return`,
`deko3d: renderer initialized`/`uam ready`, swapchain 1280x720;
`GFX_TASK seq=1 microcode=f3dex bytes=208 packets=28 used_words=98
sprite_draws=0 sprite_rects=0 arena_peak=98`; `PUMP call=2 enter`; stages
through `interp_run_enter`; `program_create_enter id0=0000000010000108
id1=fffffffffffe0320`; Prism vertex/fragment template 11,099 B, GLSL
1,319/2,704 B; cache miss `./cache/dksh/09951b75d302c1fc.dksh` and
`ebd7882902d57461.dksh`; worker received; `uam_compile_return stage=vertex
ok=1 ms=55.3 dksh_bytes=768` and `stage=fragment ok=1 ms=133.6
dksh_bytes=1536`; result publish/receive/cache write; DKSH loads 768/1536
ok; `shader_program_valid ... valid=1 vs_bin=768 fs_bin=1536`;
`first_game_draw_enter recording=1 have_prog=1 valid=1 tris=2` /
`first_game_draw_return tris=2`; `interp_run_return`; ImGui 401/228 B
shaders compiled 54.6/53.8 ms; `gpu_submit_enter/return`,
`gpu_present_enter slot=0`/`return`, `gpu_endframe_return`; `PUMP call=2
rc=1`; `#66 FIRST_GRAPHICS_PRESENT value=1 extra=0`. The first program is a
valid draw and returned present; no `SSSV_NATIVE_GFX_SPRITE_PRESENTED`
(all logged tasks `sprite_draws=0`), and pre-close screenshots were uniform
black (22,161 B SHA `711B4760...12529`, mean RGB 0/0/0, distinctColors 1): no
visible content/title claim. After first present, `GFX_TASK seq=2..8` logged
(cap 8), 10 `ImportTexture` warnings, `PUMP idle=2`/`idle=3`, last stdout
`SSSV_NATIVE_PUMP idle=3 return`; no 10 s PROGRESS/RESULT/APP_EXIT; residual
stall after first presented frames not localized.

**Cleanup.** Immediate runner capture HTTP 404 both logs; verified
non-restarting `close-app` (`recovery-20261215-101317-n64z`) succeeded
(verified HOME frame 156,268 B `61CF1626...44981`, state=closed,
inputCleared=true, uptime 70,436 s). Locked post-close read recovered
`native-diag.log` 3,991 B `E219EE23...D4E3` (67 records, ends
`FIRST_GRAPHICS_PRESENT`) and `native-boot.log` 2,669 B
`688A9D78...4828` (42 records, ends `MAIN_ENTER`). Live stdout 17,367 B
`F259A6A0...A2C8`, stderr 0 B. Non-restarting `netloader --restore`
(`recovery-20261215-101347-qbsa`) verified HOME, tapped A,
`state=netloader-ready`, canTransfer=true, restartAuthorized=false,
inputCleared=true, uptime 70,466 s. Final status uptime 70,475 s, battery
95 %, lock absent/port 28771 free/nxlink gone; uptime continuous
70,327->70,475 s; no restart; isolated cwd preserved existing saves
(R48 open).

**Fix and verification.** Split checked-in patches into mandatory
`lus-native-uam-isolation.patch` (SHA `8C4952E9...97E7`, switch.cmake
`fe344bc1...8488d7`) and diagnostic-only `lus-native-shader-trace.patch`
(SHA `4E533BDF...5240`, gfx `69dc8c31...3cead5e`); `stage_lus.py` accepts
isolation always and trace only diagnostic; CMake uses default separate
staging dirs and adds POST_BUILD `audit_uam_isolation.py`. TDD RED commit
`866c234` -> GREEN `3bbe2a2`; tests `test_lus_stage.py`+`test_uam_isolation.py` 15 OK
(real-object audit FAILS drawtrace/prodcheck baselines, PASSES shadertrace);
full Python discovery 36 OK, HIL offline 71 OK, self-check 31/31, 19 native
C++ suites 1,520/0, `rom_identity_test` 11/0. Fresh builds: production
`out/native/build-m04a-uamiso-prod` (`m04a-uamiso-prod-20261215`, NRO
`2BB30DB024FB6871AF75111CC8B4C3E7B6A9AB532126C94A6FF7A648F4978955`
12,337,208 B, ELF `9AB9F541...3103`, map `C4C53ED0...F1D`, build log
`FBFB5A20...7C44`; isolation-only manifest, no trace define/markers; UAM
audit PASS vtable slots 0x6b6820/0x6b6840; link audit PASS bytes 14,577,491;
artifact audit PASS errors=0 `mapped=0xf78000 rela=74 relr=804/30,893`;
`nm -u` 0) and diagnostic `out/native/build-m04a-uamiso-diag`
(`m04a-uamiso-diag-20261215`, NRO `8D8EB5F7...7D88` 12,357,688 B, ELF
`772124B4...E50B`, map `D10CC3D5...0DB5`, build log `8B3C9B16...7500B`;
isolation+trace manifest, trace define present, 42 trace markers; UAM audit
PASS vtable slots 0x6b9c60/0x6b9c80; link audit PASS bytes 14,605,873;
artifact audit PASS errors=0 `mapped=0xf7e000 rela=74 relr=805/30,978`;
`nm -u` 0). Frozen candidate and legacy Recompile/RT64 oracle untouched.
N08/R47/R48/R49/R50 remain open; console verified netloader-ready.

**Next action (one).** Non-restarting readiness, then one bounded run of the
fresh production isolation-only artifact
`out/native/build-m04a-uamiso-prod/sssvnx-native.nro` (`2BB30D...8955`) from
isolated `/switch/sssvnx-hil/` with `--seconds=60 --stall-seconds=30`,
timeout 90 s, `--no-restore`, no input/ROM/save; predict it reaches
`FIRST_GRAPHICS_PRESENT` without trace markers and isolates whether the
residual post-present timeout is independent of tracing; falsified by
stalling/crashing before first present or exiting cleanly. Preserve logs and
use verified non-restarting close-app if hung; never restart.

## Session 20 - Sprite2D BASE descriptor token fix, reuse decision, host proof and hardware progress (2026-12-15)

Starting HEAD `89ee11f82ffb8a16831cab81e262b543f2d04bd6` clean; pins unchanged/clean (`mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`,
Shipwright ref `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`). Reuse decision (architect/search-first):
Shipwright `Graph_ProcessGfxCommands` -> `OTRGlobals.cpp:1878`/`Fast3dWindow::DrawAndRunGraphicsCommands`
is already the SSSV production path through `gfx_submit.cpp:166-205`; Shipwright compiles
`F3DEX_GBI_2`, SSSV compiles `F3DEX_GBI` 8-byte GBI1 and widens in `gfx_translate.cpp`, with runtime
`ucode_f3dex`. LUS `f3dexHandlers` lacks 0x09 and maps 0xBE/0xBD to CULLDL/POPMTX (legacy Sprite2D
means BASE/SCALEFLIP/DRAW); no upstream legacy GBI1 Sprite2D implementation found (local pins + GitHub
raw/web search). Preserved existing adapter, token registry, snapshot ring, Fast3D/deko3d, UAM
isolation; no renderer/S2DEX/global GBI/shader/COMDAT work.

Defect (cpp-reviewer independently confirmed codegen; strongest alternative scope only): production
header `sssvnx_gbi_compat.h:26-39` stages every BASE via `sssvnx_sprite_stage(s)`, while pinned
`main_10DC0.c:127,185` pass `OS_K0_TO_PHYSICAL(&gDisplayListContext->sprites[...])`, which staged
`PR/os.h:1004-1005` expands to a u32 registry token. Preprocessed calls (`-E -dD -H`) and objects/ELF
(shadertrace object draw_sprite_with_prim_depth 0xec token_from_ptr, 0xf0 mov w0,w0, 0xf4
sprite_stage, 0xf8 token_from_ptr, 0xfc str w1; draw_sprite 0xdc/e0/e4/e8/ec; linked no fixes) prove
`memcpy` in `gu_compat.c:315` receives the token value; registry resolves only live host pointers
(64-bit host pointers -> dynamic 0x2xxxxxxx; token unchanged by `sssvnx_gfx_token_from_ptr`).
Focused `-Werror=int-conversion` probe on the recorded target command fails rc=1 with 4 errors at both
lines (CMake demotes at line 328). Pinned caller audit: main_10DC0.c:127,185 linked;
`overlay2_7A0DA0.c:2385` and `sssv/ui_main_menu.c:1340` same wrapper but not linked in the prod ELF/map
(overlay2 OFF); left unchanged per narrow-fix instruction / N04 boundary.

Fix: `stage_game_sources.py` emits build-owned `main_10DC0.c` with only those two outer wrappers
removed (live descriptor -> existing snapshot helper; stable copy pointer tokenized into w1 by gDma1p).
Per-function brace-depth exact-match replacement plus guards (no remaining `OS_K0_TO_PHYSICAL`, exactly
two `gSPSprite2DBase` calls); manifest.code_files and CMake mandatory staged-source list updated;
staged file verified compiled exactly once in prod/diag compile_commands. Global conversions and
overlay2/ui files unchanged. TDD RED `5c0c7ef` (`sprite2d_path_test` 207/2) -> GREEN `45c22ae`
(220/0); hardening `0119d6d` (code-reviewer re-review PASS). `sprite2d_path_test` now links actual
staged `main_10DC0.c` (production header), real `gfx_token.c` registry and real `gu_compat.c` snapshot
(renamed impl) behind guarded identity spy; checks 64-bit pointer, one packet/BASE and one usedSprites
per draw, w1 resolve distinct snapshot, overwrite stability, and isolated 320x240 RGBA16 stride320
scale1024 no-flip scissor(8,8)-(312,232) 38 bands. Full host: 19 suites 1,540/0, rom_identity 11/0,
Python 36 OK, HIL offline 71 OK, self-check 31/31. Fresh prod `build-m04a-sprite-prod` (NRO
`3EEC125E...603C4`, ELF `660992...C593`, map `69C392...EA9`, manifest `743886...D28`, build log
`F16020...5D61`, isolation only, UAM PASS slots 0x6b6820/0x6b6840, link PASS 14,577,444, artifact PASS
relr 804/30,893, `nm -u` 0) and diag `build-m04a-sprite-diag` (separate fresh game stage `sssv-diag`,
NRO `B4507FF4...C4DE`, ELF `8DDC10...7766`, map `72A8A5...B4C`, manifest `91C999...70C0`, build log
`F431D6...EDA6`, trace present, UAM PASS slots 0x6b9c60/0x6b9c80, link 14,606,046, artifact PASS relr
805/30,978, `nm -u` 0). Staged main_10DC0.c SHA `DE126D99BA25AEBBDD7E76129BCCE2DCABDF8408CBB97283FC2B62EDE1C25296`.

Hardware: one bounded production run `nxlink-20261215-113348-ci5k` from isolated
`/switch/sssvnx-hil/` reached 262 accepted/translated/executed/presented frames with 238 consecutive
expanded/presented title-sprite frames (seq 11..248, job seq 10..247, draws=1 rects=38, 0 translate
failures), then clean FAIL `overlay2-not-linked` (known N04; `SSSV_NATIVE_APP_EXIT status=clean`, exit 0,
9,827.52 ms, inputCleared=true, no timeout/crash/fatal, no visible content capture). Fresh
`native-diag.log` `BC341F...5601`; `native-boot.log` was stale session-19 `688A9D...4828` (prod early
diag OFF); stdout `448CD7...CAA`, stderr `B2CF22...7BFC`. Final Sphaira-visible (`F95BDB...CB76`),
uptime 75,262->75,382 s continuous, lock absent/port free/nxlink gone, no restart; R48 save isolation
kept; N08/R47/R48/R49/R50 remain open. Next experiment: one bounded run of unchanged production
artifact with a named-owner panel observation of the title-sprite window (prediction visibly
non-uniform 320x240 title sprite during seq 11..248; falsified by a valid observation/capture showing
uniform black or absent title sprite despite presented frames); visible content remains NOT OBSERVED
until proven; then N04 overlay-2 linkage.

## Session 21 - trademark capture evidence, overlay-2 link trace and first data obstacle (2026-12-15)

Starting HEAD `2517b589f234358660920eff27491cd88db882be` clean; pins re-verified clean:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright ref
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream `a4dbfe40`. Frozen artifacts re-hashed
unchanged: `build-m04a-sprite-prod` NRO `3EEC125E...603C4`, ELF `660992...C593`, map
`69C392...EA9`, manifest `743886...D28`, build log `F16020...5D61`; frozen shadertrace NRO
`7A500461...0C9D`; diag NRO `B4507FF4...C4DE`. Session-20 raw log hashes verified: stdout
`448CD74D...CCCAA`, stderr `B2CF22C8...7BFC`, diag `BC341F...5601`, stale boot
`688A9D...4828`. ECC `search-first` loaded: primary sources checked in pinned checkouts and
online GitHub raw (`Shipwright-NX` `code_800FC620.c`, `libultraship-nx`
`gfx_deko3d.cpp`); no new tool dependency.

**Hardware observation (unchanged production build).** New observer
`tools/hil/observe_trademark.py` with exact `eligible(text, run_id)` predicate (unique RUN_ID,
stop-marker rejection, last presented frame 11..48/seq=frame-1/draws=1/rects=38) and one-shot
`conditional=observe` for `nxlink_runner.run_nxlink` under `hil.device_lock("nxlink-run")`;
`tools/hil/trademark_run.py` is only a thin launcher reusing the runner (no fork/second
operator/NRO change). RED -> GREEN TDD commits `53797a5`, `1cd3717`; replay on growing prefixes
of session-20 stdout plus partial/stale/late/duplicate/error/exit fake-client tests: 9 observer
tests, HIL offline 80 OK, self-check 31/31. Hardware: one `ready --no-reboot --timeout 180`
(`recovery-20261215-115919-qswj`, ok=true, canTransfer=true, state=sphaira-visible,
restartAuthorized=false, uptime 76,798 s), then one run `nxlink-20261215-115924-r7ga` with the
same `hil.new_run_id("nxlink")`, args `--seconds=60 --stall-seconds=30`, log
`/switch/sssvnx-game/native-diag.log`, timeout 90 s, `ensure=false`, `restore=false`,
`input_plan=None`, remote `/switch/sssvnx-hil/sssvnx-native-sprite.nro`; on-card SHA matched.
Run: exit 0, timedOut=false, processLeaked=false, elapsed 9,896.68 ms, inputCleared=true, verdict
FAIL `overlay2-not-linked`, `SSSV_NATIVE_APP_EXIT status=clean` (exact `APP_EXIT=clean` is
PASS-only, absent; post-exit capture skipped by `restore=false`). Observer: eligible at frame
13/seq 12 `4323.08 ms`; request `4325.08 ms`, return `5960.83 ms`, temp timeout 5.0 s restored
to 15 s, `force=False`, no guard refusal; JPEG `trademark-115930-382246.jpg` 173,290 B
1280x720 SHA `9EF35451...018D` (no exact frame assigned); latest frame before request 13,
235 subsequent presented frames 14..248 logged. Source verification: `sssv.us.yaml:3973`
`img/menu/trademark` at ROM `0x698340` 320x240 RGBA16, `overlay1_6384F0.c:544` unpack,
`:891-922` counter/fade/scissor (`(8,8)-(312,232)`). Comparison against local extraction
`out/native/evidence/session16-analysis/menu_trademark.bin`: bilinear 3x pillarbox+scissor
full-frame MAE 1.537/RMSE 4.459/correlation 0.99683; bbox `(193,24)-(1095,695)` matches mapped
reference; 99.995% outside scissor <=8 dark; 92,293 JPEG colors vs 1,486 source colors. Credible
visible-title evidence obtained; named human panel evidence NOT OBSERVED (formal acceptance
pending). Logs: stdout 44,720 B `9EE2C1F1...C61A`, stderr 26 B `B2CF22C8...7BFC`, fresh
diag 3,757 B `685B1FB7...5087` (68 lines, ends VERDICT FAIL), stale boot `688A9D...4828`; no
10 s PROGRESS; no crash/fatal. Cleanup: final status uptime 76,867 s continuous from 76,798 s,
battery 73%, lock absent/port 28771 free/nxlink gone, final guarded non-forced screenshot
`0xe0ce` (foreground unverified; no restart/close-app), console untouched, isolated cwd
preserved saves (R48 open).

**Overlay transition trace (architect review + source).** Pinned overlay1 `:912-922`:
counter >260 sets `D_80299E08_63D4A8=761`; `>=0x2F9 && <0x3E8` sets `D_80152E90=0`,
`gOverlayState=4`, `gAttractModeState=10`. `thread6.c:267-296` transforms state 4 to 2
(phi_s1=1), after 3 frames sets `D_80152E98=1` and `load_overlay(D_80152E90=0)`; native
`overlay_dispatch.h:12-14` maps ID 0 to overlay 2, `libultra_compat.c:307-339` logs/gates
`func_80294E50_6A6500`. Entry `overlay2_6A6500.c:61-64` sees `D_80152E98==1`, calls
`func_8038FD74_7A1424` and clears flag; `overlay2_7A0DA0.c:437-441` branches
`gAttractModeState==10 -> load_intro()` which sets `gGameState.level = DMA_INTRO` (`:358`,
`levels.h:41` = 36), `init_level()`/`reset_player_progress()`. Branch statically reachable and
selected by the live transition; entry call itself unexecuted in the failing OFF run because
`overlay2-not-linked` fires first. Shipwright reference `code_800FC620.c:23` makes `Overlay_Load`
a no-op with static host objects; SSSV N64 loader instead DMA-reloads text/data/rodata and
`bzero`s BSS on every `load_overlay`; native `main_7770.c` staged stub disables DMA/bzero, so
overlay `.data/.rodata/.bss` initialize once at process load and persistent overlay state is
not reset on re-entry (architect uncertainty: no native re-entry path exercised).

**ON cross-build and exact link failure.** `build_native.ps1` extended with
`-Overlay2Linked`, `-GameStageDir`, `-LusStageDir`, `-ImGuiStageDir`; default overlay OFF.
Fresh isolated cross-build command: `build_native.ps1 -Fresh -BuildDir out/native/build-m04a-ov2
-LinkGame -Overlay2Linked -BuildId m04a-ov2-link-20261215 -GameStageDir .../staged/sssv-ov2
-LusStageDir .../deps/lus-staged-ov2 -ImGuiStageDir .../deps/imgui-staged-ov2 -Seed
.../deps/imgui-staged/imgui-src` (Ninja, devkitA64, no shared-stage overwrite). Effective
`SSSVNX_NATIVE_OVERLAY2_LINKED=1` verified in compile_commands and object disassembly:
`libultra_compat.c.obj` has `bl func_80294E50_6A6500` at `sssv_native_overlay_frame+0x40`
(overlay1 path at +0x28). First link failed: unique unresolved 215 / 619 references
(`ov2-before-link.log` SHA `2410208944...BBC`, map `E7C57C50...BE257`, before cref map SHA
`72F38763...9B51EB9B`); `nm -A` showed `terminal_background.c.obj` U for
`D_803B6310_7C79C0`, `gTerminalFadeStep`, `gTerminalPhase`, `gTerminalTransitionCounter`,
`D_803B58E0_7C6F90`; `--trace-symbol` shows the four 0x7C79C0 refs from
`terminal_background.c.obj`; `--cref` confirms. Ownership: pinned `asm/data/7C79C0.data.s`
(only in raw asm, not C data files), `sssv.us.ld:7469-7470`, `sssv.us.yaml:4180-4181`,
`symbol_addrs.us.txt:1928-1930`; schema u16 @0 size4 slot, s16 @4, u8 @8, u8 @12, 16 bytes
with padding spans `(2,4),(6,8),(9,12),(13,16)`. Not archive ordering/local symbols; excluded
source/generated data (native links 637 generated `src.us/data/*.c`, not raw pinned
`asm/data/*.s`); OFF `nm -u=0` proved nothing about ON.

**First verified obstacle removed locally.** `gen_standalone_data.py` parses the pinned asm,
fails closed on label/offset/drift/overlap, decodes big-endian values with signed s16,
emits typed writable C definitions + explicit padding into the ON build stage only
(`sssvnx_terminal_data_7C79C0.c`), never zero-filling unknown data or hardcoding ROM values.
`stage_game_sources.py --overlay2-linked` runs it, adds `standalone_data_files` and the new
staged file list; `CMakeLists.txt` adds it with `-fno-toplevel-reorder` only when ON; staged
object `nm -n -S` offsets `0,2,4,6,8,9,12,13` (fields 0,4,8,12 sizes 2,2,1,1; pad 2,6,9,13),
section size 0x10, bytes all zero (actual pinned values). Synthetic nonzero/signed/padded
fixture tests (`test_overlay2_staging.py` 6 emitter tests) + host C fixture PASS. Rebuild ON:
unique unresolved 215 -> 211, total 619 -> 589, removed exactly the four symbols, no added
(after log SHA `3E98CFF1...0BB1`). Remaining blockers exact: 211 unique
(144 raw data/global, 66 `__7D...Segment*` link symbols, 1 binary asset
`D_010084A0_41D70_bin`); next direct overlay-2 group is `D_803B58E0_7C6F90` (pinned
`asm/data/7C6F90.data.s`, 2 refs in `terminal_background.c.obj`), plus other raw
`asm/data/*.s` groups/segment symbols; ON link still fails, no NRO/ELF produced.

**R47/R49 and remaining BASE wrappers (host).** `text_compat.c` R49 fix clears full offset
table on every successful decode and installs EOM at `data[0]` for zero messages; RED 80/4 ->
GREEN 80/0 (`text_compat_test` includes canaries, 200 vs 201 offsets, 6000+32 words 6016 vs
6000+34 words 6017, malformed/rollback, signed s16). Staged `main_78F0.c`/`functions.h` now
take `msg_offsets_count,data_capacity`; all 8 staged callers pass 350/7000 (`D_8022E3F0`) or
200/0x1780 (`D_803F3330`/`D_803F34C0`) by destination; UnpackRNC error loop bounded by
capacity; `scorpion.c` declarations guarded. Two remaining BASE wrappers in
`overlay2_7A0DA0.c:2385`/`ui_main_menu.c:1340` removed under per-function exact-match guards,
coordinate units preserved (overlay2 direct 4x coords; UI `*4`). `test_overlay2_staging.py`
9 OK; 45 Python tests OK; 19 native suites 1,559/0; `sprite2d_path_test` 220/0; artifact audit
PASS for frozen production; OFF regression details below. N08/R47/R48/R49/R50 remain open
(no runtime safety claim from failed link); no push/release/milestone closure.

**OFF regression and artifact audits.** Fresh isolated OFF cross-build
`out/native/build-m04a-ov2-off-reg` (`m04a-ov2-off-reg-20261215`, LinkGame ON,
Overlay2 OFF, fresh stages `sssv-ov2-off`/`lus-staged-ov2-off`/
`imgui-staged-ov2-off`, no `-DSSSVNX_NATIVE_OVERLAY2_LINKED=1` in
compile_commands, no standalone data file in OFF stage) succeeded exit 0:
NRO `CB3C4E6BD3E32FEB334C4B520BB6B628F06B388E0E9592D63FE1916DD606B09B`
12,341,304 B; ELF
`3F7861F81EEF8352D414B30F2BE0D486746AFE1982497FDC5777888725C28E0E`
26,960,848 B; map
`21D65037F9198339E9B6A15581167EBA6F38A92C72368F5B58E45C9BA598BFEC`
14,742,577 B; NACP `2E7FD5E0...C950`; link audit PASS bytes 14,577,843; UAM
isolation audit PASS 13/0; artifact audit PASS errors=0
`mapped=0xf79000 rela=74 relr=804/30,893`; `nm -u` 0; NOT DEPLOYED. Frozen
production artifact audit PASS independently (`m04a-sprite-prod-20261215`,
relr 804/30,893, `nm -u` 0). Final code-reviewer review of code diff
`2517b589...835b299`: two HIGH findings fixed in `835b299` (text fixture
350-offset canary array enlarged 202->352; stage-directory overrides in
`build_native.ps1` and destructive staging in `stage_game_sources.py`/
`stage_imgui.py` now require strict children of repo `out/`; observer record
writes catch OSError and STOP_PREFIXES is shared); re-review APPROVE (both
HIGH findings resolved, no new blocker).

## Session 22 - Overlay-2 link closure: Dan clips, animal table, binary mipmap (2026-12-15)

Starting HEAD `eadaa384dab2449e51cea2846e940acdcba21d23` clean; compared equal to
the requested baseline (no newer work). Pins re-verified clean: `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`. Frozen artifacts re-hashed unchanged
(`m04a-sprite-prod` NRO `3EEC125E...603C4`, ELF `660992...C593`, map `69C392...EA9`;
shadertrace NRO `7A500461...0C9D`; sprite-diag `B4507FF4...C4DE`;
uamiso-prod `2BB30D...8955`; uamiso-diag `8D8EB5...7D88`). ECC: `search-first`
loaded and applied locally plus primary GitHub raw checks (Shipwright
`AnimationFactory.cpp` at `ac8b23a`, `mkst/sssv` `dan.c` at `1ed404c`);
architect ownership/lifetime trace; tdd-guide wrote the RED suite (`f9f9138`,
refined `bea1d4e`); cpp-reviewer ABI/bounds/relocation review; code-reviewer
final diff review; verification-loop applied manually for ON/OFF comparison.
cpp-reviewer confirmed no CRITICAL/HIGH defects and identified LOW fail-open
validation gaps, fixed and re-checked: mandatory dan.h slot-table match,
ROM-qualified rig symbol VRAM/ROM prefix check, exactly 33 ClipData `&`
references, required valid bank index in alias emission, nonzero standalone
remainder, duplicate bin asset refusal, and host harness ROM SHA-256 gate plus
VCVARS override; affected Python (79 OK) and Dan host harness (4,697/0) rerun.
code-reviewer final diff review found no blocking code defects; one required
docs-accuracy correction (RED evidence is 34 tests, `failures=39, skipped=3`)
was applied to the session records.

**Baseline ON reproduction.** Fresh isolated ON build command:
`build_native.ps1 -Fresh -LinkGame -Overlay2Linked -BuildId
m04a-ov2-link-20261215-s22a -BuildDir out/native/build-m04a-ov2-s22a
-GameStageDir out/native/staged/sssv-ov2-s22a -LusStageDir
out/native/deps/lus-staged-ov2-s22a -ImGuiStageDir
out/native/deps/imgui-staged-ov2-s22a -Seed
out/native/deps/imgui-staged/imgui-src`. Link failed exit 1: **211 unique / 589
reported references**, log `58AE1155...929C` (191 MB), exact set + per-symbol
counts equal session-21 after log `3E98CFF1...0BB1`; session-21 recorded hashes
re-verified (before log `2410208944...5BBC`, before map `E7C57C50...BE257`, cref
map `72F38763...9B51EB9B`; no post-fix map exists because link fails). Effective
`SSSVNX_NATIVE_OVERLAY2_LINKED=1` confirmed in `compile_commands.json`; object
`libultra_compat.c.obj` has `bl func_80294E50_6A6500` at
`sssv_native_overlay_frame+0x40` (overlay1 path +0x28). Local sorted inventory
`out/native/evidence/session22/inventory_on_baseline.tsv` distinguishes final
link unresolved names (211/589) from archive per-object `nm -A -u` names
(2,951 unique/6,492 lines; 2,740 resolved before final link); remaining 112
grouped by owning pinned asm file in `inventory_remaining_groups.txt` (15
groups: gorilla 20, kangaroo 16, polar_bear 15, overlay2_707310 12, evo 11,
scorpion 9, overlay2_6DCA10/vulture/walrus 5 each, 7B7C80/overlay2_716900 4
each, overlay2_725D10/rabbit 2 each, 2CB20/overlay2_716900_data 1 each).

**Dan clip group (verified before implementing).** Joined `dan.h:91-134`
(33 `ExtraRomData` rows) and `:273-308` (33 `ClipData` rows) with
`sssv.us.yaml` (`_7D1AD0` onward), `symbol_addrs.us.txt:1248-1281`, generated
`sssv.us.ld` and current-build `rom_assets.json`: all 33 published
ROM-qualified identities/offsets match and `rig_rom - segment_rom_start ==
rig_vram - segment_vram` for all 33. Clips 13 and 21 share `0x803FE52C` but are
distinct ROM-qualified symbols `D_803FE52C_7D6DDC` and `D_803FE52C_7D9ECC`
(segments `_7D6770`/`_7D9860`; keyframe data differ). First two rigs are defined
by C objects `7D1AD0.c.obj`/`7D2F50.c.obj`; other 31 YAML entries are raw data.
Intersection: the baseline's 66 missing `__7D...SegmentStart/DataEnd` names and
31 missing raw `RigAnimation` names (all 97) were targeted. `gen_dan_data.py`
validates the N64 in-segment layout (signed s16 leading at +0, padding +2..4,
10 descriptors at +4 of u32 pointer/s16 count/u16 pad = 0x54 bytes; clip 1 rig
at +0x3BC in 0x410 segment leaves exactly 0x54), translates each pointer
relative to its own segment with checked bounds/alignment/count/null/rig-header
overlap/sharing rules, rejects unexplained layouts with clip index and offending
offset, verifies every track/keyframe of C controls 7D1AD0.c/7D2F50.c, and
enforces leading == sum(counts) across all 33 (clip1 leading 0x44=68, fixed
playback loop stays 10). Emits 31 scalar native `RigAnimation` + private static
keyframe arrays (typed values; stable owned storage) and one assembly unit with
two 16-byte BSS anchors (`0x1480`/`0x840`) plus 66 section-relative aliases
(no absolute N64 RAM addresses). `dan.h` staged declaration fix changes the 33
`extern RigAnimation X[]` declarations to compatible scalar `extern RigAnimation
X` and adds `&` to the 33 ClipData table references (scalar no longer decays to
a pointer); clip/sfx tables and selection logic otherwise unchanged. devkitA64
probe rc=0: `offsetof(RigAnimation,boneTrack)=8`, `sizeof(BoneTrack)=16`,
`sizeof(RigKeyframe)=14`, ten tracks=0xA8; ABI asserts added to
`abi_game_contract.c`. Effective compile paths show staged `dan.c` with game
include order; target objects verified (`VERIFY_DAN_TARGET checks=742
failures=0`: 31 rigs size 0xA8; 66 aliases in `.bss.sssvnx_dan_banks` size
0x1cc0 align 16; `dan.c.obj` 165 `R_AARCH64_ABS64` table relocations exact
33x5 fields). Host harness (`build_dan_host_test.py`, test-only doubles) passes
**4697 checks/0 failures**: exact `func_80397734_7A8DE4(10,0)`, slot offsets
0/23/10, both banks, clips 13/21, repeated loads, long-then-short transfers with
guard canaries, signed extremes, null count-0 tracks, fixed 10-track loop; this
is host code exercise, not a hardware menu call. The separate attract-state 10
branch `load_intro` at overlay2_7A0DA0.c:438 remains untested on hardware.

**Independent data cases.** `D_803B58E0_7C6F90`: pinned asm single label extent
0x440, 68 `struct107` rows (7 signed s16, stride 0x0E) = 0x3B8 bytes + 0x88
verified zero remainder; boundaries verified against YAML `[0x7C6F90,data]` ->
`[0x7C73D0, .data, ...]` and ld `build/asm/data/7C6F90.data.s.o`; emitted typed
`struct107[68]` + explicit remainder array (never a 16-byte stride/invented
padding); all 68 rows match pinned `behaviours.c` table, first/last IDs tested,
synthetic signed/remainder/drift tests; target object symbol size 0x3B8 +
remainder 0x88 in 0x440 section align 2. `D_010084A0_41D70_bin`: YAML entry
`[0x41D70, bin, D_010084A0_41D70]` to next boundary 0x43DA0 = 0x2030 bytes;
symbol_addrs VMA 0x010084A0 = segment1 vram 0x01000000 + (0x41D70-0x398D0);
referring object `overlay2_6AE5A0.c:1175` addresses
`base + ((frame*1372)<<1)` = `+frame*0xAB8`, frames 0..2 (3x0xAB8=0x2028 plus
8 zero tail bytes confirmed); ON-only whitelisted `gen_rom_segments`/`gen_game_assets`
path emits 16-byte aligned blob, manifest and VMA registration with no PNG
conversion/blanket binary inclusion; target object symbol at 0xa700 size 0x2030
equals ROM slice and blob (SHA `A09D068D...B550`).

**Generation and link stages.** CMake invokes `gen_dan_data.py` after
`gen_rom_segments.py` succeeds using the current build's `rom_assets.json`
(never prior stage), passes `--overlay2-linked` only ON, wires all new inputs
into `CMAKE_CONFIGURE_DEPENDS`/mandatory staged files, and adds ON-only
generated C (`-fno-toplevel-reorder`) and ram asm. Deterministic final stage
hashes: dan data `0CBDB53D...523B` (113,151 B), dan ram `3BBB9F2D...17BA`
(11,264 B), standalone 7C6F90 `9AEA1E9F...741B` (4,774 B), terminal 7C79C0
`2840A378...B17A` unchanged. Incremental ON relinks exact: **211/589 -> 114/459**
(removed exactly 66 RAM + 31 rig = 97; added 0; refcounts unchanged; log
`5A8BEE95...E3D`), **-> 113/457** (removed exactly `D_803B58E0_7C6F90`; added 0;
log `60A57E72...DFD`), **-> 112/453** (removed exactly
`D_010084A0_41D70_bin`; added 0; log `4BFF3EB7...22B`). Final remaining 112 =
baseline 112 OTHER_DATA exactly. Map object diff baseline->final: three new
objects (`sssvnx_dan_data.c.obj`, `sssvnx_dan_ram.s.obj`,
`sssvnx_standalone_data_7C6F90.c.obj`), zero discarded objects. ON link still
fails; no ON ELF/NRO produced, so ON link/artifact audits NOT RUN.

**Tests and OFF regression.** TDD RED `f9f9138` (34 tests, failures=39,
skipped=3) -> GREEN 34 new tests; combined Python **79 tests OK** (45 existing + 34 new);
nineteen existing native host suites **1,559/0** plus Dan focused host harness
**4,697/0**; offline HIL **80 OK**; self-check **31/31**. Fresh isolated OFF
regression `build-m04a-ov2-off-reg-s22` (`m04a-off-reg-20261215-s22`, LinkGame
ON, Overlay2 OFF, fresh stages `sssv-ov2-off-reg-s22`/`lus-staged-ov2-off-reg-s22`/
`imgui-staged-ov2-off-reg-s22`) exit 0: NRO `9E667A0A...BC54` 12,341,304 B;
ELF `6FF98AB2...D995` 26,961,256 B; map `3A6579CE...3FDD` 14,742,881 B; NACP
`2E7FD5E0...C950`; audit_link PASS bytes 14,578,148; UAM isolation PASS 13/0
(slots 0x6b6860/0x6b6880); audit_artifact full-native PASS errors=0
`mapped=0xf79000 rela=74 relr=804/30,893`; `nm -u` 0; OFF stage has no Dan
generated C/ram, no 7C6F90 file, no bin blob/table entry, no overlay2 define.
N08, human acceptance, R47-R50 remain open; no console access/deployment/
restart/renderer change/dependency update/push/release. Local raw evidence:
`out/native/evidence/session22/` (`inventory_on_baseline.tsv`,
`inventory_remaining_groups.txt`, `baseline-summary.txt`, `final-evidence.txt`,
logs/audits above).

**Next action (one).** Implement the next whole residual raw-data owner group
`asm/data/sssv/animals/gorilla.data.s` (20 symbols) through the same fail-closed
typed writable generation plus fresh ON restage/relink; prediction: unresolved
unique 112 -> 92 and references 453 -> 307, removing exactly those 20 names with
no added names; falsified if the removed set differs, any new name appears, or
ownership/provider evidence disagrees.

## Session 41 (2026-12-17) - CPU framebuffer coherency and interactive START

Starting HEAD `32a684beefe8534966ea6dd99f5f267fa6399fad`; pins unchanged (`mkst/sssv`
`1ed404c...`, SDK fork `ebc73baf...`). Baseline S42 candidate/captures re-verified unchanged
under `out/native/evidence/session41/`. TDD RED `66d0e85` -> GREEN `5b0a4b5` -> review hardening
`1a6b01f`: `framebuffer_readback.c/.h` converts Fast3D fb0 bottom-up host-order RGBA5551 via the
4:3 content rect (160..1119 at 1280x720) into 320x240 big-endian top-down (153,600 B), rejects
unchanged/incomplete (first or last sentinel untouched) scratch, bounds all geometry dimensions
and never partially writes; `framebuffer_sync.cpp` serializes guest consumers with an
owner/generation token and handles abort during in-flight service (`SSSV_FB_SYNC_ABORTED`, no
sticky failure); compat header uses matching `int` prototype; `gfx_submit.cpp` services readback
on the main pump, holds interpreter shared_ptr, clears texture cache on success, and reports
`fb_cpu=failed|coherent|untested` with failure precedence; staging inserts sync before
`func_80298F1C_63C5BC`, thread6 fade copy (`memcpy_sssv(src,dst)` source is first argument),
overlay2 pause background and mission-brief consumers (on demand only; no RNC scratch writes).
Scene observation appends read-only `ready/pad/g00c/g020/pending` (768-byte formatter, old
markers rejected); `tools/hil/interactive_start.py` sends one source-backed `PLUS` tap, requires
strict ok/ordered causal events/nonzero FB_SYNC between ready and transition/finalize fresh-log
reparse and a local-verified fresh-log-bracketed `post_start` capture; passive input path
unchanged. Review dispositions in `out/native/evidence/session41/reviews.md`. Fresh production
candidate `out/native/build-m04a-fbsync-prod-s41-r2` (`54011D79...8F9A45E`, 13,552,907 B) and
diagnostic counterpart audits PASS (link 16,304,117/16,345,573; UAM 13/0; artifacts errors=0;
`nm -u` 0). Bounded run `nxlink-20261217-s41-fbsync-int-r2` (on-card SHA matched, 125,498.88 ms,
PASS/clean, 6,382 presented/0 failed) validated `PLUS` tap -> raw pad `0x1000` frame1119 ->
state 10 frame1120 -> `pending=1` frame1151 -> overlay2 frame1152 ->
`SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=65913 fnv=8B326B8A` ->
`fb_cpu=coherent failed=0 fb_sync_ok=1 fb_sync_fail=0` and sceneVerified BANK SELECT capture
180,641 B `EA1A3942...73E5` (fresh anomalies before/after []); no input after START;
non-restarting restore `recovery-20261217-053331-c5u1` netloader-ready/home/inputCleared,
uptime 226,310 -> 226,446 s. R65 corrected (GfxSpVertex also applies AdjX; 2D stays 160..1119
while 3D/fullscreen paint margins 32..1247); aspect policy unchanged. Human visual/N08
acceptance remains NOT VERIFIED.

## Session 42 (2026-12-17) - standalone normal-mode launch, Minus+ZR exit and source-faithful trademark fade

Starting HEAD `25f4616fe4ca82a9cfe978f3c43606e8b7b2eda8` clean; pins unchanged
(`mkst/sssv` `1ed404c...`, SDK fork `ebc73baf...`; no SDK change). The native
route no longer applies an unconditional 5 s deadline to no-argument launches:
`native_args` selects normal mode (no deadline/bounded stall) vs bounded
`--seconds=1..3600` strict test mode, rejecting malformed/duplicate/conflicting/
unknown/overlong/unsafe-path arguments and clearing parsed fields on rejection;
`run_verdict` passes normal only on explicit user/platform exit and bounded only
on deadline. `native_exit` implements the 20-consecutive-poll Minus+ZR chord;
`platform_switch` owns one SDL-compatible HID configuration in platform init and
polls user/platform exit before each frame input pump; `controller_bridge`
strips N64 R while the chord is held (A/Start preserved); `lus_platform` reads
`window->IsRunning()` without a second appletMainLoop; `g_game_frames` and the
scene marker formatter are 64-bit. `normal_launch.py` provides an NXLink
normal-mode observer (distinct from physical Sphaira manual launch) with exact
final-log evidence, guarded pre-input screenshot and 1800 ms chord; shared HIL
game-launch validation enforces strict bounded/normal grammar, 1800/255-byte
final Sphaira cap and explicit `normal_mode=True`; `production_run` delegates to
it. Path overrides are structurally constrained and ROM header log output is
sanitized.

Fade fix: original N64 layout maps `gAsinDegreesQ8Table[counter+233]` to
`gSineTable[counter-159]`; native AArch64 OOB read landed in atan floats and
produced non-monotonic intensities with no zero. `stage_game_sources.py` now
emits the exact `spC7 = 0xFF - gSineTable[D_80299E08_63D4A8 - 159]` (staged
`overlay1_6384F0.c:932`) with fail-closed drift/duplicate checks; semantic tests
pin the monotonic 247..0 curve and first zero at counter 244. No SDK or game
source is committed.

TDD/evidence commits `07363d4`..`8a2dbd9` (details in `docs/PROGRESS.md`);
independent reviews (`architect`, `cpp-reviewer`, `code-reviewer`,
`security-reviewer`, `tdd-guide`) in
`out/native/evidence/session42/reviews.md`. Host verification: native Python
191 OK, HIL 178 OK, self-check 37/37, hygiene PASS, MSVC suites (native_args
386/0, native_exit 75/0, run_verdict 82/0, controller_bridge 29/0,
startup_diag 93/0, others), scene host 64/0, framebuffer 131/0.

Final production candidate `out/native/build-m04a-launch-prod-s42-r2`
(`sssv-nx-20261217-s42-launch-prod-r2`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2
linked, fresh stage `sssv-launch-prod-s42-r2`): NRO `19E6ABB7...87530`
(13,561,099 B), ELF `CFFC6AE8...D4EE5` (34,525,232 B), map `306EDD55...C389`
(16,499,883 B), NACP `DDAD6FCA...5ED88`; link audit PASS bytes=16309611; UAM
13/0 trace absent; full-native artifact PASS errors=0 nro_bytes=13561099
mapped=0x1171000 rela=638 relr=984/32738; `nm -u` 0; baseline `0F798824...`
unchanged. Hardware matrix A-F (D-79, no restart, uptime 245,207->246,259 s):
true manual Sphaira launch ran 94.111 s to title/PRESS START and exited cleanly
via Minus+ZR (`RUN=unset`, `VERDICT PASS reason=user-exit`); NXLink bounded run
125,667 ms PASS 6,386 frames/all six captures; fade full/dim captures and
transition frame245 timer260; interactive START->BANK SELECT PASS 125,536 ms
with `fb_cpu=coherent` and post_start 110,484 B `C01C31A0...FE764`; all
restores non-restarting ok; final on-card SHA matched final NRO. Human
visual/N08 acceptance NOT VERIFIED; R65 policy open; residual risks R66-R69.
Evidence `out/native/evidence/session42/` (`hardware-run-summary.md`,
`launch-matrix.md`, `reviews.md`, `hardware/`), raw runs `out/hil/runs/`.
