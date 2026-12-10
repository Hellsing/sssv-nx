# PROGRESS — current state

**This file is the single mutable pointer.** If it disagrees with any other document, this file wins until corrected.

---

## Now

| Field | Value |
|---|---|
| **Milestone** | `M01` — Toolchain smoke test |
| **State** | M00 `DONE` (accepted 2026-12-10) · M01 `ACTIVE` |
| **Last task** | M01-T01/T02 — disk measured (125.74 GB free), inventory recorded |
| **Blocked by** | install approval (devkitPro) |

## Next action

> **One action only:** approve and execute M01-T03 — install devkitPro to `C:\devkitPro` per `milestones/M01-toolchain-smoke.md` §T03, then run its seven verification checks.

## Open blockers

| Blocker | Affects | Owner | Note |
|---|---|---|---|
| SSSV US 1.0 ROM not available | M02 | user | hash `0x912A068AADB0D0C5` |
| devkitPro toolchain not installed (no AArch64 cross-compiler) | M01 | user | needs install approval |
| No physical Switch | M04+ | user | |
| License reply | M11 | user | **deferred by decision** — do not chase |

## Decisions on record

| ID | Decision | Date |
|---|---|---|
| D-1 | Build tree **stays in OneDrive** (owner choice). Mitigations recorded as R8 | 2026-12-10 |
| D-2 | Governance files + shader inventory first; no toolchain installs yet | 2026-12-10 |
| D-3 | License request **deferred** until later. Draft stays local, unsigned | 2026-12-10 |
| D-4 | **ADR 0001 accepted.** RT64 `9166076` on `plume`/`plume_deko3d` is the target architecture | 2026-12-10 |
| D-5 | **M01 disk decision:** install M01 dependencies only. 125.74 GB free measured on C:; no cleanup, no relocation. 20 GB free-space guardrail replaces the 30 GB target | 2026-12-10 |

## Session log

| Date | Milestone | What changed |
|---|---|---|
| 2026-12-10 | M00 | 8-document M0 set committed (`c5ae2f2`); pins independently re-verified; shader pipeline characterised |
| 2026-12-10 | M01 | M01 opened; blind resume test PASS; disk measured; dependency inventory recorded; doc corrections C1–C7 |

---

## How to update this file

- Overwrite `Now` and `Next action` every session. Do not append history here.
- Keep exactly **one** next action. If there are two, the second belongs in the milestone file.
- Move finished work into the milestone file, not into this list.
- Append one row to the session log per session that changes tree state.
