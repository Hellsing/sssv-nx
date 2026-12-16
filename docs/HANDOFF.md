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
DONE on the host 2026-12-15 (session 23)**. Session 24 fixed the proven
`gWaterTextureBuffer` img_water overflow; session 25 closed the serialized
level-data/DMA rejection defects; session 26 fixed the little-endian `Pos`
layout; session 27 fixed the confirmed little-endian `FracIntHelper` and
big-endian `G_VTX` tail-byte defects; session 28 reproduced the overlay-2
boundary and built the diags28 reload/pipeline diagnostic candidate.
Session 29 localized the overlay-2 stall to the N64 KSEG pointer mask in
`sssv/hilites.c` and built the audited candidate
`out/native/build-m04a-ov2-ksegfix`. **Session 30 ran that unchanged
candidate once on hardware (no restart): the original LOOKATX/LOOKATY
boundary was passed (`run_step_done` both commands, full tokens, no
`token_low_pointer` warnings), overlay-2 level 36 rendered and retired
multiple frames (8 explicitly tracked frames seq=261..268; 552 overlay-2-era
frames presented by `elapsed=30`, `game_frames=813`), confirming sustained
level rendering. The run then stalled inside one main-thread
`sssv_native_game_run_frame()` call after `elapsed=30`: no PROGRESS 40/50/60,
no RESULT/APP_EXIT, host timeout 90 s. Non-restarting `close-app` failed
closed on the rendered-but-frozen foreground (`screen=unknown`), so the
console is NOT ready for another run and host cleanup is incomplete. A new
linked source-level pointer narrowing was found in `sssv/animals/scorpion.c`
(not reached on the level-36 path, not fixed).** N08 remains open. Open risks:
R47, R48, R49, R50, R51, R52, R53, R55, R56, R57; R54 is hardware-validated
on the observed LookAt path. Signed left-shift UB in pinned `mtx.c` remains
reported but unfixed (out of scope).

## Session 30 (2026-12-16, hardware validation; one bounded run, no restart)

Starting HEAD `c7bb20a63ad792a17df5ce9da97cb5bf69bc402c` clean. Pins verified
clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, legacy upstream
`a4dbfe40e205bd804c76db62227e94f6d5858a9b` (pre-existing dirty upstream
submodules/tools untouched). Frozen Session-25..29 artifacts re-hashed
unchanged; candidate `out/native/build-m04a-ov2-ksegfix` unchanged
(NRO `897393E5...D2C7` 13,566,008 B; ELF `A3630A4B...6257` 34,466,632 B; map
`C5B0DD3B...93FE` 16,485,528 B; NACP `A35F1E24...0242` 16,384 B).

**Fresh CLI HIL (no restart).** `ready --no-reboot --timeout 180`
(`recovery-20261216-051531-x9et`) returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, `screen=home`, uptime 138,969 s,
`restartAuthorized=false`. The running MCP adapter was not used for
control-plane operations. One unchanged bounded run:
`nxlink-20261216-051542-d0cy` (remote
`/switch/sssvnx-hil/sssvnx-native-s29-ksegfix.nro`, args
`--seconds=60 --stall-seconds=30`, log
`/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no
input/ROM/save; local/on-card SHA matched). Result: nxlink elapsed
90,141.45 ms, exit 1, `timedOut=true`, `processLeaked=false`,
`inputCleared=true`, verdict FAIL `timeout`, no RESULT/APP_EXIT. stdout
426,376 B / 5,842 lines SHA `B4562F15...80EB`; stderr 0 B.

**KSEG fix hardware-validated.** The Session-29 failing command now completes:
`step n=76488 ... op=0x03 depth=2 w0=03840010 w1=df4c3a00` followed by
`run_step_done depth=2`; `step n=76489 ... w0=03820010 w1=df4c3a10` followed
by `run_step_done depth=2` (both LOOKATX/LOOKATY, length 0x10; resolved
full-width host pointers whose low 32 bits are printed by the trace; +0x10
= `LookAt.l[1]`; no `token_low_pointer` anywhere). Target preprocessing
confirms staged `hilites.c` expands through `sssvnx_gfx_token_from_ptr` on
`&...lookAts[usedHilites].l[0]/.l[1]`
(`out/native/evidence/session30/preprocess-hilites.i:9594-9595`).

**Rendering/frame evidence.** Overlay-2 load=0 entry=2, level 36 enter/return,
full reload frame=1, then tracked tasks accepted=262..269 / seq=261..268 each
translated `ok=1 packets=188 used_words=7668` and reached `DRAW_RETURN ok=1`,
`PRESENT game_frames=262..269`, `WORKER_RETURN status=0`, `SCHED_DONE`
(8-task diagnostic budget; interp trace capped at 4096 lines; only first
overlay-2 job has DK/interp trace). PROGRESS lines: `elapsed=10 frames=333
game_frames=284`, `elapsed=20 frames=1158 game_frames=541`, `elapsed=30
frames=2050 game_frames=813` — 552 overlay-2-era presented frames by 30 s.
Delayed `native-diag.log` 5,335 B SHA `8DEBB073...F542` (`#0..#90`, includes
`FIRST_GRAPHICS_PRESENT value=1` and overlay2 dequeued/draw/present seq
261..268); immediate capture HTTP 404. `native-boot.log` is stale Session-19/18
(2,669 B SHA `688A9D78...4828`, build m04a-shadertrace). No new crash/fatal.
Outcome **A. SUSTAINED_LEVEL_RENDERING_CONFIRMED**; visible correctness NOT
VERIFIED (post-run foreground capture shows a frozen white polygon + three
small marks on black, 2.352% nonblack, SHA `A7AC8D8F...7161`; no GPU readback,
no input/gameplay).

**New blocker after 30 s.** Last stdout line 5,842 is PROGRESS `elapsed=30`
(right after `shader_program_valid id0=d0003d32818a818a id1=ffffffffffff0211`);
PROGRESS `elapsed=40` and 60 s deadline/RESULT/APP_EXIT never appear despite
90 s host timeout. Watchdog/deadline run only between game-frame calls
(`native_main.cpp:185-235`), so the main thread is blocked inside one
`sssv_native_game_run_frame()` call after `elapsed=30`; exact sub-boundary
(deko3d fence/acquire/present/flush, shader wait, draw, job/worker handoff)
is unresolved. No sticky failure marker.

**Cleanup incomplete (D-79 honored).** Post-run fresh CLI `close-app`
`recovery-20261216-051814-835j` returned `ok=false`, `state=unknown`,
`screen=unknown`, `restartAuthorized=false` with no input sent (rendered frame
is not `black`/`NO_FRAME`, so close-app fails closed and will not send HOME).
Final status uptime 139,618 s continuous (no restart), battery 100%, lock
absent, nxlink gone, port 28771 free. Console foreground appears to remain
the frozen NRO; **not ready for another authorized run** without operator
handling or an approved non-restarting resolution.

**Pointer audit + semantic regression.** `out/native/evidence/session30/`
`pointer-audit.txt`: staged R4300.h `K0_TO_PHYS`, os.h `OS_K0_TO_PHYSICAL` /
`OS_PHYSICAL_TO_K0`, PR/mbi.h `SEGMENT_OFFSET`, `osVirtualToPhysical` and
prod compat macros were expanded with the target compiler and classified;
no `K1_TO_PHYS`/`KDM_TO_PHYS`/`OS_K1_TO_PHYSICAL`/`OS_PHYSICAL_TO_K1` uses in
compiled game sources; tortoise.c:415 preserved K0_TO_PHYS is idempotent
(nested token). **Confirmed linked defect not fixed:**
`sssv/animals/scorpion.c:203/205` `(u32)&D_04006190_ED740[...]` /
`D_040063D0_ED980[...]` and `:208` `(u32)(D_801D9EC4 + SEGMENT_OFFSET(spF4))`
truncate 64-bit host pointers before segment-offset write and `gSPVertex`
(four call sites :255/260/265/270); linked (`perform_behavior_scorpion`),
not reached in the Session-30 level-36 evidence; needs dedicated fix/test.
`objects.c:19` collision top-nibble test is ambiguous/LP64-risky; left
unchanged. Token low-pointer acceptance and dynamic/KSEG pass-through
preserved.

New test commit `c89420d2f90e3da5ab04f9c16a8e3e7474965921` adds
`switch/native/tests/build_lookat_pointer_host_test.py`,
`lookat_pointer_producer.c/.h`, `lookat_pointer_path_test.cpp` and README
coverage: compiles the staged 2.0I GBI headers with production
`sssvnx_gbi_compat.h` + real `gfx_token.c` + production `gfx_translate.cpp`,
real host allocations, verifies full-width LookAt tokens/translation/bytes/
two contexts/token idempotence/low-address round-trip, and includes a
controlled legacy masked producer detected as truncated (never dereferenced).
Result `RESULT: PASS checks=35 failures=0`. Verification: 19 existing host
suites 1,664/0; 21 targeted staging tests OK; native Python 129 OK; HIL
offline 91 OK; self-check 31/31. ASan/UBSan for the test-only harness NOT
RUN; no target/production source changed so no new artifact/ABI audit needed.
Independent ECC reviews: `cpp-reviewer`, `code-reviewer` and `tdd-guide`
reviewed `c89420d`; findings (vacuous Light-bytes unchanged assertion,
wrong host fixture `list_bytes`, host layout dependence, duplicate
assertion, legacy Y/word checks, null-deref guard, builder pin/timeout/exact
staged assertions/result regex, README suite counts/warning wording, missing
RED evidence) were fixed in `61cad2f` and all three re-reviews approved with
no remaining CRITICAL/HIGH/MEDIUM findings. GREEN `RESULT: PASS checks=45
failures=0`; controlled RED `--legacy-producer` `RESULT: FAIL checks=45
failures=15` exit 1 (`LEGACY_PRODUCER_CONTROL detected`).

## Next action (one)

Localize and fix the post-30 s main-thread stall before any new hardware
deployment: first resolve the console foreground non-restartingly (do not
restart under D-79; current foreground is the frozen rendered NRO and
close-app returns `state=unknown`/`screen=unknown`), then produce and review
a bounded diagnostic candidate that adds a main-loop heartbeat/watchdog
boundary inside `sssv_native_game_run_frame()` / `sssv_native_gfx_pump()` and
RendererJob/EndFrame stages (outside the exhausted 8-task/4096-line ranges)
to identify the exact blocking call; run it only after cleanup conditions
and fresh artifact audits pass. Falsified/confirmed by the next bounded
hardware run showing the exact stage where execution blocks after
`game_frames=813`; do not claim visual correctness or gameplay until
separately verified.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 30 used only
non-restarting fresh-CLI readiness, one bounded run, and one non-restarting
`close-app` attempt that failed closed on the rendered unknown screen; no
restart occurred (uptime continuous 138,962 -> 139,618 s). Do not bypass the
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
- Both native diagnostic logs can be HTTP 404 immediately and become readable
  later; preserve initial 404/stale distinctions. Re-read approved paths under
  explicit `hil.device_lock` after closure.
- `--no-restore` skips netloader restoration and post-exit capture but still
  cleans input; clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`;
  exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot are not foreground/sleep proof and
  never authorize restart.
- The running MCP adapter process may lag behind source commits; use fresh CLI
  processes for state-changing recovery until its operator restarts it.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
- close-app classification is German-1280x720-specific and only treats
  `black`/`unavailable` as an actionable hung frame; a non-black rendered
  frozen frame returns `screen=unknown` and fails closed without input. Record
  this state honestly; do not bypass it.
