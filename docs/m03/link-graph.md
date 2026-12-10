# M03 — link-graph reconnaissance

- **Date:** 2026-12-10
- **Task:** M03-T01
- **State:** inputs recorded; decisions open

---

## 1. Inputs and pins

| Input | Value | Evidence |
|---|---|---|
| Upstream SSSV_Recomp | `a4dbfe4` | sibling checkout, `git rev-parse HEAD` |
| N64ModernRuntime | `ca568b6` | submodule pin |
| RT64 | `9166076` | submodule pin |
| DevkitA64 | GCC 16.1.0 | M01 |
| Switch CMake toolchain | `C:\devkitPro\cmake\Switch.cmake` | exists |
| deko3d | `libdeko3d.a` 3,633,342 B; `libdeko3dd.a` 3,831,300 B | `C:\devkitPro\libnx\lib` |
| uam | `C:\devkitPro\tools\bin\uam.exe` 2,492,928 B | exists |
| `plume_deko3d` | MIT files in `%TEMP%\sssv-research\sa2-nx\app\thirdparty\plume` | deps.lock §5.1 |

---

## 2. Target link graph

```
SSSVRecompiled.nro / .elf
├── switch/source/stub_main.cpp     libnx applet loop + stub recomp_entrypoint
├── librecomp                       GPL-3.0; core runtime (29 sources)
├── ultramodern                     GPL-3.0; scheduling, VI, AI, PI, timers
├── N64Recomp (runtime library)     GPL-3.0; recompiler support
├── LiveRecomp + sljit              GPL-3.0; JIT (decision required)
├── rt64                            MIT; renderer core
├── plume_deko3d                    MIT; deko3d RHI backend
├── deko3d                          zlib; libdeko3d.a
└── libnx                           MIT
```

All libraries are static. M03 links them; M04 boots them.

---

## 3. What is already portable

- **`ultramodern`** is platform-neutral apart from `task_win32.cpp`, whose entire body is
  `#ifdef _WIN32` (`ultramodern/src/task_win32.cpp:1-13`). Off Windows it is an empty translation
  unit. `scheduling.cpp` uses the runtime's own thread queue, not OS threads
  (`ultramodern/src/scheduling.cpp:3-48`).
- **`librecomp`** is a 29-file static library (`librecomp/CMakeLists.txt:9-39`) with platform
  branches only for `NOMINMAX` (`:59-61`).
- **`deko3d`** and the **Switch CMake toolchain** are installed.

---

## 4. Gaps that shape M03

### G1 — RT64's CMake is desktop-only

`lib/rt64/CMakeLists.txt`:

- `:6-8` Apple, `:38-63` Windows/macOS/Linux tool paths (DXC), `:74-80` plume subdirectory,
  `:284-304` SDL2 lookup, `:419-428` include paths and DXC.
- There is **no** `NintendoSwitch` branch, and the RT64 tree vendors its own `plume`
  (`src/contrib/plume`), not `plume_deko3d`.

**Consequence:** a Switch target must compile the RT64 core without its desktop frontend and
without its own `plume` backend, then link `plume_deko3d`.

### G2 — the plume interfaces diverge

| Header | RT64 `9166076` | `sa2-nx` plume |
|---|---|---|
| `plume_render_interface.h` | `3271F45F17DB…` | `3E9BE3179CB3…` |
| `plume_render_interface_types.h` | `AA33CEA539ED…` | `5D92CCA6E58E…` |
| `plume_render_interface_builders.h` | `98E02089C979…` | `B0F4B0A24FC9…` |

`plume_deko3d` is written against the `sa2-nx` interface; RT64 is written against its own.
This is the milestone's central decision (T04).

> **Correction (T04, 2026-12-10).** The hashes differ, but the *contents* do not diverge.
> The sa2-nx copy is a **strict superset** of RT64's: virtuals 123→128 (+5/−0), enum
> members 263→273 (0 removed), structs 80→81, and **0 of 115 shared signatures changed**.
> What is genuinely absent is the `__SWITCH__` platform branch — RT64's `types.h` ends in
> `static_assert(false, 'RenderWindow was not defined for this platform.')`. T01's hash
> comparison was correct but did not license the 'divergent fork' reading; the decision is
> smaller than this section implied. See [`t04/interface-spike.md`](t04/interface-spike.md).

### G3 — `PLUME_DEKO3D` expects uam **source**

`sa2-nx/app/thirdparty/plume/CMakeLists.txt`:

- `:187` `option(PLUME_DEKO3D "deko3d back end (Switch)" ON)`
- `:189-191` requires `PLUME_SWITCH_UAM_DIR` and fails without it
- `:198-200` compiles `plume_deko3d.cpp` + `plume_deko3d_commands.cpp` and defines `PLUME_DEKO3D=1`
- `:217-219` runs a shader build through the devkitA64 linker/nm/objcopy

devkitPro ships `uam.exe`, not the source tree. Either drive `uam.exe` directly for the required
shader set, or vendor the uam source with its license.

### G4 — `RECOMP_FUNC_WEAK` is absent

```text
git -C lib/N64ModernRuntime grep -n RECOMP_FUNC_WEAK   → exit 1
```

R6 predicted this. The weak-override mechanism must be added as a minimal runtime patch, or the
override strategy documented. It is a link-time requirement for patch functions that replace
recompiled game functions.

### G5 — `LiveRecomp` brings sljit JIT

`librecomp/CMakeLists.txt:66` links `ultramodern N64Recomp LiveRecomp` privately.
`N64Recomp/CMakeLists.txt:181-193` defines `LiveRecomp` as `live_generator.cpp` + `sljitLir.c`.
sljit emits executable code at runtime, which is a Horizon constraint and unnecessary for an MVP
built from precompiled functions.

**Options:** exclude `LiveRecomp` behind a guard in the `librecomp` link; keep it only if a runtime
feature requires it.

---

## 5. Source inventory

### `ultramodern` (16 files)

`audio.cpp`, `error_handling.cpp`, `events.cpp`, `extensions.cpp`, `input.cpp`, `mesgqueue.cpp`,
`misc_ultra.cpp`, `renderer_context.cpp`, `rsp.cpp`, `scheduling.cpp`, `task_win32.cpp` (empty off
Windows), `threadqueue.cpp`, `threads.cpp`, `timer.cpp`, `ultrainit.cpp`.

Includes: `include/`, `thirdparty/`, `thirdparty/concurrentqueue`, `thirdparty/sse2neon`.

### `librecomp` (29 files)

`ai.cpp`, `cont.cpp`, `config_option.cpp`, `config.cpp`, `dp.cpp`, `eep.cpp`, `euc-jp.cpp`,
`extensions.cpp`, `files.cpp`, `flash.cpp`, `heap.cpp`, `math_routines.cpp`, `mods.cpp`,
`mod_events.cpp`, `mod_hooks.cpp`, `mod_manifest.cpp`, `mod_config_api.cpp`, `overlays.cpp`,
`pak.cpp`, `patcher.cpp`, `pi.cpp`, `print.cpp`, `recomp.cpp`, `rsp.cpp`, `sp.cpp`,
`ultra_stubs.cpp`, `ultra_translation.cpp`, `vi.cpp`, plus `thirdparty/o1heap/o1heap.c`.

### `plume_deko3d` (MIT)

| File | Size |
|---|---:|
| `plume_deko3d.cpp` | 198,509 B |
| `plume_deko3d.h` | 102,919 B |
| `plume_deko3d_commands.cpp` | 144,468 B |
| `plume_deko3d_region.h` | 6,307 B |

Vendoring rule: copy only these MIT files, include the plume MIT notice and the deps.lock §5.1
attribution, and do not inherit the `sa2-nx` GPL-3.0 label for unrelated code.

---

## 6. Open decisions

| ID | Decision | Owner | Needed by |
|---|---|---|---|
| M03-D1 | Port `plume_deko3d` to RT64's interface, adopt the sa2-nx interface, or shim | user | T05 |
| M03-D2 | Use `uam.exe` or vendor uam source | agent + user if license changes | T05 |
| M03-D3 | Exclude `LiveRecomp`/sljit from the MVP | user | T03 |
| M03-D4 | `RECOMP_FUNC_WEAK`: runtime patch vs documented deferral | user | T03 |

---

## 7. T03 result — runtime libraries for aarch64

**Built:**

| Archive | Size | Objects |
|---|---:|---:|
| `libsssvnx_ultramodern.a` | 4,986,698 B | 15 |
| `libsssvnx_librecomp.a` | 22,610,846 B | 29 |

**Runtime patch:** `docs/m03/patches/0001-n64modernruntime-switch-guards.patch` — `WindowHandle`
for `__SWITCH__`, the POSIX semaphore branch, and `_Exit` instead of `quick_exit`.

**Scope decisions:**

- **LiveRecomp/sljit and the five mod sources are excluded.** `mods.cpp` needs `dlopen`;
  `recomp.cpp`'s live path needs `mman`. T06 supplies the small `recomp::mods::` surface.
- **`RECOMP_FUNC_WEAK` needs no patch at this pin.** GCC's `RECOMP_FUNC` is
  `__attribute__((noipa, optimize("rounding-math")))` (`recomp.h:26-30`); generated patch symbols
  are uniquely suffixed (`get_target_aspect_00000000`), so interposition is not used. T06's link is
  the final proof.

**Open blocker (M04):** `recomp.cpp:855` reserves **4 GiB** of virtual address space
(`addresses.hpp:12`) and commits only the 8 MiB RDRAM window. The project `sys/mman.h` shim fails
every mapping so M03 can link; the real libnx virtual-memory reservation must be implemented for
M04 before `recomp::start` can allocate RDRAM.

---

## 8. Commands used

```powershell
# interface divergence
Get-FileHash <rt64>\src\contrib\plume\plume_render_interface*.h
Get-FileHash <sa2-nx>\app\thirdparty\plume\plume_render_interface*.h

# weak symbol absence
git -C <runtime> grep -n RECOMP_FUNC_WEAK    # exit 1

# toolchain inventory
Test-Path C:\devkitPro\cmake\Switch.cmake
Get-ChildItem C:\devkitPro\libnx\lib -Filter *deko3d*
Get-ChildItem C:\devkitPro\tools\bin -Filter *uam*
```

All checks were read-only. No file outside the governance docs was changed by T01.

---

## 9. Correction — RDRAM size (2026-12-10, T05 recovery)

The M04 blocker text above says `recomp.cpp` "commits only the 8 MiB RDRAM window". That is
incorrect: `recomp.cpp:859` calls `mprotect(rdram, mem_size, PROT_READ | PROT_WRITE)` with
`mem_size = 512 MiB` (`addresses.hpp:10`). The 8 MiB figure is `osMemSize`, not the committed
window. `MEM_*` subtracts `0xFFFFFFFF80000000` and has no bounds check; the 4 GiB reservation is
the sign-extended 32-bit address space, not a requirement for 4 GiB of physical memory.

Horizon does not provide the POSIX `mmap`/`mprotect` virtual reservation the desktop runtime uses.
The M04 remediation is a `__SWITCH__` allocation branch with `mem_size` reduced to a measured
working set (64 MiB recommended; 128 MiB fallback) and `allocation_size = mem_size`, not a libnx
4 GiB virtual reservation. See [`t05/renderer-reassessment.md`](t05/renderer-reassessment.md) §9.
