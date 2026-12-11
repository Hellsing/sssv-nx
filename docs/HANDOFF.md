# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`** — accepted 2026-12-10 with two waivers. **M01 `DONE`**. **M03 `ACTIVE`** — T01–T04
done, **ADR 0002 accepted (D-16)**. **T05 is at the V01/V02 hardware gate**: two NROs are built and
hashed, but **no hardware has been run**. Option A is pinned and **blocked on an explicit
prerequisite approval**.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, `origin` =
`https://github.com/Hellsing/sssv-nx.git` (**public**, D-14). Starting checkpoint for this session was
`7d162948ec3d404f3e12b10271594d0a76564a9a`.

Frozen M01 artifact: `out/smoke/sssvnx-smoke.nro`, 215,237 B, SHA-256
`dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, from `d35a8ee`.

Upstream checkout (disposable, never pushed): `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream` @
`a4dbfe4`. N64Recomp: `C:\tools\sssv-m02\n64recomp` @ `81213c18`. NVK research: `C:\tools\sssv-m03\`
(`nvk-research`, `nvk-sdk`, `logs`), all untracked.

## The two hardware artifacts

| Probe | NRO | Size | SHA-256 | Status |
|---|---|---|---|---|
| V01/V02 NVK | `out/nvk-smoke/nvk-smoke.nro` | 11,993,144 B | `936C3CFBC745B1C1305B0F27DCCFACAE07B1C02AA2F867EAE6E996178CAA4BAD` | **AWAITING_HARDWARE** |
| Memory | `out/mem-probe/mem-probe.nro` | 241,720 B | `1BD755304C3FECF3EBFA09BC802A71BF323CA5B1D33FFF4D430E5B0CB21C4BD2` | **AWAITING_HARDWARE** |

Both launch in **title override** mode. Instructions and pass criteria:
`switch/experiments/nvk-smoke/README.md`, `switch/experiments/mem-probe/README.md`.

## What changed in this session

1. **Option P was acquired and verified.** Tarball `4AB244F9…52AF86` (3,091,612 B) and
   `libvulkan.a` `FF65A74B…737D26` (27,235,516 B) both match the published values. Extracted to
   `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1` (untracked).
2. **A packaging gap was fixed without a new dependency.** The tarball omits `include/vk_video`,
   which its own `vulkan_core.h` includes unconditionally. A version-matched overlay from the pinned
   `nxvk` 25.0.7 tree (`96e6e7b`) is at `…\25.0.7-r1-compat\include`. The two `vulkan_core.h` files
   are line-for-line identical; only line endings differ.
3. **The archive is an ICD, not a loader.** It exports only `vkGetInstanceProcAddr`, the four ICD
   entries and `vk_common_GetDeviceProcAddr`. `vk_dispatch.{h,cpp}` (original, probe-only) resolves
   the entry points a loader would provide; the MIT reference source stays otherwise unchanged.
4. **The V01/V02 NRO links** against the verified archive and produces the capability report.
5. **The memory probe is built and the host reference passes 78/78 checks.** Key measurements: 48 MiB
   arena; o1heap power-of-two rounding yields **23.94 MiB payload for 64 KiB requests** and
   **23.00 MiB for 1 MiB requests**; KSEG1/KSEG2 aliases are outside a 64 MiB backing; the raw
   `MEM_*` accessors have no bounds check.
6. **V03/V04 static fixtures exist.** 62 pinned SPIR-V blobs and 28 declared descriptor sets parsed.
   The fixture reproduces **23** raster storage-class ranges (19 SSBO + 4 storage texel), **21** RSP
   (9 SSBO + 12 uniform texel) and the 8,192-descriptor variable array. V03/V04 hardware is
   **NOT BUILT / NOT TESTED** — gated on V01/V02.
7. **Option A is pinned but blocked.** `mesa-switch` @ `4a04094` is checked out; the host lacks
   MSYS2 clang64/LLVM, meson/ninja/flex/bison, the Rust `aarch64-unknown-linux-gnu` target and the
   Switch zlib/expat/zstd portlibs. Exact request:
   [`m03/t05/option-a-requirements.md`](m03/t05/option-a-requirements.md).
8. **Three ECC reviews ran and their findings were applied.** `code-reviewer` found a hardware-fatal
   `padUpdate(0)` null call in the memory probe; `cpp-reviewer` found a latent null-call path when
   device entry-point loading fails; `architect` found the 66-vs-67 conditional range and the RSP
   descriptor-type mislabel. All are fixed; the probe NRO and V01/V02 NRO were rebuilt and rehashed.

## The one thing to know

**Nothing here is a hardware result.** The NROs prove linkage and build reproducibility only. V01/V02
must run before V03/V04 or any RT64 integration. Option P proves the platform mechanism only; a
second V01 run on the production 26.x candidate is required. **Option A is not disqualified by an
Option P failure, and Option P success does not verify Option A.**

Second trap: **the driver hides the GPU by default.** NVK enumerates only conformant discrete
Turing–Ada parts unless `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1` is set. The jhuz0 archive sets it from
a constructor with `overwrite=0`; a zero-device result is a driver/packaging failure, not a probe bug.

Third trap, inherited: **do not measure RT64 at C++20.** It is a C++17 target; C++20 produces a
`char8_t` family *and* a GCC 16.1.0 internal compiler error in `rt64_dynamic_libraries.cpp`.

Fourth trap, inherited: the global `make` is Embarcadero 37.0; use GNU make by absolute path.
`clang-cl` is the only missing desktop compiler. PowerShell 5.1 truncates native stderr at the first
colon; drive `cmake --build` through `cmd.exe` redirection.

## What is not done

- **V01/V02** — NRO built; **not run**. The next mandatory gate.
- **Memory probe** — NRO built; **not run**. Independent of V01/V02.
- **V03/V04/V05** — static fixtures only; hardware probes not built. Gated on V01/V02.
- **Option A** — blocked on approval; no build attempted.
- **M03 T06–T07** — full stub link, symbol audit, docs, closure.
- **ADR 0003 governance gap** — if accepted, it must explicitly supersede ADR 0002's **backend**
  row (the interface decision can stand); otherwise two accepted ADRs would name different backends.
- **M04** — RDRAM allocation; the 64 MiB hypothesis now has a host reference and a hardware probe,
  but the gameplay pointer trace is still required.
- M11 license request — deferred by decision; do not chase.

## Immediate next action

The owner runs `out/nvk-smoke/nvk-smoke.nro` on the physical Switch in title override mode and
returns the console log, `sdmc:/SmokeTest-trace.log` and `sdmc:/nvk-v01-caps.log`. The primary
session then marks V01/V02 `PASS`/`FAIL`/`INCONCLUSIVE` against §V01/V02 of the probe README.
**Do not** build V03/V04, integrate RT64, freeze the deko3d patch set, or accept ADR 0003 before
that.

## What T05 established (do not re-derive)

- **Option P is a packaging of nxvk 25.0.7**, MIT. It is a probe, not a production dependency.
- **The 23-vs-16 descriptor problem is a deko3d limit.** The declared RT64 layouts are 23 and 21
  storage-class ranges; NVK's per-stage limits are `1<<20`, and the active shaders use far fewer.
- **The deko3d G2 claim is narrowed, not solved.** `sa2-nx/tools/deko3d_glsl.py` exists but its input
  contract is Renut's, not RT64's.
- **The runtime memory recommendation is 64 MiB** (supported hypothesis). o1heap payload is about
  half the arena for power-of-two-sized requests; the pointer trace remains the ceiling test.

## What T04 established (do not re-derive)

- The two plume interfaces are a strict **superset** relation, not divergent forks: +5/−0 virtuals,
  0 removed enums/structs, 0 of 115 shared signatures changed.
- RT64's own interface **cannot compile for `__SWITCH__`** (`RenderWindow` static_assert).
- With the sa2-nx interface, **0** diagnostics name plume across 9 renderer TUs.
- `plume_deko3d` requires `uam_api.h`, not `uam.exe`; uam must be vendored as a static library.
- `RECOMP_FUNC_WEAK` is absent but unnecessary at this pin (suffixed patch symbols).

Full evidence: `docs/m03/t04/interface-spike.md`; corrections: ADR 0002 §Revision record.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1). The OneDrive client is not running on this host (D-12), but
  re-check each session. The proposed Option A 10 GB build tree is a separate location decision.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- Public **source** only (D-14): docs, tooling, stub, GPL-3.0 runtime patches. Never binaries/`.nro`,
  releases, ROM data, ROM-derived files, `SSSV_Recomp` code, or GLideN64.
- The environment holds live API credentials. Never paste environment dumps into transcripts, and
  never record a credential name plus its status in a public document.
