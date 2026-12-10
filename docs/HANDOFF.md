# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`** — accepted 2026-12-10 with two waivers. **M01 `DONE`**. **M03 `ACTIVE`** — T01–T04
done, **ADR 0002 accepted (D-16)**, **T05's matrix complete and T05 stopped at its renderer gate.**

T05 is now **blocked on an owner decision**, not on work. Read
[`m03/t05/integration-gate.md`](m03/t05/integration-gate.md) §8.2 before touching anything in
`switch/` or the RT64 patch set.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, `origin` =
`https://github.com/Hellsing/sssv-nx.git` (**public**, D-14).

Frozen M01 artifact: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256
`dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, built from `d35a8ee`.

Upstream checkout (disposable, never pushed): `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream` @
`a4dbfe4`. N64Recomp clone: `C:\tools\sssv-m02\n64recomp` @ `81213c18`. Tool assets:
`C:\tools\sssv-m02\` (`xxhsum`, `n64-toolchain`, `logs`).

## What changed in the last session

1. **T05 step 1 is done: the full RT64 matrix exists** at `docs/m03/t05/compile-matrix.md`.
   81 in-scope units, derived from RT64's `SOURCES` list (not a glob), compiled with devkitA64
   under RT64's own `-DHLSL_CPU -DFFX_GCC`. **54 clean / 27 failing at `-std=gnu++17`.** Three root
   causes: SDL window header (24 units), `sys/mman.h` (2), thread `static_assert` (1).
2. **Three corrections to the accepted patch list.** The `char8_t` patch is **withdrawn** — those
   sites only fail at C++20 and RT64 declares C++17 (`CMakeLists.txt:3`). `-fno-exceptions` was an
   artifact of my own probe, not an RT64 flag. `sys/mman.h` is a residual the list never contained.
3. **Two things the sample could not see.** `rt64_application_window.cpp` carries its own
   `static_assert(false)` at `:125` and `:160`, masked by the SDL include failure — so that unit
   needs body-level arms, not just an include guard. And `pthread_setname_np` **compiles and does
   not link**: it is declared under `_GNU_SOURCE` and is in no devkitA64 archive (verified with a
   real AArch64 link probe). Do not take the `__linux__` branch.
4. **T05 stopped at a renderer gate that no compile flag can pass.** Verified against source:
   RT64 has **no `RenderShaderFormat::DEKO3D` arm at all** (`rt64_shader_library.cpp:168-174`,
   `rt64_raster_shader.cpp:439-441`), so every `createShader` returns `nullptr`; there is **no
   HLSL→GLSL stage** anywhere and the backend's binding tool (`tools/deko3d_glsl.py`) is missing;
   and RT64's raster descriptor set needs **23 storage ranges where 16 slots exist**
   (`rt64_descriptor_sets.h:216-285` vs `plume_deko3d_commands.cpp:1248-1252`).
5. **Architecture reaffirmed (D-18).** The owner re-examined using the matching decompilation
   (`mkst/sssv`) as the production foundation and chose to **stay on static recompilation**. The
   decompilation is a technical reference only. ADR 0001 and ADR 0002 are reaffirmed, not rewritten.
6. **Nothing was vendored, no patch was applied, no dependency pin moved.** Steps 2–7 of T05 are
   untouched.

## The one thing to know

**A green build would not have meant a working renderer, and this time the gap is not a flag.**
The last two sessions were burned by probe configuration (`HLSL_CPU`, then `char8_t`). This one is
different in kind: the blockers are *designed-in* absence — RT64 never had a deko3d shader format,
and never had a GLSL path. Compilation is silent about all three; the draw path logs nothing and
simply draws nothing.

Second trap: **do not measure RT64 at C++20.** It is a C++17 target. At C++20 it produces a
`char8_t` family *and* a GCC 16.1.0 internal compiler error in `rt64_dynamic_libraries.cpp` that is a
compiler defect, not a source problem.

Third trap, inherited: the global `make` is Embarcadero 37.0; use GNU make by absolute path. N64Recomp
does **not** normalise ROM byte order. `clang-cl` is the only missing desktop compiler.

Fourth trap, new: Windows PowerShell 5.1 rewrites a native process's stderr into `ErrorRecord` text,
which silently truncates compiler diagnostics at the first colon. The matrix runner therefore drives
`System.Diagnostics.Process` directly. Do not "simplify" it back to `& $exe 2>&1`.

## What is not done

- **M03 T05** — matrix done; **blocked at the renderer gate**. Steps 2–7 (vendoring, uam, RT64
  patch set, link, shader blobs) are not started.
- **M03 T06–T07** — full stub link, symbol audit, docs, closure.
- **M04 blocker** — RDRAM's 4 GiB virtual reservation (libnx).
- M11 license request — deferred by decision; do not chase.

## Immediate next action

The owner decides `docs/m03/t05/integration-gate.md` §8.2: **(A)** approve the DEKO3D shader +
descriptor work as separate scoped work, **(B, recommended)** descope T05 to compile+link and carry
the renderer to its own task with its own ADR, or **(C)** re-evaluate the renderer under
`MASTER_PLAN.md` trigger 3. Do not vendor uam, freeze the patch set, or implement G1–G3 first.

## What T05 established (do not re-derive)

- 81 in-scope RT64 units; **54 compile clean** for `aarch64-none-elf` at C++17. The whole of
  `render/`, `preset/`, `rhi/` and `shared/` is clean.
- The include-path substitution is **load-bearing and measured**: 54 clean with the vendored sa2-nx
  interface, 23 with RT64's own. The 31-unit delta is exactly the interface category.
- 674 warning lines deduplicate to **17 distinct warnings; 2 in RT64's own code**. The other 672 are
  one `-Wcast-user-defined` family from `hlslpp/include/hlsl++/dependent.h`.
- `plume_deko3d*` **is** MIT — `sa2-nx/THIRD_PARTY_NOTICES.md:29` grants it at repository level.
  uam is zlib + Mesa-MIT + MPL-2.0 patches, and both the zlib and MIT texts **are** present in
  `uam/LICENSE`; only the MPL text is absent, and this repo already carries it.

## What T04 established (do not re-derive)

- The two plume interfaces are **not divergent forks**. The sa2-nx copy is a strict **superset**:
  virtuals 123→128 (+5/−0), enums 263→273 (0 removed), structs 80→81, **0 of 115 shared signatures
  changed**. All five added virtuals have default bodies.
- RT64's own interface **cannot compile for `__SWITCH__`** — it ends in
  `static_assert(false, "RenderWindow was not defined for this platform.")`. Strategy A as
  originally worded ("keep the RT64 pin untouched") is unattainable.
- With the sa2-nx interface, **0** diagnostics name plume across 9 renderer TUs. With RT64's
  interface the same TUs fail only on the `RenderWindow` cascade.
- `plume_deko3d` vs RT64's interface: 18 distinct missing entities. vs sa2-nx: exit 0.
- `plume_deko3d` uses `uam_api.h`, not `uam.exe`; uam must be vendored as a static library and is
  **not reentrant** (single compile thread).
- `RenderCommandSemaphore` / empty `RenderSwapChain::wait()` are explained by construction: one
  queue, `presentWait` defaults to `false` (`plume_render_interface_types.h:1790-1791`). Static
  reading only; M05 confirms at runtime.

Full evidence: `docs/m03/t04/interface-spike.md`; corrections: ADR 0002 §Revision record.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1). The OneDrive client is not running on this host (D-12), but
  re-check each session.
- `L:` is a network backup share. No build tree or toolchain there, and its address is not to be
  re-recorded.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- Public **source** only (D-14): docs, tooling, stub, GPL-3.0 runtime patches. Never binaries/`.nro`,
  releases, ROM data, ROM-derived files, `SSSV_Recomp` code, or GLideN64. See
  `docs/licensing/position.md` §4.
- The environment holds live API credentials. Never paste environment dumps into transcripts, and
  never record a credential name plus its status in a public document.
