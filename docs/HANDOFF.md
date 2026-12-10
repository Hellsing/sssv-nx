# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `AWAITING_HARDWARE`. T03–T05 verified 2026-12-10. T06 (physical Switch test) awaits authorization.**

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote. Build revision: **`d35a8ee`**.

## What changed in the last session

1. **Incident and fix:** an unbounded `grep -rn` lost its path operand and ran from the MSYS login shell's home, scanning `.local`/`AppData`. The process tree (22024/23008/23080) was terminated; no files were changed. `AGENTS.md` now has a "Search and working-directory discipline" section: verify CWD, always pass a path, never recurse into the profile, prefer `git grep`, bound output.
2. **T05:** two independent clean builds from `d35a8ee` with `SOURCE_DATE_EPOCH=1796900400` produced **byte-identical** ELF, NRO, NACP and MAP. Embedded id `d35a8ee2152e` (clean), timestamp `2026-12-10T11:00:00Z`.
3. **Artifact validation:** ELF64 / AArch64 / PIE, no `NEEDED`; NRO header, three segments, `bss`, `ASET` asset header, icon and NACP ranges all validated against `nro.h`.
4. T06 checksum cell filled; M01 moved to `AWAITING_HARDWARE`.

## The one thing to know

**Do not rebuild before T06.** The frozen artifact is:

- `out/smoke/sssvnx-smoke.nro`
- SHA-256 `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`
- 215,237 bytes; id `d35a8ee2152e` / `2026-12-10T11:00:00Z`

Copy exactly this file to `sdmc:/switch/sssvnx-smoke.nro`. If it must be rebuilt, use `make -C switch/smoke` with `SOURCE_DATE_EPOCH=1796900400` from commit `d35a8ee` and verify the hash first.

## What is not done

- **T06 not run** — eight hardware cases in `docs/milestones/M01-toolchain-smoke.md`. No physical execution has been claimed.
- T07 close-out pending.
- M02 not started; ROM and repo-bootstrap/remote decisions still open.

## Immediate next action

Run **M01-T06 on authorization**: launch via hbmenu, record launch/init/identification/input/loop/exit/relaunch/stability with screenshots. Use a Joy-Con or Pro Controller (NpadStandard only). On a black screen, `consoleInit` failed — record FAIL and stop.

## Constraints to carry forward

- **Search discipline:** `bash --login` starts in `/home/laris`; `cd` explicitly, pass paths, never recurse into the profile/AppData.
- Build tree stays in OneDrive (D-1), accepted risk R8. `RecompiledFuncs/`/`patches.bin` must never reach cloud storage.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
