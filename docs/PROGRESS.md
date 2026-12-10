# PROGRESS — current state

**This file is the single mutable pointer.** If it disagrees with any other document, this file wins until corrected.

---

## Now

| Field | Value |
|---|---|
| **Milestone** | `M03` — ARM64 compile (stub entrypoint) |
| **State** | M01 `DONE` · **M02 `DONE`** (accepted 2026-12-10, two waivers) · M03 `PENDING` |
| **Last task** | M02 accepted DONE: desktop baseline reproduced, title screen reached, reproducible codegen |
| **Blocked by** | M03 transition needs owner acceptance; no license reply (M11 only) |

## Next action

> **One action only:** owner accepts opening M03; then write `docs/milestones/M03-arm64-stub.md` and start T01 (aarch64 link graph: `ultramodern` + `rt64` + `plume_deko3d` + `deko3d`, stub entrypoint).

## Open blockers

| Blocker | Affects | Owner | Note |
|---|---|---|---|
| M03 transition | M03 | user | needs a milestone file + owner acceptance |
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

---

## How to update this file

- Overwrite `Now` and `Next action` every session. Do not append history here.
- Keep exactly **one** next action. If there are two, the second belongs in the milestone file.
- Move finished work into the milestone file, not into this list.
- Append one row to the session log per session that changes tree state.
