# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `ACTIVE`. T03 verified 2026-12-10. Next task is T04 (smoke app), not started.**

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, no remote. Toolchain is installed at `C:\devkitPro`.

## What changed in the last session

1. Installed **devkitPro 3.0.3** from the official GitHub release. SHA-256 `038A99DC84F1CA0B52E9E0E074A94A3B0672E6D7BF0988563F0AB0812DCBB38D`; Authenticode valid, signed by David Murphy (devkitpro.org). The installer installed the **Switch** group.
2. Completed the MSYS2 core update: `pacman -Syu` upgraded 100, installed 32, removed 27, 0 pending.
3. Verified the toolchain: **GCC 16.1.0** (`aarch64-none-elf`), binutils **2.46.0**, newlib `4.6.0.20260123`, libnx `4.12.0`, switch-tools `1.13.1`. 173 packages archived in `out/dkp-packages.txt`.
4. **Reverted a global PATH change.** The installer had prepended `C:\devkitPro\msys2\usr\bin`, which shadowed `make`, `link`, `timeout` and others in every new shell. HKLM `Path` was restored byte-for-byte from backup (579 chars, 18 entries, `REG_SZ`); `DEVKITPRO`/`DEVKITARM`/`DEVKITPPC` were kept. Global `make` is Embarcadero again.
5. Amended T03 criteria 1/2/4/6 to the real tool names: absolute GCC path, `elf2nro` (not `nx_create_nro`), `pacman` (no `dkp-pacman` wrapper), `DEVKITPRO` + `base_tools` PATH injection (no `DEVKITA64`).
6. Filled `deps.lock.md` §4 with measured versions; updated `PROGRESS`, `milestones/index`, `env-setup`.

## The one thing to know

**Build inside the devkitPro MSYS shell, never from a plain Windows shell.**

```bash
"C:\devkitPro\msys2\usr\bin\bash.exe" --login
```

Inside it: `make` is GNU 4.4.1, `DEVKITPRO=/opt/devkitpro`, and `devkitA64/base_tools` puts `tools/bin` and `devkitA64/bin` on the build PATH. Outside it, `make` is Embarcadero and no devkitPro tool resolves — by design, after the PATH correction.

Second: `DEVKITPRO` at Windows level is `/opt/devkitpro`, an MSYS path. PowerShell commands must use `C:\devkitPro\...` explicitly.

## What is not done

- **T04 not started** — `switch/smoke/Makefile` + `source/main.c`.
- T05 build evidence, T06 hardware test pending.
- `deps.lock.md` §4 is filled; T07 remains the close-out.
- Repo bootstrap / remote strategy (M00-T03) still undecided; it bites at M02.

## Immediate next action

Start **M01-T04 on approval**: add `switch/smoke/` from the libnx template with the banner, build id, heartbeat, button mask and PLUS-exit. Build with `elf2nro` via the upstream rules; do not begin until approved.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1). Accepted risk R8. The concrete hazard: `RecompiledFuncs/` or `patches.bin` reaching cloud storage is a licensing breach.
- `L:` is a **network backup share**. No build tree or toolchain there.
- No global PATH changes without approval. The installer's prepend was removed deliberately; do not re-add it.
- License request deferred (D-3). Do not chase it. M11 stays blocked.
- No system installs without approval. M01 requested exactly one: devkitPro — done.
- No distribution of any kind: no remote, no push, no release, no upload.
- `DEEPSEEK_API_KEY` is live in the environment. Do not paste environment dumps into transcripts that may be shared or synced.
