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

M04A status: N01/N02/N03 host-complete; **N04 overlay-2 data/link closure
DONE on the host 2026-12-15 (session 23)**. Sessions 24-29 fixed water overflow,
level-data serialization/DMA rejection, LE `Pos`, `FracIntHelper`/`G_VTX` tail
bytes, overlay-2 reload diagnostics, and the KSEG LookAt pointer mask. Session
30 hardware-validated the KSEG LookAt fix, sustained overlay-2 level-36
rendering (552 overlay-2-era frames by `elapsed=30`, `game_frames=813`), and
found the post-30 s main-thread stall (`shader_program_valid
id0=d0003d32818a818a id1=ffffffffffff0211` was the last pre-stall shader).
Session 31 built and hardware-ran the diagnostic-only lock-free snapshot
observer candidate once (no restart): the stall reproduced earlier, after
`PROGRESS elapsed=20` and the same `shader_program_valid` id, with no PROGRESS
30+ / RESULT / APP_EXIT / crash during the 90 s timeout. The observer logged
`SSSV_NATIVE_SNAPSHOT status=started path=/switch/sssvnx-game/native-snapshot.log`,
but HIL reads of `native-snapshot.log` and `native-diag.log` returned HTTP 404
or connection reset while the hung NRO remained foreground; non-restarting
`close-app` again failed closed `screen=unknown` on the same frozen rendered
frame (`A7AC8D8F...7161`), so the snapshot content was **not retrieved** and
exact blocking sub-stage remains unresolved (R55/R57/R58). The separate host
GU compatibility correction is committed (`41426ff`) and host-verified with
MSVC, clang-cl UBSan and payload translation tests, but is **not** in the
diagnostic artifact and **not hardware-validated**. N08 remains open. Open
risks: R47, R48, R49, R50, R51, R52, R53, R55, R56, R57, R58; R54 is
hardware-validated on the observed LookAt path. Signed left-shift UB in pinned
`mtx.c` remains reported but unfixed (out of scope).

## Session 31 (2026-12-16, host + one bounded run; no restart)

Starting HEAD `52a0addbbf20f9add74471fac5276450379c5236` clean. Pins verified
clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, legacy upstream
`a4dbfe40e205bd804c76db62227e94f6d5858a9b` (pre-existing dirty
submodules/tools untouched). Commits: `a78c9fe` diagnostic snapshot observer
(amended once after the first build attempt caught a generated thread6
14-vs-13 argument call; no artifact from the failed attempt survived);
`41426ff` host GU correction (separate, not in diagnostic artifact); docs
commit follows.

**Diagnostic-only snapshot build (fresh isolated dirs).**
`out/native/build-m04a-snapdiag31` (`m04a-snapdiag-20261216-s31`, fresh
`sssv-ov2-snapdiag31` / `lus-staged-snapdiag31` / `imgui-staged-snapdiag31`,
LINK_GAME=ON, OVERLAY2_LINKED=ON, DIAGNOSTIC=ON, EARLY_BOOT_DIAGNOSTIC=OFF,
built from `a78c9fe` before the GU fix):
NRO `1E5C33A470761711B1DE8803DAA9955872D20AEC1BCA08C78FC8D0F232407083`
13,578,296 B; ELF `C8A70B71D483616C43DB93B9253F53A1CD4D233DF03B4F83BE677CA242D58082`
34,579,328 B; map
`693C32AF0AC79A7A4AC109C5528F0D7B4D50BC32BBED3C8F6FA4EFA2D2827715` 16,501,213 B;
NACP `A35F1E24...0242`; build log
`5375201A...9A62` 191,241,104 B. LUS trace patch SHA
`b85e8043...0ce5` matches CMake/stage_lus; patched gfx_deko3d
`a8a292a7...32ec`, gfx_sdl2 `e4dceaee...d4ee`, interpreter `6593fb52...e5fb`.
Audits exit 0: `audit_link` PASS bytes=16,311,006; UAM isolation PASS 13/0
trace on; `audit_artifact --profile full-native` errors=0 mapped=18,321,408
rela=638 relr_entries=984 relr_target_count=32742; `nm -u` 0. ELF strong
providers include LUS `__libnx_exception_handler` 0xe0d40,
`__nx_exception_stack` 0xe18060, `__nx_exception_stack_size` 0xc94930, plus
snapshot core symbols (`sssv_snap_observer_run` 0x21ba0 etc). NRO markers:
`SSSV-SNAP v1`, `native-snapshot.log`, `SNAP tick=`, `SSSV_NATIVE_SNAPSHOT`,
`lus.deko_screenshot_wait`. Diagnostic hooks are compile-time guarded; no
production behavior changed. Snapshot observer is a separate low-priority
libnx thread (`0x38`, 64 KiB stack) using per-owner seqlock atomics (AArch64
release fence after odd sequence), fresh generation/loop/job/present/sched
counters, own bounded `SssvDiagStore` at `/switch/sssvnx-game/native-snapshot.log`
(512 records / 256 KiB), independent of `startup_diag`/stdout/nxlink. HIL
snapshot capture budget raised to 300,000 B so >64 KiB capture preserves the
run-identity header. LUS hook stages include distinct deko wait stages 101-103
(readback/tex-write/screenshot) plus 98 flush wait, 90-100 deko and 110-116
shader-worker events; guest overlay2/thread6 hooks report overlay state,
overlay id, intro flags, frame loop and load_overlay enter/return. LookAt
producer/consumer host test remains normal `45/0`, legacy control `45/15`
(exit 0) after pinning exact failures and separating output dirs.

**Hardware run (one run, no restart).** Fresh CLI status uptime 158,455 s;
`ready --no-reboot --timeout 180` `recovery-20261216-104019-0f3c` returned
`ok=true canTransfer=true state=sphaira-visible screen=sphaira
restartAuthorized=false`. One run `nxlink-20261216-104025-bjdi` (remote
`/switch/sssvnx-hil/sssvnx-native-s31-snapdiag.nro`, args
`--seconds=60 --stall-seconds=30`, log path
`/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no
input/ROM/save, on-card SHA matched): elapsed 90,068.57 ms, nxlink exit 1,
timedOut=true, processLeaked=false, inputCleared=true, inputsApplied=[],
verdict FAIL `timeout`. stdout 405,301 B / 5,612 lines SHA
`A2DFCEDCC174993EB25D94B353A0AA4EABEE1731B2760F162F8AE67D1DE88FB7`; stderr 0 B.
No RESULT/APP_EXIT/FATAL/token_low_pointer. The run completed title/overlay-1
and overlay-2 level 36, 8 tracked tasks seq=261..268, TEXT messages=215;
PROGRESS lines only line 5530 `elapsed=10 frames=637 game_frames=379`, line
5585 `elapsed=20 frames=1629 game_frames=679`; last line 5612
`SSSV_NATIVE_SHADER_TRACE shader_program_valid id0=d0003d32818a818a
id1=ffffffffffff0211 valid=1 vs_bin=768 fs_bin=2816` (same shader program id
as Session 30's last pre-stall line). No PROGRESS 30/40/50/60, deadline,
RESULT or APP_EXIT appeared for the rest of the 90 s: the post-30 s stall
reproduced, here inside a frame after elapsed=20 and after shader valid,
before returning to the progress check. Diagnostic line 12 logged
`SSSV_NATIVE_SNAPSHOT status=started path=/switch/sssvnx-game/native-snapshot.log`.
Immediate capture got HTTP 404 for `native-diag.log` and `native-snapshot.log`;
stale `native-boot.log` 2,669 B `688A9D78...4828` (S19). Post-run delayed reads
returned HTTP 404 / console connection reset, so snapshot content was NOT
retrieved; exact blocking sub-stage remains unlocalized (R55/R58).

**Cleanup blocked (D-79 honored).** Post-run screenshot
`A7AC8D8F5830B553CBAAF662D345B357A4733A410DBDDD6F3120D360897E7161` 28,153 B is
byte-identical to Session 30's frozen rendered foreground (white polygon +
marks on black; non-uniform). Fresh CLI `close-app` `recovery-20261216-104242-5t2y`
failed closed `ok=false state=unknown screen=unknown restartAuthorized=false`
with no input. Device actions were stopped; final status uptime 158,626 s
continuous (158,455 -> 158,626; no restart), battery 100%, lock absent,
nxlink exited, port 28771 free. Console is NOT ready for another run; visual
correctness/gameplay NOT VERIFIED.

**Host tests and reviews.** `native_snapshot_test` `RESULT: PASS checks=93
failures=0`; `crash_log_gate_test` `PASS checks=10 failures=0`;
`test_crash_log_gate_contract.py` passes; Python discovery 138 OK; HIL offline
92 OK; targeted 59 OK. ECC search-first + pinned/online GU/switch source
recheck + independent code-explorer x2/architect + cpp-reviewer/code-reviewer/
tdd-guide reviews; findings addressed before successful build (AArch64
seqlock release fence, torn-read `torn` formatting, stop-line write failure
return, limit/header byte-budget contracts, distinct deko wait stages 101-103,
guest overlay-load return mapping, thread6 symbol/arity/loop fixes, 300,000 B
snapshot capture budget with >64 KiB header test, strengthened contract/
staging drift and production-staging negative tests, control-profile snapshot
tokens, README suite registration).

**Separate GU compatibility correction (`41426ff`, host-only).** Links the
real `gu_compat.c` against fresh staged 2.0I headers in MSVC and clang-cl UBSan
builds plus payload test through staged `gSPLookAtX/Y`, real `gfx_token.c` and
production `gfx_translate.cpp`. RED baseline `--expect-red` exit 0: `GU_PROBE
checks=62 failures=43`, `GU_EXTRA checks=178 failures=58`, UBSan
`gu_compat.c:42/45` signed left-shift runtime errors; baseline payload
`RESULT: FAIL checks=29 failures=6`. GREEN: `GU_PROBE 62/0`, `GU_EXTRA 178/0`,
payload `RESULT: PASS checks=29 failures=0`, no UBSan output in both normal and
UBSan builds. Fixes: unsigned `guMtxF2L` packing; reference `guPerspectiveF`
matrix/clip planes/all-16 scale and `perspNorm` formula; `guLookAtHiliteF`/
`guLookAtReflectF` both axes, colors, FTOFRAC8 and near-opposite fallback;
`guRotateF` row-vector signs with zero-axis guard; `guRotateRPYF` composition
guard retained. Not included in the Session-31 diagnostic artifact; hardware
validation NOT PERFORMED.

## Next action (one)

Do not build or deploy another artifact or rerun the unchanged candidate.
With all device actions stopped while the console returns `screen=unknown`,
first obtain non-restarting operator closure of the frozen foreground (D-79:
never restart without a fresh explicit owner instruction; do not bypass the
close-app guard with blind input). Then, under approved HIL read, retrieve
`/switch/sssvnx-game/native-snapshot.log` from Session-31 run
`nxlink-20261216-104025-bjdi` (expect header `SSSV-SNAP v1`,
`BUILD=m04a-snapdiag-20261216-s31`, `RUN=nxlink-20261216-104025-bjdi`, and
final records whose `main=` owner segment identifies the blocking stage with
`stalled=1`); falsified/confirmed by the recovered header and last `main=`
stage identifying the call after `shader_program_valid id0=d0003d32818a818a
id1=ffffffffffff0211`; if the file is absent or header mismatched the
retrieval hypothesis failed. Keep evidence under
`out/native/evidence/session31/`; GU `41426ff` remains host-only pending
hardware validation.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 31 used only
non-restarting fresh-CLI readiness, one bounded run, and one non-restarting
`close-app` attempt that failed closed on the rendered unknown screen; no
restart occurred (uptime continuous 158,455 -> 158,626 s). Do not bypass the
close-app guard with blind HOME/X/A input.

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
- close-app classification is German-1280x720-specific and only treats
  `black`/`unavailable` as an actionable hung frame; a non-black rendered
  frozen frame returns `screen=unknown` and fails closed without input. Record
  this state honestly; do not bypass it.
