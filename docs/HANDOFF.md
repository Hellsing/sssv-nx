# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`** — accepted 2026-12-10. **M02 `BLOCKED` on the US 1.0 ROM.**

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote.

Frozen M01 artifact: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256 `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, built from `d35a8ee` (`d35a8ee2152e`).

## What changed in the last session

1. T07 close-out: `pacman -Q` remains byte-identical to the T03 archive (173 packages, 0 pending); machine and user PATH still match the pre-install backup; global `make` resolves to Embarcadero; frozen NRO hash/size/id unchanged.
2. M01 marked `DONE`; exit criteria complete; a 7-point retrospective recorded in the milestone.
3. State consistency fixed: `AGENTS.md`, `docs/README.md`, `env-setup.md` §1, `MASTER_PLAN.md`, `milestones/index.md`, `PROGRESS.md`.
4. No packages installed, removed or upgraded; no rebuild; no application source change.

## The one thing to know

**M02 cannot start without the ROM.** The entry conditions are: US 1.0 ROM with hash `0x912A068AADB0D0C5`, a repo bootstrap/remote decision (M00-T03), Windows CMake ≥ 3.24 + Ninja, the libdragon MIPS64 toolchain (not devkitPro), N64Recomp `81213c18`, and MSVC Build Tools (already present).

Do not clone, build or install anything for M02 until the ROM is available and the installs are approved.

## Carry forward from M01

- Isolate toolchains; do not mutate the global PATH.
- Verify CWD and actual argv across shell boundaries (`bash --login` starts in `/home/laris`).
- Scope recursive searches; never the profile/`AppData`; prefer `git grep`.
- Distinguish installer behaviour from installed tooling.
- Require reproducible artifact identities.
- Compilation/linking/packaging/execution are separate gates.
- Preserve hardware evidence; record waivers explicitly.

## What is not done

- **M02** — blocked as above.
- M11 license request — deferred by decision; do not chase.

## Immediate next action

Obtain the SSSV US 1.0 ROM and verify its hash `0x912A068AADB0D0C5`. No M02 work starts before that.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1), accepted risk R8. `RecompiledFuncs/`/`patches.bin` must never reach cloud storage.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
