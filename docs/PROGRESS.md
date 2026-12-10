# PROGRESS — current state

**This file is the single mutable pointer.** If it disagrees with any other document, this file wins until corrected.

---

## Now

| Field | Value |
|---|---|
| **Milestone** | `M01` — Toolchain smoke test |
| **State** | M00 `DONE` · M01 `AWAITING_HARDWARE` (T05 verified; T06 user-reported 8/8 PASS, evidence pending) |
| **Last task** | M01-T06 — hardware results reported PASS; launch/post-input images not supplied |
| **Blocked by** | T06 evidence attachments or explicit waiver |

## Next action

> **One action only:** supply the T06 launch-screen and post-input images, or explicitly waive the attachment requirement. T07 is not authorized until T06 is verified.

## Open blockers

| Blocker | Affects | Owner | Note |
|---|---|---|---|
| SSSV US 1.0 ROM not available | M02 | user | hash `0x912A068AADB0D0C5` |
| T06 attachments or waiver missing | M01 | user | eight PASS reported; images pending |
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

## Session log

| Date | Milestone | What changed |
|---|---|---|
| 2026-12-10 | M00 | 8-document M0 set committed (`c5ae2f2`); pins independently re-verified; shader pipeline characterised |
| 2026-12-10 | M01 | M01 opened; blind resume test PASS; disk measured; dependency inventory recorded; doc corrections C1–C7 |
| 2026-12-10 | M01 | T03 verified: devkitPro 3.0.3 + `switch-dev` (GCC 16.1.0, libnx 4.12.0, 173 packages); installer PATH prepend reverted; criteria amended |
| 2026-12-10 | M01 | T04 verified: smoke app builds AArch64 ELF + NRO, 0 warnings; reviews applied; `.gitattributes` pins Makefile to LF |
| 2026-12-10 | M01 | Incident: unbounded grep (lost path operand + login-shell CWD) scanned the profile; process tree killed; AGENTS.md search-scope rule added |
| 2026-12-10 | M01 | T05 verified: two clean builds byte-identical; NRO header/segments/assets validated; artifact frozen for T06 |
| 2026-12-10 | M01 | T06 hardware report: 8/8 PASS on `d35a8ee2152e`; recorded, but launch/post-input images and observations are outstanding |

---

## How to update this file

- Overwrite `Now` and `Next action` every session. Do not append history here.
- Keep exactly **one** next action. If there are two, the second belongs in the milestone file.
- Move finished work into the milestone file, not into this list.
- Append one row to the session log per session that changes tree state.
