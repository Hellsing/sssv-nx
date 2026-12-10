# M03-T05 — Full RT64 compile matrix

- **Status:** measured 2026-12-10. First mandatory T05 gate — **complete**.
- **Subject:** RT64 `9166076c81de25c45b6f87eda32c83a4e627d0b2` (`lib/rt64` in the pinned upstream
  checkout at `a4dbfe40e205bd804c76db62227e94f6d5858a9b`).
- **Compiler:** devkitA64 `aarch64-none-elf-g++` 16.1.0 (GCC 16.1.0).
- **Tooling:** [`tools/m03/t05/compile_matrix.ps1`](../../../tools/m03/t05/compile_matrix.ps1),
  [`tools/m03/t05/summarize_matrix.py`](../../../tools/m03/t05/summarize_matrix.py).
- **Raw logs:** outside the repository, `C:\tools\sssv-m03\logs\t05\<run>\`. Only counts,
  categories and source locations are reproduced here; full compiler output quotes dependency
  header contents and absolute host paths.

This document replaces the earlier 86-of-221 sample described in
[ADR 0002](../../adr/0002-plume-interface-strategy.md) §Correction. It is a complete inventory of
RT64's renderer translation units under the accepted T05 scope, not a sample.

---

## 1. How the inventory is derived

Two independent enumerations, so that no unit is silently dropped:

```powershell
# A. On-disk C/C++ units under <rt64>/src, all subdirectories
Get-ChildItem <rt64>/src -Recurse -File -Include *.cpp,*.c,*.mm |
  ForEach-Object { $_.FullName.Substring($rt64.Length+1) } | Sort-Object -Unique   # 591

# B. The units the shipped `rt64` target actually compiles
[regex]::Matches((Get-Content <rt64>/CMakeLists.txt -Raw), `
  '\$\{PROJECT_SOURCE_DIR\}/(src/[^"]+\.(?:cpp|c|mm))') | % { $_.Groups[1].Value }   # 100
```

`B` is authoritative for "what the target compiles": a glob would pull in 491 `contrib/`
sub-project files that RT64 never builds. `A` is retained so the delta is visible. Both are
produced by the runner; `inventory.csv` carries the per-unit disposition.

### 1.1 Disposition of every discovered unit

| Disposition | Units | Rule |
|---|---:|---|
| `EXCLUDED_SCOPE` | 504 | `src/contrib/` and `src/gui/` — excluded by the accepted T05 scope |
| **`IN_SCOPE`** | **81** | listed in the `rt64` target's `SOURCES` **and** outside `contrib/` and `gui/` |
| `EXCLUDED_TOOL` | 4 | `src/tools/{file_to_c,texture_hasher,texture_packer,spirv_cross_msl}` — host executables |
| `EXCLUDED_PLATFORM` | 2 | `src/apple/rt64_apple.mm` (added only under `if(APPLE)`, `CMakeLists.txt:451-457`); `src/imgui/imgui_impl_sdl2_custom.cpp` (SDL2 ImGui backend) |
| **total** | **591** | |

`81 + 4 + 2 + 504 = 591`. There is no unclassified unit.

### 1.2 Why this is not the earlier "86 of 221"

The T04 figure counted **files matching `SRC_EXT`** (`*.c/*.cc/*.cpp/*.cxx/*.h/*.hpp/*.hxx/*.inl`)
under `src/` minus `contrib/` — a header-plus-source corpus used to measure *interface reachability*
([`callsite_audit.py`](../../../tools/m03/t04/callsite_audit.py)). A header is not a translation
unit. This matrix measures **81 compile units**, is keyed to the `SOURCES` list, and compiles each
one exactly once. The two denominators are not comparable and should not be quoted together.

---

## 2. Compile configuration

Taken from RT64's own `CMakeLists.txt`, not invented:

| Item | Value | Source |
|---|---|---|
| Definitions | `-DHLSL_CPU -DFFX_GCC -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES` | `CMakeLists.txt:295-299` (`add_compile_definitions`, directory-wide) |
| Target definitions | `-D__SWITCH__ -D_GNU_SOURCE` | project convention, `switch/CMakeLists.txt:89,151` |
| `-DRT_ENABLED=0` | passed for parity with T04; **a no-op** | `RT_ENABLED` is never defined anywhere in the tree, so every `#if RT_ENABLED` already evaluates to 0 |
| Include order | vendored plume interface **first**, then `src`, `src/contrib`, `src/contrib/plume`, `src/contrib/imgui`, `hlslpp/include`, mupen64plus api, nfd include, libnx, portlibs, `contrib/zstd/lib` | `CMakeLists.txt:415-424`, `:474` |
| Standard | **`-std=gnu++17`** for `baseline` (RT64's own), `gnu++20` as a comparison run | `CMakeLists.txt:3` sets `CMAKE_CXX_STANDARD 17` |

**`-DRT_ENABLED=0` is redundant but harmless.** T04 passed it; so does this. It is recorded rather
than silently kept, because the earlier 886-diagnostic episode came from a flag nobody had checked.
Its only effect here is to make an already-false compile-time condition explicit.

**Warning profile.** RT64 applies `-Wall -Wextra` **only when the compiler is Clang**
(`CMakeLists.txt:82-89`). This matrix applies them under GCC too, so the warning numbers below are
*stricter* than RT64's own GCC build and can only ever add warnings, never errors.

---

## 3. Results — three runs

| Run | Standard | Interface | Clean | Failing | Units |
|---|---|---:|---:|---:|---:|
| `t05-baseline-cxx17` | C++17 | sa2-nx superset (vendored) | **54** | **27** | 81 |
| `t05-baseline-cxx20` | C++20 | sa2-nx superset (vendored) | 51 | 30 | 81 |
| `t05-rt64iface-cxx17` | C++17 | RT64's own copy (control) | 23 | 58 | 81 |

### 3.1 Residual categories at the real standard (C++17)

| Root cause | Units | Location | Remediation | MVP? |
|---|---:|---|---|---|
| `SDL.h` not found | **24** | `hle/rt64_application_window.h:15-19` — unconditional SDL includes; the `#ifdef _WIN32`/`__APPLE__` block above them covers only platform handles | `__SWITCH__` guard around the includes **plus** forward declarations for `SDL_Window`, `SDL_Event`, `SDL_EventFilter` — the class declaration uses those types at `:38,:55,:56,:76`, so a guard alone is insufficient | yes |
| `sys/mman.h` not found | **2** | `common/rt64_mapped_file.h:12` — the non-Windows branch includes it unconditionally | `-I switch/compat` (the project shim already exists) for compilation; the shim fails every mapping by design | yes (compile) |
| `static_assert(false, "Unimplemented")` | **1** | `common/rt64_thread.cpp:51` (thread name), `:65` (thread priority) | `__SWITCH__` arm. Name must be a no-op; priority can use `svcSetThreadPriority(threadGetCurHandle(), …)` or also be a no-op, matching the existing `__linux__`/`__APPLE__` precedent at `:58-63` | yes |

Everything else — **54 of 81 units, including the whole of `render/`, `preset/`, `rhi/` and
`shared/` — compiles clean** against the vendored sa2-nx interface.

### 3.2 Per-unit residual list

Generated mechanically from `matrix.csv`; reproduced in
[`residuals-cxx17.md`](residuals-cxx17.md). All 24 `SDL.h` failures are the same first diagnostic
(`hle/rt64_application_window.h:15`), reached transitively: 13 `gbi/` units, 11 `hle/` units.

---

## 4. Three corrections to the accepted T05 patch list

These are corrections of *measurement*, not of direction. No ADR is reopened.

### 4.1 `char8_t` is not a Switch problem — it is a C++ standard problem

ADR 0002 and the milestone list "the `char8_t` sites" as one of three RT64 platform patches.
Measured:

```
rt64_replacement_database.cpp   -std=gnu++17 → exit 0, 0 errors
                                -std=gnu++20 → exit 1, 4 errors   (std::u8string → std::string)
rt64_texture_cache.cpp          -std=gnu++17 → exit 0, 0 errors
                                -std=gnu++20 → exit 1, 2 errors
```

`std::filesystem::path::u8string()` returns `std::string` before C++20 and `std::u8string` from
C++20 on. RT64 declares `CMAKE_CXX_STANDARD 17` itself. The root project's
`set(CMAKE_CXX_STANDARD 20)` is what would inject C++20.

**Conclusion: no `char8_t` patch.** The RT64 target is given `CXX_STANDARD 17`. Two further
consequences worth recording:

- The affected sites number **8 across 6 renderer files**, not the 4 across 2 that the sample
  found; most are masked behind the earlier `SDL.h` failure in the same units. Building at C++20
  would surface them one at a time.
- **A C++20 build also triggers a GCC defect.** `common/rt64_dynamic_libraries.cpp:18-24` (a
  `const auto` initializer list of `std::pair<std::string,bool>`) produces
  `internal compiler error: in build_cleanup, at cp/decl2.cc:4047` in GCC 16.1.0 at `-std=gnu++20`
  only. This is a **toolchain bug**, not source incompatibility; at C++17 it compiles. Recorded so
  nobody later "fixes" the source for it.

This is the third instance of the same failure class in this project (886 → 2 after adding
`HLSL_CPU`; 4 `char8_t` sites → 0 after setting the standard). The rule holds: **a diagnostic is
only real if the flag set matches the shipping build.**

### 4.2 `-fno-exceptions` was an artifact of this probe, and is removed

The first version of this runner passed `-fno-exceptions`. That is not an RT64 flag — `CMakeLists.txt`
has no exception setting — and it produced a false failure in `rt64_user_configuration.cpp:171`
(`try`/`catch` around the JSON parser). Corrected in the runner; the unit now compiles clean.
Recorded because the wrong number (27 failing including this unit) was briefly visible and must not
be inherited.

### 4.3 `sys/mman.h` is a gap the accepted list does not contain

The accepted patch list is SDL window include, thread name/priority, `char8_t`. The matrix finds
**`mman.h` in 2 units** and **no `char8_t` need at the shipping standard**. The patch list is wrong
in both directions. The `mman.h` fix is *not* an RT64 patch: `switch/compat/sys/mman.h` already
exists as an accepted, fail-closed shim (`project decision, M03-T03`), and merely needs to be on the
include path for the RT64 target. Its behaviour — every mapping fails — is a documented M04 concern,
not something this task changes.

---

## 5. Two further findings the matrix surfaced

Both are invisible until the first failure is cleared; both are recorded now so the patch set is
sized correctly.

1. **`rt64_application_window.cpp` has its own `static_assert(false)` pairs.** After the SDL include
   guard, `:125` and `:160` (`"Unimplemented"`), plus Android arms at `:107` and `:151`, become
   reachable. The unit therefore needs *body-level* `__SWITCH__` arms, not only an include guard.
   The `setup(const char*, Listener*)` body is entirely SDL (`SDL_CreateWindow`, `SDL_SysWMinfo`,
   `SDL_GetWindowWMInfo`, …); on Horizon there is no window manager equivalent.
2. **`pthread_setname_np` is a link trap, not a portability shortcut.** It is *declared* by
   devkitA64's newlib when `_GNU_SOURCE` is defined, so the obvious `__linux__`-style arm compiles —
   and then fails to link: the symbol is in no archive (`libpthread.a` is an 820-byte stub;
   `libc.a`, `libnx.a` and `libsysbase.a` do not export it). Any Switch arm that calls it produces a
   binary that does not link. Confirmed by an actual AArch64 link probe, not by reading headers.

---

## 6. Include-path precedence is verified, not assumed

The control run compiles the same 81 units against **RT64's own** `src/contrib/plume` interface,
reached by dropping the vendored directory from the front of the include list while leaving RT64's
copy in its real position. That is the substitution mechanism ADR 0002 specifies, tested in the one
way that can fail.

| Interface selected | Clean | Interface-category failures |
|---|---:|---:|
| sa2-nx superset, at higher precedence | **54** | **0** |
| RT64's own copy | 23 | **31** |

RT64's interface ends at `plume_render_interface_types.h:63-64` with
`static_assert(false, "RenderWindow was not defined for this platform.")` — there is no `__SWITCH__`
arm. So 31 units fail *purely* because of which header won the include search, and the delta
(54 − 23 = 31) is exactly the interface category. Precedence selects the accepted interface and the
selection is load-bearing.

---

## 7. Warnings, deduplicated

The runner's raw count is **674 warning lines**. That is one header family repeated per unit, not
674 defects:

| Distinct warning | Occurrences | Location | Owner |
|---|---:|---|---|
| `casting 'const hlslpp::floatN' to 'hlslpp::uintN&' does not use …` (16 variants, `-Wcast-user-defined`) | 672 | `src/contrib/hlslpp/include/hlsl++/dependent.h` | **third-party header** (`hlslpp`, MIT) |
| `suggest parentheses around '&&' within '||'` (`-Wparentheses`) | 2 | `render/rt64_render_target_manager.cpp` | RT64 |

**17 distinct warnings; 2 in RT64's own code; 672 from one vendored header included by 42 units.**
No warning is suppressed to obtain a clean build, and none is treated as a defect to fix in this
task. Note also that RT64 itself enables `-Wall -Wextra` only for Clang, so these 17 are stricter
than RT64's own GCC build.

---

## 8. What this matrix does and does not establish

**Establishes.** 81 of 81 in-scope units are enumerated and dispositioned; 54 compile clean for
`aarch64-none-elf` at the standard RT64 itself declares; 27 fail for three root causes, each with a
located source line and a bounded remediation; include-path precedence selects the accepted
interface and is worth exactly 31 units.

**Does not establish** — and must not be read as:

- **That RT64 can render anything.** Compilation says nothing about it. The independent semantic
  audit found statically demonstrable blockers that no compile flag can reveal; they are recorded in
  [`integration-gate.md`](integration-gate.md).
- **That the shader path exists.** Two units (`render/rt64_raster_shader.cpp`,
  `render/rt64_shader_library.cpp`) compile here only because the runner supplies **empty
  placeholder** headers for the generated `shaders/*.hlsl.spirv.h` and `RenderParams.hlsli.rw.h`.
  Those placeholders let the compiler see past the `#include`; they are not shaders, carry no bytes,
  and prove nothing except that the surrounding C++ is well-formed. The real headers must come from
  a working offline shader pipeline, which does not exist yet.
- **That the compiled surface equals the tested surface.** `-DRT_ENABLED=0` gates more than
  ray tracing: it also removes the blue-noise resource path (`hle/rt64_application.cpp:15-17`) and
  the shared-queue/RT-ext paths in `rt64_workload_queue.*`, `rt64_state.*` and
  `rt64_framebuffer_renderer.cpp`.
- **Anything about runtime behaviour** of `MappedFile` under the fail-closed `mman` shim, of
  `detectRefreshRate()` (no Switch arm, returns `0`), or of thread priorities.

---

## 9. Reproduce

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
foreach ($cfg in @(@('cxx17','baseline'), @('cxx20','baseline'), @('cxx17','rt64iface'))) {
  powershell -NoProfile -ExecutionPolicy Bypass `
    -File tools/m03/t05/compile_matrix.ps1 -Standard $cfg[0] -Pass $cfg[1]
}
python tools/m03/t05/summarize_matrix.py C:/tools/sssv-m03/logs/t05/t05-baseline-cxx17
```

Expected: `cxx17/baseline` 54 clean / 27 failing; `cxx20/baseline` 51 / 30; `cxx17/rt64iface`
23 / 58. Any deviation means a pin, a flag or the toolchain moved.

---

## 10. Effect on T05's acceptance criteria

| T05 criterion | State after this matrix |
|---|---|
| Full RT64 matrix exists | **met** — this document |
| Required translation units identified | **met** — 81 in scope, 4 host tools, 2 platform, 504 out of scope |
| Every residual classified | **met** — 3 root causes, each located |
| Required platform patches justified by evidence | **met for three of them**; the `char8_t` item is withdrawn and `mman` added |
| Shader blobs deterministic | **NOT MET** — blocked, see [`integration-gate.md`](integration-gate.md) |
| Renderer targets build for AArch64 | **NOT MET** — 27 units still fail pending the patch set |

The patch set was **not** frozen before this matrix existed, as T05 requires. It is now sized from
measurement: five source sites (two of which were not in the accepted list), one withdrawn item, and
build-configuration changes rather than source changes for `mman`, `zstd` and the shader-generated
headers.
