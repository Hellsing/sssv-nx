# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route, production path since ADR 0004
/ D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 34 (2026-12-16 UTC): fixed the confirmed little-endian `CmdType61`
staging defect, added a separate fail-closed audit record for `CmdType77/89`,
built and audited one fresh diagnostic candidate, performed one bounded hardware
run, recovered snapshot/diag via verified non-restarting closure, and
confirmed on target both the progress correction (`gLevelProgress=24`) and the
persistent frame-562 stall now localized to immediately after a
`run_entity_script` return. No restart. Console restored to verified
`netloader-ready`. N08/R50/R55/R56/R59 open; R57/R58 resolved.

## Session 34 (2026-12-16 UTC)

Starting HEAD `cef6ad510f8470dea8b2aca98376cdd03601be1f` clean; commits:
`62bb562` CmdType61 RED tests, `df48558` CmdType61 LE fix, `37f13c6` verified
close second frame fingerprint, `e8a33ce` frame-562 guest checkpoints,
`633e174` CmdType61 ABI alignment hardening.

**CmdType61 defect and fix.** Pinned `include/structs.h` declares
`unk7 { u8 unk0:4; u8 unk4:4; }`, which puts the low nibble in `unk0` on LE.
The INTRO `.cmd` table has 58 CmdType61 records; 57 have low nibble 0, so the
original LE build took the copy-only branch for 57/58 (idx0 copied 8 instead
of `8|16=24`; idx391 `|=128` became a no-op; idx399/401 semantics changed).
`transform_cmd61_little_endian` swaps only this bitfield declaration order
under a little-endian guard while preserving size 8, offsets, raw op byte and
all other bitfields; missing/ambiguous anchors fail closed. Host production
decode/semantics regression (canary + ASan/UBSan) passes
`RESULT: PASS checks=15 failures=0` with
`op60=136 op13=24 op01=7 op24=1 op00=7 loop steps=8 tmp=3 stopped=1`; the
devkitA64-compiled `.cmd61` object bytes are `60 13 A5`; `abi_game_contract.c`
asserts size 8, `_Alignof==2`, offsets and `unk7` offset 7 in both targets.
CmdType77/89 have separate LE layout mismatches confirmed by the audit but were
not changed (risk R59; require independent wire evidence/tests).

**Diagnostic candidate.** `out/native/build-m04a-frame562-s34`, build ID
`m04a-frame562-20261216-s34` (LINK_GAME=ON, OVERLAY2_LINKED=ON, DIAGNOSTIC=ON,
fresh game/LUS/ImGui stages): NRO
`DD21DE9C8207FE88D30B0E9878D8860152E81FF7F1674177EF73CA0E5A363DB2`
(13,582,392 B), ELF
`75C2F3745C89D3B3F44FF56F6C92129DD1DB69C644D75F6CAF78854E1C742059`
(34,623,424 B), map
`262AFC5C83E3D7775384054F3928D8A2FF86E3AEEA0CFCC971887E0842B39245`
(16,507,433 B), NACP `A35F1E24...0242`, build log
`C1B25618EC6C0B53A23ECEE33A8587EBEDD6E4D65B402253CB48416341F20268`
(191,291,369 B). Inline audit_link PASS bytes=16,317,142; UAM isolation PASS
13/0 (trace on); standalone `audit_artifact --profile full-native` ok=true
errors=[]; `nm -u` 0 lines; NRO contains `SSSV-SNAP v1`, `native-snapshot.log`,
`SSSV_NATIVE_SNAPSHOT` and all eight new stage names. Staging adds diagnostic
stages 130-137, guest checkpoint publisher, exact-anchor guarded hooks in eight
pinned files, CMake mandatory staged-file checks, and tests; fresh staging tree
matches compiled stage byte-for-byte in 78 include + 674 `src.us` files.
Snapshot stages are published into existing guest slots (no value/byte cap
growth), with `job_sequence` carrying the latest guest overlay-2 frame.

**One bounded run and recovery.** `python tools/hil/switch_hil.py ready
--no-reboot --timeout 180` (`recovery-20261216-133235-togh`) verified
`netloader-ready`, canTransfer=true, uptime 168,792 s. One run
`nxlink-20261216-133940-8ulc` (remote
`/switch/sssvnx-hil/sssvnx-native-s34-frame562.nro`, args
`--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`,
timeout 90 s, `--no-restore`, on-card SHA matched): elapsed 90,127.32 ms,
nxlink exit 1/timeout, inputCleared=true, verdict FAIL timeout, no
RESULT/APP_EXIT/FATAL; immediate diag/snapshot reads 404. The frozen frame was
different from S30/S31: 25,812 B SHA
`CA1AAA94B3ED3B714899659203E1D74776E8E2030F2910DCB8B9FEBA15130D41`
(verified visually as the same polygon scene shifted). First
`close-app --sssv-frame` (`recovery-20261216-134116-d25o`) failed closed
`screen-unverified` with zero input. Commit `37f13c6` recorded the exact second
fingerprint and requires both live captures to match the same fingerprint
(offline HIL 110 OK, self-check 31/31). Fresh
`close-app --sssv-frame` (`recovery-20261216-134203-yth9`) succeeded: ok=true,
state=closed, screen=home, elapsed 4712 ms, two captures 588 ms apart both
CA1AAA..., verified HOME/X/A active/dialog/home, final home JPEG 156,666 B
SHA `52A4B76A...D3C9`, inputCleared=true, uptime continuous 169,313->169,359 s,
no restart. Non-restarting `netloader --restore`
(`recovery-20261216-134450-s2lv`) restored verified `netloader-ready`
(canTransfer=true, home, inputCleared=true, uptime 169,526 s continuous, no
restart).

**Retrieved evidence and localization.** Locked `attempt-1` read snapshot first
then diag. Snapshot: 64,325 B SHA
`80F625D6C4698050B1C5DF0D1703F7185584A39AD3C47EB5277A62BF248D7C98`, exact
`SSSV-SNAP v1` / `BUILD=m04a-frame562-20261216-s34` /
`RUN=nxlink-20261216-133940-8ulc` / `PATH=/switch/sssvnx-game/native-snapshot.log`,
68 records lines 5-72, trailing partial 0, span 27,222,910,260 ns, max line
1,010 B, caps 512/262,144 untouched, no `stalled=1`/`stopped=1`. Diag: 5,337 B
SHA `1C7A5EF100219F54E22440E9A054D99B25892AB6D572B2E1A3EF3307FBD84460`, exact
`SSSV-DIAG v1` identity, 95 lines, 91 records `#0..#90` monotonic, ends
`#90 NOTE OVERLAY2_GFX_PRESENT_SEQ=268`.

L29 (`tick=169261879285625`, pres=354) guestf
`guest.frame_stage/point loop=94 job=94 v=[8,8,24,2,0,10,0,7,...]` decodes as
marker tag 8, gNumAnimals=8, **gLevelProgress=24**, overlay_state=2, c0426=0,
attract=10, input_mode=USER (hardware confirmation of CmdType61 fix; S31 was 8).

L68-L72 (`tick=169277716897760..169279338027395`) presentation flat
`pres=822`, `sched_ok=822`, `sched_fail=0` while main
`bridge.job_wait_owner`/`main.sleep` advanced pgen 503,661->506,844 and loop
2,123->2,283; gfxw `gfx.task/return` froze at tick 169277465232812 (loop
822/job 821; age 251->1,872 ms), schedw wait froze at the same tick, retrace
advanced. guestf froze at `guest.script/return` tick 169277496642031 pgen
503238 loop=3 job=562
`v=[15361232176,287,11,19,0,0,33,1,0,0,0,0,0]`; guestc froze at
`guest.sync/point` tick 169277496260885 loop=2294 job=561
`v=[3,0,0,0,2,0,1,0,...]` (thread6 marker before `osRecvMesg` done receive).
Output ends 1.841 s after the guest freeze with no stalled/stopped marker and
no cap. Decoding: `run_entity_script` entry 169277496640781 -> return
169277496642031 (1.25 ms, 3 command dispatches) for `arg0=0x39399cd30`,
`unk16C->objectType=287` = `OB_TYPE_ANIMAL_OFFSET(256)+DOG(31)`,
`commands.unk19C.count=11`, `payload.type=19 (0x13 delete_or_run_target)`,
`unk1A8` base index 33 (stable script index; INTRO global cmd 44 is type 0x13).
The post-call checkpoints in `overlay2_707310.c` were not reached, so the last
marker is the function exit inside `run_entity_script` and the stall lies after
its return. Uninstrumented callers in the animal path are
`overlay2_716900.c:1660` (`func_80309F38_71B5E8`, called by the animal loop at
`overlay2_6D9AF0.c:137/142`) and `overlay2_739290.c:732/767`
(`func_80328520_739BD0`, called at `overlay2_6D9AF0.c:150`). Candidate
post-return code includes `func_80309C8C_71B33C`, `func_80362CC4_774374`,
`func_803633C4_774A74`, `func_803071BC_71886C`,
`func_802A935C_6BAA0C` and `func_802AA0A0_6BB750`; exact blocker is not yet
proven. CmdType61 fix changed progress and FOV/render output (new frozen frame)
but did not eliminate frame 562.

**Host checks.** `native_snapshot_test` 118/0 MSVC and WSL GCC
ASan/UBSan; `native_snapshot_switch_test` 86/0 WSL ASan/UBSan;
`test_guest_diag_staging.py` 4/4; `build_cmd61_layout_host_test.py` 15/0
canary+ASan; native Python discovery 149 OK; HIL offline 110 OK; self-check
31/31. ECC: CmdType61 audit, snapshot architecture, INTRO causality subagents
and code-reviewer (production diagnostic-header leak fixed and covered).

**Evidence.** `out/native/evidence/session34/` (artifact identity/audits,
markers, stage verification, run result, close-app/netloader outputs,
attempt-1 snapshot/diag, parser outputs, tests).

## Next action (one)

Build a fresh separately identified diagnostic candidate (keep the `CmdType61`
fix; do not change game behavior) that adds bounded guest checkpoints around
the uninstrumented post-script-return region in the animal path: immediately
after `run_entity_script` in `overlay2_716900.c:1660`
(`func_80309F38_71B5E8`) and `overlay2_739290.c:732/767`
(`func_80328520_739BD0`), around `func_80309C8C_71B33C`,
`func_80362CC4_774374`, `func_803633C4_774A74`, `func_803071BC_71886C`,
`func_802A935C_6BAA0C`, `func_802AA0A0_6BB750`, and the animal-loop markers
after `func_80328520_739BD0`/switch, using exact fail-closed anchors and
synchronized snapshot stages. Run all project audits, then at most one bounded
60 s run with `--stall-seconds=30`, 90-second host timeout, `--no-restore`
from isolated `/switch/sssvnx-hil/` after fresh readiness, on-card SHA
verification, and verified non-restarting cleanup/retrieval. Predicted
observation: the first checkpoint reached after `guest.script/return`
identifies the exact blocking function/loop; falsifier: frame 562 exits or the
stall occurs before that post-return checkpoint. If the candidate cannot be
built/audited, do not run it. Evidence under
`out/native/evidence/session34/`.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`. The
owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path; Session 33 resolved R57 and Session 34
extended the exact frozen-frame allowlist after a fresh verified frame. Never
bypass the close-app gates with blind HOME/X/A input.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.**
  D-79; automatic recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL; metadata-only `hash_file` under lock
  is permitted.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure`.
- Both native diagnostic logs and the snapshot log can be HTTP 404 immediately
  and become readable later; preserve initial 404/stale distinctions. Re-read
  approved paths under explicit `hil.device_lock` after closure.
- `--no-restore` skips netloader restoration and post-exit capture but still
  cleans input; clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`;
  exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot are not foreground/sleep proof and
  never authorize restart. If screen is `unknown`, stop device actions.
- The running MCP adapter process may lag behind source commits; use fresh CLI
  processes for state-changing recovery until its operator restarts it.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
- close-app classification is German-1280x720-specific; default close-app
  still treats only `black`/`unavailable` as NO_FRAME and fails closed on a
  non-black rendered `unknown` frame. The opt-in `--sssv-frame` path
  requires two live JPEGs >=0.5 s apart matching the SAME exact fingerprint
  (`28153 B`/`A7AC8D8F...7161` from S30/S31 or
  `25812 B`/`CA1AAA94...0D41` from S34) before one HOME; it never accepts a
  caller hash and retains verified `_close` X/A gates. Record any unmatched
  screen and never bypass these gates with blind input.
