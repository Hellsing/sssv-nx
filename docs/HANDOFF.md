# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `AWAITING_HARDWARE`. T06 was reported 8/8 PASS, but the launch/post-input images and observations are missing, so T06 is not yet VERIFIED.**

Checkpoint: `43ff93d`. Frozen artifact source revision: `d35a8ee` (`d35a8ee2152e`).

## What changed in the last session

1. T06 results were reported by the project owner: all eight cases PASS on build `d35a8ee2152e`.
2. The results were recorded verbatim in the M01 milestone, explicitly marked **user-reported, not verified**.
3. The artifact was re-checked after the test: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256 `DC28E399…F4CD1` — unchanged.
4. No source, artifact, dependency or system change was made; nothing was rebuilt.

## The one thing to know

**T06 is not closed.** The protocol requires a launch-screen and a post-input photo/screenshot; neither was attached, and the observations field was empty. Do not mark T06 verified, do not close M01, and do not start T07 until the images arrive or the owner explicitly waives the attachment requirement.

Do not rebuild or replace the artifact before that decision. If a rebuild ever becomes necessary, re-verify the hash and record the change.

## What is not done

- **T06 verification** — evidence gap only; all eight cases were reported PASS.
- **T07 close-out** — not authorized.
- M02 not started.

## Immediate next action

Supply the two T06 images, or explicitly waive the attachment requirement. Then record the T06 verification and request T07 approval.

## Constraints to carry forward

- **Search discipline:** `bash --login` starts in `/home/laris`; `cd` explicitly, always pass a path operand, never recurse into the profile/AppData, prefer `git grep`, bound output.
- Build tree stays in OneDrive (D-1), accepted risk R8. `RecompiledFuncs/`/`patches.bin` must never reach cloud storage.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
