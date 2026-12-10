# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`** — accepted 2026-12-10 with two waivers. **M01 `DONE`**. **M03 `ACTIVE`** — T01–T03 done; **T04 evidence complete, awaiting the owner's decision on ADR 0002**.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, `origin` = `https://github.com/Hellsing/sssv-nx.git` (**public**, D-14).

Frozen M01 artifact: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256 `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, built from `d35a8ee` (`d35a8ee2152e`).

Upstream checkout (disposable, never pushed): `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream` @ `a4dbfe4`.
N64Recomp clone: `C:\tools\sssv-m02\n64recomp` @ `81213c18`.
Tool assets: `C:\tools\sssv-m02\` (`xxhsum`, `n64-toolchain`, `logs`).

## What changed in the last session

1. **ROM gate passed.** `rom/SpaceStation Silicon Valley (USA).z64`, 8,388,608 bytes, z64 `80 37 12 40`, XXH3-64 `912a068aadb0d0c5` via `xxhsum -H3`. The file is ignored by `*.z64`; the `rom/` folder is tracked by a README.
2. **M02 opened** with a task graph (`docs/milestones/M02-desktop-baseline.md`); state table and `PROGRESS.md` updated.
3. **D-9:** sibling pinned checkout supersedes M00-T03. The governance repo now has a public `origin` (D-14, 2026-12-10) with a bounded source-only scope; the sibling's push URL stays `no_push`.
4. **D-11:** clang-cl 22.1.3 installed via VS 18; libdragon MIPS64 prebuilt and xxhsum 0.8.4 verified by SHA-256.
5. **T01–T07 done:** upstream `a4dbfe4` with matching submodules; N64Recomp/RSPRecomp built; `patches.elf` 158,032 B (ELF32 BE MIPS); 1812 functions generated; regenerated RSP is identical.
6. **T08–T12 done:** `SSSVRecompiled.exe` 18,162,176 B (SHA-256 `a81c010c…c1daa3`), 95 warnings; runtime accepted the ROM and reached the title screen; codegen and patch regeneration are byte-identical across runs.
7. **D-12:** OneDrive client is not running (0 processes, 0 services); R8 is procedural only on this host.

Two local third-party SDL header patches (clang 22) are recorded in `docs/m02/`. No SSSV source edits.

7. **M02 accepted `DONE`** (D-13). Waivers: second-machine check `NOT PERFORMED` (carried to M10); clean exit not honoured (frontend limitation).
8. **M03 opened**, T01 done: link graph in `docs/m03/link-graph.md`. RT64 and `plume_deko3d` use **different plume interfaces**; `RECOMP_FUNC_WEAK` is absent; `LiveRecomp` pulls in sljit.
9. **T02 done:** `switch/CMakeLists.txt` + `switch/toolchain.cmake` build `out/m03/build/sssvnx-stub.nro` (208,952 B) — AArch64 ELF, `NRO0` header.
10. **T03 done:** `libsssvnx_ultramodern.a` + `libsssvnx_librecomp.a` built for aarch64. Mods/LiveRecomp excluded; `RECOMP_FUNC_WEAK` documented as unnecessary at this pin; runtime patch in `docs/m03/patches/`. RDRAM's 4 GiB reservation is an M04 blocker.

## The one thing to know

`clang-cl` is **the only missing compiler**. CMake `4.3.1-msvc1` and Ninja `1.13.2` are already present inside VS 18 BuildTools but are **not on PATH**. Build with absolute paths or a Developer PowerShell.

Second trap: the global `make` is Embarcadero 37.0. `PatchesBin` must use GNU make through a one-line wrapper — never prepend all of `C:\devkitPro\msys2\usr\bin`, because it shadows MSVC `link.exe`.

Third trap: N64Recomp does **not** normalize ROM byte order. Codegen must receive the verified big-endian `.z64`; `.v64`/`.n64` renamed to `.z64` will produce garbage code.

## Carry forward from M01

- Isolate toolchains; do not mutate the global PATH.
- Verify CWD and actual argv across shell boundaries (`bash --login` starts in `/home/laris`).
- Scope recursive searches; never the profile/`AppData`; prefer `git grep`.
- Distinguish installer behaviour from installed tooling.
- Require reproducible artifact identities.
- Compilation/linking/packaging/execution are separate gates.
- Preserve hardware evidence; record waivers explicitly.

## What is not done

- **M03 T04** — evidence done; **owner decision pending** on ADR 0002.
- **M03 T05–T07** — deko3d + uam vendoring, link, symbol audit.
- **M04 blocker** — RDRAM's 4 GiB virtual reservation (libnx).
- M11 license request — deferred by decision; do not chase.

## Immediate next action

The owner accepts or rejects **ADR 0002** (`docs/adr/0002-plume-interface-strategy.md`,
status **Proposed**). It recommends compiling RT64 `9166076` unchanged against the sa2-nx
plume interface via include-path precedence. If accepted, T05 begins: vendor the three
interface headers + the four `plume_deko3d` files, audit and vendor uam, add the `select()`
patch.

## What T04 established (do not re-derive)

- The two plume interfaces are **not divergent forks**. The sa2-nx copy is a strict
  **superset**: virtuals 123→128 (+5/−0), enums 263→273 (0 removed), structs 80→81,
  **0 of 115 shared signatures changed**. All five added virtuals have default bodies.
- RT64's own interface **cannot compile for `__SWITCH__`** — it ends in
  `static_assert(false, "RenderWindow was not defined for this platform.")`. Strategy A as
  originally worded ("keep the RT64 pin untouched") is therefore unattainable.
- With the sa2-nx interface, **0** diagnostics name plume across 9 RT64 renderer TUs.
  With RT64's interface the same TUs fail only on the `RenderWindow` cascade.
- `plume_deko3d` vs RT64's interface: 18 distinct missing entities. vs sa2-nx: exit 0.
- **T05 scope grew twice:** (1) `plume_deko3d` uses `uam_api.h`, not `uam.exe` — uam must
  be vendored and built as a static library, and it is **not reentrant**; (2) RT64 needs a
  one-line `select()`/hlslpp fix in `src/shared/rt64_hlsl.h:271` (newlib collision,
  interface-independent).

Full evidence: `docs/m03/t04/interface-spike.md`.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1). The OneDrive client is not running on this host (D-12), but re-check each session.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- Public **source** only (D-14): docs, tooling, stub, GPL-3.0 runtime patches. Never binaries/`.nro`, releases, ROM data, ROM-derived files, `SSSV_Recomp` code, or GLideN64. See `docs/licensing/position.md` §4.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
