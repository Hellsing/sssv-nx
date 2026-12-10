# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`** — accepted 2026-12-10 with two waivers. **M01 `DONE`**. **M03 `ACTIVE`** — T01–T04
done, **ADR 0002 accepted (D-16)**, **T05's matrix complete and T05 stopped at its renderer gate.**

The **T05 recovery investigation is complete**: the comparative renderer reassessment is at
[`m03/t05/renderer-reassessment.md`](m03/t05/renderer-reassessment.md), ADR 0003 is **proposed, not
accepted**, and the isolated V01/V02 probe source is at
`switch/experiments/nvk-smoke/`. **No driver was installed and no hardware was run.** T05 is blocked
on the driver dependency approval (reassessment §17), not on more source reading.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, `origin` =
`https://github.com/Hellsing/sssv-nx.git` (**public**, D-14).

Frozen M01 artifact: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256
`dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, built from `d35a8ee`.

Upstream checkout (disposable, never pushed): `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream` @
`a4dbfe4`. N64Recomp clone: `C:\tools\sssv-m02\n64recomp` @ `81213c18`. Tool assets:
`C:\tools\sssv-m02\` (`xxhsum`, `n64-toolchain`, `logs`). NVK research checkouts live under
`C:\tools\sssv-m03\nvk-research\` (untracked).

## What changed in the last session

1. **Six ECC specialist sessions plus one adversarial `code-reviewer` pass** (architect ×2,
   cpp-reviewer ×2, cpp-build-resolver, docs-lookup, code-reviewer) reconstructed the WaveRace
   RT64/NVK mechanism, audited RT64's Vulkan requirements, compared three driver candidates,
   reassessed the deko3d fallback and traced the N64ModernRuntime memory model. All findings are in
   the reassessment; the primary session re-checked the load-bearing claims and rejected one
   reviewer premise (Vulkan has no separate per-stage texel-buffer limits).
2. **The deko3d G2 claim was corrected.** `tools/deko3d_glsl.py` **does exist** at
   `sa2-nx/tools/deko3d_glsl.py` (22,586 B) and `_opt.py` (164,988 B); the T05 gate searched only
   the plume and uam trees. The tool is GPL-3.0 and its input contract is Renut's, not RT64's, so
   G2 is narrowed, not solved.
3. **G3 was corrected and scoped.** The raster set has 23 storage-buffer-class ranges; the RSP set
   has **21**, and the deko3d layout builder counts formatted buffers as SSBO slots. Under Vulkan,
   NVK's per-stage limit is `1<<20` and the active MVP shaders declare only 5–9 storage buffers.
   **G3 is a deko3d property, not a Vulkan/platform property.**
4. **The memory model was re-derived.** `recomp.cpp` commits **512 MiB**, not 8 MiB; the 4 GiB
   reservation is the sign-extended 32-bit space, not physical RAM. A local scan (not committed;
   exact game addresses withheld as ROM-derived) found SSSV's generated code inside the 8 MiB RDRAM
   window; the patch area and heap base are runtime constants. **64 MiB** is the supported-hypothesis
   recommendation; 128 MiB matches the RT64 reference. Goemon reports 512 MiB does not run in applet
   mode; SSSV's exact ceiling awaits the pointer trace, so this is **HARDWARE TEST REQUIRED**.
5. **The V01/V02 probe source was prepared and host-compiled.** `SmokeTest.cpp` (MIT reference,
   `danfromtico/vulkan-smoke-test-switch` @ `a4c8de2`) plus original `v01_caps.cpp` pass
   `aarch64-none-elf-g++ -fsyntax-only` **and** `-c -O2` with the project arch flags. No link and no
   hardware run.
6. **Nothing was vendored, no dependency was downloaded, no production patch was applied, no pin
   moved.** The RT64 pin, runtime pin and all frozen artifacts are unchanged.

## The one thing to know

**NVK is an investigation priority, not an accepted architecture.** The strongest new evidence is
that RT64's Vulkan backend and all 56 SPIR-V shaders already exist at the SSSV pin, and that the
23-vs-16 descriptor problem is a deko3d limit rather than a Vulkan one. The strongest remaining
risk is the driver: Mesa does not list Tegra/GM20B as supported, NVK's own source says
`/* Tegra is not currently supported */`, and the Switch port bypasses the conformance gate under
`#ifndef __SWITCH__`. **No hardware has been run.** V01/V02 only prove bring-up; V03/V04 are the
real RT64 resource/shader gate.

Second trap: **do not measure RT64 at C++20.** It is a C++17 target. At C++20 it produces a
`char8_t` family *and* a GCC 16.1.0 internal compiler error in `rt64_dynamic_libraries.cpp` that is a
compiler defect, not a source problem.

Third trap, inherited: the global `make` is Embarcadero 37.0; use GNU make by absolute path. N64Recomp
does **not** normalise ROM byte order. `clang-cl` is the only missing desktop compiler.

Fourth trap, new: Windows PowerShell 5.1 rewrites a native process's stderr into `ErrorRecord` text,
which silently truncates compiler diagnostics at the first colon. The matrix runner therefore drives
`System.Diagnostics.Process` directly. Do not "simplify" it back to `& $exe 2>&1`.

## What is not done

- **V01/V02** — source exists and compiles; **not built, not run**. Blocked on the driver approval.
- **V03/V04/V05** — RT64 resource/shader/performance tests; not started.
- **M03 T05** — still blocked at the renderer gate; the deko3d patch set is not frozen.
- **M03 T06–T07** — full stub link, symbol audit, docs, closure.
- **M04** — RDRAM allocation: replace the failing `mman` shim with a `__SWITCH__` 64 MiB heap
  allocation; see reassessment §9.
- M11 license request — deferred by decision; do not chase.

## Immediate next action

The owner approves the consolidated dependency request in
[`m03/t05/renderer-reassessment.md`](m03/t05/renderer-reassessment.md) §17. **Option A**
(`mesa-switch` @ `4a04094`, MIT, the WaveRace lineage) is the first architecture candidate;
**Option P** (MIT prebuilt NVK 25.0.7, published SHA-256, `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1\`)
is an optional, faster bring-up probe. After approval, build `switch/experiments/nvk-smoke` and run
V01/V02 on hardware. **Do not** implement V03/V04, integrate RT64, freeze the deko3d patch set, or
accept ADR 0003 first.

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
