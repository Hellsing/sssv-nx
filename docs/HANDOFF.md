# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route — production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs
authorized, HIL §5.1; **D-79 console restart prohibited without fresh explicit
owner instruction**; owner follow-up: a hung NRO may/should be closed via
verified non-restarting `close-app`).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete with
overlay 2 open, N05 Sprite2D host proof 200/200, N06 host oracle, N07 deferred
by owner, **N08 hardware-localized 2026-12-14 (session 13)**: the reviewed
symbol-provider-corrected full-game artifact produced live application markers
and a complete fresh `native-diag.log` through platform init, all nine
libultraship `Init*` steps and game boot, then failed closed at ROM open
(`sdmc:/switch/sssv/rom.z64`, `ROM_PROBLEM=open`, `GAME_ROM_RETURN=-1`). No
`GAME_ENTRY_ENTER`, graphics task, frame, title or gameplay. `native-boot.log`
remained HTTP 404 (boot sink not persisted; separate diagnostic gap). N08
remains **OPEN**; C0 control remains built and was not deployed.

## Owner no-restart directive (binding)

On 2026-12-14, after `ready --timeout 180` returned `screen=unknown`/
`screen-unverified` and the agent wrongly escalated to `reboot --confirm`
(`recovery-20261214-143840-5uqe`), the owner forbade any further console
restart. **Never restart the Switch without a fresh, explicit owner
instruction for that restart.** Unreadable/unknown screens are not
authorization. Automatic readiness/recovery/restore paths fail closed in HIL
code; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 13 respected D-79:
no restart, no close-app needed (Sphaira was foreground), no recovery.

## Session 13 (2026-12-14, hardware) result

- **Repository baseline:** branch `main`, starting HEAD
  `ee7363bbef48daa2f758277b754bff62ac837a4e`, clean worktree; pins unchanged
  (mkst/sssv `1ed404c386dba09450502b96b631643e343b09e3`, libultraship-nx
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, libnx 4.12.0-1).
- **Artifact verification (reviewed artifact deployed unchanged):**
  `out/native/build-m04a-symfix`, build ID `m04a-symfix-20261214`; NRO
  `9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`
  12,337,208 B; ELF
  `58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`
  26,990,936 B; map
  `32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`
  14,742,249 B; NACP
  `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378` 16,384 B;
  manifest
  `959F4921F11202D631FF4340ECAF7B92E7F8F54D8BC22271D06169850F4AEE53`
  5,163 B. `audit_artifact.py --profile full-native` PASS errors=0;
  `audit_link.py --phase native` PASS; undefined symbols 0; mapped 0xF79000;
  RELA 74 all `R_AARCH64_NONE`; RELR 805 entries / 30,902 targets. Frozen
  session-11 still fails both audits with the original five provider conflicts
  (`rand`/`strcat`/`strcmp`/`strcpy`/`strncpy` from
  `native/libsssvnx_game.a(string.c.obj)`).
- **Host gates:** 15 native C++ suites **892 checks, 0 failures**
  (68/200/38/35/32/4/22/91/61/66/104/76/17/36/42); Python validator tests
  21 OK; HIL offline suite 71 tests OK; HIL self-check 31/31 PASS; all exit 0.
  Frozen session-10/11/title/legacy artifacts and C0 control hashes unchanged.
- **Independent host audits:** cpp-reviewer independently confirmed the
  pre-fix ABI collision/disassembly (`argvSetup` calls game `strncpy`
  `0x124a20`; game leaves `x0=dst+len`; stride `2*len+1` overwrites argv
  slots; `nxlinkSetup` called at `0x2d4a4` did not fault for the planned
  Sphaira layout; earliest invalid deref was `sssv_diag_parse_run_id` `0x1b358`
  on corrupted `argv[0]` before boot-log init/open). Corrected ELF calls libc
  `strncpy` `0x818900`; all five symbols resolve to `libc.a`; staged game
  `strcpy` pointer-loop object verified; renamed game helpers
  (`sssvnx_game_*`) GC-discarded in current link, future game RNG remains
  mapped to `sssvnx_game_rand`. security-reviewer independently verified D-79
  fail-closed behavior, `--no-restore` capture, lock/cleanup and no
  restart-capable path in the planned CLI procedure; no blockers.
- **Non-restarting preflight:** FW 22.5.0, Atmosphère 1.12.2, sys-autopilot
  1.6.0, battery 90 % (not charging), auth-check 401/200, uptime 5403 s, host
  port 28771 free, device lock absent, both diagnostic logs HTTP 404 baseline.
  A non-force screenshot advisory UDP probe got a positive Sphaira reply and
  consumed the one-shot discovery response; `ready --no-reboot --timeout 180`
  then saw a silent UDP probe but returned in 1,035 ms with `ok=true`,
  `canTransfer=true`, `state=sphaira-visible`, `screen=sphaira`, no input/
  navigation, `restartAuthorized=false`; previous NRO was not foreground, no
  close-app.
- **Single bounded hardware run `m04a-symfix-20261214-170952-1`:** remote
  `/switch/sssvnx-game/sssvnx-native-symfix.nro`, effective args
  `--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-170952-1`
  (runner appended run ID once), host timeout 90 s, `--no-restore`, no input
  plan, no ROM/save transfer. On-card SHA-256 matched local; nxlink stdout
  `5676072 sent (46.01%), 484 blocks`, `starting server`, `server active ...`,
  application markers, `exiting ...`; stderr `socket error 0x0 on poll`; exit
  0, `timedOut=false`, `processLeaked=false`, 4,592.41 ms. Live markers:
  `SSSV_NATIVE_BOOT route=native-source build=m04a-symfix-20261214`,
  `SSSV_NATIVE_PINS`, `SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssv/rom.z64
  assets=sdmc:/switch/sssv/data`, `SSSV_NATIVE_LOGGING status=connected ...`,
  `SSSV_NATIVE_DIAG status=ok path=/switch/sssvnx-game/native-diag.log`,
  `SSSV_NATIVE_DIAG_BACKEND open_rc=0x00000000 ...`, `RUN_ID=...`,
  `SSSV_NATIVE_ENGINE libultraship=on`, SDL controllerdb warning (non-fatal),
  `SSSV_NATIVE_ENGINE context=ready backend=deko3d`, `SSSV_NATIVE_GAME
  linked=yes`, `SSSV_NATIVE_ROM_REJECT reason=open
  path=sdmc:/switch/sssv/rom.z64`, `SSSV_NATIVE_GAME boot=rom-rejected: open`,
  zero graphics counters, `SSSV_NATIVE_GAME_REPORT failures=3 first=rom-open
  dma=0 rom=1`, `SSSV_NATIVE_PRECHECK FAIL reason=rom-open`,
  `SSSV_NATIVE_VERDICT FAIL reason=rom-open`, `SSSV_NATIVE_RESULT FAIL`,
  `RESULT: FAIL`, `SSSV_NATIVE_FIRST_FAILURE rom-open`,
  `SSSV_NATIVE_APP_EXIT status=clean`.
- **Fresh durable trace:** `native-diag.log` 3,126 B SHA-256
  `5DE4F91AE4B39097B095A13217FEB4DFC203EE8CDDAC6BE23847C06B190F0CA2`,
  header exact BUILD/RUN/PATH, 55 records `#0..#54`, monotonic sequence/ticks
  (span 12,755,943), final newline/no partial: `PREMAIN` -> `MAIN_ENTER` ->
  platform init return 0 (auto-sleep/socket/nxlink fd 3) -> `APPLET_TYPE=0`,
  `OP_MODE=0` -> `LUS_INIT_ENTER` -> all nine LUS steps `RETURN value=1`
  (success) -> `LUS_INIT_RETURN value=0` (success) -> `GAME_BOOT_ENTER` ->
  `GAME_ROM_ENTER` -> `GAME_ROM_RETURN value=-1 extra=1` ->
  `ROM_PROBLEM=open` -> `GAME_BOOT_RETURN value=1` -> `PRECHECK value=0` ->
  `SHUTDOWN_ENTER` -> `LUS_SHUTDOWN_RETURN=0` -> `SHUTDOWN_RETURN=0` ->
  `VERDICT value=0` (`FAIL`). `GAME_ENTRY_ENTER` and all graphics/frame
  checkpoints absent. `native-boot.log` remained HTTP 404 pre-run/capture/re-read;
  early observer sequence ran (`PREMAIN` from `userAppInit` present) but boot
  sink did not persist/was RAM-buffered; exact open Result unobserved.
- **Post-run / cleanup:** crash/fatal newest 2026-12-11T07:16:32Z (no new
  report); post-run screenshots failed (`ConnectionResetError`, then HTTP 500
  `0xe0ce`); final foreground not screen-verified; final UDP netloader probe
  silent; device lock released; port 28771 free; no nxlink process;
  `inputCleared=true`; uptime continuous 5452 s -> 5794 s (pre-run 5403 s; no
  restart); `--no-restore` skipped restoration; no close-app. Raw evidence:
  `out/hil/runs/m04a-symfix-20261214-170952-1/` (`result.json` 4,327 B SHA
  `50EF2864...1CB3F`; `nxlink.stdout.log` 1,787 B `49B12317...AEC63`;
  `nxlink.stderr.log` 26 B `B2CF22C8...607BFC`; `native-diag.log` 3,126 B
  `5DE4F91A...F0CA2`).
- **Interpretation:** Outcome A/B/C/D combination — symbol-provider correction
  is hardware-validated (an image that previously produced no live/durable
  evidence now reaches main/platform/full LUS init/game boot with complete
  fresh traces). ABI collision and argv-corruption mechanics are confirmed at
  source/link/disassembly; old hardware fault itself remains inferred, not
  directly observed. New first blocker is precise:
  `fopen("sdmc:/switch/sssv/rom.z64","rb")` returned NULL (`ROM_PROBLEM=open`);
  no ROM validation, `GAME_ENTRY_ENTER`, graphics, frame, title or gameplay.
  Native effective ROM path `sdmc:/switch/sssv/rom.z64` differs from the
  established verified upload destination `/switch/sssvnx-game/rom.z64`
  (`tools/hil/upload_game_data.py`; T06 hardware log confirms validated ROM
  there); this is the leading hypothesis, not proven cause — ignored
  `fsdevMountSdmc()` failure vs missing file/dir/permission remains
  undistinguished because early mount Result/errno were not logged. No ROM
  upload occurred this session. `SSSV_NATIVE_ENGINE context=ready
  backend=deko3d` is a hardcoded project marker after successful `Init*`
  calls, not a runtime backend query. On-card identity was checked by HIL HTTP
  metadata hash (in-app `selfSha256` empty); exact `APP_EXIT=clean` marker is
  PASS-only while clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`.
- **Records updated:** `docs/PROGRESS.md`, `docs/HANDOFF.md`,
  `docs/milestones/M04A-native-source-route.md`, `docs/milestones/index.md`,
  `docs/m04a/native-source-route.md` §20, `docs/m04a/startup-diagnostics.md`
  §16, `docs/m04a/startup-isolation.md` §11, `docs/HIL.md` §11.3,
  `AGENTS.md`. Local commit added (no push). Independent post-run
  code-reviewer verdict **NON-BLOCKING**; cpp/security/explore/architect/
  research findings and reviewer adjustments are in
  `out/handoffs/session-13-supervisor-handoff.txt`.

## Next action (one)

**Test the leading native ROM path hypothesis and resolve the
`ROM_PROBLEM=open` boundary. First verify read-only metadata only (HIL
`hash_file` on approved write path; no content read/upload) for
`/switch/sssvnx-game/rom.z64`, the established verified ROM destination of
`tools/hil/upload_game_data.py`; if absent or hash/size mismatched, stop and
report / seek owner-approved placement. If present and expected, run exactly
one bounded hardware experiment of the unchanged corrected artifact
`out/native/build-m04a-symfix/sssvnx-native.nro` (`9B64D9F4...0498BD`, build
`m04a-symfix-20261214`, no rebuild, no ROM upload) with remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, a fresh unique run ID, and args
`--seconds=60 --stall-seconds=30 --rom=sdmc:/switch/sssvnx-game/rom.z64`
(runner appends `--run-id` once), host timeout 90 s, `--no-restore`, no
controller input, no ROM/save transfer, no retry, only after verified
non-restarting readiness (`ready --no-reboot --timeout 180`; close a hung
foreground NRO only through verified non-restarting `close-app`; if readiness
requires a restart, stop and report — never restart).** Expected if ROM is
present/valid and `sdmc:` works: `SSSV_NATIVE_ROM loaded ...`,
`GAME_ROM_RETURN` value=0 and `GAME_ENTRY_ENTER`; if `open` repeats, stop and
diagnose `sdmc:` devoptab mount/ROM presence (errno/`fsdevMountSdmc` Result /
known-file mount probe) before any source change; do not rebuild/change
defaults until that result is known. Preserve exact evidence; do not claim a
frame/title until hardware evidence establishes it.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.** D-79;
  automated recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL except the established
  `upload_game_data.py` workflow; do not upload/replace ROM without approval.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure` (HIL §11.2/§11.3).
- Note session-13 observation: `screenshot` without `--force` runs an advisory
  UDP guard that can consume the one-shot receiver reply; a following `ready`
  can still confirm `sphaira-visible`/`canTransfer=true` from a verified frame
  even when its probe is silent.
- B-only wake; never use HOME as a repeated wake button. `0xe0ce` = capture
  unavailable, not proof of sleep or foreground identity. Always clear input
  after failures when safe/approved; never restart to recover. A hung
  foreground NRO may be closed via verified non-restarting `close-app` (owner
  follow-up 2026-12-14).
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
