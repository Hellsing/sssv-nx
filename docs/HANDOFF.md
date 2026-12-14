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

Session 16 (2026-12-14, hardware + host) executed exactly one bounded run of
the unchanged reviewed candidate `out/native/build-m04a-inputfix2`
(`m04a-inputfix2-20261214`, NRO `9345B401...222046`, re-hashed byte-identical
to manifest; frozen artifacts unchanged) as `m04a-inputfix2-20261214-1934-1`,
with no `--rom=`, `--seconds=60 --stall-seconds=30`, timeout 90 s,
`--no-restore`, no input/ROM/save transfer, on-card SHA matched. It
hardware-validated the session-15 main-thread ControlDeck fix: live
`SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F`, no config-save
error, no thread/scheduler fatal; explicit markers showed THREAD create/start
id=1/6/7/9, `setprio=0x3b`, SCHED retrace/worker, `threads=started
prio=0x38`, `osCreateScheduler cmdq=8`, audio skip, client registration
`clients=1`, overlay load 1, `overlay=1 linked=native`,
**`SSSV_NATIVE_OVERLAY_FRAME enter id=1`**, and `SSSV_NATIVE_PUMP first_rc=0`.
`retrace=first clients=0` is expected before `osScAddClient`; later delivery is
proven by overlay entry. Output then stopped: no `OVERLAY_FRAME return`, no
thread6/7 handshake, no graphics task/frame, no 10 s `PROGRESS`, no
RESULT/`APP_EXIT`; nxlink timed out at 90,170.68 ms (exit 1, `timedOut=true`,
`processLeaked=false`, `inputCleared=true`, `failureCategory=timeout`). No new
crash/fatal report (newest `2026-12-11T07:16:32Z`).

`native-diag.log` (3,029 B, SHA `1D40D87A...AB4C`, 52 records) ends
`FIRST_GAME_FRAME_RETURN value=0` after `FIRST_GFX_PUMP_RETURN value=0`; live
output also ended after `PUMP first_rc=0`, so main did not reach its 10 s
progress heartbeat. `native-boot.log` (2,628 B, SHA `E07AB92E...5CA9`, 42
records) ends `MAIN_ENTER`. Runner capture and four delayed reads returned
HTTP 404 for both logs while the hung app remained foreground. The identified
hung project NRO was closed with the verified **non-restarting** `close-app`
path (`recovery-20261214-194245-xk91`): two unavailable/TransientError frames,
one HOME, active frame, X, dialog frame, A, verified HOME frame (156,726 B SHA
`D03B60FB...45BF5`); `state=closed`, `ok=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 18,205 s. A post-close delayed read under
`hil.device_lock` at 19:42:56Z recovered both logs with exact BUILD/RUN.
Final snapshot at 19:46:45Z: uptime 18,445 s continuous (ready 17,637 s
(19:33:17Z) -> status-before 17,643 s (19:33:23Z) -> post-run 17,789 s ->
close-app 18,205 s -> final 18,445 s), battery 47 %, controllerAttached true (virtual/HOME
observation), device lock absent, port 28771 free, nxlink process gone, no
new crash/fatal. **No restart occurred; no ROM/save transfer.**

Post-run analysis found a confirmed little-endian source defect reachable
from the entered overlay-1 frame path (`title_init`/`font_init`/language-load
execution was not directly observed in inputfix2): pinned
`load_level_text_data` reads the RNC-decompressed
big-endian lang header with `((s32*)src2)[language]`; for US `LANG_ENGLISH=2`
the bytes `00 00 04 28` become `0x28040000` instead of `1064` on AArch64 LE,
followed by a wild 12,000-byte copy. The message count/lengths/s16 words are
big-endian too, and `font_init()` writes 18,992 B fonts RNC into
`D_8022E3F0.scratch` (14,000 B union inside 28,700 B `LanguageData`),
overwriting `messages[]`/`data[]`; after a failed load stale offsets feed
`COPY_MESSAGE`/`get_message_address_by_id`, risking BSS corruption. Host RNC
probe (`out/native/evidence/session16-analysis/`, pinned `core/rnc.c`, staged
`pp.h`) confirmed fonts/lang/intro streams result 0; lang34 uncompressed
8,000 B, header offsets `[48,56,1064,2040,3128,4136,5216,5832,6904]`,
language 2 has 20 messages (928 B, all EOM 30000; offsets 14=666, 16=712).
This is the leading explanation for the thread7 stall and missing main
heartbeat; exact stalled instruction/causality is not hardware-proven (no
crash/stack).

TDD `5b98086` (RED host `text_compat_test`: unresolved
`sssv_native_decode_language` LNK2019/LNK1120) -> `bab8d86` (GREEN 61/0):
new `switch/native/src/text_compat.c` + `switch/native/compat/sssvnx_text.h`
decode the BE32 header offset, swap the BE16 12,000-byte block to host order,
preserve the original `dst+copied` layout, validate language/buffer/count/
length/range/EOM, and fail closed by clearing offsets and installing an
EOM-only data[0]. `stage_game_sources.py` copies the header and patches
staged `main_78F0.c` to check `UnpackRNC`, call the helper, print
`SSSV_NATIVE_TEXT ...` and record sticky `text-*` via `sssv_native_text_fail`
in `game_glue.cpp`. A host probe on actual decompressed lang34 returned 20
messages, offset14=666/offset16=712, data14=352/EOM, data16=339/EOM PASS.
Targeted live markers were added: guarded one-time overlay1 frame and
title_init enter/return markers, per-call title_init/font_init/lang stage
markers, and main `SSSV_NATIVE_PUMP call=2..3 enter/rc` plus idle=1..3
enter/events_done/input_done/return.

New candidate **built/audited but NOT DEPLOYED**:
`out/native/build-m04a-textfix` (build `m04a-textfix-20261214`, source
`5b98086` + `bab8d86` on base `0f85fdb`): NRO
`04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`
(12,345,400 B), ELF
`EC17CFDBFA9185EFEEEC62FD37277BCE237D8A5421856944795C046C524E884D`
(27,020,872 B), map
`400EFC19169FB10D089D4B4FDF1CC638F15122D8AFD68B342B4AA6D13409A583`
(14,749,854 B), NACP `A319F8C6...B378`, manifest
`57A4BDA2FB386AE0D72E779B656A2C9733E9884CD9775C091064D16B991AAA50`
(8,074 B). Host final: 18 native suites **1,515/0**, `rom_identity_test`
11/0, validator 21 OK, HIL offline 71 OK, self-check 31/31 PASS; artifact
audit PASS errors=0 (`nro_bytes=12,345,400`, mapped `0xF7B000`, rela 74,
relr_entries 805, relr_targets 30,902); link audit PASS bytes=14,585,013;
`nm -u` 0; disassembly confirms helper call and RNC fail fallback. **No
second hardware launch in session 16.** N08 remains **OPEN**; no graphics
task/frame/title is claimed.

Known open items recorded in `docs/RISKS.md`: **R47** - the staged shared
`load_level_text_data` hardcodes 350 offsets / 7000 data s16 (correct for
current linked overlay1 callers; pinned overlay2_7A0DA0/ui_main_menu callers
use 200/6016, unreachable while overlay2 is OFF) - parameterize or patch
callers with 200/6016 tests before overlay-2/UI enablement; **R48** - native
LUS EEPROM `./default.sav` (expected `/switch/sssvnx-game/default.sav`) is
cwd-relative and outside the HIL isolated-save policy/legacy-save guard;
session 16's missing `reset all data` lines are consistent with readable prior
native EEPROM state (inferred; HIL did not stat/read saves) - add explicit
approved/isolated path or guard before M07 persistence. **R49** - zero-message
success (`num_msgs==0`, e.g. lang34 language 0 under EU) returns without
clearing trailing `messages[]`/installing EOM (tests assert untouched); current
US path forces `LANG_ENGLISH=2` with 20 messages so the US record is unaffected,
but EU/generic use must clear the full offset table and set `data[0]=EOM` first.
Local ROM-derived `out/native/evidence/session16-analysis/*.bin` files stay
uncommitted.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`.
The owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path. Session 16 used `ready --no-reboot --timeout
180` (positive `canTransfer=true`, `restartAuthorized=false`), one bounded
`nxlink-run --no-restore`, and one verified non-restarting `close-app` that
succeeded; **no restart was performed** (uptime continuous ready 17,637 s
(19:33:17Z) -> status-before 17,643 s (19:33:23Z) -> post-run 17,789 s ->
close-app 18,205 s -> final 18,445 s).
Console is now on HOME from verified close-app; netloader restoration was NOT
PERFORMED.

## Session 16 evidence and console state

- **Starting HEAD** `0f85fdbaf2df0601f5ce3eef7c017f57c615359f` clean; pins
  clean (`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`);
  frozen artifacts unchanged (inputfix2, rompath, symfix, session-11/10,
  title, legacy oracle, C0). Reviewed inputfix2 hashes matched manifest
  exactly; preflight auth 401/200; status FW 22.5.0 / Atmosphère 1.12.2 /
  sys-autopilot 1.6.0, battery 50 %; ready 17,637 s (19:33:17Z),
  status-before 17,643 s (19:33:23Z); read-only
  `--force-sphaira` screenshot classified `sphaira`; lock absent/port 28771
  free; metadata-only ROM hash under lock matched local
  `b125bf0d...ba473` / 8,388,608; baseline logs matched session-15 hashes;
  newest crash/fatal mtime 1796973392 (`2026-12-11T07:16:32Z`).
- **Preflight and run:** `ready --no-reboot --timeout 180` at 19:33:17Z:
  `ok=true`, `canTransfer=true`, `state=netloader-ready`, reply
  `626f6f746e78`, `restartAuthorized=false`, uptime 17,637 s; run launched
  without re-probe. Run `m04a-inputfix2-20261214-1934-1` 19:33:36Z-19:35:07Z,
  remote `/switch/sssvnx-game/sssvnx-native-inputfix2.nro`, args
  `--seconds=60 --stall-seconds=30` + runner run ID once, timeout 90 s,
  `--no-restore`, no input plan/ROM/save; on-card SHA matched local. Live
  output full text in `out/hil/runs/m04a-inputfix2-20261214-1934-1/
  nxlink.stdout.log` (2,226 B `EDD84AC2...15A75`); `nxlink.stderr.log` 0 B;
  `result.json` 4,097 B `88669CAF...8D535`.
- **Diagnostic traces (post-close delayed read at 19:42:56Z):**
  `native-diag.log` 3,029 B `1D40D87ADF95FB339893E5C1911395F449401F5A16477D99A140C90B1A0DAB4C`
  (52 records, `BUILD=m04a-inputfix2-20261214`, `RUN=m04a-inputfix2-20261214-1934-1`,
  ends `FIRST_GAME_FRAME_RETURN value=0`); `native-boot.log` 2,628 B
  `E07AB92E652952C80EEEEC6B09A655C9AA6874CC518CD0B702FD76E7D9695CA9`
  (42 records, ends `MAIN_ENTER`). Immediate capture and 4 attempts 404
  preserved in `result.json`/`delayed-read-attempts.txt`.
- **Post-run:** verified non-restarting `close-app`
  (`recovery-20261214-194245-xk91`) succeeded (`state=closed`, verified HOME
  frame 156,726 B `D03B60FB...45BF5`, `inputCleared=true`); final read-only
  snapshot `final-status.json` at 19:46:45Z uptime 18,445 s continuous,
  battery 47 %, controllerAttached true virtual/HOME; `final-observation.json`
  lock absent/port free/nxlink gone; `final-crash_reports.json` /
  `final-fatal_reports.json` / `final-fatal_errors.json` no new report. No
  restart, no ROM/save transfer, legacy save untouched. No `reset all data`
  lines appeared in session 16 (consistent with readable prior EEPROM
  magic/state, inferred; no save-persistence claim; file not inspected via
  HIL). `connected=0x0F` reflects LUS four-port objects, not physical pads.
- **Current console:** HOME after verified close-app; netloader restoration
  NOT PERFORMED; safe non-restarting readiness must be established before next
  run.

## Next action (one)

Establish non-restarting readiness (`ready --no-reboot --timeout 180`; the
console is on HOME after verified close-app; **never restart under D-79**;
stop and report if safe readiness cannot be established). If positive
(`canTransfer=true`; do not re-probe), run exactly one bounded hardware
experiment of the fresh-context-reviewed (NON-BLOCKING; R47/R48/R49
recorded), not-yet-deployed candidate
`out/native/build-m04a-textfix/sssvnx-native.nro`
(`04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`, build
`m04a-textfix-20261214`, unchanged; no rebuild) to remote
`/switch/sssvnx-game/sssvnx-native-textfix.nro`, fresh unique run ID, exact
`--sha256 04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`,
args `--seconds=60 --stall-seconds=30` (no `--rom=`), `--log-path
/switch/sssvnx-game/native-diag.log`, host timeout 90 s, `--no-restore`, no
input plan, no ROM/save transfer, no retry. Expect `SSSV_NATIVE_INPUT
preinit=ok owner=main connected=0x0F`, `OVERLAY_FRAME enter id=1`, new
`SSSV_NATIVE_TRACE`/`SSSV_NATIVE_TEXT` title_init/font/lang markers,
`OVERLAY_FRAME return id=1`, `SSSV_NATIVE_PUMP call=..`/idle markers,
`SSSV_NATIVE_PROGRESS`, then first `SSSV_NATIVE_GFX_TASK`/frame or next exact
blocker. Preserve raw and delayed logs; claim no frame/title without hardware
content evidence.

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
  later; session 16 showed they may remain invisible until the hung app is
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
