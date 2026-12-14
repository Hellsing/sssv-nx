# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route - production path since
ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized,
HIL §5.1; **D-79 console restart prohibited without fresh explicit owner
instruction**).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete
(overlay 2 open), N05 Sprite2D host proof 200/200, N06 host oracle, N07
deferred by owner, **N08 first native hardware frame NOT achieved.**

Session 17 (2026-12-14, hardware + host) executed exactly one bounded run of
the unchanged reviewed candidate `out/native/build-m04a-textfix`
(`m04a-textfix-20261214`, NRO `04F3E6B3...18BFD`, re-hashed byte-identical
to manifest; frozen artifacts unchanged) as `m04a-textfix-20261214-2023-1`,
with no `--rom=`, `--seconds=60 --stall-seconds=30`, timeout 90 s,
`--no-restore`, no input/ROM/save transfer, on-card SHA matched. It
**hardware-validated the session-16 language-text endian fix**: live markers
completed overlay1/title_init/font_init/language work, including
`SSSV_NATIVE_TRACE overlay1_frame enter/pre_title/done`,
`title_init enter/font_enter/font_init dma_enter/dma_done/rnc_rc=0/font_done/
images_done/lang_done/copy_enter/done/return`,
**`SSSV_NATIVE_TEXT language=2 messages=20`**, and
**`SSSV_NATIVE_OVERLAY_FRAME return id=1`**. Then the main pump accepted and
translated the first genuine F3DEX graphics task (`SSSV_NATIVE_GFX
ucode=f3dex bytes=208 flags=0x63`, `GFX_TASK seq=1 microcode=f3dex bytes=208
packets=28 used_words=98 sprite_draws=0 sprite_rects=0 arena_peak=98`), and
entered `DrawAndRunGraphicsCommands` from pump call=2. Two warnings appeared:
`ImportTexture: null texture address for tile 0 (both TMEM slots empty)` and
`deko3d: shaders/deko3d/default.shader.glsl not in the archives, using the
built-in template`; then output stopped. No `PUMP call=2 rc`,
`FIRST_GRAPHICS_PRESENT`, 10 s `PROGRESS`, `RESULT`, or `APP_EXIT`; nxlink
timed out at 90,167.58 ms (exit 1, `timedOut=true`, `processLeaked=false`,
`inputCleared=true`, `failureCategory=timeout`). No new crash/fatal report
(newest `2026-12-11T07:16:32Z`). No frame/title rendered is claimed; the first
task has `sprite_draws=0`, so Sprite2D on-console execution remains unobserved.

`native-diag.log` (3,148 B, SHA `048C8ADB...AC77`, 54 records) ends at
`FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56`; `native-boot.log` (2,624 B,
SHA `BE623269...2E89`, 42 records) ends `MAIN_ENTER`. Runner capture and a
pre-close delayed read (20:22:54Z) returned HTTP 404 for both logs while the
hung app remained foreground. The identified hung project NRO was closed with
the verified **non-restarting** `close-app` path
(`recovery-20261214-202257-lftl`: two unavailable/`TransientError` frames,
HOME, active frame, X, dialog frame, A, verified HOME frame 156,921 B SHA
`FA79050C...F4A4F`; `state=closed`, `ok=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 20,617 s). A post-close delayed read under
`hil.device_lock` at 20:23:04Z recovered both logs with exact BUILD/RUN.
Final read-only snapshot `final-status.json` recorded uptime **20,721 s**
continuous, battery 41 %, charging true, controllerAttached true (virtual/HOME
observation), FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0; device lock absent,
port 28771 free, nxlink gone, no new crash/fatal. Uptime chain continuous:
20,451 (`auth-status.json` 20:20:11Z) -> 20,458 (`status-before.json`) ->
20,483 (`ready` 20:20:43Z) -> 20,617 (close-app) -> 20,721 (final). **No
restart occurred; no ROM/save transfer; legacy save untouched.** Console left
on HOME; Sphaira/netloader restoration NOT PERFORMED (`--no-restore`).

Preflight: auth 401/200; FW 22.5.0 / Atmosphère 1.12.2 / sys-autopilot 1.6.0;
battery 40 %, charging false then true; lock absent/port 28771 free; read-only
screenshot `session17-preflight-202011-288307.jpg` 156,295 B SHA
`804839F9...41BE3` (`out/hil/runs/shot-20261214-202011-9zp0/`); metadata-only
ROM hash under lock matched local `/switch/sssvnx-game/rom.z64` SHA-256
`b125bf0d...ba473`, size 8,388,608; baseline logs matched session-16 hashes;
newest crash/fatal mtime 1796973392. `ready --no-reboot --timeout 180` at
20:20:43Z returned `ok=true`, `canTransfer=true`, `state=netloader-ready`,
probe reply `626f6f746e78`, `restartAuthorized=false`, `inputCleared=true`,
HOME->A; run launched without `--ensure` re-probe. Evidence:
`out/hil/evidence/session17-preflight/` and
`out/hil/runs/m04a-textfix-20261214-2023-1/`.

**Analysis / blocker.** Title init completed and the overlay returned, so the
session-16 little-endian language-text defect is hardware-validated as fixed
on the US run. The next blocker is inside the first
`DrawAndRunGraphicsCommands` before presentation. The ImportTexture null-tile
warning is from `Interpreter::Run` (consistent with the first small combiner
task / untextured `D_801582C0` path); the deko3d default-template warning is
from `BuildShader` -> `LoadTemplate` during shader program creation. Release
libultraship logging is `warn`, hiding pinned deko3d INFO milestones, and the
pinned method runs six stages in one call; therefore prism template
processing, the unbounded `ShaderCompiler::Get` wait for the single uam worker
(`uam::init(true)`/`uam::compile`; worker thread has 8 MiB stack, priority
0x3B; `threadStart` result ignored and `mStarted=true` set regardless), and
later draw/EndDraw/EndFrame/present cannot be distinguished. **R50** records
this open first-draw blocker.

Post-run diagnostic-only instrumented candidate (production path unchanged):
TDD commit `563a55c` (RED: `startup_diag_test` 91/2 expecting 59 checkpoints;
`gfx_draw_stages_test` C1083 missing header) -> `92de3ef` (GREEN): new
`switch/native/src/gfx_draw_stages.h` mirrors the pinned public call order
(mouse `StartFrame`, `Gui::StartDraw`, `Interpreter::StartFrame`,
`Interpreter::Run`, `Gui::EndDraw`, `Interpreter::EndFrame`) with an
entry/return trace callback; diagnostic builds (`SSSVNX_NATIVE_DIAGNOSTIC=1`,
now CMake-defined when option ON) call it in `gfx_submit.cpp` and emit one-shot
stdout `SSSV_NATIVE_GFX_STAGE <name>` lines plus 12 durable
`FIRST_GRAPHICS_STAGE value=<stage> extra=<sequence>` records for the first
draw only (no per-frame logging after the first draw); `lus_platform.cpp` diagnostic builds call
`Context::InitLogging(spdlog::level::info, spdlog::level::info)` and print
`SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`, exposing pinned deko3d
`renderer initialized`/`uam ready`/`compiled ... shader` INFO lines.
Production builds keep the pinned direct call and warn log level. Host final:
19 native suites **1,520/0** (`gfx_draw_stages_test` 5, `startup_diag_test`
91), `rom_identity_test` 11/0, validator 21 OK, HIL offline 71 OK, self-check
31/31 PASS. New candidate **built/audited but NOT DEPLOYED**:
`out/native/build-m04a-drawtrace` (build `m04a-drawtrace-20261214`, source
`563a55c` + `92de3ef` on base `77c9d18`): NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`
(12,345,400 B), ELF
`A3E540CED176C9E30063E29372B60B13AF23FFF417B9FD82758584CB749E36D3`
(27,556,368 B), map
`D56CB0E0636402E7549623988FC520DD149B2139DFE7EF48EE9CB1F419EBEB5D`
(14,750,172 B), NACP `A319F8C6...B378`, manifest
`BD8B27D9B62CA774DC8D60784120FD55C95D9292ACA9F5450CB8D20513B4BCEB`
(8,564 B); artifact audit PASS errors=0 (`mapped=0xF7B000`, rela 74,
relr_entries 805, relr_targets 30,903); link audit PASS bytes=14,585,325;
`nm -u` 0; disassembly confirms info-level InitLogging args and markers. **No
second hardware launch in session 17.** N08 remains **OPEN**.

Known open items recorded in `docs/RISKS.md`: **R47** - staged shared
`load_level_text_data` hardcodes 350 offsets / 7000 data s16 (current linked
overlay-1 callers correct; pinned overlay2/UI callers use 200/6016; overlay2
is OFF) - parameterize or patch callers with 200/6016 tests before overlay-2/UI
enablement; **R48** - native LUS EEPROM `./default.sav` (expected
`/switch/sssvnx-game/default.sav`) is cwd-relative and outside the HIL
isolated-save policy/legacy-save guard; session 16/17 absence of `reset all
data` lines is consistent with readable prior native EEPROM state (inferred;
HIL did not stat/read saves) - add explicit approved/isolated path or guard
before M07 persistence; **R49** - zero-message success leaves trailing
`messages[]` offsets stale (US forces `LANG_ENGLISH=2`, 20 messages; session-17
`m04a-drawtrace` rebuild did not change the text helper) - fix before
EU/other-language use; **payload-boundary limitation** - decoder validates
with `decompressed_size=40400` (allocation capacity) instead of actual
decompressed 8,000 B; current US workload safe, pass true decompressed length
in a future rebuild; **R50** - first-draw stall inside
`DrawAndRunGraphicsCommands`, diagnostic-only stage/INFO instrumentation
candidate `m04a-drawtrace` built/not deployed. Local ROM-derived
`out/native/evidence/session16-analysis/*.bin` files stay uncommitted.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`.
The owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path. Session 17 used `ready --no-reboot --timeout
180` (`ok=true`, `canTransfer=true`, `restartAuthorized=false`), one bounded
`nxlink-run --no-restore`, and one verified non-restarting `close-app` that
succeeded; **no restart was performed** (uptime continuous 20,451 -> 20,458 ->
20,483 -> 20,617 -> 20,721 s). Console is now on HOME from verified close-app;
netloader restoration was NOT PERFORMED.

## Session 17 evidence and console state

- **Starting HEAD** `77c9d18acf83710c256b825e9ea735da4e4438fd` clean; source
  commits `563a55c` (test) -> `92de3ef` (instrumentation) plus docs commit;
  pins clean (`mkst/sssv` `1ed404c...09e3`, `libultraship-nx`
  `90af8e5...a4bc`, Shipwright reference `ac8b23a...80ac`); frozen artifacts
  unchanged (textfix, inputfix2, rompath, symfix, session-11/10, title,
  legacy oracle, C0). Reviewed textfix hashes matched manifest exactly.
- **Preflight:** auth 401/200; FW 22.5.0 / Atmosphère 1.12.2 / sys-autopilot
  1.6.0, battery 40 %, charging false (true at ready), uptime 20,451 s
  (`auth-status.json` 20:20:11Z), 20,458 s (`status-before.json`); read-only
  screenshot `session17-preflight-202011-288307.jpg` 156,295 B
  `804839F9...41BE3`; lock absent/port 28771 free; metadata-only ROM hash
  under lock matched local `b125bf0d...ba473`/8,388,608; baseline logs matched
  session-16 hashes (`1D40...AB4C`, `E07A...5CA9`); newest
  crash/fatal mtime 1796973392 (`2026-12-11T07:16:32Z`). `ready --no-reboot
  --timeout 180` at 20:20:43Z: `ok=true`, `canTransfer=true`,
  `state=netloader-ready`, reply `626f6f746e78`, `restartAuthorized=false`,
  `inputCleared=true`, uptime 20,483 s; run launched without re-probe.
- **Run:** `m04a-textfix-20261214-2023-1` 20:21:10Z-20:22:41Z, remote
  `/switch/sssvnx-game/sssvnx-native-textfix.nro`, args
  `--seconds=60 --stall-seconds=30` + runner run ID once, timeout 90 s,
  `--no-restore`, no input plan/ROM/save; on-card SHA matched local. Live
  output full text in `out/hil/runs/m04a-textfix-20261214-2023-1/
  nxlink.stdout.log` (3,621 B `2998322D...80A1F6`); `nxlink.stderr.log` 0 B;
  `result.json` 4,078 B `3033DDE5...33317`.
- **Diagnostic traces (post-close delayed read at 20:23:04Z):**
  `native-diag.log` 3,148 B `048C8ADBE54A118B76C8E1CA9ECB9BF2A3FDB3A5C1F09C957B0239F71991AC77`
  (54 records, `BUILD=m04a-textfix-20261214`,
  `RUN=m04a-textfix-20261214-2023-1`, ends
  `FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56`); `native-boot.log` 2,624 B
  `BE623269ED78DAE935E7FEF62CD8A4C49E6313A1F00BBBE7978B1231BC342E89`
  (42 records, ends `MAIN_ENTER`). Immediate capture and pre-close delayed
  read at 20:22:54Z were 404, preserved in `result.json` and
  `delayed-read-attempts.txt` (741 B `60829168...D7117D`).
- **Post-run:** verified non-restarting `close-app`
  (`recovery-20261214-202257-lftl`) succeeded (`state=closed`, verified HOME
  frame 156,921 B `FA79050C...F4A4F`, `inputCleared=true`, no restart);
  `final-status.json` uptime 20,721 s continuous, battery 41 %, charging true,
  controllerAttached true virtual/HOME; lock absent/port free/nxlink gone
  (host observation `out/hil/evidence/session17-postrun/observation.json`
  481 B `BD58EB73...DEC5E6`);
  `final-crash_reports.json` / `final-fatal_reports.json` /
  `final-fatal_errors.json` no new report. No ROM/save transfer, legacy save
  untouched; no `reset all data` lines (consistent with readable prior native
  EEPROM state/magic, inferred; no save-persistence claim; R48 open). `connected=0x0F`
  reflects LUS four-port objects, not physical pads.
- **Current console:** HOME after verified close-app; netloader restoration
  NOT PERFORMED; safe non-restarting readiness must be established before next
  run.

## Next action (one)

Establish non-restarting readiness (`ready --no-reboot --timeout 180`; the
console is on HOME after verified close-app; **never restart under D-79**;
stop and report if safe readiness cannot be established). If positive
(`canTransfer=true`; do not re-probe), run exactly one bounded hardware
experiment of the fresh-context-reviewed, not-yet-deployed diagnostic
candidate `out/native/build-m04a-drawtrace/sssvnx-native.nro`
(`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`, build
`m04a-drawtrace-20261214`, unchanged; no rebuild) to remote
`/switch/sssvnx-game/sssvnx-native-drawtrace.nro`, fresh unique run ID, exact
`--sha256 591F161A...8072`, args `--seconds=60 --stall-seconds=30` (no
`--rom=`), `--log-path /switch/sssvnx-game/native-diag.log`, host timeout 90 s,
`--no-restore`, no input plan, no ROM/save transfer, no retry. Expect
`SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`, deko3d `renderer
initialized`/`uam ready`/`compiled ... shader` INFO lines, one-shot
`SSSV_NATIVE_GFX_STAGE ...` markers around the first draw, and
`FIRST_GRAPHICS_STAGE` durable records; the last stage/log line localizes the
hang. Preserve raw/delayed logs; if hung, use verified non-restarting
`close-app` then delayed read; claim no frame/title without hardware content
evidence.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.**
  D-79; automatic recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL; metadata-only `hash_file` on
  approved write paths is permitted (response returns `hash`, ignores
  `expected`; compare locally).
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure`.
- Both native diagnostic logs can be HTTP 404 immediately and become readable
  later; sessions 16/17 showed they may remain invisible until the hung app is
  closed via verified non-restarting `close-app`. Re-read exact approved paths
  under explicit `hil.device_lock` after closure; preserve initial 404
  evidence.
- `--no-restore` skips netloader restoration but still captures diagnostics and
  clears input. A clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`;
  exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot do not identify foreground or
  sleep state and never authorize restart. A hung foreground project NRO may
  be closed only through the verified non-restarting `close-app` path.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
