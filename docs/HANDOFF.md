# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `ACTIVE`. T03 and T04 verified 2026-12-10. Next task is T05 (build/artifact evidence), not started.**

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote. Toolchain at `C:\devkitPro`.

## What changed in the last session

1. Added `switch/smoke/Makefile` and `switch/smoke/source/main.c` from the installed libnx template (`switch-examples 20260201-1`), with three documented deltas: artifact placement under `out/smoke`, app metadata, and a traceable build id.
2. Built successfully with devkitA64 GCC 16.1.0: AArch64 ELF (PIE, static), `.nro` with `NRO0` header, `.nacp`, `.map` — **0 warnings**.
3. Fixed review findings: final frame presented before PLUS exit, production-root header added, root-anchored paths, invocation guards, fail-closed identity, quoted paths, clean covers all output forms.
4. Pinned `Makefile`, `*.mk` and `.gitattributes` itself to LF in `.gitattributes` (otherwise `core.autocrlf=true` checks them out CRLF).
5. cpp-reviewer: no CRITICAL/HIGH/MEDIUM, 4 LOW. code-reviewer: APPROVE, no CRITICAL/HIGH, 3 MEDIUM (all fixed).
6. Incident: an unbounded `grep -rn` lost its path operand and ran from the login shell's home directory, scanning `.local`/`AppData`. The process tree was terminated; `AGENTS.md` now carries search and working-directory rules. Read-only, no files changed.

## The one thing to know

**Build with `make -C switch/smoke`, never `make -f` from the repo root** — the Makefile refuses that now, because sources are CWD-relative.

```bash
"C:\devkitPro\msys2\usr\bin\bash.exe" --login
make -C switch/smoke clean
SOURCE_DATE_EPOCH=1796900400 make -C switch/smoke -j4
```

`SOURCE_DATE_EPOCH` fixes the UTC stamp. Without it, the stamp is build time and the artifact is not reproducible. The T04 artifact was built before its commit, so it legitimately says `d51a5aeb7c0b-dirty`; T05 must rebuild from the committed tree and record the clean id.

## What is not done

- **T05 not started** — clean-rebuild evidence, ELF/NRO hashes, artifact verification.
- T06 hardware test pending. No physical Switch run has been claimed.
- T07 close-out pending.
- Repo bootstrap / remote strategy (M00-T03) still undecided; it bites at M02.

## Immediate next action

Start **M01-T05 on approval**: clean rebuild from the committed tree with `SOURCE_DATE_EPOCH=1796900400`, record both builds, hashes, `readelf`, `.nro` header bytes, and state explicitly that a valid `.nro` is not evidence of execution. Do not begin without approval.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1), accepted risk R8. `RecompiledFuncs/`/`patches.bin` must never reach cloud storage.
- `L:` is a network backup share. No build tree or toolchain there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- No system installs or upgrades without approval.
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
