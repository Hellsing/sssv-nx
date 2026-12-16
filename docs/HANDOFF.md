# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route, production path since ADR 0004
/ D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

M04A status: N01/N02/N03 host-complete; N04 overlay-2 data/link closure DONE on
host (session 23). Sessions 24-30 fixed the water overflow, level-data
serialization/DMA rejection, LE `Pos`, `FracIntHelper`/`G_VTX`, overlay-2
reload diagnostics, and the KSEG LookAt pointer mask; session 30
hardware-validated the LookAt fix and sustained overlay-2 level-36 rendering
(552 overlay-2-era frames by `elapsed=30`, `game_frames=813`) but found the
post-30 s main-thread stall (`shader_program_valid
id0=d0003d32818a818a id1=ffffffffffff0211` last shader). Session 31 built and
ran the diagnostic-only lock-free snapshot observer once (no restart) and
reproduced the stall earlier (after `elapsed=20`, same shader pair, last
stdout line 5612). The snapshot file was not retrieved: initial reads were HTTP
404 stat failures; delayed reads included connection resets; post-run
close-app failed closed `screen=unknown` on the same frozen rendered frame
(`A7AC8D8F...7161`). Session 32 was host/offline only: it verified the existing
Session-31 evidence, classified the errors, ran scratch host controls, and left
the device untouched because operator closure is still UNKNOWN. The separate
GU correction `41426ff` is committed/host-verified but absent from the frozen
Session-31 diagnostic artifact and not hardware-validated. N08 remains open.
Open risks: R47-R58 except R54 (hardware-validated for observed LookAt path).
Signed left-shift UB in pinned `mtx.c` remains reported but unfixed.

## Session 32 (2026-12-16 UTC, host-only/offline; no target/Switch build/deploy/launch/restart; host scratch probes only)

Starting branch/HEAD `main` `d858db38255afe8cc1f53852ab6a6ffaa58f93a3`, clean.
Pins verified clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, legacy upstream
`a4dbfe40e205bd804c76db62227e94f6d5858a9b` (pre-existing dirty submodules/tools
untouched). The frozen Session-31 diagnostic artifact came from `a78c9fe`; the
separate GU commit `41426ff` was absent. Original run/evidence files were not
modified. No target/Switch build, deploy, launch, push, release, device action or
game-data transfer occurred; only host scratch probes were compiled/run.

**Operator closure remains unconfirmed (D-79 blocker).** The latest HIL run
directory is `out/hil/runs/recovery-20261216-104242-5t2y` (close-app failed
closed `ok=false state=unknown screen=unknown`, no input, screenshot
`A7AC8D8F...7161`). No newer HIL run or explicit operator confirmation exists;
the session brief is not confirmation. Final console state is UNKNOWN. Sections
requiring device reads (approved snapshot retrieval/status) are **NOT
PERFORMED**; per the session brief no device actions until the operator
positively confirms non-restarting closure (D-79 separately forbids restart
without fresh owner authorization and permits bounded non-restarting
close-app/unlock/receiver restore).

**Existing Session-31 evidence verified (offline).**
`out/hil/runs/nxlink-20261216-104025-bjdi/result.json` and
`nxlink.stdout.log`: runId `nxlink-20261216-104025-bjdi`, local/on-card NRO
`1E5C33A470761711B1DE8803DAA9955872D20AEC1BCA08C78FC8D0F232407083`, stdout
405,301 B / 5,612 lines SHA-256
`A2DFCEDCC174993EB25D94B353A0AA4EABEE1731B2760F162F8AE67D1DE88FB7`; matches
HANDOFF at `d858db3`. Attached reader
`C:\Users\laris\Downloads\sssv-nx-evidence.py` (SHA-256
`4D4AF3F12D9C278A026A5671C57468D8F1C188D74A5185F8A4A38D2388FDB1B3`) inspected
and run offline: `--self-test` PASS; `--run-dir` verified identity/counters and
returned an empty vbo-mismatch list (runtime check dormant, see below). Outputs: `out/native/evidence/session32/evidence-self-test.json`
and `evidence-run.json`.

Initial `diagnosticCapture` error bodies:
- `/switch/sssvnx-game/native-diag.log`: `HTTP 404 from /files?path=/switch/sssvnx-game/native-diag.log: {"error":"no such file or directory"}`
- `/switch/sssvnx-game/native-snapshot.log`: `HTTP 404 from /files?path=/switch/sssvnx-game/native-snapshot.log: {"error":"no such file or directory"}`

These are **stat** failures, not fopen failures:
`TooTallNate/sys-autopilot@031797c758e113b794840188df83187f5eb30b16`
`source/common/files.c:312-315` emits `"no such file or directory"` when `stat`
fails; `:273-276` emits `"file not found"` when `fopen` fails after stat. The
installed lightweight B01 candidate (deployment manifest
`out/hil/manifests/20261211-091411-b01-ftp-install.json`, candidate SHA
`1A25D243...EBC1`) changes `files.c` only at 131-137 (candB shifts later lines
+4, same semantics); `/status` version `1.6.0` cannot distinguish stock 1.6.0
from B01. `libnx@7644c9b26099aa2d2145bc72a21ee24190e92085`
`nx/source/runtime/devices/fs_dev.c:1102-1164` `fsdev_stat` calls
`fsFsGetEntryType` (:1119) and for files attempts `fsFsOpenFile(...,
FsOpenMode_Read)` (:1135); neither 404 proves why the operation failed. Later
read attempts were distinct: post-run snapshot and delayed/late diag reads were
HTTP 404 stat bodies; delayed/late snapshot and post-run diag reads were
`ConnectionResetError` transport failures.

Startup stdout: line 9 `SSSV_NATIVE_DIAG status=ok
path=/switch/sssvnx-game/native-diag.log`; line 10
`SSSV_NATIVE_DIAG_BACKEND open_rc=0x00000000 first_failure_rc=0x00000000
first_failure_op=0` (startup store only); line 12 `SSSV_NATIVE_SNAPSHOT
status=started path=/switch/sssvnx-game/native-snapshot.log`.
`status=started` proves only `threadCreate`/`threadStart` success
(`native_main.cpp:152-162`, `native_snapshot_switch.cpp:96-117`); the observer
return is discarded at `native_snapshot_switch.cpp:70` (`(void)`), and
`SnapshotOpen` collapses store-open/header-write failure to -1 (observer -2)
while `SnapshotWriteLine` collapses write failure to -1 (observer -3). Scratch
tests with the existing `FakeSink` and real `native_snapshot.cpp` (WSL GCC
13.3.0 `-std=c++17 -O0 -fpermissive -pthread`) produced: open failure `rc=-2`
(opens=1, closes=0, writes=0, write_attempts=0); pre-open header-budget
rejection `rc=-1` (opens=0, closes=0, writes=0, write_attempts=0); first-record
failure `rc=-3` (opens=1, closes=1, writes=0, write_attempts=1, total_bytes=35
header-only). All are invisible after the
discard. Gap: no host adapter test compiles `native_snapshot_switch.cpp`, and
existing `FakeSink` cannot model header-write failure after store open.

**Snapshot file status.** No raw `native-snapshot.log` exists locally; initial
read was 404 at stat, later reads were resets; raw bytes/SHA-256/header/record
count/tail/limits are **UNKNOWN**; `sssv-nx-evidence.py --snapshot` **NOT
RUN**. Expected header: `SSSV-SNAP v1`, `BUILD=m04a-snapdiag-20261216-s31`,
`RUN=nxlink-20261216-104025-bjdi`,
`PATH=/switch/sssvnx-game/native-snapshot.log`. Observer defaults:
sample 200 ms, min write 250 ms, heartbeat 2000 ms, stall 1000 ms, repeat
5000 ms, max 512 records / 262,144 bytes (`native_snapshot.cpp:470-481`); HIL
snapshot capture budget 300000 B (`nxlink_runner.py:169-175,200-201`) avoids
tail truncation (`hil_switch.py:704-705`). No `stalled=1`/`stopped=1` claim is
possible from the missing file.

**Session-31 stdout timeline and narrowest interval.**
- level 36 enter/return lines 706/715; 8 tracked overlay-2 tasks seq=261..268
  end `SCHED_DONE` line 5367;
- `SSSV_NATIVE_PROGRESS elapsed=10 frames=637 game_frames=379` line 5530;
  `elapsed=20 frames=1629 game_frames=679` line 5585; no `elapsed=30/40/50/60`;
- last line 5612 `SSSV_NATIVE_SHADER_TRACE shader_program_valid
  id0=d0003d32818a818a id1=ffffffffffff0211 valid=1 vs_bin=768 fs_bin=2816`;
- no FATAL/APP_EXIT/RESULT/token_low_pointer (VBO MISMATCH branch dormant:
  `layoutChecked` defaults true at staged gfx_deko3d.cpp:477); last timestamp line
  164 `[2026-12-16 11:40:35.425]`; no matching fatal/crash evidence captured
  and symbolization NOT PERFORMED (no verified exception/load base).
- Session 30 counterevidence: line 5841 same shader pair valid, line 5842
  `SSSV_NATIVE_PROGRESS elapsed=30 frames=2050 game_frames=813`, then silence.

In frozen staged source `gfx_deko3d.cpp:1793-1890` (`CreateProgram`), line 5612
is emitted at :1879-1881 after both cache-hit `LoadDksh` calls return ok=1 from
:1878 (`LoadDksh`:1764-1791). The next snapshot hooks are DKTRACE :1882,
`program_create_return` :1886 and stage-114 return :1888, but no later stdout
marker is guaranteed: INTERP_TRACE hit its 4096 cap at line 5033, SHADER_TRACE
is the only ungated trace, DK_TRACE requires
`sssv_native_diag_interp_trace_enabled()` which is cleared after the first
overlay-2 job (`gfx_submit.cpp:333-351`), the 8-task tracker exhausted at
seq=268 (`gfx_submit.cpp:82`), `frame_exit` is bounded to reload/frame<=4
(`stage_game_sources.py:2001,2024`), and first-draw markers are one-shot.
Therefore the narrowest supported interval is **after line 5612's
`shader_program_valid` for `d0003d32818a818a/ffffffffffff0211` (after both
cache-hit LoadDksh ok=1) and before the missing next `SSSV_NATIVE_PROGRESS
elapsed=30`/deadline/RESULT**; the exact sub-call (CreateProgram return, VBO
build, Flush/DrawTriangles/FlushState, EndFrame/fence/acquire/present/flush,
SDL/pacing or worker handoff) remains UNRESOLVED. `game_frames=679` is not
evidence of the final frame; silent frames occurred after the 8-task tracker
ended at 269. `sched.worker_submit` and `bridge.job_wait_result` are one
synchronous worker handoff chain (`libultra_compat.c:437-456` ->
`gfx_submit.cpp:660-681` -> `gfx_bridge.c:208-218`), not the cache-hit shader
compiler path; guestf/guestc values are unavailable without the snapshot.

**Independent ColorCombinerKey defect (host sensitivity only).**
Pinned `include/fast/interpreter.h:90-98` (same staged) declares
`combine_mode`, `options`, `shader_id` with defaulted `<=>`;
`src/fast/interpreter.cpp:1940-1944` (staged 2016-2020) constructs
`ColorCombinerKey key;` and sets only `combine_mode`/`options`.
`LookupOrCreateColorCombiner` (pinned 435-446; staged 470-482) compares/finds
the full key and flushes on miss. `GenerateCC` (pinned 198-203,427-428; staged
233-238,462-463) uses only `combine_mode`/`options` to derive
`comb->shader_id0/1`; the separate program cache uses pair
`(comb->shader_id0, comb->shader_id1 | tm*...)` (`interpreter.cpp` staged
2160-2167; `gfx_deko3d.cpp:629,1811,2315-2317`). High id1 bits are the
`-1 << SHADER_ID_SHIFT` (shift 17) shader sentinel (`interpreter.cpp:1921-1925`
pinned / 1997-2001 staged), not an address fault. Target build flags are
`-O3 -std=c++20` without `-ftrivial-auto-var-init`
(`build-m04a-snapdiag31/build.ninja:15579-15584`).
Scratch probe `out/native/evidence/session32/scratch/color_combiner_key_probe.cpp`
with exact key definition under WSL GCC 13.3.0 `-O0 -std=c++20`:
- fully initialized keys differing only in `shader_id`: separate map entries
  (`map_size=2`); changed options also `map_size=2`;
- original construction: default `shader_id=00000000000011ff`/repeat
  `0000000000000001` (`repeat_equal_original=0`, value_init `0`, lookup miss
  then `map_size=2`); `=zero` `shader_id=0` (equal, `map_size=1`); `=pattern`
  `shader_id=fefefefefefefefe` (not equal to zero key, `repeat_equal_original=1`,
  lookup miss then `map_size=2`). Reading the indeterminate member is UB;
  `-ftrivial-auto-var-init` is a nonstandard GCC extension and `-O0` results
  are host stack-layout observations only.
Pinned Shipwright `ac8b23a` pins the same libultraship `90af8e5`; upstream
`Kenix3/libultraship` main `759b1340` still has the same construction, so no
upstream fix was adopted. This is host sensitivity only; target behavior and
freeze causality are NOT proven. No draw is independently tied to the final
shader pair after line 5612, so the 21-floats/vertex and
`lenFloats==63*numTris` check is NOT PERFORMED; the runtime VBO MISMATCH branch
is dormant (`layoutChecked` defaults true at gfx_deko3d.cpp:477) and compares
`lenFloats/(numTris*3)` with `stride/4`. Vendor, target, GU and LookAt sources
were left unchanged.

**ECC use and gaps.** search-first skill; independent read-only `code-explorer`
(HIL/HTTP/files path) and `architect` (renderer/guest timeline) reviews; no
subagent touched HIL/device or edited files. `tdd-guide` reviewed the host test
matrix; `tdd-workflow` and `cpp-testing` skills applied to scratch probes (no
production code change, so no production RED/GREEN checkpoint). `cpp-reviewer`
and `code-reviewer` challenged the evidence; `verification-loop` manual phases
recorded. Gaps: operator closure UNKNOWN; raw snapshot unavailable; no device
read/status; no target runtime key proof; no executable Switch SnapshotOpen
adapter test; no tied-draw layout check (runtime check dormant).

## Next action (one)

Host-only, with all device actions still stopped until operator confirmation:
add a host-tested diagnostic surface for the independent snapshot observer's
first write result so open/header/first-record failures return distinct,
visible outcomes (for example, surfacing observer rc/first-failure through the
existing diagnostic path rather than discarding it). Predicted observation:
scratch/host tests using the existing `FakeSink` plus a Switch-store adapter
show distinct visible status for -1/-2/-3 (including header-only state);
falsifier: any open/header/first-record failure remains silent or the observer
return remains discarded. Do not build/deploy/launch a Switch artifact until
this is host-tested and closure is positively confirmed; evidence stays under
`out/native/evidence/session32/`.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`. The
owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path. Session 32 took no device actions; the last
close-app in Session 31 failed closed on the rendered unknown screen; no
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
