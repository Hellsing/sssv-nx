# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - the production path since ADR 0004 /
D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete with
overlay 2 open, N05 Sprite2D host proof 200/200, N06 host oracle, N07 deferred
by owner, **N08 blocked by the missing first native hardware frame**.

**This session (2026-12-14, session 9) was strictly host-side** for N08: the
black-screen startup hang is now instrumented in a separately identified,
reviewed diagnostic artifact. **No hardware run was performed.** The frozen
Sprite2D title artifact was not rebuilt or substituted.

## What was built (host)

- **Durable, nxlink-independent startup diagnostics** in
  `switch/native/src/startup_diag.{h,c}` with the Switch backend in
  `platform_switch.c`:
  - fixed SD path `/switch/sssvnx-game/native-diag.log`, HIL exact-file
    read-only (write-denied through HIL; no ROM/save/dir access);
  - initialized in libnx **`userAppInit()`** after `fsInitialize`,
    `fsdevMountSdmc` and `__libnx_init_cwd`, before all `.init_array`
    constructors; uses only direct libnx `fs*`/`armGetSystemTick` calls and an
    allocation-free formatter (no stdio/malloc/libultraship/SDL/graphics);
  - header (`SSSV-DIAG v1`, `BUILD=`, `RUN=`, `PATH=`), monotonic
    `#seq POINT value= extra= tick=` records and sanitized `NOTE` lines;
    58 checkpoints covering pre-main, platform/logging, every libultraship
    `Init*`, game boot/ROM/entry, first pump/job/draw/present, verdict and
    shutdown; bounded 256 records / 64 KiB; fresh run truncates stale content;
  - any open/write/limit failure is sticky, makes diagnostics unavailable, and
    forces final verdict FAIL before any `RESULT` output; no diagnostic write
    happens after final result output; failure chronology is preserved across
    runtime first-failure via `sssv_run_state_mark_diag_failure()`/`diag_first`.
- **Logging lifecycle fixed** in `switch/native/src/platform_logging.{h,c}` +
  `platform_switch.c`: one owner of socket/nxlink (no `PreInitPhase` call);
  records exact `appletSetAutoSleepDisabled` Result,
  `socketInitializeDefault()` Result and `nxlinkStdio()` fd/errno (errno
  normalized to 0 on successful fd); closes owned nxlink fd before
  `socketExit()`; partial nxlink failure releases the socket immediately and is
  not double-cleaned; auto-sleep restored only if acquired; startup continues
  without nxlink (logging failure is not classified as a rendering failure).
- **Build identity/provenance fixed:** native target now compiles the actual
  build ID and both pins; CMake/build script validate `BuildId`
  (`[A-Za-z0-9._-]{1,64}`) and 40-hex pins; effective build ID computed per
  configure; stdout/console/path args sanitized; `--run-id` parsed/validated
  once for header, notes, `RUN_ID`, `HOLD_START`. Diagnostic NACP title is
  `SSSV-NX (native diag)`, short `SSSV-NX diag`, version `0.1.0-m04a-diag`.
- **HIL:** added exact read-only `READ_FILES` entry
  `/switch/sssvnx-game/native-diag.log` (write-denied, game folder
  non-listable, ROM/save denied); test suite now 48 scenarios (30/30
  self-check unchanged). No recovery-flow changes.

## Diagnostic artifact identity

Built fresh in `out/native/build-m04a-diag` via
`pwsh switch/native/tools/build_native.ps1 -BuildDir out/native/build-m04a-diag -LinkGame -Diagnostic -BuildId m04a-diag-20261214 -Jobs 8`:

```text
SSSVNX_BUILD_NATIVE=ON
SSSVNX_NATIVE_LUS=ON
SSSVNX_NATIVE_LINK_GAME=ON
SSSVNX_BUILD_GAME=OFF
SSSVNX_NATIVE_OVERLAY2_LINKED=OFF
SSSVNX_NATIVE_DIAGNOSTIC=ON
SSSVNX_NATIVE_BUILD_ID=m04a-diag-20261214
AUDIT phase=native result=PASS map=sssvnx-native.map bytes=14541717
nm -u = 0; ELF64 DYN AArch64; userAppInit called after fs* init in __appInit
```

| Artifact | SHA-256 | Bytes |
|---|---|---:|
| `out/native/build-m04a-diag/sssvnx-native.nro` | `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF` | 12,324,920 |
| `out/native/build-m04a-diag/native/sssvnx-native.elf` | `CD8A8A510ED98A77E933828BB7A3629A518DAD5251BC7C2E4E64EF8EE9E6A366` | 26,896,864 |
| `out/native/build-m04a-diag/sssvnx-native.map` | `B6CB40DDE181A0576AB388FAFE085A809198013C4AB8F9E28E1034CD1872B63A` | 14,705,997 |
| `out/native/build-m04a-diag/sssvnx-native.nacp` | `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242` | 16,384 |

Local manifest: `out/native/build-m04a-diag/DIAGNOSTIC_MANIFEST.txt`; build log
`out/native/m04a-diag-build2.log`; evidence under
`out/native/build-m04a-diag/evidence/`.

Frozen title artifact remains unchanged:
NRO `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE`
(12,312,632 B), ELF `CDBEFA39...C1FE` (26,816,208 B), map `9908BE5D...F62C`
(14,688,430 B). Legacy Recompile/RT64 evidence untouched.

## Verification

- TDD RED commit `bec4097`: `startup_diag_test` 66/41, `platform_logging_test`
  54/33, `run_verdict_test` 26/5 failures before implementation.
- GREEN host suite (MSVC x64; commands in `switch/native/tests/README.md`):
  `gfx_translate` 68/0, `sprite2d_path` 200/0, `sched_core` 38/0,
  `run_verdict` 35/0, `dma_contract` 32/0, `overlay_dispatch` 4/0,
  `f3dex_accept` 22/0, `startup_diag` 91/0, `platform_logging` 61/0.
- HIL: `python -m unittest discover -s tools/hil -p "test_*.py"` 48 tests OK;
  `python tools/hil/switch_hil.py self-check` 30/30 PASS.
- Three fresh-context ECC reviews (`cpp-reviewer`, `security-reviewer`,
  `code-reviewer`) found two blocking issues and several medium/low issues
  (late-write false PASS, build-ID injection/stale cache, fail-open
  uninitialized/invalid config, stale nxlink errno, malformed repeat init
  ownership loss, failure chronology, partial LUS cleanup, sanitization,
  run-id consistency, tests README); all were fixed and the affected tests/
  build rerun. Artifact includes the final review fixes.

## The exact boundary

**The old frozen NRO launched and stayed black with no markers.** The new
diagnostic artifact distinguishes: pre-`userAppInit`/libnx or diagnostic-FS
failure (no fresh `RUN=` header), static-constructor hang (`PREMAIN` only),
platform/logging failures (`SOCKET_*`/`NXLINK_*` values), each libultraship
Init* step, game ROM/boot, and first-frame pump/job/draw/deko3d-present
(`FIRST_GRAPHICS_PRESENT` is recorded only after
`DrawAndRunGraphicsCommands` returned true, i.e. after `dkQueueSubmitCommands` +
`dkQueuePresentImage` + `dkQueueFlush`). The `--seconds`/stall watchdogs still
cannot interrupt a blocking main-thread call; no forced termination/watchdog
silo was added; the 300 s host HIL bound remains external. Full checkpoint
semantics, ranked hypotheses, upstream research and the hardware procedure are
in [`m04a/startup-diagnostics.md`](m04a/startup-diagnostics.md).

## Immediate next action (one)

**Run one bounded title-only hardware diagnostic session with the reviewed
artifact** `out/native/build-m04a-diag/sssvnx-native.nro`
(SHA `1CA4790D...FC2BF`) exactly as in `docs/m04a/startup-diagnostics.md` §10:
unique run ID, args `--seconds=240 --stall-seconds=30`, 300 s host bound,
native `nxlink` via `switch_hil.py nxlink-run --ensure` to
`/switch/sssvnx-game/sssvnx-native-diag.nro`, then read
`/switch/sssvnx-game/native-diag.log` and classify the last completed
checkpoint. Do not repeat the frozen title run, deploy any other artifact,
attempt gameplay, enable overlay 2 or enable audio, and claim no frame/title
until hardware evidence establishes it.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native
  nxlink, bounded watchdog (60-600 s), isolated save, netloader restore. No
  firmware, bootloader, NAND, sysmodule, clock or HIL-permission change. A new
  explicit owner stop is obeyed immediately.
- Owner-authorized recovery/restart/unlock/close/restore is performed by the
  harness (`switch_ready`/`switch_reboot`) without human confirmation. Only
  report a physical blocker after bounded recovery with the exact reason.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not proof of sleep. Always clear input after failures.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
