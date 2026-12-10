# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 opened and `ACTIVE` (2026-12-10). Blocked at T03 on install approval.** Pre-code: no port code, no toolchain, no ROM.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote.

## What changed in the last session

1. Wrote `docs/milestones/M01-toolchain-smoke.md` — the full task breakdown T01–T07.
2. Ran the **formal blind resume test** deferred from M00: `PASS` from `AGENTS.md` + `PROGRESS.md` + `HANDOFF.md` alone. One stale fact (disk size) found, not a state-layer defect.
3. **Measured the disk:** 125.74 GB free on C: (recorded command + timestamp). The "≈26 GB vs 30 GB target" was stale. Decision D-5: install M01 dependencies only; 20 GB guardrail replaces the 30 GB target.
4. Recorded the minimal dependency inventory (devkitPro installer `3.0.3` → `C:\devkitPro` → `switch-dev` + `switch-tools`). Nothing installed.
5. Applied doc corrections C1–C7 across `PROGRESS`, `milestones/index`, `RISKS` (R7 downgraded), `MASTER_PLAN`, `env-setup`, `renderer/shader-variants`, `deps.lock`.

## The one thing to know

**`make` on this machine is not GNU make.** It resolves to `C:\Program Files (x86)\Embarcadero\Studio\37.0\bin\make.exe`. Every M01 build must run inside the devkitPro MSYS shell and assert GNU Make **before** building, or the failure will look like a broken Makefile.

Second: the devkitPro Windows route is the **graphical installer only** — it bundles its own customised MSYS2. `winget` has no devkitPro package (measured). Do not invent a substitute; if the 2018-era installer fails on Windows 11 26300, stop and request approval for the MSYS2 + dkp-repo fallback.

## What is not done

- **T03 install not started** — needs the user's approval (UAC, `DEVKITPRO`/`DEVKITA64`, PATH entry).
- T04 smoke app, T05 build evidence, T06 hardware test all pending.
- `deps.lock.md` §4 still carries "version unrecorded" for the Switch toolchain until T07.
- Repo bootstrap / remote strategy (M00-T03) still undecided; it becomes a real problem at M02.

## Immediate next action

Approve and execute **M01-T03**: install devkitPro to `C:\devkitPro` per `milestones/M01-toolchain-smoke.md` §T03, then run its seven verification checks. Stop at `AWAITING_HARDWARE` after T05.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1). Accepted risk R8. The concrete hazard: `RecompiledFuncs/` or `patches.bin` reaching cloud storage is a licensing breach.
- `L:` is a **network backup share**, not storage. No build tree, no toolchain, no artifact backup target assumptions beyond what it is.
- License request deferred (D-3). Do not chase it. M11 stays blocked.
- No system installs without approval. M01 requests exactly one: devkitPro.
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
