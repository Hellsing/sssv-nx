# M03 — ARM64 compile with a stub entrypoint

- **State:** `ACTIVE` — opened 2026-12-10 after M02 acceptance
- **Gate type:** cross-compile + link map + symbol audit (no execution)
- **Owner:** agent for T01–T06; user for T04 decision and T07 acceptance

---

## Why this milestone exists

M02 produced a working **desktop** control. M03 proves the same runtime and renderer sources
compile and **link for aarch64**, with a stub entrypoint, before any attempt to run on hardware.
Execution is M04. This is the cheapest place to discover that a library assumes Windows, a
renderer backend is missing, or a symbol cannot be overridden.

M03 touches **no game code**. It produces a linkable Switch binary whose entrypoint is a stub.

---

## Starting state — measured 2026-12-10

At `HEAD = c64bd3a`, branch `main`, working tree clean, no remote.

| Item | Value | How |
|---|---|---|
| M00–M02 | `DONE` | `docs/milestones/index.md` |
| `switch/smoke` | libnx Makefile build; M01 hardware PASS | `switch/smoke/Makefile` |
| `switch/CMakeLists.txt` | **absent** | `glob switch/**` |
| DevkitA64 | GCC 16.1.0 at `C:\devkitPro` | M01 |
| Switch CMake toolchain | `C:\devkitPro\cmake\Switch.cmake` | `Test-Path` |
| deko3d | `libdeko3d.a` 3,633,342 B; debug `libdeko3dd.a` 3,831,300 B | `C:\devkitPro\libnx\lib` |
| `uam` | `C:\devkitPro\tools\bin\uam.exe` 2,492,928 B | `Get-ChildItem` |
| Upstream | `a4dbfe4`, sibling checkout | D-9 |
| Runtime pin | `ca568b6` | `deps.lock.md` §2 |
| RT64 pin | `9166076` | ADR 0001 |
| `RECOMP_FUNC_WEAK` | **absent** at `ca568b6` | `git grep` exit 1 |
| `plume_deko3d` sources | MIT files in the `sa2-nx` research clone, ~500 KB | `%TEMP%\sssv-research` |
| plume interface | **RT64 and `sa2-nx` versions differ** | header SHA-256 comparison |

---

## Link-graph reconnaissance (T01, done)

Full detail and file:line evidence: [`../m03/link-graph.md`](../m03/link-graph.md).

Summary of the target:

```
SSSVRecompiled.nro / .elf
├── switch/source/stub_main.cpp        (libnx applet loop, stub recomp_entrypoint)
├── librecomp                          (GPL-3.0; runtime)
├── ultramodern                        (GPL-3.0; scheduling, VI, AI, PI)
├── N64Recomp (runtime library)        (GPL-3.0; recompiler support at runtime)
├── LiveRecomp + sljit                 (GPL-3.0; JIT — decision required)
├── rt64                               (MIT; renderer core)
├── plume_deko3d                       (MIT; deko3d RHI backend, vendored)
├── deko3d                             (zlib; libdeko3d.a)
└── libnx                              (MIT)
```

**Five concrete gaps found:**

1. **RT64's CMake has no Switch branch.** It selects Windows/macOS/Linux, requires SDL2/NFD/DXC,
   and adds its own `src/contrib/plume` (`rt64/CMakeLists.txt:38-80`). A Switch target must compile
   the RT64 core against the deko3d plume backend instead.
2. **The plume interface versions differ.** `plume_render_interface.h`, `_types.h` and `_builders.h`
   hash differently between RT64's copy and the `sa2-nx` copy that `plume_deko3d` targets. This is
   the milestone's central decision.
3. **`PLUME_DEKO3D` wants uam source, not the installed binary.** The `sa2-nx` CMake requires
   `PLUME_SWITCH_UAM_DIR` and builds a patched uam (`CMakeLists.txt:187-200`). devkitPro ships
   `uam.exe`; the shader pipeline must be adapted or the uam source vendored with its license.
4. **`RECOMP_FUNC_WEAK` is absent.** `recomp.h` has no weak-symbol mechanism at `ca568b6` (R6).
   Patch the runtime or document the override strategy.
5. **`LiveRecomp` pulls in sljit JIT.** `librecomp` links it privately
   (`librecomp/CMakeLists.txt:66`); sljit generates executable code, which is a Horizon constraint.
   Decide whether the MVP links it at all.

`task_win32.cpp` is **not** a blocker: its body is entirely `#ifdef _WIN32`
(`task_win32.cpp:1-13`), so it becomes an empty translation unit off Windows.

---

## Tasks

| ID | Task | Depends on | Autonomy |
|---|---|---|---|
| T01 | Link-graph reconnaissance and decision inputs | — | done |
| T02 | `switch/` CMake root + libnx stub `.nro` | T01 | **done** |
| T03 | `ultramodern` + `librecomp` compile for aarch64 | T02 | **done** |
| T04 | RT64 × `plume_deko3d` interface decision | T01/T03 | **user decision** |
| T05 | deko3d backend + uam shader path | T04 | yes (bounded) |
| T06 | Full link with stub entrypoint + symbol audit | T03/T05 | yes |
| T07 | Docs, corrections, closure | all | user accepts |

---

### T01 — Link-graph reconnaissance (DONE)

**Evidence.** `docs/m03/link-graph.md`; header hashes; `git grep RECOMP_FUNC_WEAK` exit 1;
`switch/smoke` inspection; devkitPro toolchain/deko3d/uam inventory.

**Decision inputs produced.** RT64 port strategy, plume interface choice, LiveRecomp scope, uam
shader path.

---

### T02 — `switch/` CMake root and libnx stub

**Scope.** Create the production build root required by `MASTER_PLAN.md:73`; do not touch
`switch/smoke`.

- `switch/CMakeLists.txt` — `project(SSSVRecompiledNX C CXX)`, `CMAKE_CXX_STANDARD 20`,
  `-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE`, `-D__SWITCH__`, link `nx`.
- `switch/toolchain.cmake` if a project-local wrapper is needed around
  `C:\devkitPro\cmake\Switch.cmake`.
- `switch/source/stub_main.cpp` — `consoleInit`, applet loop, a stub `recomp_entrypoint` that
  prints and exits.

**Command shape.**

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
cmake -S switch -B out/m03/build -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE=switch/toolchain.cmake `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DCMAKE_MAKE_PROGRAM=<vs18>/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe
cmake --build out/m03/build
```

**Toolchain deviation.** devkitPro's `Switch.cmake` hard-fails on `CMAKE_HOST_WIN32`
(`dkp-initialize-path.cmake:3-5`) and requires `switch-pkg-config`, which is not installed.
`switch/toolchain.cmake` states the same devkitA64 compilers directly; it is project-owned and has
no MSYS2 or package dependency.

**Acceptance — met.** ELF64 AArch64 PIE, 2,941,384 B; `.nro` 208,952 B with `NRO0` at offset
`0x10`; `sssvnx-stub.nacp` 16,384 B; map 491,576 B; no game code, no runtime libraries.

---

### T03 — Runtime libraries compile for aarch64

**Scope.** Compile `ultramodern` and `librecomp` (and the `N64Recomp` runtime library) from the
sibling checkout for Switch. Do not build the host tools.

**Known work.**

- `N64Recomp/CMakeLists.txt` defines `N64RecompCLI`, `RSPRecomp`, `RecompModTool`,
  `RecompModMerger`, `LiveRecompTest` unconditionally. Add a `RECOMP_BUILD_TOOLS` guard in a
  **patch**, or list only the runtime sources in `switch/CMakeLists.txt`.
- Decide `LiveRecomp`: if the MVP uses only precompiled functions, exclude it and patch
  `librecomp`'s private link (`librecomp/CMakeLists.txt:66`) behind a guard.
- `RECOMP_FUNC_WEAK`: add the weak-attribute mechanism to `recomp.h` as a minimal patch, or record
  why the override can wait. R6 already anticipates this patch queue.

**Acceptance — met.** `libsssvnx_ultramodern.a` (4,986,698 B, 15 objects) and
`libsssvnx_librecomp.a` (22,610,846 B, 29 objects) built with devkitA64 GCC 16.1.0. No Windows
headers; no host tool was built.

**Runtime patch (recorded).** `docs/m03/patches/0001-n64modernruntime-switch-guards.patch`:
`WindowHandle` for `__SWITCH__` (`renderer_context.hpp`), the POSIX semaphore branch
(`lightweightsemaphore.h`), and `_Exit` instead of `quick_exit` (`error_handling.cpp`).

**D3 — LiveRecomp/sljit and mods excluded.** The five mod sources and LiveRecomp are not compiled:
`mods.cpp` needs `dlopen`, and `recomp.cpp`'s live path needs `mman`. T06 supplies the small
`recomp::mods::` surface referenced by `recomp.cpp`.

**D4 — `RECOMP_FUNC_WEAK` documented, not patched.** At `ca568b6`, GCC's `RECOMP_FUNC` is
`__attribute__((noipa, optimize("rounding-math")))`, not weak (`recomp.h:26-30`), and the generated
patch symbols are uniquely suffixed (`get_target_aspect_00000000`), so no symbol interposition is
required for this pin. Adding a weak attribute would weaken every game function for no benefit.
This resolves the M03 exit criterion by documentation; T06's link is the final proof.

**Open blocker for M04.** `recomp.cpp:855` reserves **4 GiB** of virtual address space
(`addresses.hpp:12`) with `mmap`/`mprotect` and commits only the 8 MiB RDRAM window. `sys/mman.h`
here is a compile-time shim that fails every mapping; the real libnx virtual-memory reservation is
an M04 task, not a link requirement.

**Stop.** A required runtime patch exceeds the documented patch queue; `LiveRecomp` cannot be
excluded without changing `librecomp` semantics beyond a guard.

---

### T04 — RT64 × plume_deko3d interface decision

**Scope.** Resolve the divergent interface before writing the backend into the build:

- **Option A — port `plume_deko3d` to RT64's interface.** Keep ADR 0001's RT64 pin untouched; adapt
  the MIT backend to RT64's `plume_render_interface.h`. Risk: the sa2-nx backend may rely on newer
  interface members.
- **Option B — adopt the sa2-nx plume interface for RT64.** Replace RT64's
  `src/contrib/plume/plume_render_interface*.h` with the sa2-nx versions. Risk: RT64 may depend on
  its own members; larger blast radius.
- **Option C — keep both interfaces behind a shim.** Highest effort, best isolation.

**Deliverable.** A short decision record (`docs/adr/0002-...` if the choice changes ADR 0001's
implementation assumptions) plus a spike that compiles one RHI translation unit against the chosen
interface.

**Acceptance.** One option chosen with evidence; a single RT64 RHI file compiles against
`plume_deko3d`'s interface; the decision is recorded before T05.

**Owner.** User decides; agent supplies the spike and consequences.

---

### T05 — deko3d backend and uam shader path

**Scope.** Vendor the MIT `plume_deko3d` files into `switch/thirdparty/plume_deko3d/` with the
upstream MIT notice and explicit attribution (deps.lock §5.1), then compile and link:

- `plume_deko3d.cpp`, `plume_deko3d_commands.cpp`, `plume_deko3d_region.h`.
- `libdeko3d.a` from `C:\devkitPro\libnx\lib`.
- Shader path: compile the required DKSH with `uam.exe`, or vendor the uam source with its license
  if the patched build is required. Record the exact shader set and hashes.

**Acceptance.** The deko3d backend and deko3d appear in the link map; shader blobs are produced
deterministically; no GPL code from `sa2-nx` is copied — only the MIT `plume_deko3d*` files.

---

### T06 — Full link and symbol audit

**Scope.** Link the stub entrypoint against `ultramodern`, `librecomp`, `rt64`, `plume_deko3d`,
`deko3d` and `libnx`; produce the `.elf`/`.nro` and map.

**Acceptance.** Link succeeds; the map contains every required library; `aarch64-none-elf-nm`
shows the stub `recomp_entrypoint`; no unresolved host-only symbols; the binary is a valid NRO.
No execution is claimed.

---

### T07 — Docs and closure

**Scope.** Record the final link graph, patches, versions, artifact hashes, and any deviations;
update `index.md`, `PROGRESS.md`, `HANDOFF.md`; write the retrospective.

**Acceptance.** Every exit criterion proven; `git status` clean; user accepts.

---

## Exit criteria

Definition of done, quoted from `MASTER_PLAN.md:73`:

> `switch/` CMake root links `ultramodern` + `rt64` + `plume_deko3d` + `deko3d` for aarch64 with a stub entrypoint; `RECOMP_FUNC_WEAK` override resolved or documented.

- [x] Link graph and gap analysis recorded (T01)
- [x] `switch/CMakeLists.txt` builds a libnx stub NRO (T02)
- [x] `ultramodern` + `librecomp` compile for aarch64 (T03)
- [ ] RT64 × `plume_deko3d` interface decision recorded (T04)
- [ ] deko3d backend + uam shaders link (T05)
- [ ] Full stub link + symbol audit (T06)
- [x] `RECOMP_FUNC_WEAK` resolved or documented (T03)
- [ ] Docs updated; governance tree clean (T07)
- [ ] User accepts M03

---

## Risks

| Risk | Impact | Mitigation |
|---|---|---|
| plume interface divergence | **High** — blocks the backend | T04 spike before any integration; prefer porting the MIT backend |
| uam source vs binary | Medium | Try `uam.exe` first; vendor source only with license review |
| sljit JIT on Horizon | Medium | Exclude `LiveRecomp` from the MVP if precompiled code is enough |
| RT64 desktop assumptions (SDL2/NFD/DXC/imgui) | Medium | Compile the RT64 core only; no frontend in M03 |
| `RECOMP_FUNC_WEAK` absence | Medium | **Resolved by evidence:** GCC path is `noipa`, patch symbols are suffixed; no weak interposition needed |
| RDRAM needs a 4 GiB virtual reservation (`mmap`) | **High — M04** | Implement with libnx virtual memory in M04; M03 links with a failing shim |
| Build time on 13.8 GB host | Low | `--parallel 3`; keep the build under `out/m03` |

---

## Evidence log

| Date | Task | Command | Result |
|---|---|---|---|
| 2026-12-10 | T01 | header SHA-256 comparison | RT64 and `sa2-nx` plume interfaces differ (`3271F45F…` vs `3E9BE317…`) |
| 2026-12-10 | T01 | `git grep RECOMP_FUNC_WEAK` at `ca568b6` | exit 1 — absent |
| 2026-12-10 | T01 | devkitPro inventory | `Switch.cmake`, `libdeko3d.a`, `uam.exe` present |
| 2026-12-10 | T02 | `cmake -S switch -B out/m03/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=switch/toolchain.cmake` | configure + build exit 0 |
| 2026-12-10 | T02 | `readelf -h`, NRO header | ELF64 AArch64 PIE; `NRO0` at 0x10; NRO 208,952 B |
| 2026-12-10 | T03 | `cmake --build ... --target sssvnx_ultramodern sssvnx_librecomp` | both archives built; 15 + 29 objects |
| 2026-12-10 | T03 | `recomp.h:26-30`; patch symbol names | GCC `noipa`; suffixed patch symbols; no weak patch needed |

Logs: `C:\tools\sssv-m02\logs` (shared with M02; M03 uses `C:\tools\sssv-m03`).
