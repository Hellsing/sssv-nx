# PROGRESS — current state

**This file is the single mutable pointer.** If it disagrees with any other document, this file wins until corrected.

---

## Now

| Field | Value |
|---|---|
| **Milestone** | `M00` — Bootstrap & governance |
| **State** | `ACTIVE` |
| **Last task** | M00-T01 (state files) · M00-T04 (shader inventory) |
| **Blocked by** | nothing |

## Next action

> **One action only:** write `docs/milestones/M00-bootstrap.md` closing out T02 (pin-verification record) and T04 (shader inventory result), then present M00 for acceptance.

## Open blockers

| Blocker | Affects | Owner | Note |
|---|---|---|---|
| SSSV US 1.0 ROM not available | M02 | user | hash `0x912A068AADB0D0C5` |
| Toolchain not installed (no cmake, ninja, devkitPro, MIPS64) | M01 | user | needs install approval |
| Disk free ≈26 GB, target ≥30 GB | M01 | user | devkitPro + MSYS2 + 2 build trees |
| No physical Switch | M04+ | user | |
| License reply | M11 | user | **deferred by decision** — do not chase |

## Decisions on record

| ID | Decision | Date |
|---|---|---|
| D-1 | Build tree **stays in OneDrive** (owner choice). Mitigations recorded as R8 | 2026-12-10 |
| D-2 | Governance files + shader inventory first; no toolchain installs yet | 2026-12-10 |
| D-3 | License request **deferred** until later. Draft stays local, unsigned | 2026-12-10 |

## Session log

| Date | Milestone | What changed |
|---|---|---|
| 2026-12-10 | M00 | 8-document M0 set committed (`c5ae2f2`); pins independently re-verified; shader pipeline characterised |

---

## How to update this file

- Overwrite `Now` and `Next action` every session. Do not append history here.
- Keep exactly **one** next action. If there are two, the second belongs in the milestone file.
- Move finished work into the milestone file, not into this list.
- Append one row to the session log per session that changes tree state.
