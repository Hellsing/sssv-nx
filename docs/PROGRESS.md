# PROGRESS — current state

**This file is the single mutable pointer.** If it disagrees with any other document, this file wins until corrected.

---

## Now

| Field | Value |
|---|---|
| **Milestone** | `M03` — ARM64 compile (stub entrypoint) |
| **State** | M02 `DONE` (accepted 2026-12-10) · **M03 `ACTIVE`** (T01–T03 done; T04 evidence done) |
| **Last task** | M03-T04 — interface spike measured; ADR 0002 proposed (not accepted) |
| **Blocked by** | M03-D1 interface decision — **owner decision on ADR 0002**; RDRAM reservation (M04); no license reply (M11 only) |

## Next action

> **One action only:** the owner accepts or rejects [ADR 0002](../adr/0002-plume-interface-strategy.md) (M03-D1). If accepted, T05 starts: vendor the sa2-nx plume interface + `plume_deko3d`, audit and vendor uam, add the `select()` patch.

## Open blockers

| Blocker | Affects | Owner | Note |
|---|---|---|---|
| M03-D1 plume interface choice | M03 | user | **Evidence complete** (`docs/m03/t04/interface-spike.md`). sa2-nx is a strict superset of RT64's interface; ADR 0002 proposes Strategy B (4.55 vs 2.60 vs 3.40). Awaiting acceptance |
| RDRAM 4 GiB virtual reservation | M04 | agent | M03 links with a failing `mman` shim; libnx reservation needed before execution |
| License reply | M11 | user | **deferred by decision** — do not chase |

## Decisions on record

| ID | Decision | Date |
|---|---|---|
| D-1 | Build tree **stays in OneDrive** (owner choice). Mitigations recorded as R8 | 2026-12-10 |
| D-2 | Governance files + shader inventory first; no toolchain installs yet | 2026-12-10 |
| D-3 | License request **deferred** until later. Draft stays local, unsigned | 2026-12-10 |
| D-4 | **ADR 0001 accepted.** RT64 `9166076` on `plume`/`plume_deko3d` is the target architecture | 2026-12-10 |
| D-5 | **M01 disk decision:** install M01 dependencies only. 125.74 GB free measured on C:; no cleanup, no relocation. 20 GB free-space guardrail replaces the 30 GB target | 2026-12-10 |
| D-6 | **M01 toolchain:** devkitPro 3.0.3 installer + `pacman` inside `C:\devkitPro\msys2`. Installer's machine-PATH prepend removed (global `make`/`link` shadowing); PATH restored from backup. T03 criteria amended to `elf2nro`, `pacman`, absolute GCC path | 2026-12-10 |
| D-7 | **Smoke build convention:** artifacts under `out/smoke`; identity = 12-char HEAD + `-dirty`; `SOURCE_DATE_EPOCH` fixes the UTC stamp; `Makefile`/`*.mk` pinned to LF | 2026-12-10 |
| D-8 | **M01 closed.** T06 accepted with an explicit image/observation waiver; frozen NRO `dc28e399…4cd1` retained as the hardware-tested artifact | 2026-12-10 |
| D-9 | **Upstream bootstrap = sibling pinned checkout** at `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream`; supersedes M00-T03. Governance repo keeps no remote; sibling push URL set to `no_push` | 2026-12-10 |
| D-10 | **ROM verified local-only:** `rom/SpaceStation Silicon Valley (USA).z64`, XXH3-64 `912a068aadb0d0c5`. File ignored by extension; `rom/` folder tracked by a README | 2026-12-10 |
| D-11 | **Dependency package approved:** clang-cl (VS 18 component), libdragon MIPS64 prebuilt, xxhsum 0.8.4 | 2026-12-10 |
| D-12 | **R8 re-scoped:** OneDrive client is not running (0 processes, 0 services) and the owner states it never will be. Re-verify each session; procedural, not enforced | 2026-12-10 |
| D-13 | **M02 accepted `DONE`** with two waivers: second-machine check `NOT PERFORMED` (carried to M10); clean exit not honoured (frontend limitation) | 2026-12-10 |
| D-14 | **Repo stays public:** `origin` = `https://github.com/Hellsing/sssv-nx.git` (public, `origin/main = 42e8913`). Scope: source only — original docs, tooling, Switch stub, GPL-3.0 runtime patches. Binaries/`.nro`, releases, ROM-derived files, `SSSV_Recomp` code and GLideN64 stay prohibited. Commits are authored as `Hellsing <info@hellsing.dev>`; repo-local git identity pinned to match | 2026-12-10 |

## Session log

| Date | Milestone | What changed |
|---|---|---|
| 2026-12-10 | M00 | 8-document M0 set committed (`c5ae2f2`); pins independently re-verified; shader pipeline characterised |
| 2026-12-10 | M01 | M01 opened; blind resume test PASS; disk measured; dependency inventory recorded; doc corrections C1–C7 |
| 2026-12-10 | M01 | T03 verified: devkitPro 3.0.3 + `switch-dev` (GCC 16.1.0, libnx 4.12.0, 173 packages); installer PATH prepend reverted; criteria amended |
| 2026-12-10 | M01 | T04 verified: smoke app builds AArch64 ELF + NRO, 0 warnings; reviews applied; `.gitattributes` pins Makefile to LF |
| 2026-12-10 | M01 | Incident: unbounded grep (lost path operand + login-shell CWD) scanned the profile; process tree killed; AGENTS.md search-scope rule added |
| 2026-12-10 | M01 | T05 verified: two clean builds byte-identical; NRO header/segments/assets validated; artifact frozen for T06 |
| 2026-12-10 | M01 | T06 verified: 8/8 PASS on `d35a8ee2152e`; image/observation requirement waived by owner; M01 open for T07 |
| 2026-12-10 | M01 | M01 closed: T07 re-verified packages, PATH and frozen artifact; retrospective recorded; M02 blocked on ROM |
| 2026-12-10 | M02 | Opened: ROM `912a068aadb0d0c5`; upstream `a4dbfe4` + submodules; N64Recomp built; `patches.elf` 158,032 B; 1812 functions; RSP identical |
| 2026-12-10 | M02 | Desktop build `SSSVRecompiled.exe` 18,162,176 B; title screen reached; codegen/patch regeneration byte-identical; docs corrected |
| 2026-12-10 | M02 | **M02 accepted `DONE`** with two waivers; state pointer moved to M03 |
| 2026-12-10 | M03 | Opened; T01 link graph recorded; plume interface divergence and `RECOMP_FUNC_WEAK` absence confirmed |
| 2026-12-10 | M03 | T02 verified: `switch/` CMake root builds an AArch64 ELF + valid NRO (`sssvnx-stub.nro`, 208,952 B) |
| 2026-12-10 | M03 | T03 verified: `libsssvnx_ultramodern.a` + `libsssvnx_librecomp.a`; runtime patch recorded; mods/LiveRecomp excluded |
| 2026-12-10 | M03 | T04 spike measured: interfaces are a strict superset relation (+5/−0 virtuals, 0 signature changes); RT64's own interface cannot compile for `__SWITCH__`; sa2-nx interface yields **0** interface diagnostics across 9 RT64 TUs; deko3d fails RT64's interface with 18 missing entities |
| 2026-12-10 | M03 | T04 also found: `plume_deko3d` needs uam as a **library** (`uam_api.h` absent from devkitPro) and RT64 needs a `select()` patch in `rt64_hlsl.h`. ECC subagent delegation **blocked** by `experimental.subagent_depth = 1` |
| 2026-12-10 | gov | **D-14:** public repo kept with a bounded source-only scope. T04 commit re-authored from `SSSV agent <agent@local>` to `Hellsing <info@hellsing.dev>` (now `16d3cd6`); repo-local git identity pinned. Licensing §4, AGENTS.md, HANDOFF, RISKS updated to match |

---

## How to update this file

- Overwrite `Now` and `Next action` every session. Do not append history here.
- Keep exactly **one** next action. If there are two, the second belongs in the milestone file.
- Move finished work into the milestone file, not into this list.
- Append one row to the session log per session that changes tree state.
