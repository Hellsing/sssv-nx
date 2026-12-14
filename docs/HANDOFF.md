# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route — production path since
ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized,
HIL §5.1; **D-79 console restart prohibited without fresh explicit owner
instruction**).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete
(overlay 2 open), N05 Sprite2D host proof 200/200, N06 host oracle, N07
deferred by owner, **N08 first native hardware frame NOT achieved.**

Session 15 (2026-12-14, hardware + host) hardware-validated the reviewed
`out/native/build-m04a-rompath` candidate (`m04a-rompath-20261214`, NRO
`F83568B8...F41DF`, unchanged) with **no `--rom=` override**: the compiled
default path loaded the verified US 1.0 ROM, and the session-14 priority
defect was eliminated (no `threadCreate`/`threadStart` fatal). `osInitialize`/
`func_80125950`/`init2` ran on the main thread; thread1 started the original
thread6, which executed `SSSV_NATIVE_ROM_HEADER offset=0x20 ... region=US`,
`osCreateScheduler cmdq=8 retrace=16.666ms`, `audio=disabled
reason=n07-deferred`, `SSSV_NATIVE_SCHED client=0 clients=1`, controller-init
path/EEPROM `reset all data - 3..0`, and the staged overlay-1 load wrapper
(`SSSV_NATIVE_OVERLAY load=1 state=linked entry=1`, `SSSV_NATIVE overlay=1
linked=native`; overlay code/data is linked, not DMAed, and overlay-1
entry/execution was not observed). Thread7/thread9 starts produced no fatal
but their execution was not directly observed in the deployed artifact.

Then output stopped: no `SSSV_NATIVE_PROGRESS` (10 s cadence), no graphics
task/frame, no RESULT/`APP_EXIT`; the host timed out at 90,193.94 ms
(`timedOut=true`, nxlink exit 1, `processLeaked=false`, `inputCleared=true`,
`failureCategory=timeout`). Fresh `native-diag.log` (3,021 B
`537238BC...769D84`, recovered delayed) ends at `FIRST_GAME_FRAME_RETURN
value=0` after `FIRST_GFX_PUMP_RETURN value=0`: the main thread completed
its first pump and then hung before 10 s progress/first graphics task. No
new crash/fatal report; screenshot HTTP 500 `0xe0ce`; one non-restarting
`close-app` attempt (`recovery-20261214-183835-d1s2`) failed closed
`state=screen-unverified` after one HOME escape, input cleared, no restart.

A source race on the executed normal boot path was confirmed and fixed: guest
thread6 `osContInit` called libultraship `ControlDeck::Init` (mapping/CVar
mutation) while the main pump called `WriteToPad`/`ReadToOSContPad`; the live
log showed `Could not open "./sssv-native.json.tmp" to save config` from that
path immediately before output stopped. This is the leading consistent
explanation for the main-loop hang, but the exact stalled point is not
directly observed (no crash/stack; thread7/scheduler state was unobserved in
the deployed artifact) and the next candidate's markers will confirm or
refute it. TDD `012a6c2` (RED link failure) -> `d40e7d3` (GREEN
`controller_bridge_test`) + hardening `8393c2c` (25/0): main-thread
`sssv_native_input_preinit` before game boot, guest init consumes only the
cached connected mask, preinit failure is fail-closed (`input-preinit`);
scheduler `threadStart` results are checked and partial create/start failures
cleaned up; missing `appletExit()` returns/sticky failures and token-table
returns added; boot-entry wrapper fails closed on synchronous sticky failure;
targeted live markers added (`SSSV_NATIVE_INPUT preinit`, `THREAD
create/start/setprio`, `SCHED threads/retrace/worker`, `OVERLAY_FRAME
enter/return`, `PUMP first_rc`).

New candidate **built/audited but NOT DEPLOYED** (supersedes the preserved
pre-hardening `out/native/build-m04a-inputfix` candidate):
`out/native/build-m04a-inputfix2` (build `m04a-inputfix2-20261214`, source
commits `012a6c2` + `d40e7d3` + `8393c2c`): NRO
`9345B401A553A995542B5852CED3FED036BE78F3E97F251C16679F25DE222046`
(12,341,304 B), ELF
`1BAFEB7AE55522F28B12208AAD8F641236B2BDF18A51711CD05E1A20541E16F4`
(27,001,168 B), map
`BE8AA554B0B016C4CA5B23F4A9A7E20848FDA768AD20B782AD71D158241CD373`
(14,746,238 B), NACP `A319F8C6...B378`, manifest
`7DFAA3AA4C81C38CE3FDDF8C441CA3F7B92383E59D4040FBE307B2A08DA6C42C`
(6,247 B). Host gates: 17 suites **1,454/0**, `rom_identity_test` 11/0,
validator 21 OK, full-native artifact audit PASS, link audit PASS, `nm -u` 0,
HIL offline 71 OK, self-check 31/31 PASS. N08 remains **OPEN**.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`.
The owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path. Session 15 used `ready --no-reboot
--timeout 180` (positive `canTransfer=true`, `restartAuthorized=false`), one
bounded `nxlink-run --no-restore`, and one `close-app` attempt that failed
closed after one HOME escape; **no restart was performed** (uptime continuous
13,430 s raw preflight -> 14,174 ready -> 14,277 raw post-run -> 14,356 raw
close-app -> 15,703 s raw final snapshot).

## Session 15 evidence and console state

- **Starting HEAD** `0d6a9e2cf27f2cc5ad57853c45f39fa348e480eb` clean; pins clean
  (`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`); frozen
  artifacts unchanged (rompath, symfix, session-11, session-10, title, legacy
  oracle, C0).
- **Candidate validation (pre-run):** `out/native/build-m04a-rompath` hashes
  matched manifest exactly; full-native artifact audit PASS; link audit PASS;
  `nm -u` 0; disassembly confirmed priority mapper used by `osCreateThread`,
  `osCreateScheduler`, `osSetThreadPri`; ELF contained new default ROM path and
  no old literal.
- **Preflight:** auth 401/200, FW 22.5.0 / Atmosphère 1.12.2 / sys-autopilot
  1.6.0; lock absent; port 28771 free. Metadata-only ROM hash under exclusive
  lock: `/switch/sssvnx-game/rom.z64` SHA-256 `b125bf0d...ba473`, size
  8,388,608, matched local verified ROM (`B125BF0D...BA473`, XXH3
  `912a068aadb0d0c5`); no ROM content returned/transferred. `ready --no-reboot
  --timeout 180` at 18:35:34Z: `ok=true`, `canTransfer=true`,
  `state=netloader-ready`, `restartAuthorized=false`, uptime 14,174 s, no
  input/navigation.
- **Single run `m04a-rompath-20261214-1836-1`:** 18:35:39Z-18:37:10Z; remote
  `/switch/sssvnx-game/sssvnx-native-rompath.nro`; on-card SHA matched local
  `F83568B8...F41DF`; args
  `--seconds=60 --stall-seconds=30 --run-id=m04a-rompath-20261214-1836-1`
  (runner appended run ID once; **no `--rom=`**); host timeout 90 s;
  `--no-restore`; no input plan/ROM/save transfer. Live output (full text in
  `out/hil/runs/m04a-rompath-20261214-1836-1/nxlink.stdout.log`, 1,882 B
  `49012EB0...1896C`) reached the markers listed above and then stopped after
  `SSSV_NATIVE overlay=1 linked=native`. `nxlink.stderr.log` empty.
- **Diagnostic traces (recovered delayed; initial runner capture and early
  delayed reads 404):** `native-diag.log` 3,021 B SHA
  `537238BC4FA89682064769E0B27834230814D0E5E0BA66B6499EB862E0769D84`
  (`BUILD=m04a-rompath-20261214`, `RUN=m04a-rompath-20261214-1836-1`, 52
  records `#0..#51`, ends `FIRST_GAME_FRAME_RETURN value=0` after
  `FIRST_GFX_PUMP_RETURN value=0`); `native-boot.log` 2,624 B SHA
  `34FD7F5DA9514C678C82B467D3A7D2D9E5970A2449E49D4E6F0C6E9DB704240E`
  (`BUILD`/`RUN` exact, 42 records `#0..#41`, `SD_MOUNT_RETURN value=0`,
  `CWD_INIT_RETURN value=0`, ends `MAIN_ENTER`; no shutdown flush because app
  did not exit). Both saved in the run directory with `.final-delayed`
  duplicates; initial 404 is preserved in `result.json`.
- **Raw run evidence:** `out/hil/runs/m04a-rompath-20261214-1836-1/`:
  `result.json` 4,078 B `A819DEDC...662BE`; `nxlink.stdout.log` 1,882 B
  `49012EB0...1896C`; `nxlink.stderr.log` 0 B `E3B0...B855`; `native-diag.log`
  3,021 B `537238BC...769D84`; `native-boot.log` 2,624 B
  `34FD7F5D...240E`; `post-run-status.json` 272 B `CD12CE6F...09DE`;
  `final-status.json` 249 B; `final-observation.json` 580 B;
  `final-crash-reports.json` 6,207 B; `final-fatal-reports.json` 263 B;
  `delayed-read-attempts.txt` 1,400 B. Preflight evidence at `out/hil/evidence/session15-preflight/` (ROM hash
  raw response, status, session-14 logs, ready output).
- **Post-run/cleanup:** no new crash/fatal report (raw `final-crash-reports.json`
  / `final-fatal-reports.json` newest mtime 1796973392 =
  `2026-12-11T07:16:32Z`); final observation at 19:01:05Z: nxlink process
  gone, device lock absent, port 28771 free, input cleared. Screenshot
  attempt failed HTTP 500 `0xe0ce`; `close-app`
  (`recovery-20261214-183835-d1s2`, result under
  `out/hil/runs/recovery-20261214-183835-d1s2/`) observed unavailable frames
  (transport errors), sent one HOME escape, then failed closed
  `state=screen-unverified`, `ok=false`, `restartAuthorized=false`,
  `inputCleared=true` (raw snapshot: uptime 14,356 s, battery 61 %). Final
  read-only snapshot (`final-status.json`): service authenticated, FW 22.5.0,
  AM 1.12.2, uptime 15,703 s continuous (raw preflight `status.json` 13,430 s;
  ready 14,174 s; raw post-run 14,277 s), battery 57 %, controllerAttached
  true (virtual/HOME state observation; not proof of physical controller).
  **Final foreground is screen-unverified; console was left untouched after
  the failed close-app; no restart.**
- **Persistence policy:** legacy production save
  `/switch/sssvnx-game/saves/sssv.n64.us.1.0.bin` untouched and protected.
  LUS `os_eeprom.cpp` uses `./default.sav` relative to cwd; `__libnx_init_cwd`
  chdirs to the NRO directory, so the **inferred** expected path is
  `/switch/sssvnx-game/default.sav` (distinct from the legacy save; no prior
  native run reached EEPROM). This path/file creation was not directly observed
  (HIL did not read/stat saves); the run printed `reset all data - 3..0` and
  ignores EEPROM write failures, while the relative config temp open failed
  (`Could not open "./sssv-native.json.tmp" to save config`), so write
  success/file creation is not claimed. No save data was read/transferred via
  HIL.
- **First new blocker:** after the first main pump returned
  (`FIRST_GFX_PUMP_RETURN=0`, meaning no job consumed within the 2 ms wait;
  measured tick delta 1,569,500 = 81.745 ms, not 1.6 ms; `FIRST_GAME_FRAME_RETURN=0`)
  and thread6 completed the staged overlay-1 load wrapper, the main loop
  stopped making progress before the 10 s heartbeat and no graphics task was
  submitted; the app did not exit and could not be verified/closed. The
  confirmed source defect on that path is the concurrent guest
  `ControlDeck::Init`/snapshot mutation and main
  `WriteToPad`/`ReadToOSContPad` access; it is the leading explanation, while
  whether thread7's overlay1 entry or scheduler thread starts also played a
  part is not yet observed (new markers will distinguish).
- **Implementation:** commits `012a6c2` (RED test/fake LUS headers), `d40e7d3`
  (fix), and `8393c2c` (preinit fail-closed, partial scheduler cleanup,
  remaining `appletExit`/token-table returns): `controller_bridge.{h,cpp}`
  main-thread preinit/cached mask; `game_glue.cpp` calls preinit before game
  boot (fail-closed `input-preinit`), returns fail-closed boot entry status,
  prints first-pump marker; `libultra_compat.c` lifecycle returns/sticky
  failures/threadStart checks/partial cleanup and live thread/scheduler/overlay
  markers; `gfx_token.c` token-table returns/sticky failures;
  `platform_switch.c` corrected `appletExit` comment;
  `switch/native/tests/README.md` updated.
- **New candidate:** see header above; manifest
  `out/native/build-m04a-inputfix2/DIAGNOSTIC_MANIFEST.txt`. **NOT DEPLOYED.**

## Next action (one)

First verify whether the console foreground is safely usable without a
restart. It was `screen-unverified` after one HOME escape; screenshots
returned `0xe0ce`/transport errors. Use only non-restarting checks (status is
reachable); if safe foreground/readiness cannot be established, stop and
report — **never restart under D-79**. If readiness is positive
(`ready --no-reboot --timeout 180`, `canTransfer=true`; do not re-probe), run
exactly one bounded hardware experiment of the reviewed, not-yet-deployed
candidate `out/native/build-m04a-inputfix2/sssvnx-native.nro`
(`9345B401...222046`, build `m04a-inputfix2-20261214`, unchanged; no rebuild)
to remote `/switch/sssvnx-game/sssvnx-native-inputfix2.nro`, fresh unique run
ID, exact `--sha256 9345B401A553A995542B5852CED3FED036BE78F3E97F251C16679F25DE222046`, args
`--seconds=60 --stall-seconds=30` (no `--rom=`), `--log-path
/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input
plan, no ROM/save transfer, no retry. Expect `SSSV_NATIVE_INPUT preinit=ok
owner=main`, no `threadCreate/threadStart` fatal, `THREAD`/`SCHED` markers,
`OVERLAY_FRAME enter/return id=1`, `PUMP first_rc`, `SSSV_NATIVE_PROGRESS`,
then first `SSSV_NATIVE_GFX_TASK`/frame or the next exact blocker. Preserve
evidence including delayed logs; claim no frame/title without hardware content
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
- `--no-restore` skips netloader restoration but still captures diagnostics and
  clears input. A clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`;
  exact `APP_EXIT=clean` is PASS-only.
- Both native diagnostic logs can be HTTP 404 immediately and become readable
  later (observed even longer for an app that did not exit/close); re-read the
  exact approved paths under an explicit `hil.device_lock` before declaring
  logs lost, and preserve initial 404 evidence.
- `0xe0ce` / transport errors on screenshot do not identify foreground or
  sleep state and never authorize restart. A hung foreground project NRO may
  be closed only through the verified non-restarting `close-app` path; if its
  frames are unreadable and it fails closed `screen-unverified`, leave the
  console untouched and report.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
