# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `ACTIVE`. T06 is VERIFIED (8/8 PASS). T07 close-out awaits approval.**

Frozen artifact source revision: `d35a8ee` (`d35a8ee2152e`). Repository checkpoint: the HEAD commit that contains this file.

## What changed in the last session

1. The project owner reported all eight T06 cases PASS on build `d35a8ee2152e`.
2. The owner explicitly **waived** the launch/post-input image requirement. The waiver is recorded in the M01 milestone; the eight results are accepted as T06 evidence.
3. The artifact was re-checked after the test: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256 `DC28E399…F4CD1` — unchanged, not rebuilt.
4. T06 marked VERIFIED. M01 moved from `AWAITING_HARDWARE` to `ACTIVE` solely for T07 close-out.

## The one thing to know

**M01 is not DONE.** T07 (close-out) is not authorized and has not been started. It will update `deps.lock`/state docs and move M01 to `DONE` only with approval.

Do not rebuild or replace the frozen artifact before T07 decides what to archive.

## What is not done

- **T07 close-out** — awaiting approval.
- M02 not started.
- Repo bootstrap / remote strategy (M00-T03) still open; it bites at M02.

## Immediate next action

Start **M01-T07 on approval**: confirm `deps.lock.md` §4 against `pacman -Q`, record install size, update `PROGRESS`/`HANDOFF`, and move M01 to `DONE` on acceptance. Do not begin without approval.

## Constraints to carry forward

- **Search discipline:** `bash --login` starts in `/home/laris`; `cd` explicitly, always pass a path operand, never recurse into the profile/AppData, prefer `git grep`, bound output.
- Build tree stays in OneDrive (D-1), accepted risk R8. `RecompiledFuncs/`/`patches.bin` must never reach cloud storage.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
