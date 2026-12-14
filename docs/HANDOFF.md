# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route — production path since
ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized,
HIL §5.1; **D-79 console restart prohibited without fresh explicit owner
instruction**; owner follow-up: a hung NRO may/should be closed via verified
non-restarting `close-app`).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete with
overlay 2 open, N05 Sprite2D host proof 200/200, N06 host oracle, N07 deferred
by owner, **N08 first native hardware frame NOT achieved.** Session 14
(2026-12-14, hardware + host) resolved the ROM-open blocker: the unchanged
reviewed `out/native/build-m04a-symfix/sssvnx-native.nro`
(`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`, build
`m04a-symfix-20261214`) was launched once with explicit
`--rom=sdmc:/switch/sssvnx-game/rom.z64` and **loaded the verified US 1.0 ROM**
(`SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E
crc=BFE23884/EF48EAAF`), recorded `GAME_ROM_RETURN=0`, `ROM_PROBLEM=ok`,
`GAME_ENTRY_ENTER`, `GAME_ENTRY_RETURN=0`, `GAME_BOOT_RETURN=0` (wrapper markers; proof original code ran is live `osInitialize` + `init2`/`threadCreate` failure), then failed in
original game startup at `osInitialize`/`init2`:
`SSSV_NATIVE_FATAL threadCreate id=1 rc=0xe001` (Kernel `InvalidPriority`) and
`SSSV_NATIVE_FATAL threadStart rc=0xe401` (Kernel `InvalidHandle`). No ROM
header DMA, scheduler, controllers/EEPROM, overlay 1, graphics task, frame,
title or gameplay occurred; verdict FAIL `no-game-frame`; clean app exit.
The first blocker's root cause is confirmed: old `map_priority(10)` mapped N64
priority 10 to `0x3E`, outside the nx-hbloader NPDM priority mask `0x1C..0x3B`
(Atmosphere `CheckThreadPriority` rejects with `InvalidPriority`). A new
independently audited host candidate fixes both the shared ROM default path
and the priority mapping, and is **built but NOT deployed**:
`out/native/build-m04a-rompath` (build `m04a-rompath-20261214`, NRO
`F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF`, ELF
`4CA4875A781EC02C8725D2DD06EF6AB1AAA7274BA3570D2D47C6E58A9A66D338`, map
`3B932E04EA73C872A4DBB5E198C996E63FEA63060EA9CEAA3E3E5ED76416BFED`, manifest
`84E5FF64156F2673EBD2D4FC29E130215C89422403B36E987A82BAA59134B3A0`).
N08 remains **OPEN**.

## Owner no-restart directive (binding)

On 2026-12-14, after an earlier agent wrongly escalated `screen=unknown` to
`reboot --confirm`, the owner forbade any further console restart. **Never
restart the Switch without a fresh, explicit owner instruction for that
restart.** Unreadable/unknown screens are not authorization. Automatic
readiness/recovery/restore paths fail closed in HIL code; manual restart
requires BOTH confirmation and explicit `owner_authorized`. The owner follow-up
permits closing a hung foreground NRO via the verified non-restarting
`close-app` path. Session 14 respected D-79: `ready --no-reboot --timeout 180`
returned `state=netloader-ready`, `canTransfer=true`, `restartAuthorized=false`
with no input/navigation; uptime was continuous (`10026/10048 -> 10143 ->
10892 -> 10908 s`); no restart, no close-app needed, no restart-capable path
used.

## Session 14 (2026-12-14) result

- **Repository baseline:** branch `main`, starting HEAD
  `c39de91531722907eaf09fa87034c050eba1e8dd`, clean tree. Pins verified:
  mkst/sssv `1ed404c386dba09450502b96b631643e343b09e3`,
  libultraship-nx `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`,
  libnx 4.12.0-1 / upstream `7644c9b26099aa2d2145bc72a21ee24190e92085`,
  nx-hbloader reference `v2.4.5` (`82b95122c5ae8dc059bf23893ba7623c72c86773`).
  Local commits: `7596bb3` (RED policy tests), `797e2d5` (fix), plus docs
  commit.
- **Host baseline/gates:** symfix artifact re-hashed byte-identical to manifest
  (NRO `9B64D9F4...0498BD` 12,337,208 B; ELF `58957823...16872`; map
  `32006653...3B5CE`; NACP `A319F8C6...B378`; manifest
  `959F4921...AEE53`); `audit_artifact.py --profile full-native` PASS;
  `audit_link.py --phase native` PASS; 15 pre-change native suites 892/0;
  validator 21 tests OK; HIL offline 71 tests OK; self-check 31/31. Frozen
  session-10/11/title/legacy/C0 artifacts unchanged.
- **ROM metadata (metadata-only, under device lock, 2026-12-14T17:26:34Z):**
  local `rom/SpaceStation Silicon Valley (USA).z64` size 8,388,608 B,
  XXH3-64 `912a068aadb0d0c5`, SHA-256
  `B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`.
  HIL `GET /files/hash?path=/switch/sssvnx-game/rom.z64` returned
  `{"algorithm":"sha256","hash":"b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473","path":"/switch/sssvnx-game/rom.z64","size":8388608}`.
  Identity match confirmed; no ROM content read/upload. Note the deployed
  sys-autopilot HTTP endpoint ignores the `expected` query parameter and
  returns `hash`; comparison was performed locally on the response.
- **Pre-run evidence:** full `native-diag.log` baseline 3,126 B SHA
  `5DE4F91A...F0CA2` (session 13); `native-boot.log` was now readable with
  session-13 records (2,740 B SHA `4EF3F11B...4301`, including
  `SD_MOUNT_RETURN value=0`, `DIAG_FLUSH_RETURN extra=3126`), preserved under
  `out/hil/evidence/session14-preflight/`; raw ROM-hash response/recheck at `rom-hash.json` (17:54:39Z identical), pinned hbl.json at `nx-hbloader-82b95122-hbl.json` (SHA-256 `1EFEF8ED...4EBA`), post-run status snapshot at run-dir `post-run-status.json` (17:54:39Z uptime 11,720 s). This supersedes session 13's 404
  observation: the boot file appeared after that run/capture had finished.
- **Single bounded hardware run `m04a-rompath-20261214-1727-1`:** unchanged
  symfix NRO, remote `/switch/sssvnx-game/sssvnx-native-symfix.nro`,
  `--sha256 9B64D9F4...0498BD`, effective args
  `--seconds=60 --stall-seconds=30 --rom=sdmc:/switch/sssvnx-game/rom.z64
  --run-id=m04a-rompath-20261214-1727-1` (runner appended run ID once), host
  timeout 90 s, `--no-restore`, no input plan, no ROM/save transfer. On-card
  SHA matched local; nxlink exit 0, elapsed 65,109.54 ms, `timedOut=false`,
  `processLeaked=false`, `inputCleared=true`. Live output confirmed
  `SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssvnx-game/rom.z64`,
  `SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E
  crc=BFE23884/EF48EAAF`,
  `SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native:
  sdmc:/switch/sssvnx-game/rom.z64`, `SSSV_NATIVE_LIBULTRA osInitialize`,
  then `SSSV_NATIVE_FATAL threadCreate id=1 rc=0xe001`,
  `SSSV_NATIVE_FATAL threadStart rc=0xe401`, `HOLD_START=...`, six
  `SSSV_NATIVE_PROGRESS` lines (frames 997..4989, game_frames=0), zero
  graphics counters, `SSSV_NATIVE_GAME_REPORT failures=0 first=none dma=0 rom=0`,
  `SSSV_NATIVE_PRECHECK/VERDICT FAIL reason=no-game-frame frames_run=5986
  game_frames=0`, `RESULT: FAIL`, `SSSV_NATIVE_APP_EXIT status=clean`.
- **Fresh durable evidence:** `native-diag.log` 3,491 B SHA
  `89D8656060D512DEE82CAE489FD4AAC5713F256C39F129A7E775219FA5769031`
  (61 records `#0..#60`, exact BUILD/RUN/PATH, monotonic): `GAME_ROM_ENTER`,
  `GAME_ROM_RETURN value=0 extra=0`, `NOTE ROM_PROBLEM=ok`,
  `GAME_ENTRY_ENTER`, `GAME_ENTRY_RETURN value=0`, `GAME_BOOT_RETURN value=0`,
  first game frame/pump checkpoints value=0, PRECHECK FAIL `no-game-frame`,
  LUS shutdown 0, VERDICT 0. `native-boot.log` was 404 in the runner's
  immediate capture but later read successfully (under lock): 2,737 B SHA
  `97FDD5D75AF3672A27A3D14685089E5CA63CD864ACD09C6A0BCAF5453512EA79`,
  header `BUILD=m04a-symfix-20261214` / `RUN=m04a-rompath-20261214-1727-1`,
  `#0..#43` including `SD_MOUNT_RETURN value=0`, `DIAG_FILE_DELETE_RETURN
  value=0`, `DIAG_FLUSH_RETURN extra=3491`; saved into the run directory.
- **Post-run/cleanup:** status reached at uptime 10,143 s / 10,892 s /
  10,908 s continuous (no restart); no new crash/fatal (newest
  2026-12-11T07:16:32Z); device lock released; port 28771 free; no nxlink
  process; no close-app; `--no-restore` skipped netloader restoration. One
  read-only post-run screenshot succeeded: `post-run-174111-318818.jpg`
  156,536 B SHA `FEC8B46DF89306F0FFD13523F87C409856133620017D7EA4F69DD414FD4C71D7`,
  1280x720, HOME menu visible with Sphaira tile selected (not game content).
  Raw evidence directory `out/hil/runs/m04a-rompath-20261214-1727-1/`:
  `result.json` 4,228 B SHA
  `0C9700BA9156185CC27F40B6E9486CEFE55DDFDA488D8A7F18F87C22C689F5D5`;
  `nxlink.stdout.log` 2,338 B SHA
  `79B78295F4E2D9AAF6E6ED394EDB2727A864FDF4CF60AB9DB8FE7405CFB66B1E`;
  `nxlink.stderr.log` 26 B SHA
  `B2CF22C8B53F1D41222A72A5B608ED0EA0157162E85DFFF9698B5A5865607BFC`;
  `native-diag.log` 3,491 B `89D86560...69031`; `native-boot.log` 2,737 B
  `97FDD5D7...2EA79`.
- **First new blocker / root cause:** original `func_80125950` ran
  `osInitialize`, `clear_framebuffer`, then `init2`:
  `osCreateThread(&gThread1, id=1, prio=10)` -> `threadCreate` returned
  `0xE001` = `KERNELRESULT(InvalidPriority=112)`. Because the handle was
  never valid, `threadStart` returned `0xE401` = `InvalidHandle=114`.
  `map_priority(10)` evaluated to `0x3E`; nx-hbloader's NPDM (`hbl.json`)
  grants priority mask compatible with numeric range `0x1C..0x3B` (main
  `0x2C`, highest numeric `59=0x3B`, lowest numeric `28=0x1C`), and
  Atmosphere `KService::CreateThread` checks
  `process.CheckThreadPriority(priority)` (bit in mask) returning
  `InvalidPriority`. `map_priority` also mapped `OS_PRIORITY_IDLE` (0) and 8-10
  all to `0x3E`. This is a confirmed native compatibility defect, not a
  renderer or ROM fault; original game never got past `init2` so no
  ROM header DMA/scheduler/controller/EEPROM/overlay1/graphics task ran.
- **Legacy oracle comparison:** frozen Recompile artifact
  `7D754719...349B` was not run or modified; its historical title-screen
  path through generated MIPS/N64ModernRuntime/RT64 remains the behavioral
  reference. Native now reaches original game entry/init2 but no game thread;
  drawing semantic comparisons are not yet applicable.
- **Implementation (TDD `7596bb3` RED 281 checks / 12 failures -> `797e2d5`
  GREEN):** added `switch/native/src/native_policy.{h,c}` with
  `sssv_copy_bounded_path` (reject NULL/empty/overlong with dst unchanged,
  no truncation) and `sssv_map_n64_priority` (clamped monotonic map to
  `0x1C..0x3B`: 0->0x3B, 8->0x3A, 9/10->0x39, 20->0x38, 255->0x1C); added
  `SSSVNX_ROM_PATH_MAX 256` and `SSSVNX_ROM_DEFAULT_PATH
  "sdmc:/switch/sssvnx-game/rom.z64"` in `sssvnx_rom.h`; `set_path` now
  returns int and `native_main.cpp` fails closed `rom-path-invalid` on bad
  override, logs effective path and records `ROM_PATH_SET` return value;
  `rom_loader.c` uses shared default/helper; `libultra_compat.c` uses shared
  mapper and clears failed slots / marks sticky `thread-create`/`thread-start`
  failure; CMake adds `native_policy.c`; added `native_policy_test.cpp`
  (537 checks) and README entries. `options.asset_dir`
  (`sdmc:/switch/sssv/data`) has no runtime consumer beyond printing
  `SSSV_NATIVE_LIMITS`; actual assets are compiled/ROM-backed; no asset-path
  correction made.
- **New host candidate (NOT DEPLOYED):** `out/native/build-m04a-rompath`,
  build `m04a-rompath-20261214`, command
  `pwsh switch/native/tools/build_native.ps1 -BuildDir out/native/build-m04a-rompath -Fresh -LinkGame -Diagnostic -EarlyBootDiagnostic -BuildId m04a-rompath-20261214 -Jobs 8`.
  NRO `F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF`
  12,337,208 B; ELF `4CA4875A781EC02C8725D2DD06EF6AB1AAA7274BA3570D2D47C6E58A9A66D338`
  26,992,264 B; map `3B932E04EA73C872A4DBB5E198C996E63FEA63060EA9CEAA3E3E5ED76416BFED`
  14,744,597 B; NACP `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378`
  16,384 B; manifest `84E5FF64156F2673EBD2D4FC29E130215C89422403B36E987A82BAA59134B3A0`
  5,171 B. `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`. `audit_artifact.py
  --profile full-native --expect-build-id m04a-rompath-20261214` PASS
  errors=0; `audit_link.py --phase native` PASS bytes=14579825; `nm -u` 0;
  binary has new default string and no old `sdmc:/switch/sssv/rom.z64`
  literal; asset literal preserved. Host tests after change: 16 suites
  **1,429 checks / 0 failures**, validator 21, HIL 71, self-check 31/31.
  Symfix/frozen artifacts untouched.
- **ECC record:** planner, explore/code-explorer, architect, security-reviewer,
  cpp-reviewer, general deep-research used read-only in parallel (no subagent
  touched the console or lock); TDD and verification-loop run by the primary
  agent; fresh-context code-reviewer final audit recorded in
  `out/handoffs/session-14-supervisor-handoff.txt`. No global ECC config
  changed.

## Next action (one)

**Run exactly one bounded hardware experiment of the reviewed, not-yet-deployed
candidate `out/native/build-m04a-rompath/sssvnx-native.nro`
(`F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF`, build
`m04a-rompath-20261214`, ELF/map/NACP/manifest as above; no rebuild) to validate
the authoritative ROM default and priority mapping. First establish
non-restarting readiness (`python tools/hil/switch_hil.py ready --no-reboot
--timeout 180`; do not re-probe after `canTransfer=true`; close a hung
foreground NRO only via verified non-restarting `close-app`; if readiness cannot
be established without restart, stop — never restart). Run with remote
`/switch/sssvnx-game/sssvnx-native-rompath.nro`, fresh unique run ID, exact
`--sha256 F83568B8...F41DF`, args `--seconds=60 --stall-seconds=30` (runner
appends `--run-id` once; omit `--rom`), `--log-path
/switch/sssvnx-game/native-diag.log`, `--timeout 90`, `--no-restore`, no input
plan, no ROM/save transfer, no retry. Expected if both fixes work: same ROM
load/game entry, no `SSSV_NATIVE_FATAL threadCreate/threadStart`, thread1/6/7/9
created/started, `SSSV_NATIVE_ROM_HEADER ...`, `SSSV_NATIVE_LIBULTRA
osCreateScheduler`, controller/EEPROM/overlay markers, then first graphics
task/frame or the next exact blocker. Preserve all raw evidence including
delayed `native-boot.log`; do not claim title/frame without hardware content
evidence.**

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.** D-79;
  automated recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL except the established
  `upload_game_data.py` workflow; do not upload/replace ROM without approval.
  Metadata-only `hash_file` on approved write paths is permitted (no content
  returned).
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure` (HIL §11.2/§11.3).
- Non-force `screenshot` runs an advisory UDP guard that can consume the
  one-shot receiver reply; use `ready` after it if needed. `0xe0ce` = capture
  unavailable, not proof of sleep or foreground identity. Post-run captures can
  succeed even with `--no-restore` (session 14 HOME frame verified; session 13
  failed) — record each result rather than assuming.
- B-only wake; never use HOME as a repeated wake button. Always clear input
  after failures when safe/approved; never restart to recover. A hung
  foreground NRO may be closed via verified non-restarting `close-app` (owner
  follow-up 2026-12-14).
- `nxlink-run` host `app_exit_clean` check requires exact `APP_EXIT=clean`,
  which the native app prints only on PASS; a clean FAIL teardown prints
  `SSSV_NATIVE_APP_EXIT status=clean`. Do not interpret that check's failure
  message as proof of a crash/hang when the explicit clean marker and nxlink
  exit 0 are present. `--no-restore` suppresses netloader restoration.
- `native-boot.log` can remain HTTP 404 during immediate post-run capture and
  become readable later (observed both session 13->pre-run and session 14);
  capture it again read-only before declaring the boot trace lost.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
