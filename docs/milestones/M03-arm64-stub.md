# M03 — ARM64 compile with a stub entrypoint

- **State:** `DONE` - owner accepted M03-T07 on 2026-12-12. T05 **CLOSED 2026-12-11**; **T06 COMPLETE 2026-12-12** (official A-H matrix; rendering, VI presentation, panel observation, clean shutdown and repeatability); save persistence consolidated and verified 2026-12-12. M04 opened 2026-12-12.
- **Gate type:** cross-compile + link map + symbol audit for T02–T05. **T06 adds an owner-authorized integration smoke test** (T06-D1..D4): the real generated entrypoint executes on hardware, bounded to the startup path. This is not full execution/M04 acceptance.
- **Owner:** agent for T01–T06; user for T04 decision and T07 acceptance

---

## Why this milestone exists

M02 produced a working **desktop** control. M03 proves the same runtime and renderer sources
compile and **link for aarch64**, with a stub entrypoint, before any attempt to run on hardware.
Execution is M04. This is the cheapest place to discover that a library assumes Windows, a
renderer backend is missing, or a symbol cannot be overridden.

M03 originally touched **no game code**. The owner's 2026-12-11 T06 scope amendment
(T06-D1..D4, PROGRESS D-48) carves out a bounded **integration smoke test**:
link the real locally generated SSSV functions, execute the real entrypoint, and
attempt the first game-generated graphics task/frame. Full gameplay, M04
bring-up and M05 renderer comparison remain out of scope and `PENDING`.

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
| T04 | RT64 × `plume_deko3d` interface decision | T01/T03 | **done** — ADR 0002 accepted (D-16) |
| T05 | Renderer feasibility gate (Vulkan route) | T04 | **DONE / CLOSED 2026-12-11** — [closure record](../m03/t05/closure-20261211.md) |
| T06 | Integration smoke test: link, bootstrap, real entrypoint, first graphics-task/frame attempt | T03/T05 | **DONE 2026-12-12** - A-H complete; owner panel observation; save writes open separately |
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

### T04 — RT64 × plume_deko3d interface decision (DONE)

**Status.** Spike done 2026-12-10. Evidence: [`../m03/t04/interface-spike.md`](../m03/t04/interface-spike.md).
[ADR 0002](../adr/0002-plume-interface-strategy.md) — **accepted by the owner 2026-12-10 (D-16)**,
after a same-day audit corrected its evidence sections. The decision is unchanged.

**Outcome.** The milestone's premise needed correcting. The interfaces are **not** divergent
forks: the sa2-nx copy is a **strict superset** of RT64's, measured as +5/−0 virtual
declarations, 0 removed enum members, 0 removed structs, and **0 of 115 shared signatures
changed**. RT64's own interface additionally cannot compile for Switch at all — it ends with
`static_assert(false, "RenderWindow was not defined for this platform.")`.

**Probes.** devkitA64 GCC 16.1.0, `-fsyntax-only`, no artifact produced.

| Probe | Subject | Result |
|---|---|---|
| P01 | 1 RT64 TU vs RT64 interface | exit 1 — `RenderWindow` static_assert, 5 diagnostics |
| P02 | same TU vs sa2-nx interface | **exit 0, zero diagnostics** |
| P02b | 9 RT64 TUs, both interfaces | sa2-nx never adds an error; delta is exactly the `RenderWindow` cascade; **0** diagnostics name plume |
| P03 | `plume_deko3d` vs RT64 interface | exit 1 — 26 diagnostics, **18 distinct missing entities** |
| P03 control | `plume_deko3d` vs sa2-nx interface | **exit 0** on both `.cpp` files |
| P05 | minimal adaptation | **NOT PERFORMED** — not justified: the 18 entities already exist |

**Recommendation (proposed).** Strategy B — compile RT64 `9166076` unchanged against the
sa2-nx plume interface, substituted by include-path precedence inside `switch/`, with the
`plume_deko3d` backend vendored unmodified. Weighted **4.55** vs A **2.60** vs C **3.40**. The
upstream tree stays byte-for-byte unmodified, so the M02 desktop build cannot regress and
rollback is deletion rather than a revert.

**Findings that change T05's scope** (revised 2026-12-10 after the audit):

1. **uam must be vendored as a static library.** `plume_deko3d` uses `uam_api.h`, not
   `uam.exe`; `uam_api.h` is absent from devkitPro (`Get-ChildItem C:\devkitPro -Recurse
   -Filter uam_api.h` → empty). T05's "try `uam.exe` first" option is closed for this backend.
2. **The `select()` patch is not required.** The original claim came from a probe that omitted
   RT64's own `HLSL_CPU`/`FFX_GCC` defines (`lib/rt64/CMakeLists.txt:296-297`). Under the real
   defines `rt64_hlsl.h:7` takes the hlslpp branch and the fallback `select_uint` is not compiled.
   Re-measured residual on the same nine units: **886 → 2**.
3. **RT64 needs three platform fixes before it links** (SDL2 window include, thread
   name/priority, `char8_t` sites), carried as recorded patches against the MIT pin. The 9-unit
   sample missed all of them; a sweep of **86 of 221** source units is **50 clean, 36 failing**,
   and the SDL2 group is every `gbi/` file — the capability ADR 0001 selected RT64 for.

**Corrections to the T04 scope as originally written.** Options A/B/C remain the right shape,
but "keep ADR 0001's RT64 pin untouched" (A) is unattainable as worded. B no longer touches no
upstream file: the *interface* substitution touches none, but RT64's own platform enablement
does. That work is recorded as patches, not ad-hoc edits.

**Acceptance — met.** Owner accepted Strategy B on 2026-12-10 (D-16). ADR 0002 carries the
revision record and the corrected T05 scope.

---

### T05 — Renderer feasibility gate — DONE / CLOSED 2026-12-11

**Status: CLOSED.** Full closure record, C1-C8 disposition, owner decisions
T05-D1..T05-D12, the physical-panel observation and the accepted exit-criterion
amendment: [`../m03/t05/closure-20261211.md`](../m03/t05/closure-20261211.md).

The owner observed the frozen textured one-frame artifact `AC0742F5…`
(workload `--textured --frames=1`, run `t05c-panel-observe-20261211-2032`,
`PASS checks=33 failures=0`, on-card hash matching) on the physical panel for
**approximately 2-3 seconds**. The C7 criterion is an observation predicate, not
a minimum-duration predicate, so no duration waiver is required; the shorter
duration than the procedure's "~10 s exit window" is recorded, not inflated.
In-app capture returned `0xe0ce`; no screenshot or video of the observed frame
exists. ADR 0003A stays **ACCEPTED route-only**; ADR 0003B stays **PROPOSED**.
The deko3d/uam steps below are **superseded for the accepted Vulkan route** and
are retained as historical scope plus the documented contingency.

The historical 2026-12-10 text follows.

**Status 2026-12-10 — step 1 done, then STOPPED at the renderer gate.**

Step 1 is complete: the full RT64 matrix exists at
[`../m03/t05/compile-matrix.md`](../m03/t05/compile-matrix.md). 81 in-scope units, enumerated from the
`SOURCES` list rather than a glob; **54 clean / 27 failing** at `-std=gnu++17` under RT64's own
defines. Three root causes: SDL window header (24 units), `sys/mman.h` (2), thread
`static_assert` (1). The include-path substitution is proved load-bearing: 31 units separate the
vendored interface from RT64's own.

**Four corrections to the scope below, from measurement:**

1. **The `char8_t` patch is withdrawn.** Those sites fail only at C++20; RT64 declares
   `CMAKE_CXX_STANDARD 17` (`CMakeLists.txt:3`). The RT64 target takes C++17. A C++20 build also
   trips a GCC 16.1.0 internal compiler error in `rt64_dynamic_libraries.cpp`, which is a toolchain
   defect, not a source one.
2. **`sys/mman.h` is a real residual the list did not contain** — `common/rt64_mapped_file.h:12`.
   Fixed by putting the existing `switch/compat` shim on the RT64 include path, not by an RT64 patch.
3. **`rt64_application_window.cpp` needs body-level arms, not only an include guard**: it carries
   its own `static_assert(false)` at `:125` and `:160`, masked by the SDL include failure.
4. **`pthread_setname_np` must not be used.** It compiles under `_GNU_SOURCE` and fails to link —
   the symbol is in no devkitA64 archive. Verified by an AArch64 link probe.

**Why T05 stopped.** Step 6's acceptance ("shader blobs are deterministic") is unreachable, and not
for a vendoring reason. Three blockers were verified against the pinned source:

- **G1** — RT64 has no `RenderShaderFormat::DEKO3D` arm anywhere. Its `CREATE_SHADER_INPUTS` yields
  `nullptr, 0` off Windows/Apple (`rt64_shader_library.cpp:168-174`) and `RasterShaderUber` hits
  `default: assert(false); return;` (`rt64_raster_shader.cpp:439-441`), while the backend rejects
  any non-`DEKO3D` shader (`plume_deko3d.cpp:2025`) and reports `shaderFormat = DEKO3D`
  (`:3408`). Every `createShader` returns `nullptr`.
- **G2** — uam consumes GLSL; the backend's blob is GLSL + optional DKSH
  (`plume_deko3d.cpp:2029-2044`). RT64 produces HLSL and SPIR-V; no HLSL/SPIR-V→GLSL stage exists in
  any of the three trees, and the binding-renumbering tool the backend's contract depends on
  (`tools/deko3d_glsl.py`, cited at `plume_deko3d.cpp:2954`) is absent.
- **G3** — RT64's raster set 0 declares **23 storage-buffer ranges** (`rt64_descriptor_sets.h:216-285`);
  the backend keeps 16 slots per stage and one image table per command buffer
  (`plume_deko3d_commands.cpp:1248-1252`, `:1196-1216`). Seven bindings are truncated and sets 1–3
  hide set 0. No shader toolchain fixes this.

Full evidence and the three options: [`../m03/t05/integration-gate.md`](../m03/t05/integration-gate.md).
Steps 2–7 below are **not** started: no vendoring, no patch set frozen, no uam.

**T05 recovery (2026-12-10).** *(Historical; the 2026-12-11 execution record below supersedes the
status sentence.)* A comparative renderer reassessment was run after the owner
identified a public RT64/Vulkan/NVK Switch port. It is recorded in
[`../m03/t05/renderer-reassessment.md`](../m03/t05/renderer-reassessment.md); ADR 0003 is
**proposed, not accepted**. It corrects G2 (`sa2-nx/tools/deko3d_glsl.py` exists; its input
contract is Renut's) and scopes G3 as a deko3d limit rather than a Vulkan limit. The isolated
V01/V02 probe source is `switch/experiments/nvk-smoke/`; it compiles host-side but was **not
linked or run**. T05 remains **BLOCKED**, now on the driver dependency approval in reassessment
§17. No dependency was installed; no RT64 patch was applied; no pin moved.

**T05 execution — NVK feasibility (2026-12-11, owner-approved).** The owner approved Option A as the
primary candidate and Option P as a bounded probe. Starting checkpoint `7d16294`; working tree clean.

| Item | Result |
|---|---|
| Option P tarball | `nvk-switch-25.0.7.tar.xz`, 3,091,612 B, SHA-256 `4AB244F9…52AF86` — **matches published** |
| Option P archive | `lib/libvulkan.a`, 27,235,516 B, SHA-256 `FF65A74B…737D26` — **matches published** |
| Packaging gap | tarball omits `include/vk_video`; its `vulkan_core.h` includes it unconditionally. Version-matched overlay staged from `nxvk` 25.0.7 `96e6e7b`; `vulkan_core.h` identical line-for-line (line endings only). No new dependency |
| ICD/loader finding | the archive exports only `vkGetInstanceProcAddr`, the four ICD entries and `vk_common_GetDeviceProcAddr`. Direct entry points are absent. An original loaderless dispatch (`vk_dispatch.{h,cpp}`) resolves them; it is probe-only |
| V01/V02 NRO | `out/nvk-smoke/nvk-smoke.nro`, **11,993,144 B**, SHA-256 `936C3CFB…CAA4BAD` — **BUILT, AWAITING_HARDWARE** |
| Memory probe NRO | `out/mem-probe/mem-probe.nro`, **241,720 B**, SHA-256 `1BD75530…21C4BD2` — **BUILT, AWAITING_HARDWARE** |
| Memory host reference | 78/78 checks PASS; 48 MiB arena; 383×64 KiB payload 23.94 MiB; 23×1 MiB payload 23.00 MiB; KSEG1/KSEG2 outside 64 MiB; raw `MEM_*` unchecked |
| Reproducibility | clean rebuild in the recorded build directory reproduces both NRO hashes exactly; a different directory changes the linker build-id at offset `0x40` |
| ECC review | `cpp-reviewer`, `code-reviewer`, `architect`; fixed a hardware-fatal `padUpdate(0)` null call, a latent null-call path after device-load failure, instance teardown, swapchain entry-point guard, and assertion quality in the memory probe |
| V03 static fixtures | 62 pinned SPIR-V blobs parsed; 28 declared descriptor sets parsed. Reproduces **23** storage-class raster ranges (19 SSBO + 4 storage texel), **21** RSP (9 SSBO + 12 uniform texel), 8,192-image variable array |
| V03/V04 hardware | **PASS (2026-12-11).** `rt64-vk` probe 90 checks / 0 failures twice; 66-range common set, 21-range RSP set and 8192-entry texture set accepted and executed; five genuine shader fixtures byte/value-exact |
| Option A | source pinned at `4a04094`; **BLOCKED ON APPROVAL** — [`../m03/t05/option-a-requirements.md`](../m03/t05/option-a-requirements.md) lists the exact MSYS2/LLVM/Rust/portlib set |
| Production integration | none; deko3d remains the fallback; ADR 0003 remains proposed |

The first hardware gate is V01/V02 on `nvk-smoke.nro`; the memory probe is an independent second
artifact and does not block V01/V02.

**Hardware result 2026-12-11: V01 `PASS`, V02 `PASS`** (Option P, FW 22.5.0). V01 capability report
complete (`nvk-v01-caps.log`); V02 swapchain 3×1280×720 FIFO with acquire/submit/present all
`VK_SUCCESS`, a captured uniform clear frame (RGB 12/89/229), and a clean `+` exit. The memory probe
also passed on hardware: 78/78. Evidence: `docs/HIL.md` §10, `out/hil/evidence/20261211-nvk/`.
V03/V04 were **not started** at that point and ADR 0003 is **not** accepted.

**V03/V04 hardware result 2026-12-11 (Option P): both `PASS`; V05 measured.**
The isolated probe `switch/experiments/rt64-vk/` reproduces RT64's declared layouts from
`rt64_descriptor_sets.h` and executes the pinned M02 SPIR-V blobs. Two consecutive runs completed
**90 checks / 0 failures** each. Evidence:
[`../m03/t05/v03-v04-hardware-results.md`](../m03/t05/v03-v04-hardware-results.md).

| Gate | Result |
|---|---|
| V03-A limits/features | **PASS 23/23** — per-stage/per-set limits 1048576, push 256 B, all indexing features present |
| V03-B layouts | **PASS** — common 66 ranges (18 immutable samplers), texture 8192 variable/partial/UAB, framebuffer 3, RSP 21, raster pipeline layout 4 sets |
| V03-C worst-case texture set | **PASS** — pool 0.20 ms, counts `{0,1,64,1024,8192}`, 8192 descriptors in one update **0.29 ms**, sparse partial binding, 8192-slot pool |
| V04-1 `HistogramClearCS` | **PASS** — byte-exact against `(x*y) >> 2` word stores |
| V04-2 `FbWriteColorCS` | **PASS** — 16 RGBA8 texels byte-exact through a storage texel buffer |
| V04-3 `RSPProcessCS` | **PASS** — 12 uniform texel + 9 SSBO; `dstPos/dstTc/dstCol` exact |
| V04-4 `VideoInterfacePSRegular` | **PASS** — output equals input RGB, alpha 1.0 |
| V04-5 raster pair | **PASS** — 4 sets, 2×8192 arrays; every pixel `(0,0,0,7)` and coverage `(255,255,255,255)` |
| V05 | measured — raster pipeline create **569.68 ms**, submit **0.060 ms**, dispatch **5.6 µs**, 64 MiB host write 5177 MiB/s |

Three probe defects were found and fixed during the work (immutable-sampler indexing by range
position, a one-element image-info array for an 8192-count write, and an SPIR-V opcode decode). One
**driver** finding remains: destroying a descriptor pool before the buffers it referenced, then
freeing those buffers, hangs NVK; destroying resources before the pool completes. Neither finding
changes the V03/V04 verdict, which is about creation and execution.

C7 is now **PARTIAL — all code-path links measured; physical panel NOT PERFORMED**: a genuine pinned RT64 Application, F3DEX fill/triangle, VI swapchain and GPU readback pass for 3/10/100 frames; a real RGBA16 textured draw through TextureCache/TextureDecodeCS passes; direct counters prove 100/100 successful `vkQueuePresentKHR` calls, 8/8 application-created uber pipelines, 100 GPU readbacks and clean teardown; and a narrow Runtime `RendererContext` adapter passes in adapter mode (27/0), full dispatch (20/0) and fail-closed partial init (3/0). Still open: physical panel observation (owner), production cache/driver, real game microcode hash match and full game dispatch. See [`../m03/t05b/present-and-pipeline-evidence.md`](../m03/t05b/present-and-pipeline-evidence.md) and [`../m03/t05b/runtime-renderer-context.md`](../m03/t05b/runtime-renderer-context.md).

Remaining rendering coverage: the all-zero spec-constant raster state is never
sampled, runtime raster specialisation is measured only in C6, pipeline caching
is not in production, and full F3DEX/S2D/S2DEX content is still NOT VERIFIED.
**ADR 0003B remains PROPOSED; the deko3d T05 scope below is unchanged and still
blocked on the owner.**

**C3/C5/C6/C8 evidence update — 2026-12-11 (Option P, owner-authorized).** New
fixture `switch/experiments/rt64-perf/` on the frozen V03/V04 device/layout
builders. Full record: [`../m03/t05/pipeline-cache-results.md`](../m03/t05/pipeline-cache-results.md).

| Gate | Result |
|---|---|
| C3 pipeline cache | **MEASURED.** 8 genuine uber states; 5 fresh-process samples for A/B/D; C destroys/recreates 5×. A: state0 6.718 s, states1–7 ~2.11 s. B: state0 ~6.72 s, states1–7 0.043–0.051 ms. D: 614,552 B loaded in ~0.27 ms, state0 2.5–3.35 ms, 8/8 feedback hits. Cache 614,552 B / 4 object records; all scenario/state readbacks identical |
| C5 churn | **ORDER-B SOAK PASS.** 110/110 and 1000/1000 iterations; app-owned peak 46,144 B → 0 B; order-A control **NOT PERFORMED**; driver heap reports zero |
| C6 specialization/texture | **PASS (RGBA8 scope).** 3 non-default spec states raw vs respv-baked identical (`(255,0,0,7)`); all 6 optimized blobs match host SHA and validate with `spirv-val`; the corrected `TextureDecodeCS` (`8D153E66…`, Rgba8) matches a derived 8-bit oracle for 11 formats incl. CI4 palette bank 0/1 and CI8 RGBA16/IA16 — 39 checks / 0 failures. YUV and 32-bit non-RGBA remain untested; the former “CI8 palette selection” item is withdrawn as a terminology error |
| C7 RT64 frame | **PARTIAL — all code-path links measured; physical panel NOT PERFORMED.** Genuine RT64 Application through the actual Runtime `RendererContext` factory + `send_dl`; F3DEX GBI, VI `VK_NN_vi_surface` swapchain and GPU readback; direct counters: 100/100 `vkQueuePresentKHR` success, 0 failures/skips, image ring 0/1/2 (34/33/33), 100 readbacks, one swapchain creation, clean teardown; 8/8 application-created uber pipelines; adapter-mode 27/0, full dispatch 20/0, fail-closed partial init 3/0. The NVK present-wait capability quirk remains required. Open: physical panel (owner), production cache/driver, real game microcode/full dispatch |
| C8 corpus | **62/62 PASS** (56 RT64 + 6 frontend); clocks not read; F3DEX/S2D/S2DEX NOT VERIFIED |
| Netloader | A later bounded nxlink transaction (`c3a-20261211-1500`) proved restoration after the final acceptance cycle; HOME screenshot alone is not proof |

**T05b continuation — direct present/pipeline and Runtime adapter (2026-12-11).**
Full records: [`../m03/t05b/present-and-pipeline-evidence.md`](../m03/t05b/present-and-pipeline-evidence.md),
[`../m03/t05b/runtime-renderer-context.md`](../m03/t05b/runtime-renderer-context.md).

| Gate | Result |
|---|---|
| Direct present | Frame NRO `AC0742F5…`: 100/100 `vkQueuePresentKHR` success, 0 fail, 0 skip; index ring 34/33/33; 100 readback copies/maps; 1 swapchain creation, 0 recreations, 1 destruction; 3/10/100 runs 36/58/328 checks 0 failures; textured 33/0 |
| Uber pipelines | 8/8 application-created states (mask `0xFF`); state 0 selected/executed by the textured quad; ~7.41 s first + ~2.11 s × 7 |
| Runtime adapter | Runtime NRO `8998809B…`: adapter-mode textured 27/0; full dispatch 20/0; fail-closed partial init 3/0 |
| Physical panel | **NOT PERFORMED** (`0xe0ce` in-app capture); owner observation or waiver required |
| Frozen evidence | `out/frozen/m03-t05b-t05c-20261211/` (both NRO/ELF/map, patch, stage manifest, SHA256SUMS, eight runs) |

**T05b scope amendment (explicit).** The existing T05/T06 split placed runtime
renderer glue in T06. The owner authorized the smallest ROM-independent
N64ModernRuntime `RendererContext` integration so C7 could be measured rather
than inferred. It is recorded as a T05b scope amendment, implemented only in the
T05b experiment target (`switch/experiments/rt64-frame/src/runtime_*`). It does
not initialize the game, run recompiled code, start T06/M04 or select a
production renderer. The T05b→T06 ownership note (adapter promotion, fixture
glue removal, real `threads.cpp` arm, no fixture GBI, probe removal) is in
[`../m03/t05b/runtime-renderer-context.md`](../m03/t05b/runtime-renderer-context.md)
§10.

The perf artifact is `rt64-perf.nro` SHA-256 `F12669AF…659C`; matching
ELF/map are archived under `out/frozen/m03-t05/`. ADR 0003A is **ACCEPTED
route-only** (2026-12-11); ADR 0003B remains **PROPOSED**. C7 remains PARTIAL
(strong) and C4 remains the owner's. T05b does not accept production driver
provenance or authorise T06/M04.

**Hardware harness (2026-12-11).** The owner authorized direct SD-card provisioning and made the
console's SD card available on the host. Setup record: [`../HIL.md`](../HIL.md).

| Item | Result |
|---|---|
| SD card | identified by layout + filesystem + volume serial on every write; backups under `out/hil/` |
| sys-autopilot | 1.6.0 installed; archive SHA-256 matches GitHub's published digest; bearer auth on |
| GDB stub | `enable_standalone_gdbstub = u8!0x1` merged; key verified in 1.12.2 source; TCP 22225; htc stays off |
| Frozen probes | deployed to `/switch/sssvnx-*` and re-hashed on the card; not rebuilt |
| Streaming | SysDVR v6.3 verified and staged, **not installed** (firmware is 22.5.0; display-path risk) |
| Rollback | dry-run **8 planned, 0 refused** |
| Host harness | restricted 17-tool MCP adapter, CLI, deterministic image oracle, 16/16 self-checks |
| Vision | model interpreted a synthetic target correctly (offline evidence) |
| Boot with HIL additions | **FAIL** — `2001-0132 (0x10801)` in `am` on FW 22.5.0; evidence preserved, **B00** baseline restored |
| B00 boot | **PASS** (hardware, 2026-12-11) |
| B01 candidate | installed over FTP; **boot PASS**; `.bss` 2,399,592 vs 6,528,360 stock |
| Hardware results | **HIL-002 PASS (78/78)**, **HIL-003 PASS**, **V01/V02 PASS** (Option P, FW 22.5.0); V03/V04 not started |

**Proposed restructuring (not accepted as written).** If the owner accepts ADR
0003, split the renderer work into T05a (driver V01–V05 feasibility) and T05b
(RT64/plume Vulkan platform integration), and change the M03 exit criterion's
link target from `plume_deko3d + deko3d` to `plume Vulkan + libvulkan.a`. Until
that acceptance, the existing T05 scope and the existing exit criterion stand
unchanged.

> **Status 2026-12-11:** ADR 0003A (RT64 + Vulkan + plume Vulkan) was accepted
> **route-only** and the T05b split is in effect. The M03 **exit-criterion**
> amendment was **ACCEPTED 2026-12-11** (T05-D5) and T05 is **CLOSED**; see
> *Exit criteria* below and [`../m03/t05/closure-20261211.md`](../m03/t05/closure-20261211.md).
> The C1–C8 matrix is unchanged; C7 was closed by the owner's physical-panel
> observation. T06 is active.

**Scope** (corrected 2026-12-10, D-16). Measure before vendoring:

1. **Full RT64 matrix under the correct defines.** All source units (not the 9-unit sample), with
   `-DHLSL_CPU -DFFX_GCC`, `contrib/` and `gui/` excluded. Classify every remaining error. This
   list, not the ADR prose, is what T06 inherits.
2. **Vendor the interface** — sa2-nx `56ecc20d`, MIT: `plume_render_interface.h`,
   `plume_render_interface_types.h`, `plume_render_interface_builders.h` into
   `switch/thirdparty/plume/`, ordered before `<rt64>/src/contrib/plume`. The per-file MIT grant
   governs; the host repository's GPL-3.0 label does not.
3. **Vendor the backend** — the four MIT `plume_deko3d*` files into
   `switch/thirdparty/plume_deko3d/`, with the upstream notice and attribution (deps.lock §5.1).
4. **uam** — file-level licence audit, then vendor with `zlib` (own files), `MIT`
   (`mesa-imported/`), `MPL-2.0` (SwitchWakerHD patches, per-file markers preserved) and a
   `uamlib` static target. The MPL text is already in `LICENSES/`.
5. **RT64 platform patch set** — recorded patches under `docs/m03/patches/`, applied to the
   sibling checkout: `__SWITCH__` guard around the SDL includes in `hle/rt64_application_window.h`;
   thread branches in `common/rt64_thread.cpp`; the `char8_t` sites. Owner chose the header guard
   over installing `switch-sdl2`; no dependency change. Separately classify `rt64_filesystem_zip.cpp`
   (`zstd.h`): supply the dependency, or record that zip-based texture replacement is outside MVP.
6. **Link** `libdeko3d.a` from `C:\devkitPro\libnx\lib`; produce deterministic shader blobs and
   record the shader set with hashes.
7. **Notices** — update `THIRD_PARTY_NOTICES.md` if any vendored file's terms differ from §2.

**Acceptance.** The compile matrix is recorded with every residual classified; the deko3d backend
and deko3d appear in the link map; shader blobs are deterministic; no GPL code from `sa2-nx` is
copied — only the MIT `plume*` files; every vendored component has its notice and licence text.

---

### T06 — Full native application and first game execution (ACTIVE, scope amended)

**Original scope.** Link the stub entrypoint against `ultramodern`, `librecomp`,
`rt64`, `plume_deko3d`, `deko3d` and `libnx`; produce the `.elf`/`.nro` and map.

**Owner scope amendment, 2026-12-11 (T06-D1..T06-D4).** The owner authorized
actual native SSSV integration inside M03-T06 as an **integration smoke test**,
because the roadmap placed execution in M04. This amendment permits exactly the
startup path needed to execute the real recompiled entrypoint and to reach a
first game-generated frame attempt. It does **not** authorize full M04
implementation, M04 closure, gameplay, audio, input, persistence, enhancement
or performance work, and M04 remains `PENDING`.

| ID | Task | Scope |
|---|---|---|
| T06a | Horizon native RDRAM allocation | `__SWITCH__` branch in the pinned `recomp::start`; 64 MiB physically backed + zeroed, 16 MiB runtime floor, ~48 MiB o1heap arena; no generic POSIX VM emulation; documented loss of the desktop guard region |
| T06b | Full application link | Locally generated SSSV functions + `librecomp` + `ultramodern` + RSP support + `SwitchRT64Context` + pinned RT64/Plume + loaderless volk + Option P NVK; real symbols in the final ARM64 ELF |
| T06c | Native bootstrap | Minimal libnx application-mode bootstrap: config path, ROM registration/validation/load, Runtime callbacks, VI readiness, `recomp::start` + `start_game`, controlled shutdown. Isolated project save path; no user save overwrite |
| T06d | Execute the real entrypoint | nxlink deploy with trace points at real call sites: Runtime init, RDRAM allocation, ROM validation, game registration, overlay/section init, `start_game`, generated entrypoint entry, first game thread progression |
| T06e | First game graphics task and frame attempt | Real `OSTask` through the Runtime/RT64 path; real microcode identification; display-list processing; present/readback; first game-generated frame **attempt**. Desktop-baseline renderer comparison is M05, not T06 |

**Acceptance (amended).** The real generated SSSV functions are present in the
final ARM64 ELF; the native NRO starts in application mode and reaches
`recomp::start`; the RDRAM allocation succeeds and its invariants are verified;
the real ROM is validated locally and loaded; the real generated entrypoint
executes; and the earliest achieved stage among "first game graphics task" and
"first game-frame attempt" is recorded with the exact earliest blocker if not
reached. No execution result is claimed without a live log or a named human
observation. A game-generated frame is **not** compared against the desktop
baseline here; that is M05.

**Stage classification (T06).** A: T05 closed (done). B: Runtime allocation
integrated and executed. C: full link with real game functions. D: NRO starts
and reaches Runtime initialization. E: real game entrypoint executes. F: real
game graphics task reaches RT64. G: first game frame rendered/presented.
H: controlled shutdown and repeatability. Each stage is reported separately.

**Historical scope (superseded).** Link the stub entrypoint against
`ultramodern`, `librecomp`, `rt64`, `plume_deko3d`, `deko3d` and `libnx`; the map
contains every required library; `aarch64-none-elf-nm` shows the stub
`recomp_entrypoint`. The deko3d half is superseded by ADR 0003A. The real
game-function link and symbol audit are carried by T06b.

---

### T07 — Docs and closure (DONE 2026-12-12)

**Scope.** Record the final link graph, patches, versions, artifact hashes, and any deviations;
update `index.md`, `PROGRESS.md`, `HANDOFF.md`; write the retrospective.

**Acceptance.** Every exit criterion proven; `git status` clean; user accepts.

**Owner acceptance record (2026-12-12).** The Project Owner explicitly accepted
M03 and authorized M04. The acceptance covers the demonstrated M03 native
Runtime and renderer integration:

- native ARM64 game-code execution;
- native RDRAM allocation within the tested scope;
- full generated game-code linkage;
- genuine Runtime initialization;
- real SSSV entrypoint execution;
- genuine F3DEX graphics-task processing;
- successful game VI presentation;
- physical owner-observed game rendering;
- controlled application shutdown and repeatability;
- the subsequently verified persistence-consolidation baseline.

The acceptance is limited to that demonstrated scope. It is **not** a claim of
valid GPU readback, pixel-perfect rendering, full desktop visual equivalence,
complete gameplay compatibility, complete guest-memory correctness, complete
thread-resource cleanup, production Vulkan driver readiness, full-speed
execution, or publication authorization.

**GPU readback is not a missing waiver.** The official G-render wording
("first game frame rendered/presented") permits a named human observation and
does not mandate GPU readback; `final-report.md` §22.5 records that reading.
Readback remains unsafe/default-off (the 3.52 MiB buffer hung
`Application::end()`), and no readback predicate is created retroactively.

**T07 review record (2026-12-12).** The mandated ECC specialists were invoked
on the T07 closure and the M04-T01 implementation: `architect` (input
architecture), `cpp-reviewer` (PadState lifetime, races, callback semantics),
`security-reviewer` (guest bounds, diagnostics, HIL isolation) and
`code-reviewer` (evidence/consistency/regression). Material findings applied:
neutral-on-disconnect guest write, Minus+ZR exit (Plus remains Start), locked
diagnostic state, pinned decomp/provenance and symbol widths, corrected
M03 counter/artifact attribution, and HIL input-plan validation. No
unreconciled HIGH software finding remains. The `main.cpp` comment keeps the
shorthand "thread6 init_controllers" to preserve the exact tested artifact
binary; the precise attribution (defined in `thread9.c`, called from
`thread6.c:222`) is recorded in `docs/m04/input-integration.md` and the M04
milestone. Remaining findings are limited to hardware/progression evidence.

**Governance state at acceptance.** ADR 0003A remains **ACCEPTED route-only**;
ADR 0003B remains **PROPOSED**; Option P remains the experimental integration
driver; all previously recorded technical debt is preserved. M03 is `DONE` and
M04 is `ACTIVE` in [`M04-runtime-bringup.md`](M04-runtime-bringup.md).

---

## Exit criteria

Definition of done, quoted from `MASTER_PLAN.md:73`:

> `switch/` CMake root links `ultramodern` + `rt64` + `plume_deko3d` + `deko3d` for aarch64 with a stub entrypoint; `RECOMP_FUNC_WEAK` override resolved or documented.

> **T05 exit-criterion amendment — ACCEPTED 2026-12-11 (T05-D5).** ADR 0003A
> accepted the RT64 `9166076` + Vulkan + plume Vulkan route (route-only) and
> superseded ADR 0001's Graphics RHI/Presentation rows. The accepted replacement
> wording is: “`switch/` CMake root links `ultramodern` + `rt64` + plume Vulkan
> for aarch64 with a stub entrypoint; the RT64/plume/VI platform seam is
> evidenced by T05b; `RECOMP_FUNC_WEAK` override resolved or documented; deko3d
> is retained only as the documented contingency.” Closure record:
> [`../m03/t05/closure-20261211.md`](../m03/t05/closure-20261211.md). It is not a
> silent weakening of T05: the C1–C8 matrix is unchanged and C7 was closed by
> the owner's panel observation, not waived.

> **T06 exit-criterion amendment (owner scope amendment T06-D1..D4).** The
> "stub entrypoint" clause above covers T02-T05. T06 adds a bounded
> **integration smoke test**: the real locally generated SSSV functions are in
> the final ARM64 ELF, the real entrypoint executes, and a first game graphics
> task/frame is attempted. Full execution is still M04; the desktop-baseline
> renderer comparison is M05. T06 does not close M04 or M05.

- [x] Link graph and gap analysis recorded (T01)
- [x] `switch/CMakeLists.txt` builds a libnx stub NRO (T02)
- [x] `ultramodern` + `librecomp` compile for aarch64 (T03)
- [x] RT64 × `plume_deko3d` interface decision recorded (T04) — **ADR 0002 accepted 2026-12-10 (D-16)**
- [x] Full RT64 compile matrix recorded, every residual classified (T05 step 1) — [`../m03/t05/compile-matrix.md`](../m03/t05/compile-matrix.md)
- [x] **V03/V04 PASS on hardware (Option P)** — RT64 layouts and genuine shaders execute; [`../m03/t05/v03-v04-hardware-results.md`](../m03/t05/v03-v04-hardware-results.md)
- [x] Renderer feasibility gate (T05) — **CLOSED 2026-12-11**; C1–C8 disposed; deko3d/uam superseded by the accepted Vulkan-route amendment; [`../m03/t05/closure-20261211.md`](../m03/t05/closure-20261211.md)
- [x] Full native application with real generated game code + symbol audit (T06b)
- [x] Horizon RDRAM allocation integrated and executed through `recomp::start` (T06a/C) — 78/78 fixture, base `0x1278db000`
- [x] Native bootstrap and real game entrypoint execution (T06c/T06d)
- [x] First real game graphics task **submitted** (T06e) — F3DEX hash hit, display list `0x162B38`, 2,440 B
- [x] Real F3DEX task GPU execution - **PASS**; 428-1297 real `send_dl` tasks per run, F3DEX `detected_id=6`, no fallback, no device loss after the empty-dummy correction
- [x] First game-generated frame rendered - **PASS (panel-observed)** on `2C2A4CA2...` and confirmed on `F14EEB73...`; game framebuffers `0x400`/`0x25C00`. The `569/569` and `1181/1181` VI-present counters belong to the separate counter artifacts `FFA1B1B3...` and `C300E76C...`, not to the panel artifacts; GPU readback not used (3.52 MiB buffer hangs teardown)
- [x] First game-generated frame **presented** - **PASS**; owner observed native game rendering in `t06-panel-observe-20261212-2212` on `2C2A4CA2...` and confirmed the same behavior on `F14EEB73...`; no present counter was re-measured on the final artifact (source-identical presentation path)
- [x] Clean shutdown after a frame (stage H) - **PASS**; seven runs (`2C2A4CA2...` three, `F14EEB73...` four), `SHUTDOWN: clean`/`APP_EXIT=clean`, `forced=0`, `grace=0`; the 120 s run-bound requested quit; save failure remains separate
- [x] Save persistence consolidation (separate task, outside official A-H) - **PASS 2026-12-12**; patch `0004`, final artifact `7D754719...`, Runtime first/verify (23/0, 13/0, cross-process C hash match), two native game runs `RESULT: PASS`/`failures=0`, clean shutdown, HIL PASS; game-progress reload not claimed. [`../m03/t06/persistence.md`](../m03/t06/persistence.md)
- [x] `RECOMP_FUNC_WEAK` resolved or documented (T03; **superseded at T06** by patch `0003`, which makes `RECOMP_FUNC` weak on `__SWITCH__` so the recompiled patch functions interpose)
- [x] Docs updated; governance tree clean (T07)
- [x] User accepts M03 - **owner acceptance recorded 2026-12-12**

**T06 evidence (2026-12-11, historical).** The first native integration proved
the real entrypoint, F3DEX hash hit and first display-list submission, but the
first VI presentation lost the device before the task reached the GPU; frozen
under `out/frozen/m03-t06-20261211/`.

**T06 continuation (2026-12-12).** Full record:
[`../m03/t06/final-report.md`](../m03/t06/final-report.md) ?21. The
reproducible device loss was the pre-game **dummy workload fill**, not the
game's 16-bit VI. The empty reference-port implementation removed it. Final
panel artifact `2C2A4CA2...`: 1250/1092/1262 real F3DEX tasks, 0 Vulkan errors,
three clean shutdowns and the owner physical-panel observation. Final
fixed-source artifact `F14EEB73...`: 1297/1254/1295/1278 real tasks, 0 Vulkan
errors, four clean shutdowns, and the owner confirmed the same behavior. Readback is not used (diagnostic
only, default off; 3.52 MiB buffer unsafe); save writes remain failing. M04
remains `PENDING`.

**T06 persistence consolidation (2026-12-12, separate owner-authorized task).**
This is not a reopening of the T06 A-H matrix; the T06 scope amendment
explicitly excluded persistence. The separate save-write blocker is closed:
`std::filesystem::copy_file` returned `EEXIST` before copying because libnx
`fsdev_fstat` leaves `st_dev`/`st_ino` zero, so libstdc++ `equiv_files` treats
distinct files as the same; `fchmod` is also `ENOSYS` but was not reached.
Patch `0004` adds the Switch rename rotation, expected-temp/primary-size
validation, last-valid-backup preservation, short-read backup fallback,
write/flush/close propagation and the saving-thread drain. Final artifact
`7D754719...`: isolated Runtime persistence first/verify PASS (23/0, 13/0;
cross-process payload C `DFB9495AF1FB86C2`) and two 120 s native game runs
PASS (`RESULT: PASS`, `failures=0`, clean shutdown, HIL PASS); run 1 creates a
512-byte production save, run 2 loads it without a new write. Game-progress
reload and desktop regression are **not** claimed. Record:
[`../m03/t06/persistence.md`](../m03/t06/persistence.md); frozen evidence
`out/frozen/m03-t06-save-20261212/`. M04 remains `PENDING`.

---

## Risks

| Risk | Impact | Mitigation |
|---|---|---|
| plume interface divergence | **Resolved by measurement (T04)** — a strict superset relation, not divergent forks | T04 evidence: `docs/m03/t04/interface-spike.md`; ADR 0002 proposes the sa2-nx interface |
| uam must be vendored, not invoked | **Medium–High** — `plume_deko3d` links uam via `uam_api.h`; devkitPro ships only `uam.exe`. New build surface; MPL-2.0 asserted with no text upstream | T05: vendor uam + `uamlib` after a file-level license audit; `LICENSES/MPL-2.0.txt` already present |
| **RT64 has no Switch platform layer** (SDL2 window include, thread `static_assert`, `char8_t`, `zstd`) | **High** — measured 27 of 81 units fail at C++17; `char8_t` withdrawn | T05: recorded patch set; full matrix done. Owner chose header guard over installing `switch-sdl2` |
| **RT64 cannot drive the deko3d backend at all** (no `DEKO3D` shader format, no HLSL→GLSL stage, 23 storage ranges vs 16 slots) | **Critical** — every `createShader` returns `nullptr`; verified statically, not by execution | [`../m03/t05/integration-gate.md`](../m03/t05/integration-gate.md); **owner decision required** before any further T05 work |
| **RT64 interface divergence** | **Resolved** — strict superset; 0 changed signatures | ADR 0002 accepted |
| uam source vs binary | Medium | `uam.exe` cannot serve this backend; vendor source with license review |
| sljit JIT on Horizon | Medium | Exclude `LiveRecomp` from the MVP if precompiled code is enough |
| RT64 desktop assumptions (NFD/DXC/imgui) | Medium | Compile the RT64 core only; no frontend in M03 |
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
| 2026-12-10 | T04 | `interface_inventory.py` (3 headers) | strict superset: virtuals 123→128 (+5/−0); enums 263→273 (0 removed); structs 80→81; **0** shared signatures changed |
| 2026-12-10 | T04 | `callsite_audit.py` (221 RT64 files) | 94/115 virtuals reachable; 21 unreachable (10 raytracing, 4 capture/root, 7 present/vsync) |
| 2026-12-10 | T04 | P01 devkitA64 `-fsyntax-only`, RT64 TU vs RT64 iface | **exit 1** — `static_assert: RenderWindow was not defined for this platform` |
| 2026-12-10 | T04 | P02 same TU vs sa2-nx iface | **exit 0**, zero diagnostics |
| 2026-12-10 | T04 | P02b 9 TUs × 2 interfaces | sa2-nx never adds an error; delta = `RenderWindow` cascade only; 0 diagnostics name plume |
| 2026-12-10 | T04 | P03 `plume_deko3d` vs RT64 iface | **exit 1** — 26 diagnostics, 18 distinct missing entities |
| 2026-12-10 | T04 | P03 control vs sa2-nx iface | **exit 0** on `plume_deko3d.cpp` + `plume_deko3d_commands.cpp` |
| 2026-12-10 | T04 | `Get-ChildItem C:\devkitPro -Recurse -Filter uam_api.h` | empty — uam must be vendored as a library; G3 confirmed |
| 2026-12-10 | T04 | `git -C lib/rt64 rev-parse HEAD`; `status --short --ignore-submodules=all` | `9166076` unchanged; tracked files clean |
| 2026-12-10 | T04 | `lib/rt64/CMakeLists.txt:296-297` vs `tools/m03/t04/probe_compile.ps1:52` | probe omitted `HLSL_CPU`/`FFX_GCC`; `rt64_hlsl.h:7` gates hlslpp and `interop::` behind `HLSL_CPU` |
| 2026-12-10 | T04 | same 9 TUs re-run with `-DHLSL_CPU -DFFX_GCC` | **886 → 2** diagnostics; `select()` not compiled under real defines |
| 2026-12-10 | T04 | 86-of-221 unit sweep, correct defines, `contrib/`+`gui/` excluded | **50 clean / 36 failing** — SDL2 30, thread 1, `char8_t` 2, `zstd` 1, texture hasher 1 |
| 2026-12-10 | gov | full-history audit of public `42e8913` | no ROM, binary, `SSSV_Recomp` code, GLideN64 or secret in any commit; 2 personal-infrastructure disclosures found |
| 2026-12-10 | gov | licence-notice audit vs `LICENSES/` and patch headers | GPL-3.0 §5(a)/§4 and zlib clause 2 unmet → corrected same day |
| 2026-12-10 | T05 | `compile_matrix.ps1` over the `SOURCES`-derived inventory, `-DHLSL_CPU -DFFX_GCC`, `contrib/`+`gui/` excluded | **81 in-scope units: 54 clean / 27 failing** at `gnu++17` |
| 2026-12-10 | T05 | same run at `-std=gnu++20` | 51 clean / 30 failing — adds 2 `char8_t` units and 1 GCC ICE; **`char8_t` patch withdrawn** |
| 2026-12-10 | T05 | `-Pass rt64iface` control (RT64's own plume copy at normal precedence) | 23 clean / 58 failing; **31 units** are exactly the interface category — precedence is load-bearing |
| 2026-12-10 | T05 | warning deduplication over all 81 logs | 674 raw lines → **17 distinct**; 672 are one `hlslpp` header family, **2** are RT64's own code |
| 2026-12-10 | T05 | `Get-ChildItem <rt64>/src` inventory vs CMake `SOURCES` regex | 591 files on disk = 81 in scope + 4 tools + 2 platform + 504 out of scope; no unclassified unit |
| 2026-12-10 | T05 | `createShader` path read: `rt64_shader_library.cpp:156-174`, `rt64_raster_shader.cpp:416-442`, `plume_deko3d.cpp:2025,3408` | **G1** — no `DEKO3D` arm; every shader is `nullptr` |
| 2026-12-10 | T05 | `plume_deko3d.cpp:2029-2044,2954`; `deko3d_glsl.py` absent from both trees | **G2** — uam takes GLSL; no HLSL/SPIR-V→GLSL stage exists |
| 2026-12-10 | T05 | `rt64_descriptor_sets.h:216-285` counted; `plume_deko3d_commands.cpp:1248-1252,1196-1216` | **G3** — 23 storage ranges vs 16 slots; one image table per command buffer |
| 2026-12-10 | T05 | `sa2-nx/THIRD_PARTY_NOTICES.md:29-30` read | `plume_deko3d*` MIT confirmed at repository level; "no grant" claim rejected |
| 2026-12-10 | T05 | AArch64 link probe for `pthread_setname_np` | declared under `_GNU_SOURCE`, **absent from every archive** — link failure, not a shortcut |
| 2026-12-11 | T05 | `Get-FileHash nvk-switch-25.0.7.tar.xz -Algorithm SHA256` | `4AB244F9…52AF86` — matches published value; 3,091,612 B |
| 2026-12-11 | T05 | `Get-FileHash lib/libvulkan.a -Algorithm SHA256` | `FF65A74B…737D26` — matches published value and shipped `.sha256`; 27,235,516 B |
| 2026-12-11 | T05 | `aarch64-none-elf-nm --defined-only libvulkan.a`; exported-symbols list | only 5 Vulkan globals: ICD entry points + `vk_common_GetDeviceProcAddr`; direct entry points absent |
| 2026-12-11 | T05 | `cmake --build out/nvk-smoke` with loaderless dispatch | exit 0; NRO 11,993,144 B; SHA-256 `936C3CFB…CAA4BAD`; map shows `libvulkan.a` |
| 2026-12-11 | T05 | host `mem_probe_host.exe` | 65 checks, 0 failures; arena 48 MiB; 383×64 KiB and 23×1 MiB capacity |
| 2026-12-11 | T05 | `cmake --build out/mem-probe` | exit 0; NRO 241,720 B; SHA-256 `1BD75530…21C4BD2` |
| 2026-12-11 | T05 | `spirv_descriptors.py` over 62 `*.spirv.c` blobs | 22 compute / 32 fragment / 8 vertex; per-shader types/counts recorded |
| 2026-12-11 | T05 | `rt64_layout_requirements.py` over `rt64_descriptor_sets.h` | 28 sets; raster common **23** ranges (19 SSBO + 4 storage texel); RSP **21** (9 SSBO + 12 uniform texel); texture set 8,192 |
| 2026-12-11 | T05 | host prerequisite audit (MSYS2 packages, clang64, Rust targets, portlibs) | Option A **BLOCKED**; exact request in `docs/m03/t05/option-a-requirements.md` |

Logs: `C:\tools\sssv-m02\logs` (shared with M02; M03 uses `C:\tools\sssv-m03`).
