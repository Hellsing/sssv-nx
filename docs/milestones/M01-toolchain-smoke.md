# M01 — Switch toolchain and minimal NRO bring-up

- **State:** `ACTIVE` — opened 2026-12-10
- **Gate type:** toolchain + artifact + **human hardware test**
- **Owner:** agent for T01–T05, T07; hardware test executed by the user at T06

---

## Why this milestone exists

M00 proved the architecture on paper. Nothing has ever compiled for AArch64, and no artifact has ever run on a Switch. M01 is the cheapest possible test of the whole premise: can this machine produce a real Switch binary, and does that binary run on real hardware?

M01 touches **no game code, no ROM, no N64ModernRuntime, no RT64, no deko3d**. It links `libnx` only.

Second purpose: discharge M00's deferred formal blind resume test (below).

---

## Blind resume test — performed at opening, result `PASS`

Run before opening any document other than `AGENTS.md`, `docs/PROGRESS.md`, `docs/HANDOFF.md`.

| Question | Reconstructed from the three files | Matches repo |
|---|---|---|
| Project objective | Native Switch `.nro` from statically recompiled ARM64 *Silicon Valley* code, reusing `SSSV_Recomp` output | ✅ |
| Milestone status | M00 `DONE` (2026-12-10), M01 opening, pre-code | ✅ |
| Accepted architecture | ADR 0001: RT64 `9166076` on `plume`/`plume_deko3d`, separate `switch/CMakeLists.txt` | ✅ |
| Governance rules | ROM never committed; nothing distributed; no GLideN64; evidence rule; approval gates | ✅ |
| Known blockers | ROM absent, toolchain absent, no Switch, license deferred | ✅ |
| Next action | Write this file with the disk decision as T01 | ✅ |
| Docs still needed | `milestones/index.md`, `MASTER_PLAN.md`, `deps.lock.md`, `RISKS.md`, `env-setup.md` | ✅ |

**One stale fact found:** the recorded "disk ≈26 GB vs 30 GB target" is wrong; measured 125.74 GB free on C: (see T01). That is document staleness, not a state-layer defect — hence the corrections applied at opening.

---

## Starting state — measured 2026-12-10T12:32+01:00

At `HEAD = 2a93a839d198`, working tree clean, no remote.

| Item | Value | How |
|---|---|---|
| Free space, C: | 125.74 GB of 475.52 GB | `Get-Volume -DriveLetter C` |
| Other volumes | one 1.15 GB EFI/recovery volume; `L:` is a **network share** (`\\192.168.178.34\LarissaBackup`, DriveType 4) | `Get-CimInstance Win32_LogicalDisk` |
| `C:\devkitPro` | absent | `Test-Path C:\devkitPro` → `False` |
| `C:\msys64` | absent | `Test-Path C:\msys64` → `False` |
| CMake / Ninja | absent | `Get-Command cmake,ninja` → 0 results |
| devkitPro via winget | **no package exists** | `winget search devkitpro` → no package found |
| `make` on PATH | **wrong**: `C:\Program Files (x86)\Embarcadero\Studio\37.0\bin\make.exe` | `Get-Command make` |
| devkitPro installer | `v3.0.3`, published 2018-06-03, `196304` bytes | GitHub releases API |
| Git | `2.56.1.windows.2` | `git --version` |
| Python | `3.15.3` (`C:\Python315`) — not needed for M01 | `python --version` |

`L:` cannot host a toolchain or build tree: network latency, no stable path, and it is the machine's backup target.

---

## Tasks

### T01 — Disk-space assessment and decision ✅

**Measured (2026-12-10T12:32+01:00):**

```powershell
Get-Volume -DriveLetter C | Select-Object DriveLetter,@{n='FreeGB';e={[math]::Round($_.SizeRemaining/1GB,2)}},@{n='TotalGB';e={[math]::Round($_.Size/1GB,2)}}
```

```text
DriveLetter FreeGB TotalGB
          C 125,74  475,52
```

(working tree: 19 files, 0.10 MB; 94 files / 0.21 MB including `.git`)

**Decision: option C — install only the M01 dependencies. No cleanup, no cache clearing, no relocation, no deletion.**

- Install root: `C:\devkitPro` (short local path).
- Build output: `out/smoke/` inside the repo, already covered by `/out/` in `.gitignore`.
- **Guardrail:** keep ≥ 20 GB free on C: before any future install. This replaces the retired "30 GB target".
- Estimates that are **not** measurements: devkitPro + `switch-dev` 2–5 GB (replaced by the T03 measurement before the install is approved); M02 tree 5–15 GB; M03 tree 1–3 GB. Measured at their own milestones.

**Acceptance:** met — value recorded with command and timestamp; every volume classified; estimates labelled; decision recorded; no storage change.

---

### T02 — Minimal dependency inventory ✅ (recorded, nothing installed)

| # | Item | Source | Command | Verify | Admin | Rollback |
|---|---|---|---|---|---|---|
| D1 | devkitPro Updater `3.0.3` | `github.com/devkitPro/installer/releases/latest` | run installer, root `C:\devkitPro` | `Test-Path C:\devkitPro\dkp-pacman` | **UAC** | uninstaller, or remove dir + `DEVKITPRO`/`DEVKITA64` + PATH entry |
| D2 | `switch-dev` | `pkg.devkitpro.org` | `dkp-pacman -S --needed switch-dev switch-tools` | `aarch64-none-elf-gcc --version` | no | `dkp-pacman -Rns` |
| D3 | `switch-tools` | same | same | `nx_create_nro --help`, `nxlink --help` | no | as D2 |
| D4 | GNU make | bundled in devkitPro MSYS2 | — | `make --version` inside devkitPro MSYS | no | n/a |

- D1 sets `DEVKITPRO`, `DEVKITA64` and a PATH entry — the only system-wide change M01 needs.
- `switch-tools` membership inside `switch-dev` is unconfirmed; `--needed` makes the explicit install idempotent either way. Confirm with `dkp-pacman -Sg switch-dev`.
- **Deferred, with the milestone that needs them:** CMake ≥ 3.24 + Ninja + `switch-deko3d` (M03); libdragon MIPS64, N64Recomp, RSPRecomp (M02); MSVC/SDL2/DXC/SPIRV-Cross/`uam` (M02/M05). A second MSYS2 is **not** installed: D1 already provides one.

---

### T03 — Toolchain installation and verification ⏳ *blocked on approval*

**Route:** the official Windows installer. Verified from the devkitPro wiki: on Windows, the graphical installer is the supported path and it bundles a customised MSYS2 already configured with devkitPro pacman. `winget` has no devkitPro package (measured). No substitute is invented.

```powershell
# T03.1 pre-install record
(Get-Date).ToString('o')
Get-Volume -DriveLetter C | Select-Object DriveLetter,@{n='FreeGB';e={[math]::Round($_.SizeRemaining/1GB,2)}}
```

```text
# T03.2 installer (user approval + UAC)
https://github.com/devkitPro/installer/releases/latest
asset: devkitProUpdater-3.0.3.exe (196304 bytes)
root: C:\devkitPro      select: devkitA64 / Switch development
```

```bash
# T03.3 inside "devkitPro > MSYS"
dkp-pacman -Syu
dkp-pacman -Sg switch-dev                        # record members
dkp-pacman -Si $(dkp-pacman -Sg switch-dev | awk '{print $2}') \
  | grep -E '^(Package|Download Size|Installed Size)'   # measured size BEFORE install
dkp-pacman -S --needed switch-dev switch-tools
```

**Acceptance — all seven, with pasted output:**

1. `aarch64-none-elf-gcc --version` reports a GCC targeting `aarch64-none-elf`.
2. `nx_create_nro --help` and `nxlink --help` execute.
3. `make --version` is **GNU Make**, not the Embarcadero binary.
4. `dkp-pacman -Q | sort > /c/Users/laris/OneDrive/Dokumente/SSSV/out/dkp-packages.txt` written; package count recorded.
5. `du -sh /c/devkitPro` recorded.
6. `DEVKITPRO` and `DEVKITA64` resolve in a **fresh** shell.
7. `int main(void){return 0;}` cross-compiles to an AArch64 object — proves the compiler runs, not just that a file exists.

**Rollback:** uninstaller if present (verify its path at install time — do not assume), otherwise remove `C:\devkitPro` and the two env vars and the MSYS2 PATH entry.

**Stop conditions:** installer fails on Windows 11 26300 → stop, do not improvise a different route, request approval for the MSYS2 + dkp-repo fallback. Measured install > 15 GB → stop and re-measure. `make` resolves to Embarcadero → stop.

---

### T04 — Minimal native Switch application

```
switch/smoke/Makefile            # official libnx template + 3 documented deltas
switch/smoke/source/main.c       # ~60 lines, C
out/smoke/sssvnx-smoke.{elf,nro,nacp,map}
```

Deliberately **not** the production build root. One header comment: *"M01 smoke test only. Production build root is `switch/CMakeLists.txt` (M03)."*

**Source skeleton** (from the verified official template): `consoleInit` → `padConfigureInput(1, HidNpadStyleSet_NpadStandard)` → `padInitializeDefault` → `appletMainLoop()` → `padUpdate` → `consoleUpdate` → `consoleExit`. Plus: banner `SSSVRecomp-NX` / `M01 toolchain smoke test`; build id from `-DSSSVNX_BUILD_ID`; a frame counter printed every 60 frames (proves the loop advances); last button mask on change (proves input arrives); exit on **PLUS** → back to hbmenu. No ANSI cursor codes, no threads, no heap growth, no filesystem, no ROM.

**Makefile deltas only:** `TARGET := ssvnx-smoke`; output/build under `out/smoke/`; `APP_TITLE/APP_AUTHOR/APP_VERSION`; `BUILD_ID` from `git rev-parse --short=12 HEAD`, fixed `SOURCE_DATE_EPOCH`, `-ffile-prefix-map`. `switch_rules`, `-lnx`, and the upstream AArch64 flags stay untouched.

**Acceptance:** zero warnings under the template's `-Wall`; every behaviour above present in source; `cpp-reviewer` and `code-reviewer` findings recorded — actual results only.

---

### T05 — Build and artifact verification

```bash
cd /c/Users/laris/OneDrive/Dokumente/SSSV/switch/smoke
export SOURCE_DATE_EPOCH=1796900400   # 2026-12-10T12:00:00+01:00
make -j"$(nproc)" 2>&1 | tee ../../out/smoke/build-1.log
make clean && make -j"$(nproc)" 2>&1 | tee ../../out/smoke/build-2.log
sha256sum ../../out/smoke/sssvnx-smoke.{elf,nro}
```

```powershell
& "$env:DEVKITPRO\devkitA64\bin\aarch64-none-elf-readelf.exe" -h out\smoke\sssvnx-smoke.elf   # Machine = AArch64, 64-bit
& "$env:DEVKITPRO\devkitA64\bin\aarch64-none-elf-readelf.exe" -d out\smoke\sssvnx-smoke.elf   # NEEDED entries
Get-FileHash -Algorithm SHA256 out\smoke\sssvnx-smoke.elf, out\smoke\sssvnx-smoke.nro
```

**Acceptance:** ELF is AArch64/64-bit; `.nro` and `.nacp` exist and are non-empty; header bytes recorded verbatim (do not assert offsets from memory); SHA-256 of both artifacts pasted with timestamps; second clean build byte-identical **or** the differing bytes identified and the attempted mitigation recorded. A mismatch is reported, never smoothed over. The milestone file must state explicitly: **a valid `.nro` is not evidence of execution.**

---

### T06 — Physical hardware validation 🔒 *human*

| Item | Value |
|---|---|
| Artifact | `out/smoke/sssvnx-smoke.nro` |
| Checksum | SHA-256 recorded at T05 |
| SD path | `sdmc:/switch/sssvnx-smoke.nro` |
| Launch | hbmenu → **SSSVRecomp-NX M01** |
| Expected | banner, `M01 toolchain smoke test`, `build: <rev>/<utc>`, incrementing `loop:` counter, `buttons down: 0x...`, `PLUS = exit` |

| # | Case | Pass criterion |
|---|---|---|
| 1 | Launch via hbmenu | app starts, no hbmenu error |
| 2 | Initialisation | banner rendered legibly |
| 3 | Identification | name + build id match the checksummed artifact |
| 4 | Controller input | mask updates on press |
| 5 | Loop | counter keeps advancing, no freeze |
| 6 | Exit (PLUS) | returns to hbmenu, no crash screen |
| 7 | Relaunch | same result |
| 8 | Stability | no crash, hang, or system misbehaviour across both runs |

Screenshot or photo of launch screen and of a post-input screen, attached. On crash: record the on-screen error and the console's crash-report location, then stop.

**State:** after T05 the milestone moves to `AWAITING_HARDWARE` — the only state an agent may declare alone. `DONE` requires the eight results from a named human.

---

### T07 — Close-out

- Fill `deps.lock.md` §4 with the real `dkp-pacman -Q` versions (replacing every "via devkitPro" placeholder).
- Record measured install size and free space after install.
- `PROGRESS.md` → M01 `DONE`, exactly one next action (M02 desktop baseline vs ROM availability).
- `HANDOFF.md` rewritten.
- Forward findings, **not implemented here**: M02 needs the upstream clone + ROM and depends on the undecided repo-bootstrap/remote question (M00-T03); RT64 SPIR-V enumeration belongs to M03; MSVC Build Tools already present for the desktop baseline; single physical disk is a single point of failure for the M10 artifact backup; build trees must never live on `L:`.

---

## Exit criteria

- [x] Storage measured and decision recorded (T01)
- [x] Dependency inventory recorded, nothing installed (T02)
- [ ] Toolchain installed and verified (T03) — **blocked on user approval**
- [ ] Clean build produces AArch64 ELF and valid NRO (T04, T05)
- [ ] Checksums and build configuration recorded (T05)
- [ ] Physical hardware test passed by the user (T06)
- [ ] State docs updated, one next action (T07)

---

## Notes

- **Do not reopen ADR 0001.** No decision content in `docs/adr/` is edited by this milestone.
- **Do not install** CMake, Ninja, deko3d, MIPS, Mesa, or a second MSYS2 here.
- **Do not distribute anything** — no remote, no push, no upload, no release.
- The `make` hazard is real: `Embarcadero\Studio\37.0\bin\make.exe` precedes anything installed later. Every M01 build must run inside the devkitPro MSYS shell and assert GNU Make first.
- If the 2018-era installer fails on this Windows build, **stop** and request approval for the documented MSYS2 + pacman fallback.
