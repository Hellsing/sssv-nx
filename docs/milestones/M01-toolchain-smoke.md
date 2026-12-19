# M01 — Switch toolchain and minimal NRO bring-up

- **State:** `DONE` — accepted 2026-12-10 (T06 hardware verified, T07 closed)
- **Gate type:** toolchain + artifact + **human hardware test**
- **Owner:** agent for T01–T05, T07; hardware test executed by the user at T06

---

## Why this milestone exists

M00 proved the architecture on paper. Nothing has ever compiled for AArch64, and no artifact has ever run on a Switch. M01 is the cheapest possible test of the whole premise: can this machine produce a real Switch binary, and does that binary run on real hardware?

M01 touches **no game code, no ROM, no N64ModernRuntime, no RT64, no deko3d**. It links `libnx` only.

Second purpose: discharge M00's deferred formal blind resume test (below).

---

## Blind resume test — performed at opening, result `PASS`

Run before opening any document other than `AGENTS.md`, `docs/PROGRESS.md` (at the time this historical test also allowed `docs/HANDOFF.md`; the special handoff workflow was retired 2026-12-19 and that file is archival only).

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
| Other volumes | one 1.15 GB EFI/recovery volume; `L:` is a **network share** (private LAN address, redacted 2026-12-10; DriveType 4) | `Get-CimInstance Win32_LogicalDisk` |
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
| D1 | devkitPro Updater `3.0.3` | `github.com/devkitPro/installer/releases/latest` | run installer, root `C:\devkitPro` | `Test-Path C:\devkitPro\msys2\usr\bin\pacman.exe` | **UAC** | `C:\devkitPro\uninst.exe`, or remove dir + `DEVKITPRO`/`DEVKITARM`/`DEVKITPPC` |
| D2 | `switch-dev` | `pkg.devkitpro.org` | `pacman -S --needed switch-dev switch-tools` | absolute `aarch64-none-elf-gcc --version` | no | `pacman -Rns` |
| D3 | `switch-tools` | same | same | `elf2nro` usage, `nxlink --help` | no | as D2 |
| D4 | GNU make | bundled in devkitPro MSYS2 | — | `make --version` inside devkitPro MSYS | no | n/a |

- D1 set `DEVKITPRO`, `DEVKITARM`, `DEVKITPPC` and a machine-PATH entry. **The PATH entry was removed at T03** (deviation 2); `DEVKITA64` was never set by the installer.
- `switch-tools` **is** a `switch-dev` group member (confirmed 2026-12-10); `--needed` keeps the explicit install idempotent.
- **Deferred, with the milestone that needs them:** Windows CMake ≥ 3.24 + Ninja (M03; MSYS2 carries `cmake 4.5.1` but no Ninja); libdragon MIPS64, N64Recomp, RSPRecomp (M02); MSVC/SDL2/DXC/SPIRV-Cross (M02/M05). `deko3d` and `uam` are **not** deferred — they arrive with `switch-dev`. A second MSYS2 is **not** installed.
  - *Correction 2026-12-10 (M02 opening):* the upstream minimum is **CMake 3.20**, and VS 18 BuildTools already bundles CMake `4.3.1-msvc1` + Ninja `1.13.2` off PATH. `clang-cl` is the missing compiler, not CMake/Ninja.

---

### T03 — Toolchain installation and verification ✅

**Verified 2026-12-10.** Criteria 1, 2, 4 and 6 were rewritten at approval time because the original text named commands that no longer exist in the current devkitPro layout. No toolchain failure occurred; the amendment is recorded below.

**Installer provenance**

| Item | Value |
|---|---|
| Source | `github.com/devkitPro/installer/releases/download/v3.0.3/devkitProUpdater-3.0.3.exe` |
| Size | `196304` bytes — matches the GitHub asset metadata |
| SHA-256 | `038A99DC84F1CA0B52E9E0E074A94A3B0672E6D7BF0988563F0AB0812DCBB38D` |
| Authenticity | Authenticode **Valid**; signer `CN="Open Source Developer, David Murphy"`, `davem@devkitpro.org` |
| Published checksum | **none** — the release carries no digest or checksum asset |

**Pre-install safeguards (2026-12-10T12:37+01:00)**

- Backups outside the repo: `C:\Users\laris\sssv-env-backup\m01-t03-20261210-123755\` — machine/user registry exports plus raw PATH text. Not committed.
- Machine PATH: 579 chars, 18 entries, `REG_SZ`, no devkitPro entry.
- User PATH: 1493 chars, 21 entries. All `DEVKIT*` variables empty.
- Resolution: `make` → Embarcadero 37.0, `powershell` → System32, `git` → Program Files, `python` → `C:\Python315`.
- Disk: 125.73 GB free.

**Upstream issues investigated first**

- **#15 (PATH loss, open since 2019):** the NSIS script reads the machine PATH, strips old devkitPro entries, prepends `msys2\usr\bin`, writes it back. Truncation is the failure mode; 3.0.3 was rebuilt with 8192-char NSIS strings. Here PATH was 579 chars, so **no truncation occurred** (579 → 606, zero entries lost). The ordering side effect did occur and was corrected (deviation 2).
- **#59 (core update aborts package install, closed as expected behaviour):** the installer's single `pacman -Syu` left upgrades pending. A second `-Syu` upgraded 100, installed 32, removed 27, reached 0 pending.

**Executed**

1. Installer 3.0.3 (GUI, UAC): default `C:\devkitPro`, "Download and install", "Keep downloaded files". The **Switch development** group was selected, so the installer installed `switch-dev` at 12:50 (`installed.ini` → `[SwitchDev] Enabled=1`; other six groups `Enabled=0`).
2. `pacman -Syu --noconfirm` (12:53–12:54) — 100 upgraded, 32 installed, 27 removed, 0 pending. Log: `out/m01-t03-pacman-syu.log`.
3. `pacman -S --needed --noconfirm switch-dev switch-tools` — "nothing to do". Log: `out/m01-t03-group.log`.
4. `pacman -Q | sort > out/dkp-packages.txt` — 173 packages.

**Verification — all seven pass under the amended criteria**

| # | Amended criterion | Result |
|---|---|---|
| 1 | `C:\devkitPro\devkitA64\bin\aarch64-none-elf-gcc --version` | **PASS** — `(devkitA64) 16.1.0`; `-dumpmachine` → `aarch64-none-elf`; ld/readelf → GNU Binutils 2.46.0.20260210 |
| 2 | `elf2nro` usage + `nxlink --help` | **PASS** — both execute; `nx_create_nro` absent (`switch-tools 1.13.1` ships `elf2nro`) |
| 3 | GNU Make inside devkitPro MSYS | **PASS** — `/usr/bin/make`, GNU Make 4.4.1 (package `4.4.1-3`) |
| 4 | `pacman -Q` archive | **PASS** — 173 packages, `out/dkp-packages.txt`, 3276 bytes |
| 5 | `du -sh /c/devkitPro` | **PASS** — 1.1 G allocated; 1.66 GB logical across 26,610 files; 1.49 GB / 25,007 files at install completion; 198 M is the pacman cache |
| 6 | `DEVKITPRO` resolves and compiler is reachable in the build environment | **PASS** — `DEVKITPRO=/opt/devkitpro`; `$DEVKITPRO/devkitA64/bin/aarch64-none-elf-gcc` executable; `base_tools:15` prepends `tools/bin` and `devkitA64/bin` to PATH. `DEVKITA64` is undefined by design — `devkit-env.sh` sets only PRO/ARM/PPC |
| 7 | Trivial source cross-compiles | **PASS** — ELF64, `Machine: AArch64`, `Type: REL`, gcc exit 0 |

Verification log: `out/m01-t03-verification.log` (2026-12-10T12:59:11+01:00).

**Installed versions** — the installer version 3.0.3 is unrelated to package versions:

| Package | Version |
|---|---|
| `devkita64-gcc` | `16.1.0-1` |
| `devkita64-binutils` | `2.46.0-1` |
| `devkita64-newlib` | `4.6.0.20260123-4` |
| `devkita64-rules` | `1.1.1-1` |
| `devkitA64` | `r30-1` |
| `libnx` | `4.12.0-1` |
| `switch-tools` | `1.13.1-1` |
| `deko3d` | `0.5.0-1` |
| `uam` | `1.1.0-2` |
| `switch-cmake` | `1.5.2-1` |
| `switch-examples` | `20260201-1` |
| `catnip` | `0.2.0-1` |
| `general-tools` | `1.4.4-1` |
| `make` | `4.4.1-3` |
| `msys2-runtime` | `3.6.12-1` |
| `cmake` (MSYS2, not Windows) | `4.5.1-1` |

**Deviations and corrections**

1. **Amended criteria 1/2/4/6.** The original text named a bare `aarch64-none-elf-gcc`, `nx_create_nro`, `dkp-pacman`, and `DEVKITA64`, none of which exist in the current layout. Approved by the user and applied 2026-12-10.
2. **Global PATH side effect — corrected.** The installer prepended `C:\devkitPro\msys2\usr\bin` to the machine PATH, shadowing `make` (GNU), `link` (GNU coreutils), `timeout`, `sort`, `find`, `tar`, `curl` in every new shell. That violated the project rule against replacing Embarcadero Make globally and endangered MSVC/C++Builder linkers. With approval, HKLM `Path` was restored byte-for-byte to the backed-up 579-char `REG_SZ` value (18 entries); `DEVKITPRO`/`DEVKITARM`/`DEVKITPPC` were kept. Verified: `make` → Embarcadero, `timeout` → System32, `link` unshadowed. Record: `PATH-restore-result.txt`.
3. **`DEVKITPRO` is MSYS-style** (`/opt/devkitpro`), not `C:/devkitPro`. PowerShell steps use `C:\devkitPro\...`; M03's native CMake must be given the Windows path explicitly.
4. **`switch-dev` is not minimal.** The group pulls `deko3d`, `uam`, `switch-cmake`, `switch-examples`, `devkitA64-gdb`, `catnip`. Unavoidable. No desktop renderer, no Mesa, no SDL2, no second MSYS2 was installed.

**Size and space:** 125.73 → 124.13 GB free (1.60 GB net); 1.49 GB at install completion, 1.1 G after obsolete packages were removed.

**Rollback:** `C:\devkitPro\uninst.exe` (registered as `devkitProUpdater 3.0.3` under WOW6432Node). PATH can be restored from the `.reg` backup. No other system change was made.

---

### T04 — Minimal native Switch application ✅

**Verified 2026-12-10.** No hardware run is claimed; that is T06.

**Created**

| File | Purpose |
|---|---|
| `switch/smoke/Makefile` | Official libnx template + three documented deltas |
| `switch/smoke/source/main.c` | Banner, build id, frame heartbeat, button mask, PLUS exit |

Generated under `out/smoke/` (gitignored): `sssvnx-smoke.elf`, `.nro`, `.nacp`, `.map`, plus `obj/` (`main.o`, `main.d`, `sssvnx-smoke.lst`).

**Provenance.** Template copied from the installed `switch-examples 20260201-1` at `/opt/devkitpro/examples/switch/templates/application/` (`Makefile` 7,654 bytes, `source/main.c` 1,820 bytes). Skeleton, comment style and Makefile body are upstream; deviations are listed below.

**The three deltas**

1. **D1 — artifact placement.** `TARGET`/`BUILD`/`OUTPUT`/`DEPSDIR` are anchored on the repository root and write to `out/smoke/`; `--nacp` and `-Wl,-Map` follow the artifact. The template's `BUILD != notdir(CURDIR)` guard cannot express a multi-component `BUILD`, so it is replaced by an `SSSVNX_SUBMAKE` sentinel, plus two guards: refuse invocation from outside `switch/smoke`, and refuse a recursive make without the top-level environment. `.nacp`/`.map` no longer land in the source tree.
2. **D2 — metadata.** `APP_TITLE := SSSVRecomp-NX M01`, `APP_AUTHOR := SSSVRecomp-NX`, `APP_VERSION := 0.1.0-m01`.
3. **D3 — build identity.** `BUILD_ID` = `git rev-parse --short=12 HEAD` plus `-dirty` when the tree differs; `BUILD_UTC` from `SOURCE_DATE_EPOCH` (or build time); `-ffile-prefix-map` strips absolute source paths. The build fails closed on an invalid `SOURCE_DATE_EPOCH`.

Repository-level companion change: `.gitattributes` now pins `Makefile`, `*.mk` and `.gitattributes` itself to LF. Reason: with `core.autocrlf=true` a fresh checkout would otherwise materialise the Makefile as CRLF and make the build non-deterministic; a CRLF attributes file can also break its own patterns.

**Build (actual)**

```bash
"C:\devkitPro\msys2\usr\bin\bash.exe" --login
make -C switch/smoke clean
SOURCE_DATE_EPOCH=1796900400 make -C switch/smoke -j4
```

`BUILD_EXIT=0`; `warning:` count **0**. Guard tests (all exit 2 as intended): `make -f switch/smoke/Makefile` from the repo root, `SSSVNX_SUBMAKE=1 make`, and `SOURCE_DATE_EPOCH=abc make`.

**Artifacts**

| File | Bytes | SHA-256 |
|---|---|---|
| `out/smoke/sssvnx-smoke.elf` | 2,941,816 | `b3eccbe886b1cb31f56a2c48f489485e7fabc0e582c5c4c635dca372ea63e5e0` |
| `out/smoke/sssvnx-smoke.nro` | 215,237 | `b9da707ebb9c829081214d0929975452868d6e073f050ffb19fbf37045df942d` |
| `out/smoke/sssvnx-smoke.nacp` | 16,384 | `9e2186d9b04514fea8171dd7ff8e9cf0ffdbcd7cd717c4eb872e720a7bb71f9c` |
| `out/smoke/sssvnx-smoke.map` | 490,722 | `5ca61c6ccbd31009964408d11a7041d2aea5faf8953ae33ece94e40717cc0146` |

- ELF: `ELF64`, `DYN` (PIE), `Machine: AArch64`, no `NEEDED` entries (static).
- `.nro` header at offset 16: `4e 52 4f 30` (`NRO0`). Bytes recorded, not assumed.
- Embedded identity: `d51a5aeb7c0b-dirty` / `2026-12-10T11:00:00Z`. The `-dirty` suffix is accurate: the build ran before the T04 commit. T05 must rebuild from the committed tree and record the clean id.
- Scope: only `<stdio.h>` and `<switch.h>`; `LIBS := -lnx`; no ROM, game code, runtime, renderer, threads, heap growth, or filesystem.

**Acceptance**

| Criterion | Evidence |
|---|---|
| Zero warnings under `-Wall` | build log, `warning:` count 0 |
| Banner, build id, heartbeat, mask, PLUS exit present in source | source review; `strings` on the ELF contains the banner, `M01 toolchain smoke test`, `build: %s / %s`, `buttons down: 0x%016llx`, `loop: %llu`, and the build id |
| `cpp-reviewer` findings recorded | no CRITICAL/HIGH/MEDIUM; 4 LOW. Fixed: final frame not presented before exit, missing production-root header. Documented: `consoleInit` failure is silent (black screen), Joy-Con/Pro Controller required |
| `code-reviewer` findings recorded | APPROVE, no CRITICAL/HIGH; 3 MEDIUM, all fixed: Makefile LF pin, root-anchored paths + invocation guards, T05 logging/hash commands. LOW fixes: sentinel guard, quoted paths, fail-closed identity, clean covers nsp/nso/npdm, D1 marker. Not applied: identity inputs re-evaluated in the sub-make (two extra git passes, functionally correct). Noted: `obj/` holds `main.o`, `main.d`, `.lst` — all inside `out/` |

**Deviation from the plan text:** the template's recursion guard was replaced by a sentinel as part of D1 (the plan named three deltas but did not anticipate the guard). `.gitattributes` gained three lines. Both are recorded here.

**Not claimed:** physical Switch execution. That is T06.

---

### T05 — Build and artifact verification ✅

**Verified 2026-12-10.** Source revision **`d35a8ee2152e`** (the governance commit), work tree clean before and after both builds.

**Build configuration.** devkitA64 GCC 16.1.0, binutils 2.46.0.20260210, libnx 4.12.0-1, switch-tools 1.13.1-1, GNU Make 4.4.1-3, `SOURCE_DATE_EPOCH=1796900400`.

**Commands (actual, twice, each preceded by `make clean`):**

```bash
cd /c/Users/laris/OneDrive/Dokumente/SSSV
export SOURCE_DATE_EPOCH=1796900400
make -C switch/smoke clean
make -C switch/smoke -j"$(nproc)" 2>&1 | tee out/smoke/build-1.log
sha256sum out/smoke/sssvnx-smoke.elf out/smoke/sssvnx-smoke.nro out/smoke/sssvnx-smoke.nacp out/smoke/sssvnx-smoke.map > out/smoke/hashes-1.txt

make -C switch/smoke clean
make -C switch/smoke -j"$(nproc)" 2>&1 | tee out/smoke/build-2.log
sha256sum out/smoke/sssvnx-smoke.elf out/smoke/sssvnx-smoke.nro out/smoke/sssvnx-smoke.nacp out/smoke/sssvnx-smoke.map > out/smoke/hashes-2.txt
```

`BUILD1_EXIT=0`, `BUILD2_EXIT=0`; `warning:` count **0** in both logs. `git status --porcelain` was empty before build 1, after build 1, and after build 2.

**Two-build comparison — identical**

| Artifact | Bytes | SHA-256 (build 1 = build 2) |
|---|---|---|
| `sssvnx-smoke.elf` | 2,941,816 | `50369e99b090d6daac88acaeb0c8f646be3b813d24f3b7c585b4478a947759ca` |
| `sssvnx-smoke.nro` | 215,237 | `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1` |
| `sssvnx-smoke.nacp` | 16,384 | `9e2186d9b04514fea8171dd7ff8e9cf0ffdbcd7cd717c4eb872e720a7bb71f9c` |
| `sssvnx-smoke.map` | 490,722 | `9ed407a942447c293022164e33b970cce6fcd696fff551e30e300e10f4c8bdd6` |

`diff out/smoke/hashes-1.txt out/smoke/hashes-2.txt` → no output; `HASHES_IDENTICAL=YES`.

**ELF**

- `Class: ELF64`; `Data: 2's complement, little endian`; `Type: DYN (Position-Independent Executable file)`; `Machine: AArch64`; `Entry point 0x0`.
- `readelf -d` → **no `NEEDED` entries** (static; only `-lnx`).
- Embedded identity: **`d35a8ee2152e`**, no `-dirty`; timestamp **`2026-12-10T11:00:00Z`** (matches `SOURCE_DATE_EPOCH=1796900400`).

**NRO structural validation** (parsed from `switch/nro.h`, not magic alone):

| Field | Value |
|---|---|
| Magic at `0x10` | `0x304F524E` (`NRO0`) |
| Header `size` | 192,512 (≤ file 215,237) |
| Segment 0 (text) | offset 0, size 139,264 → end 139,264 |
| Segment 1 (ro) | offset 139,264, size 32,768 → end 172,032 |
| Segment 2 (rw) | offset 172,032, size 20,480 → end 192,512 |
| `bss_size` | 16,384 |
| Asset header at `size` | magic `0x54455341` (`ASET`), version 0 |
| Icon | offset 56, size 6,285 (relative to asset header; within file) |
| NACP | offset 6,341, size 16,384; absolute end = 215,237 = file size; matches standalone `.nacp` size |
| RomFS | 0 / 0 |

All segment and asset ranges are inside the file; the codebin is contiguous.

**Artifact prepared for T06**

- Path: `out/smoke/sssvnx-smoke.nro`
- SHA-256: `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`
- Size: 215,237 bytes
- Embedded id: `d35a8ee2152e` / `2026-12-10T11:00:00Z`
- Source commit: `d35a8ee` (`d35a8ee2152e` short-12)
- Build config: GCC 16.1.0, binutils 2.46.0, libnx 4.12.0, switch-tools 1.13.1, `SOURCE_DATE_EPOCH=1796900400`

**A valid `.nro` is not evidence of execution.** Compilation, linking, reproducibility and header validation say nothing about behaviour on Nintendo Switch hardware; only T06 can establish that.

---

### T06 — Physical hardware validation ✅ *human*

| Item | Value |
|---|---|
| Artifact | `out/smoke/sssvnx-smoke.nro` |
| Checksum | SHA-256 `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1` |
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

**Controller requirement:** use a Joy-Con or Pro Controller. The app enables `HidNpadStyleSet_NpadStandard` only; GameCube pads and the N64 NSO controller are not readable through that style set (libnx 4.12.0 has no Lagon getter), so case 4 would fail with those.

**If the screen stays black:** `consoleInit` failed (renderer/framebuffer init); the app does not surface a diagnostic for that path. Record it as a FAIL and stop.

**State:** after T05 the milestone moved to `AWAITING_HARDWARE` — the only state an agent may declare alone. `DONE` required the eight results from a named human, with the evidence below.

**Result — user report, 2026-12-10 (accepted):**

Tester: project owner, via session report. The report cites build `d35a8ee2152e` and SHA-256 `dc28e399…4cd1`. The artifact was re-checked after the report: 215,237 bytes, hash unchanged. Verbatim results:

| # | Reported | Result |
|---|---|---|
| T06-1 | Anwendung startet ohne Absturz | PASS |
| T06-2 | Initialisierung erfolgreich, Konsolenausgabe sichtbar | PASS |
| T06-3 | Banner und Build-ID d35a8ee2152e stimmen | PASS |
| T06-4 | Controller-Eingaben verändern die Button-Maske | PASS |
| T06-5 | Frame-Heartbeat läuft kontinuierlich weiter | PASS |
| T06-6 | PLUS beendet die Anwendung ordnungsgemäß | PASS |
| T06-7 | Zweiter Start funktioniert ebenfalls | PASS |
| T06-8 | Keine Abstürze, Freezes oder unerwarteten Systemfehler | PASS |

**Evidence waiver:** on 2026-12-10 the project owner explicitly waived the launch/post-input image requirement and the free-text observations. The eight results above are accepted as the T06 evidence; no images will be attached. **T06 is VERIFIED on this basis.** T07 close-out is recorded below.

---

### T07 — Close-out ✅

**Closed 2026-12-10.**

- `deps.lock.md` §4 re-confirmed against `pacman -Q`: every listed version matches. `pacman -Q | sort` is byte-identical to the T03 archive (`out/dkp-packages.txt`, 173 packages); `pacman -Qu` = 0.
- Install size: `du -sh /c/devkitPro` = **1.1 G**; pacman cache 198 M. Disk free at close: **126.9 GB** of 475.52 GB. Pre-install free space was 125.73 GB; other system activity changed free space between sessions, so the delta is not a clean measure of the install.
- No unauthorized dependency or environment change: package set unchanged since T03; machine PATH still matches the pre-install backup (18 entries, no devkitPro entry); user PATH unchanged; global `make` resolves to Embarcadero; only `DEVKITPRO`, `DEVKITARM`, `DEVKITPPC` were added (accepted deviation).
- Frozen NRO re-verified: **215,237 bytes**, SHA-256 `dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, id `d35a8ee2152e`, timestamp `2026-12-10T11:00:00Z`. Not rebuilt or replaced.
- T06 report and explicit image/observation waiver preserved; no re-test and no reinstated requirement.
- Deviations reviewed: T03 criteria amendment (approved), installer PATH prepend removed (approved), `.gitattributes` LF pins (stated reason), `switch-dev` group composition (accepted), MSYS-style `DEVKITPRO` (accepted), reproducibility controls (accepted). None unaddressed.
- State docs updated; M01 `DONE`.

**Forward findings (not implemented):** M02 needs the ROM, the repo bootstrap/remote decision (M00-T03), Windows CMake/Ninja and the libdragon MIPS toolchain; RT64 SPIR-V enumeration belongs to M03; MSVC Build Tools 2019/2022/2026 are present; the single physical disk is the M10 artifact-backup risk; build trees must never live on `L:`.

## Operational incident — 2026-12-10 (unbounded grep)

**What happened.** A diagnostic command launched through the shell tool as:

```
bash --login -c 'find /opt/devkitpro/libnx/include -name "console.h"; grep -rn "PrintConsole\* consoleInit\|void consoleUpdate\|void consoleExit" /opt/devkitpro/libnx/include/switch/display/console.h 2>/dev/null | head'
```

reached the runtime as `grep.exe -rn PrintConsole*` with **no path operand**. `grep -r` therefore searched `.` — the login shell's CWD, `/home/laris` — recursively through `.local`, `AppData`, browser profiles and locked registry databases. It ran 13:06:39–13:31:22 (~25 min) and produced ~22 KB of permission/busy diagnostics. No file was modified; the scan was read-only and unelevated.

**Evidence (measured).**

- Process tree: PowerShell 23080 → `bash.exe` 23008 → `grep.exe` 22024; command line `grep.exe -rn PrintConsole*`.
- Output file `sh_25fd93190001k0GheVBqyFbsLZ.out` contains `.local/…` and `AppData/…` paths with `Permission denied` / `Device or resource busy`.
- `bash --login -c 'pwd'` → `/home/laris`; `bash -c 'pwd'` from the repo → `/c/Users/laris/OneDrive/Dokumente/SSSV`.

**Root cause.** Two independent factors:

1. Nested double quotes inside a `bash -c` string passed through PowerShell's native argument marshalling were lost at execution, so bash delivered only `-rn PrintConsole*` to grep. The path, `2>/dev/null` and `| head` operands did not survive.
2. `--login` resets the CWD to the MSYS home, so `grep -r` without a path defaulted to the Windows profile.

**Uncertainty:** the exact PowerShell→bash tokenization cannot be reconstructed byte-for-byte from the surviving artifacts. What is proven is the argv grep actually received and the CWD it ran in.

**Corrective action.** The process tree was terminated (`Stop-Process` on 22024/23008/23080). `AGENTS.md` now carries a "Search and working-directory discipline" section: verify CWD, always pass an explicit path operand, never recurse into the profile or `AppData`, prefer `git grep`, bound output and time. No global configuration, permissions, or system files were changed.

---

## Exit criteria

- [x] Storage measured and decision recorded (T01)
- [x] Dependency inventory recorded, nothing installed (T02)
- [x] Toolchain installed and verified (T03) — 2026-12-10
- [x] Clean build produces AArch64 ELF and valid NRO (T04, T05)
- [x] Checksums and build configuration recorded (T05)
- [x] Physical hardware test passed by the user (T06)
- [x] State docs updated, one next action (T07)

---

## M01 retrospective

1. **Isolate toolchain environments.** The installer wanted to prepend its MSYS2 `bin` to the global machine PATH, which shadowed `make`, `link` and Windows tools. Installing under `C:\devkitPro` and building from its own shell kept the host environment intact.
2. **Verify working directory and actual argv across shell boundaries.** `bash --login` starts in `/home/laris`, and nested quoting through PowerShell can drop operands. One `grep -rn` lost its path and scanned the user profile. Explicit `cd`, explicit path operands, bounded output.
3. **Scope recursive searches.** Repository root or named source directories, or `git grep`; never the profile, `AppData` or a filesystem root.
4. **Distinguish installed tooling from installer behaviour.** Installer 3.0.3 is a 2018 downloader; the packages it installed are current (GCC 16.1.0, libnx 4.12.0). Judge the toolchain by `pacman -Q`, not by the installer version.
5. **Require reproducible artifact identities.** Fixed `SOURCE_DATE_EPOCH`, `-ffile-prefix-map`, and a short-HEAD `-dirty` marker produced two byte-identical builds and an honest dirty-tree artifact.
6. **Compilation, linking, packaging and execution are separate gates.** A valid `.nro`, matching hashes and a valid header do not prove execution; only T06 did.
7. **Preserve hardware evidence and record waivers explicitly.** The T06 image/observation requirement was waived by the owner in writing; the eight results are the accepted evidence, and no visual evidence is implied.

---

## Notes

- **Do not reopen ADR 0001.** No decision content in `docs/adr/` is edited by this milestone.
- **Do not install** CMake, Ninja, deko3d, MIPS, Mesa, or a second MSYS2 here.
- **Do not distribute anything** — no remote, no push, no upload, no release.
- The `make` hazard is real: `Embarcadero\Studio\37.0\bin\make.exe` precedes anything installed later. Every M01 build must run inside the devkitPro MSYS shell and assert GNU Make first.
- If the 2018-era installer fails on this Windows build, **stop** and request approval for the documented MSYS2 + pacman fallback.
