# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs plus the session-42
normal-mode matrix documented in `docs/HIL.md` §5.1/§5.3; **D-79 console restart prohibited
without fresh explicit owner instruction**).

Session 42 (2026-12-17 UTC): fixed the owner-reported standalone manual launch defect and
trademark fade/flicker regression, hardened launch/exit/HIL/security with independent reviews,
built and audited a fresh production NRO, and completed the hardware launch/exit/fade/BANK SELECT
matrix A-F without restarting the console. Starting HEAD was
`25f4616fe4ca82a9cfe978f3c43606e8b7b2eda8`; pins unchanged (`mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`ebc73bafaa2d0db882be5a9da3d30d8d76f079ec`; no SDK change). Frozen baseline
`out/native/build-m04a-sdkfinal-s42/sssv-nx.nro`
`0F798824D2C53E32B6DD0684F9FB3763D479BE50318738F8689E64E9FFD34C0B` re-verified unchanged.

### Session 42 commits (main)

`07363d4` fade layout RED; `3b314c8` fade staging fix; `525669a` fade endpoint pin;
`9d654db` standalone launch/exit semantics RED; `bbec553` bounded HIL arg RED;
`c9b160e` strict bounded HIL grammar + `normal_launch.py`; `5dccf9e` separate normal/bounded
launch/exit (normal no deadline, strict parser, Minus+ZR, applet window exit, user/platform exit
verdicts, 64-bit main counters, `native_exit.c/.h`); `0b9f36c` observer fail-closed RED;
`cefd129` observer finalize fresh-log re-derivation GREEN; `a304677` launch-arg clearing RED;
`4950cf5` launch-arg clearing GREEN; `3aa5f83` exit mask RED; `22b6995` exit mask GREEN;
`628ea76` verdict/HIL boundary tests; `0184958` fade semantic/drift test hardening RED;
`de76f16` duplicate transformed-lookup rejection GREEN; `a6d4e11` launch wiring/64-bit contract
RED; `414ba5b` R-mask/poll-order RED; `288db02` exit chord N64-R suppression + 64-bit scene
formatter + HID init ownership + diag run-id/64-bit/dead-code fixes; `45132ed` shared HIL game
grammar RED; `1451617` normal-launch capture/input/terminal evidence RED; `6fa14c1` shared
grammar + normal-launch safety GREEN; `b6310c6` unsafe path override RED; `1b2bf96` path
validation/ROM header sanitization/sticky failure reason GREEN; `8a2dbd9` test README refresh;
plus the final docs/evidence commit.

### What changed

- **Launch modes (`native_args.c/.h`, `native_main.cpp`, `run_verdict.c/.h`, `platform.h`)**:
  no-argument invocation is normal interactive mode with no native deadline/stall window; explicit
  `--seconds=1..3600` is bounded test mode (stall `2..3600`, default 20). Strict parser rejects
  malformed/zero/duplicate/conflicting/unknown/overlong/unsafe-path arguments as
  `SSSV_LAUNCH_INVALID`, clearing every parsed field. `--rom`/`--assets` are structurally validated
  (`sdmc:/`, no traversal/dot/empty segment/backslash/control bytes) and HIL production/generic
  game path rejects overrides. Normal mode passes only on explicit `user-exit` or `platform-exit`;
  bounded passes only on `bounded-deadline` (`ok`); early user/platform exits fail closed. New
  stdout/durable markers: `SSSV_NATIVE_MODE mode=...`, `SSSV_NATIVE_EXIT_REQUEST reason=...`,
  bounded/normal verdict reasons. Diagnostic RUN identity uses the same `sssv_diag_parse_run_id`
  as the durable header; invalid launches skip game report.
- **Exit chord and HID (`native_exit.c/.h`, `platform_switch.c`, `platform.h`,
  `controller_bridge.cpp`, `lus_platform.cpp`)**: Minus+ZR held for 20 consecutive main-loop polls
  requests clean exit; pure host-tested mask predicate; poll runs before each frame input pump;
  platform init owns one SDL-compatible `padConfigureInput(8, HidNpadStyleSet_NpadStandard)` +
  pad initialization before LUS/SDL (poll never reconfigures HID); while the chord is held the
  input bridge strips N64 `R` (`0x0010`) from all published pads (A/Start preserved; R returns on
  release). `sssv_native_lus_running()` reads `window->IsRunning()` without a second
  `appletMainLoop()`. `g_game_frames` and scene-marker frame formatter are 64-bit.
- **Fade (`stage_game_sources.py`, `test_intro_trademark_fade.py`)**: staged native lookup is
  exactly `spC7 = 0xFF - gSineTable[D_80299E08_63D4A8 - 159];` (source line 932 in final stage),
  preserving counters/duration/alpha/transitions; fail-closed duplicate/drift checks; semantic
  tests evaluate the monotonic 247..0 curve and first zero at counter 244; pin-dependent tests
  skip cleanly on clones without the out-of-tree checkout. No SDK change.
- **HIL (`nxlink_runner.py`, `production_run.py`, `normal_launch.py`, `mcp_switch_server.py`,
  `rom_loader.c`)**: shared strict `validate_game_launch_args` for canonical game launches;
  final serialized args capped at 255 bytes; generic game NXLink launch requires bounded args
  unless explicit `normal_mode=True` (reserved for `normal_launch.py`); MCP args maxLength 255.
  `normal_launch.py` (NXLink normal-mode observer, distinct from physical manual launch) requires
  exact normal-mode/run_id line, unique exact exit/verdict/SSSV_NATIVE_RESULT/RESULT/APP_EXIT
  tokens, re-derives all evidence from the fresh final log, takes a fresh guarded screenshot
  before one 1800 ms Minus+ZR tap, refuses taps in bounded/unknown mode or after capture failure,
  and records `restorePerformed=false`, `restoreRequired=true`, `failureRecoveryRequired`.
  ROM header/name/country prints are sanitized to printable ASCII; validation errors no longer
  echo rejected token values.

### Verification (session 42, host/offline)

- Native Python discovery **191 tests OK** (`out/native/evidence/session42/native-python-tests.txt`);
  HIL **178 tests OK** (`hil-tests.txt`); `switch_hil.py self-check` 37/37; hygiene PASS
  references=0 broken_links=0.
- MSVC README suites PASS (`host-suites.txt`): gfx_translate 173/0, sprite2d 246/0, sched 38/0,
  run_verdict 82/0, dma_contract 32/0, overlay_dispatch 4/0, f3dex 22/0, startup_diag 93/0,
  platform_logging 61/0, platform_diag_store 66/0, boot_diag 104/0, early_boot_sequence 76/0,
  native_args 386/0, native_exit 75/0, native_policy 537/0, controller_bridge 29/0,
  boot_store 36/0, control_core 42/0, text_compat 80/0, gfx_draw_stages 5/0,
  native_snapshot 118/0; audit_artifact Python tests 9 + 23 OK.
- WSL GCC ASan/UBSan `build_scene_observe_host_test.py` **64/0** (64-bit frame formatter);
  framebuffer readback host **131/0** + `NEGATIVE_CONTROL: PASS legacy naive framebuffer copy rejected`.
- TDD RED/GREEN logs: fade-tests-red/green 7/7, normal-launch-red/green + harden-red/green 13/13,
  launch-contract-red/green 4/4, native-args-red/green 343->386, native-args-path-red/green,
  controller-bridge-red/green 29/0, nxlink-game-red.txt; mutant threshold-19 negative control
  fails `RESULT: FAIL checks=75 failures=2` (`mutant/native-exit-mutant-result.txt`).
- Independent ECC reviews: `architect`, `cpp-reviewer`, `code-reviewer`, `security-reviewer`,
  `tdd-guide`; all findings/dispositions in `out/native/evidence/session42/reviews.md`.

### Final artifact and audits

Fresh production candidate `out/native/build-m04a-launch-prod-s42-r2` (build ID
`sssv-nx-20261217-s42-launch-prod-r2`, `DIAGNOSTIC=OFF`, `LINK_GAME=ON`,
`OVERLAY2_LINKED=ON`, fresh stage `out/native/staged/sssv-launch-prod-s42-r2`, clean pins):

| Artifact | SHA-256 / bytes |
|---|---|
| `sssv-nx.nro` | `19E6ABB70EC76338B09C392C5C803F68CD2BDCB82793EF1D65047C8748E87530` / 13,561,099 |
| `native/sssvnx-native.elf` | `CFFC6AE88A793C03D38F95DA7E56383715B2A6C9E47B9E6D94922226794D4EE5` / 34,525,232 |
| `sssvnx-native.map` | `306EDD558ECDDE35ACFF0714224A1111A7B439B9A5C3A573168ADBE61D4EC389` / 16,499,883 |
| `sssvnx-native.nacp` | `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88` / 16,384 |

Link audit PASS bytes=16309611; UAM isolation PASS 13/0 trace absent; full-native artifact audit
PASS errors=0 nro_bytes=13561099 mapped=0x1171000 rela=638 relr=984/32738; `nm -u` 0; staged
fade line verified; baseline unchanged.

### Hardware matrix (D-79, no restart; uptime continuous 245,207 -> 246,259 s)

Full detail: `out/native/evidence/session42/hardware-run-summary.md`,
`out/native/evidence/session42/launch-matrix.md`, raw copied runs under
`out/native/evidence/session42/hardware/`, original raw runs under `out/hil/runs/`.

- **Preflight**: `switch_hil.py ready --no-reboot --timeout 180` ->
  `recovery-20261217-104613-5ncr`, `ok=true`, `canTransfer=true`, `state=sphaira-visible`,
  `screen=sphaira`, uptime 245,207 s, `restartAuthorized=false`.
- **A — Normal launch**:
  - True manual Sphaira UI launch `manual-20261217-s42-launch2` (file manager `/switch/sssv-game`,
    `sssv-nx.nro` selected, A -> “Starte sssv-nx.nro?” confirmation -> A; no nxlink host args):
    title/PRESS START capture at ~32 s (`title-032s-105950-653446.jpg`, 124,234 B); newscaster
    captures at ~74 s (`pre-exit-110023-255281.jpg`, 493,815 B; live
    `manual2-newscaster-live-110037.jpg`); durable `native-diag.log` 3,739 B
    `DDC44178...10470`: `BUILD=sssv-nx-20261217-s42-launch-prod-r2`, `RUN=unset`,
    `ARGV0=sdmc:/switch/sssv-game/sssv-nx.nro`, `RUN_ID=unset`, `EXIT_REQUEST=user-exit`,
    `PRECHECK_REASON=user-exit`, `VERDICT_NAME=PASS`, `FIRST_FAILURE=user-exit`, `VERDICT=1`;
    loop `FIRST_GAME_FRAME_ENTER`->`EXIT_REQUEST` **94.111 s** (not the old 5 s cutoff); operator
    finished clean Minus+ZR exit after helper hit known temporary diag 404 while app held log;
    first single-A attempt safely stopped on confirmation dialog with unchanged diag and skipped
    chord (`manual_attempt1/`).
  - Automated NXLink normal observer `nxlink-20261217-s42-normal`: PASS, elapsed 40,036.06 ms,
    `mode=normal seconds=0 stall_seconds=0`, pre-exit screenshot, 1800 ms Minus+ZR tap at
    36,471.33 ms, `VERDICT PASS reason=user-exit`, `SSSV_NATIVE_RESULT PASS`, `RESULT: PASS`,
    `APP_EXIT=clean`, 3018 frames_run/1213 game_frames, observerComplete=true.
- **B — Bounded NXLink**: `nxlink-20261217-s42-launch-prod` args 120/30, canonical path,
  on-card SHA matched, elapsed 125,667.04 ms, nxlink exit 0, PASS/clean, 6386 presented/0
  failed, PRECHECK PASS reason=ok frames_run=8215 game_frames=6386.
- **C — Trademark fade**: source-staged exact curve + semantic tests; bounded fade runs
  `nxlink-20261217-s42-fade`/`-fade2` (60 s PASS) capture full frame24 (173,290 B
  `9EF35451...BE018D`, mean R ~45.3) and dim fade frame244 (58,479 B
  `F76B7FA8...6B317A`, mean R ~8.6); manual early captures add dim sample 82,305 B mean R 20.0;
  new overlay_state=4 marker at frame245 timer=260 vs old baseline frame261 timer=260.
- **D — Title/PRESS START**: bounded production stages `title_screen` frame1086 122,299 B
  `6D5ED1AC...1A5789` and `press_start` frame1086 120,297 B `40D3112B...5ABD75`, both
  sceneVerified; manual title-032s screenshot shows title/PRESS START.
- **E — START -> BANK SELECT**: `nxlink-20261217-s42-launch-int` PASS elapsed 125,535.66 ms;
  PLUS 100 ms tap at 36,139.66 ms -> ready frame1086 -> startBit frame1104 pad4096(0x1000) ->
  transition frame1105 state10 -> pending frame1136 -> overlay2 frame1137 (src2 overlay_state2
  level36); `FB_SYNC ok fnv=E8FDE225`; `fb_cpu=coherent`, `fb_sync_ok=1`, 6382 frames/0 failed;
  post_start 110,484 B `C01C31A0...FE764` sceneVerified shows BANK SELECT; observerComplete=true.
- **F — Clean exit + restores**: every bounded/normal/manual run ended cleanly (`APP_EXIT=clean`
  or durable `VERDICT=1` after manual user exit); input cleared; all restores non-restarting
  `ok=true`, `state=netloader-ready`, `screen=home`, `canTransfer=true`, `inputCleared=true`,
  `restartAuthorized=false` (`recovery-20261217-104830-nnu8`, `-105058-fjlg`, `-105225-nsie`,
  `-105355-50tp`, `-105502-iqdx`, `-110327-hoc5`). Final on-card NRO SHA verified
  `19e6abb70ec76338b09c392c5c803f68cd2bdcb82793ef1d65047c8748e87530` (13,561,099 B); final
  status uptime 246,259 s, battery 100 %, firmware 22.5.0/AMS 1.12.2, no restart.

### Residual risks / not verified

- Named-human visual/N08 acceptance is **NOT VERIFIED**; agent-inspected captures are recorded as
  observations only. R65 output-aspect policy (2D pillarbox vs 3D/fullscreen margins) remains
  open; no aspect change.
- Accepted/documented review residuals (`reviews.md`): guest OS thread quiescence before LUS/SDL
  teardown on arbitrary normal exit; diagnostic-build long normal-mode note cap; full-file
  console ROM hash for manual `--rom=` overrides; automatic close-app/restore inside
  `normal_launch.py` (operator performs non-restarting restore/close-app); frame-cadence-dependent
  single-shot 1800 ms exit chord.
- R56, R59 CmdType89, R60, R64 remain open; R55/R63 resolved previously.
- The manual capture helper's temporary HTTP 404 while app held `native-diag.log` is existing HIL
  behavior; the operator completed exit via fresh screenshot + CLI press and durable log read.

### Next action (one)

Obtain named-human visual/N08 review of the Session 42 hardware captures (manual launch
title/PRESS START, trademark fade samples, bounded title/PRESS START, and START->BANK SELECT
`post_start` capture) and decide the R65 output-aspect policy. Do not restart the console under
D-79. Evidence: `out/native/evidence/session42/hardware-run-summary.md`, `launch-matrix.md`, raw
runs under `out/hil/runs/`.
