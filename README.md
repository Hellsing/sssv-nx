<p align="center">
  <img src="assets/logo/sssv-nx-logo.png" alt="sssv-nx logo" width="640">
</p>

# sssv-nx

**A native Nintendo Switch port of *Space Station Silicon Valley* (N64, US 1.0) — by Hellsing.**

`sssv-nx` compiles the original game C from the pinned [`mkst/sssv`](https://github.com/mkst/sssv)
decompilation checkout for ARM64 Horizon OS and hosts it on
[`Hellsing/libultraship-nx`](https://github.com/Hellsing/libultraship-nx) (an SDK fork descended
from `MintCarasique/libultraship-nx`). It is not an
emulator, not a Linux/Android port and not a recompilation rewrite. No game code, ROM data or
ROM-derived files are committed to this repository; the build stages the pinned source out-of-tree.

> **Status:** source-only work in progress. **M04A** (native source route) is active; **M03** is
> done; the earlier Recompile artifact is retained only as a frozen legacy target and regression
> oracle. Sessions 42-55 brought the native route through title/PRESS START, BANK SELECT, Smashing
> Start intro, rendering fixes and opt-in original game audio (latest named-human visual/audio N08
> acceptance still pending). Session 56 added first-launch US 1.0 ROM discovery, payload-free
> runtime asset extraction into a compiled-out-of-tree O2R-compatible archive, and the R3
> controller config menu. Session 57 hardened user-file safety (cache archive path
> `sdmc:/switch/sssv-game/cache/sssv-assets.o2r`, strict ownership/preservation, EEPROM/log/config
> protection), moved the menu to explicit controller navigation with single-pump input ownership,
> made the SDK `ControllerStick` the only analog deadzone, added O2R v2 SDK-compatible manifest and
> post-validation ResourceManager mount, and validated the audio-enabled candidate on hardware in
> a bounded non-restarting run (`nxlink-20261220-s57-audio-r1`, PASS, D-79). Audio remains opt-in
> (`SSSVNX_NATIVE_AUDIO=ON`); the audio-disabled fallback builds by default; there are no binary
> releases. See [`docs/PROGRESS.md`](docs/PROGRESS.md) for the authoritative state and next action.

## How it works

- **Game:** original game C compiled for AArch64 Horizon from pinned `mkst/sssv` (`1ed404c`).
- **Host/runtime:** pinned `Hellsing/libultraship-nx` SDK fork (`switch` branch) with
  Fast3D/deko3d presentation and the project's compat layer, scheduler, input, diagnostic logging
  and scene observation. The current fork pin is `43bca98634e93f7f4ef7eddec4be12f70d74f0a2`,
  published on `Hellsing/libultraship-nx` (`switch`); see
  [`docs/deps.lock.md`](docs/deps.lock.md) §10.3b.
- **Assets:** extracted at first launch from the user's own verified US 1.0 ROM into the local
  cache archive; nothing ROM-derived is tracked or embedded in the NRO.
- **Audio:** opt-in original 2.0I audio runtime (`-NativeAudio` build flag); default build is
  audio-disabled. The opt-in audio candidate is local-only and not distributable (see
  [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) §2 native-audio provenance).
- **Legacy:** the frozen Recompile target (`switch/game/`, `switch/experiments/`, `tools/m03/`,
  `tools/m02/`) and its ADR records are kept for evidence and the regression oracle. They are not
  the production path.

## Requirements

- Windows with PowerShell and the devkitPro toolchain installed at `C:\devkitPro` (devkitA64,
  libnx, `nacptool`, `elf2nro`, `nxlink`).
- CMake + Ninja from Visual Studio BuildTools (the build helper composes the PATH).
- Your own US 1.0 ROM at `rom/SpaceStation Silicon Valley (USA).z64` (gitignored; XXH3-64
  `912a068aadb0d0c5`). See [`rom/README.md`](rom/README.md).
- Pinned out-of-tree checkouts `..\sssv-native\sssv` (`mkst/sssv`) and
  `..\sssv-native\libultraship-nx-fork` (`Hellsing/libultraship-nx` SDK fork, branch `switch`);
  pin verification runs at configure time. The SDK is consumed at an exact clean commit (staged,
  unstaged and untracked SDK changes are rejected); no SDK patches are applied during the build.
  The fork commits are published on `origin/switch` at the pinned revision; a fresh clone was
  verified at the final pin.

## Build and verify

From the repository root:

```powershell
pwsh switch/native/tools/build_native.ps1 -Fresh `
  -BuildDir out/native/build-sssv-nx `
  -BuildId sssv-nx-20261216 `
  -LinkGame -Overlay2Linked `
  -GameStageDir out/native/staged/sssv-sssv-nx
```

The build produces the native game NRO `out/native/build-sssv-nx/sssv-nx.nro`, alongside the ELF
(`out/native/build-sssv-nx/native/sssvnx-native.elf`) and linker map
(`out/native/build-sssv-nx/sssvnx-native.map`) used for identity and audits. The control stub
`sssvnx-stub.nro` is a separate non-game artifact. The game NACP visible name is `sssv-nx`, author
`Hellsing`, and the original 256×256 icon is embedded from `assets/logo/sssv-nx-icon.jpg`.

Audit the artifact (the build also runs link/UAM audits automatically):

```powershell
python switch/native/tools/audit_artifact.py --profile full-native `
  --expect-build-id sssv-nx-20261216 `
  --nro out/native/build-sssv-nx/sssv-nx.nro `
  --elf out/native/build-sssv-nx/native/sssvnx-native.elf `
  --map out/native/build-sssv-nx/sssvnx-native.map
```

Host checks:

```powershell
python -m unittest discover -s switch\native\tests -p "test_*.py"
python -m unittest discover -s tools\hil -p "test_*.py"
python tools/hil/switch_hil.py self-check
python tools/hygiene/check_references.py
```

The C++ host suites under `switch/native/tests` are built with MSVC as listed in
[`switch/native/tests/README.md`](switch/native/tests/README.md).

## Deploy to the Switch

The console has **one game folder** and **one game NRO path**. Every test and production
deployment overwrites the same file:

| Item | Console path |
|---|---|
| Game NRO (canonical, overwritten per deployment) | `/switch/sssv-game/sssv-nx.nro` |
| Verified US 1.0 ROM | `/switch/sssv-game/rom.z64` |
| Durable logs | `/switch/sssv-game/native-diag.log`, `native-boot.log`, `native-snapshot.log` |
| Runtime archive cache (app-owned) | `/switch/sssv-game/cache/sssv-assets.o2r` (Session 56 path `/switch/sssv-game/sssv-assets.o2r` is a strict-validated migration source only) |
| Native save (cwd-relative `./default.sav`) | `/switch/sssv-game/default.sav` |
| Legacy/isolation save folder | `/switch/sssv-game/saves/` (`sssv.n64.us.1.0.bin` is owner data) |
| HIL probe fixtures (non-game) | `/switch/sssvnx-*` |

Canonical `nxlink` deployment (devkitPro tool; console address configured by the operator):

```powershell
C:\devkitPro\tools\bin\nxlink.exe -a <console-address> -s `
  -p /switch/sssv-game/sssv-nx.nro `
  out/native/build-sssv-nx/sssv-nx.nro `
  --args "--seconds=120 --stall-seconds=30 --run-id=<run-id>"
```

For production runs use the HIL launcher, which enforces the single canonical path, verifies the
local SHA-256, checks the on-card SHA-256 after transfer, captures the live log and cleans up:

```powershell
python tools/hil/production_run.py `
  --nro out/native/build-sssv-nx/sssv-nx.nro `
  --expected-sha256 <SHA256> `
  --remote /switch/sssv-game/sssv-nx.nro `
  --log-path /switch/sssv-game/native-diag.log `
  --run-id <run-id>
```

Native launches have two modes (session 42): no `--seconds` is **normal interactive
mode** (no native deadline/stall; exits cleanly on Minus+ZR held for 20 consecutive
main-loop polls or platform window exit); explicit `--seconds=60..600` is **bounded
test mode** (watchdog + deadline PASS/FAIL). `production_run.py` and the shared nxlink
game-launch grammar reject malformed/overlapping/override arguments and cap final
args at 255 bytes. For an automated NXLink normal-mode run with live-log evidence,
use `tools/hil/normal_launch.py` (fresh guarded screenshot before one 1800 ms
Minus+ZR tap; requires exact `user-exit` PASS/`APP_EXIT=clean`; it does not restore
or close the console itself - run non-restarting `switch_hil.py netloader --restore`
afterwards). A physical manual launch from Sphaira passes no args (`RUN=unset` in
the durable log) and uses the same normal exit path. Never restart the console under
D-79.

Upload the verified ROM once (after the game folder exists; deploying the NRO creates it):

```powershell
python tools/hil/upload_game_data.py "rom/SpaceStation Silicon Valley (USA).z64"
```

The HIL policy rejects the former `sssvnx-game` folder and any alternate `.nro` name under
`/switch/sssv-game/`, keeps the game folder non-listable, and keeps ROM/save data write-only.
**Hardware execution requires following D-79: never restart the console without a fresh explicit
owner instruction.** See [`docs/HIL.md`](docs/HIL.md) for the console setup, safety model and the
one-time migration/cleanup runbook for the old folder/NRO copies. No hardware test is claimed by
this README.

## Repository layout

| Path | Contents |
|---|---|
| `switch/native/` | Production native source route: CMake, platform/glue/compat sources, patches, staging and audit tools, tests |
| `switch/CMakeLists.txt`, `switch/source/`, `switch/smoke/` | Control stub and M01 smoke test |
| `switch/game/`, `switch/experiments/`, `tools/m02-m04/` | Frozen legacy Recompile target, probes and M02–M04 helpers (evidence/oracle) |
| `tools/hil/` | Switch hardware-in-the-loop client, CLI, MCP adapter, nxlink runner and tests |
| `tools/brand/` | Deterministic original logo/icon generator |
| `assets/logo/` | `sssv-nx` logo SVG/PNG and 256×256 JPEG home-menu icon |
| `docs/` | Project records, milestone state, HIL setup, licensing and design docs |
| `rom/` | Local ROM drop folder (gitignored contents) |
| `out/` | Gitignored build tree, staging, evidence and run logs |

## Documentation

- [`docs/README.md`](docs/README.md) — documentation index (active vs historical records)
- [`docs/PROGRESS.md`](docs/PROGRESS.md) - authoritative current state and next action
- [`docs/PROJECT.md`](docs/PROJECT.md) — scope, non-goals, constraints
- [`docs/HIL.md`](docs/HIL.md) — console harness, safety policy and migration runbook
- [`docs/licensing/position.md`](docs/licensing/position.md) — licensing position and distribution scope
- [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) — third-party notices and modification records
- [`AGENTS.md`](AGENTS.md) — operational contract for agents working in this repository

## Legal, credits and scope

- Original project by **Hellsing**. Not affiliated with or endorsed by Nintendo, the original
  *Space Station Silicon Valley* rights holders, or the upstream projects.
- No ROM data, extracted game assets, game code or ROM-derived files are committed or released.
  Users must supply their own legally obtained US 1.0 ROM.
- The repository is public source only (owner decision D-14): no binaries/`.nro` releases.
  Binary distribution still requires the licensing permission described in
  [`docs/licensing/position.md`](docs/licensing/position.md) §5.
- Third-party components, patch notices and license texts are recorded in
  [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and `LICENSES/`. Entries in historical
  records or legal patch notices that use the former project name are point-in-time evidence
  and are not current naming guidance.
