# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route, production path since ADR 0004
/ D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 33 (2026-12-16 UTC): resolved R57 with the reviewed opt-in
`close-app --sssv-frame` path (commit `d448f74`), recovered the Session-31
snapshot and diag immediately after verified non-restarting closure, and
localized the R55 stall to thread7 inside overlay2 frame 562 entry-to-exit at
level 36 DMA_INTRO while main advanced without presentation. R58 is resolved.
Session 33 also implemented and host-tested the diagnostic-only lock-free
observer status report (commit `9f998eddc173dc2de9024896d5872ed9ea81bf9a`), not yet deployed or
hardware-validated. No new target run occurred. N08 open; R55/R56 open;
R47-R53/R56 remain open as recorded; separate GU correction `41426ff` remains
host-only and absent from the frozen S31 artifact.

## Session 33 (2026-12-16 UTC)

Starting HEAD `3e6108bf20e4daa09be0240b47caa472063b72d0` clean (session 32's
docs commit; parent `d858db3`). Pins verified clean and online HEADs matched:
`mkst/sssv` `1ed404c`, `libultraship-nx` `90af8e5`, Shipwright `ac8b23a`,
pcport `7a4a7d0`, legacy upstream `a4dbfe4`. Frozen Session-31 artifacts and
old HIL evidence were re-hashed unchanged (`1E5C33A4...407083`/`C8A70B71...8082`/
`693C32AF...7715`/`A35F1E24...0242`; S31 stdout/result/close-app hashes).

**R57 and evidence recovery.** The supplied `sssv-nx-session-33.zip` (18,147 B
SHA `94482C76A6393977CED15E90A75D8636A34B5D012570F278AC9EA7B117782C49`) was
extracted outside the tree; `sssv-nx-close.patch` was reviewed, `git apply
--check` passed, integrated and hardened (hard monotonic >=0.5 s gap with
deadline fail-closed, recognized Sphaira path retained, no caller hash, default
behavior/NO_FRAME unchanged). HIL offline tests **108 OK**, self-check
**31/31**, PowerShell 5.1 image oracle OK. Fresh CLI
`python tools/hil/switch_hil.py close-app --sssv-frame` run
`recovery-20261216-121837-jqd8` succeeded within its own lock: probe silent
once, auth enforced, two live JPEGs 578 ms apart both 28,153 B SHA
`A7AC8D8F5830B553CBAAF662D345B357A4733A410DBDDD6F3120D360897E7161`, neutral
warm-up, taps HOME -> X -> A through verified `active`/`dialog`/`home` frames;
`ok=true state=closed inputCleared=true restartAuthorized=false`, final home
JPEG 156,908 B SHA `0A068D4204323C32986808390B6421DB3F136E2B438DE606D3A85E71B6282986`
classified home; uptime continuous 158,626 -> 164,353 -> 164,392 s, no restart;
lock absent, port 28771 free, nxlink gone.

First post-close locked retrieval (`out/native/evidence/session33/attempt-1/`,
snapshot first then diag) succeeded: `native-snapshot.log` 62,776 B SHA
`AFF0AA4EF9D2E3125EEC615FC23383500FAF1225387C6BFB7E24D9069CEB5B68` with exact
header `SSSV-SNAP v1`, `BUILD=m04a-snapdiag-20261216-s31`,
`RUN=nxlink-20261216-104025-bjdi`, `PATH=/switch/sssvnx-game/native-snapshot.log`;
68 records lines 5-72, 0 trailing partial bytes, 27,222 ms span, max line
1,012 B, caps 512/262,144 not reached, no `stalled=1`/`stopped=1`.
`native-diag.log` 5,337 B SHA
`12AE580FBCD2673DABB5E94F90F9F73CF588E2FBE40057BD259B75D7AAD9F5DF`, `SSSV-DIAG v1`
exact identity, 91 records `#0..#90`, ends `OVERLAY2_GFX_PRESENT_SEQ=268`.
Offline reader `--self-test`, `--run-dir`, `--snapshot` exit 0.

**Stall localization.** L67 (`tick=158522326337291`) last changing presentation
`pres=813`; L68-L72 (`tick=158522732344114..158524354334687`) presentation
flat `pres=822`, `sched_ok=822`, `sched_fail=0` while `main.sleep/enter`
advanced pgen 161,742->164,913 and loop 2,114->2,274 (age 2..6 ms). gfxw
`gfx.task/return` froze at tick 158522598818854 (loop 822/job 821; age
133->1,755 ms), schedw wait at the same tick, guestf `guest.overlay_frame/point`
at tick 158522627450885 (frame 562, `v=[1,0,562,36,2,0,0,0,0,0,0,10,8]`), guestc
`guest.ctrl_loop/point` at tick 158522610719322 (loop 2299,
`v=[2,0,2299,-1,2,0,0,0,0,0,0,10,0]`), while retrace/global gen advanced.
Observer output ends after L72 with main age 6 ms, no stalled/stopped record,
no cap (reason unresolved). Guest values show level 36 DMA_INTRO,
`gOverlayState=2`, `D_80152E90=0`, `D_803C0426=0`, `D_803C042A=0`,
`gInputMode=0` USER, no state 3/3->5/`load_overlay(1)`. Narrowest interval:
inside `func_80294E50_6A6500` frame 562 between entry hook (staged
`overlay2_6A6500.c:46`; pinned `src.us/overlay2_6A6500.c:28`) and next hook
(pinned 329/341/359 event1 or frame end); `core/thread6.c:267-302` checked; no
deko wait; last valid shader not causal (S30 printed PROGRESS 30 after same).

**Observer status report (host-only, commit `9f998eddc173dc2de9024896d5872ed9ea81bf9a`).** Diagnostic-only
`SssvSnapStatus` (seqlock over 32-bit atomics) reuses `SssvDiagStore` raw
`first_failure_rc/op`, preserves first failure through close, captures final
flush rc even with core rc 0, tracks open/header/first/later/final/flush
operation, successful records, single close confirmations, join timeout/busy
refusal and prompt first-record visibility; main logs change-only
`SSSV_NATIVE_SNAPSHOT_STATUS at=startup|progress|shutdown ...` at a bounded
500 ms startup observation, 10 s progress and shutdown. Observer never writes
stdout/startup_diag; no new socket/mutex/heap/per-frame I/O. Tests:
`native_snapshot_test` 110/0 (MSVC + WSL GCC ASan/UBSan), new
`native_snapshot_switch_test` 68/0 (WSL ASan/UBSan), contract 7/7, native
Python 139 OK, supplied 13-case probe 13/13 before and after, target syntax
diag/OFF rc 0. NOT deployed/hardware-validated.

**ECC use and gaps.** search-first skill; read-only `code-explorer` (HIL/
observer paths), `architect` (recovery/status challenge), `tdd-guide` (failure
matrix), `tdd-workflow` and `cpp-testing` skills; `code-reviewer` approved HIL
changes before live use; `cpp-reviewer` reviewed native changes; `verification-loop`
run at closeout. Gaps: supplied zip absent until late attachment (then
extracted outside tree); observer status report has no target/hardware run;
no tied GPU/shader causal test; observer stop cause after L72 unresolved; no
new artifact/run because no reproducible defect and status report does not
instrument frame-562 interior.

**Evidence.** `out/native/evidence/session33/` (final-evidence.txt,
snapshot-tail-records.json, snapshot-decisive-samples.txt, snapshot-parsed.txt,
identity-and-captures.txt, attempt-1/, adapter-baseline/, adapter-status-test/,
tests outputs, close-app-stdout.json, status-after-close.json, image-stats).

## Next action (one)

Build a separately identified diagnostic-only candidate with bounded stage
markers inside `func_80294E50_6A6500()` covering the interval after the entry
hook (pinned `src.us/overlay2_6A6500.c:28` / staged `overlay2_6A6500.c:46`)
through pinned lines 314-346 and frame exit (pinned end / staged line 484),
preserving frozen S31/evidence and not mixing unrelated fixes (note whether GU
commit `41426ff` is included). Run all project audits, then at most one bounded
60 s run with `--stall-seconds=30`, 90-second host timeout, `--no-restore` from
isolated `/switch/sssvnx-hil/` after fresh readiness, on-card SHA verification
and verified non-restarting cleanup. Predicted observation: the last
frame-section marker identifies the exact blocking callee/loop entered in
frame 562 at level 36 DMA_INTRO; falsifier: frame 562 reaches exit/next hook
without blocking or the stall reproduces outside the bracketed interval. If
the candidate cannot be built/audited, do not run it; keep evidence under
`out/native/evidence/session33/`.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`. The
owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path; Session 33 resolved R57 with the owner-authorized
opt-in `--sssv-frame` path (verified remote closure, no restart; uptime
continuous 158,626 -> 164,392 s). Never bypass the close-app gates with blind
HOME/X/A input.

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
  requires two live JPEGs >=0.5 s apart matching exact 28,153 B/SHA
  `A7AC8D8F...7161` before one HOME; it never accepts a caller hash and
  retains verified `_close` X/A gates. Record any unmatched screen and
  never bypass these gates with blind input.
