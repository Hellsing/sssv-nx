# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route, production path since ADR 0004
/ D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 35 (2026-12-16 UTC): **Outcome A** — proved the Overlay-2 frame-562 root
cause offline (deleted-entity 0x7FFF collision sentinel OOB), implemented the
source-backed EU 1.1 guard in staged `sssv/collision.c`, passed host TDD and
all audits, and ran one bounded hardware validation. The fixed candidate
completed the full 60 s window with `RESULT: PASS` / `APP_EXIT=clean`, 2,411
presented game frames, progress through `elapsed=50`, and no crash/fatal; the
console was restored non-restartingly to verified `netloader-ready`. No
restart. **R55 resolved/ hardware-validated**; R56/R59/R60 remain open; N08
remains open for visual/gameplay acceptance; visual correctness/gameplay NOT
VERIFIED.

## Session 35 (2026-12-16 UTC)

Starting HEAD `e1745f723dcaa89cb4a4c01cdcbc732733456780` clean; commits
`af638e7` (RED host regression), `72f0652` (guard transform + staging/diagnostic
layering + manifest dedupe), `2b17906` (CMake production mandatory staged
collision.c), `06169b1` (test hardening), docs commit follows. Pins verified:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3` (clean),
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`,
`Shipwright-NX` `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, `pcport`
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, `SSSV-upstream`
`a4dbfe40e205bd804c76db62227e94f6d5858a9b` (owner dirty submodules/exes
preserved). No pin changes.

**Root cause (PROVEN offline from pinned source + local S25/S34 evidence).**
INTRO level 36 global commands 42/43/44 are `type 0x0003` wait_until condition
5 (waypointMode NONE), `type 0x003D` CmdType61 subtract slot 0x7FC8, and
`type 0x0013` delete_or_run_target; script 33 relative 9..11 executes them on
DOG objectType 287 (S34 snapshot v=[15361232176,287,11,19,0,0,33,1,...]).
`func_802C83CC_6D9A7C` (`overlay2_6D9330.c:197-210`) calls
`remove_collision_list` (sets all four cells 0x7FFF) and sets
`MOVEMENT_MODE_DELETED`, leaving `unk4A == 0`; the animal loop/post-script
caller continues (`func_802A935C_6BAA0C` -> `resolve_movement_and_collision`)
to `func_8030E208_71F8B8` -> `check_collision_against_animals_6C8C7C`.
Pinned US 1.0 `ssv/collision.c:843-862` has the guard `if
(arg0->collisionGridCells[0] == 0x7FFF) return 0;` only under `#ifdef BUGFIX`
(EU 1.1 comment "prevents lockup during DMA intro"); native US build omits
BUGFIX, so `tmp=0x7FFF` indexes `gCollisionGridHeads[32767]`. Native S34 map:
`gCollisionGridHeads=0xeb3860` (40 entries), LP64 `CollisionNode` stride 24;
`0x7FFF*24=0xBFFE8` -> `0xf73848`, inside `D_80302E88` BSS (`0xed6910`, size
0xad578) at `+0x9cf38`, inside the populated overlay-1 intro newscaster image
buffer (`newscaster_1` decode at `+0x9b460`, span 0x4800); N64 stride 12 maps
elsewhere (`0x8043A104`), explaining latent US behavior. LUS strong
`__libnx_exception_handler` (`SwitchImpl.cpp:394-425`) sleeps 2 s and logs
crash text only via `NetLogWrite`, suppressed because `sNetLog=NotStarted`
(`StartNetLog` not called); S34 guest return 25.3815 s + 2 s = 27.38 s falls
after the last snapshot write 27.2229 s and before the next eligible observer
write (~27.62 s due 250 ms min-write cadence), consistent with silent abort +
handler sleep. `architect` ranked main-thread core-0 starvation/suspension
higher and noted S33/S34 0.7 ms span equality; reconciliation: both guest
last-checkpoint+2 s windows (S34 27.38 s, S33 27.50 s) fit the same cadence
gap, so span equality is quantization, though exact terminal halt mechanism is
not independently proven (no S34 crash-report listing; crash text is gated off).

**Fix (minimal, source-backed).** `stage_game_sources.py`
`transform_collision_deleted_entity_guard` replaces the exact pinned
`#ifdef BUGFIX` guard with the unconditional 1.1 guard and marker comment
`SSSV-NX N08 deleted-entity collision-cell guard`; missing/duplicate/drift/already
transformed inputs fail closed. Production staging applies it unconditionally;
diagnostic staging layers `transform_collision_diag` onto the already-guarded
staged copy via `patch_staged_text` so markers do not overwrite the guard;
manifest `code_files` includes `src.us/sssv/collision.c` once; CMake production
mandatory staged-source list includes `sssv/collision.c`. No global `BUGFIX`,
no early-return bypass, no collision suppression; valid collision behavior
unchanged.

**Tests/audits.** Host regression `build_deleted_collision_guard_host_test.py`
stages a fresh pinned tree, decodes local Session-25 INTRO command/can bytes
through production `level_compat.c`, compiles real staged structs/interpreter
(`overlay2_725D10.c`)/deletion (`overlay2_6D9330.c`)/`collist2.c`/staged
`collision.c` with WSL GCC ASan+UBSan, runs the Session-34 mid-script state
(base 33/count 9; global 42/43/44), asserts slot 100->99/count 11/payload
0x13/movementMode 6/cells 0x7FFF/grid cleared, then directly calls real
`check_collision_against_animals_6C8C7C` on the deleted DOG: GREEN
`RESULT: PASS checks=75 failures=0`; pinned negative control (`--legacy-pinned
--root out/native/tests/deleted_collision_guard_host_negative`) reproduces
exact UBSan `collision.c:862:38: index 32767 out of bounds for type
'CollisionNode [40]'` and prints `NEGATIVE_CONTROL: PASS`. Scope explicitly:
proves guarded lookup contract after real interpreter/delete transition; the
uninstrumented post-return caller chain is from source audit, not compiled in
the test; script starts from injected mid-script state. Staging tests: 4/4
`test_deleted_collision_guard_staging.py`, 4/4 `test_guest_diag_staging.py`
(includes default-staging guard + production manifest count), `test_overlay2_staging.py`
17 OK, `test_cmd61_staging.py` 5 OK; native Python discovery 153 OK; HIL
offline 110 OK; self-check 31/31.

**Candidate and audits.** `out/native/build-m04a-frame562fix-s35`, build ID
`m04a-frame562fix-20261216-s35` (`LINK_GAME=ON`, `OVERLAY2_LINKED=ON`,
`DIAGNOSTIC=ON`, `EARLY_BOOT_DIAGNOSTIC=OFF`, fresh staged game/LUS/ImGui dirs
with seed `out/native/deps/imgui-staged/imgui-src`; first attempt omitted seed
and failed at ImGui staging, preserved as `frame562fix-build-attempt1.log` /
`imgui-staged-frame562fix-s35-failed1`). NRO
`C1D369F5E20F859FF387A4029FEAAE286C221C7FD7B764602FB3EED847E50F45` (13,582,392
B); ELF `512B6EFE2ABA5ACC5BD462228B0C0612A547E76EC36EBF8F40C6E6D846451B47`
(34,625,296 B); map `345908F76B5E0DEB6ADCC338D6BAA35FC17FF335F6F7DB6A32D7BAD772BC6EC4`
(16,507,622 B); NACP `A35F1E24...0242`; build log 191,362,199 B
`09BA6600...95D4`. Audits: `audit_link` PASS bytes=16,317,330; UAM isolation
PASS 13/0 `--expect-trace on`; `audit_artifact --profile full-native` PASS
errors=0 `mapped=0x117b000 rela=638 relr_entries=984 relr_targets=32743`; `nm
-u` 0 lines; markers all present; disassembly of
`check_collision_against_animals_6C8C7C` at `0x1c9220` has `ldrsh w3,[x0,#312]`,
`mov w4,#0x7fff`, `cmp w3,w4`, `b.eq 1c94a0`; `build.ninja` compiles the staged
`sssv/collision.c`; staged diff vs S34 only `collision.c`, manifest code_files
dedupe and path strings (1119 files both).

**One bounded hardware run + cleanup.** `ready --no-reboot --timeout 180`
(`recovery-20261216-155543-3y43`) ok=true canTransfer=true state=sphaira-visible
screen=sphaira, authEnforced=true, fw 22.5.0/Atm 1.12.2, uptime 177,379 s,
restartAuthorized=false; no re-probe. `nxlink-run ... --remote
/switch/sssvnx-hil/sssvnx-native-s35-frame562fix.nro --log-path
/switch/sssvnx-game/native-diag.log --args "--seconds=60 --stall-seconds=30"
--timeout 90 --no-restore` -> run `nxlink-20261216-155557-ox92`, 65,343.53 ms,
nxlink exit 0, timedOut=false, verdict PASS, on-card SHA matched, `RESULT:
PASS`, `APP_EXIT=clean`, inputCleared=true, no timeout/crash/fatal, no restart. stdout 7,241 lines
520,516 B; no FATAL/crash/error; progress elapsed=10/20/30/40/50 with
frames=643/1634/2631/3026/3626, game_frames=381/681/981/1213/1813; overlay
load=1 state=linked entry=1; `GFX_REPORT accepted=2412 translated=2412
executed=2411 presented=2411 dropped=0 rejected=0 failed=0`; `PRECHECK PASS
reason=ok frames_run=4224 game_frames=2411 dma=0 rom=0`; `VERDICT PASS
reason=ok`; `SSSV_NATIVE_RESULT PASS` / `RESULT: PASS` / `APP_EXIT=clean` /
shutdown snapshot `done=1 core_rc=0 records=147`. Snapshot 142,201 B
`775DB0FF87DE411D51D3120F06097B163CA7CB47F961D81B7BD5E9BFA977EF76` exact
BUILD/RUN header, 151 lines = header+147 records, 62.119553177 s span, max
pres=2411, max loop=4223; record at 25.589 s guestf `guest.thread7_sync/point`
job=567 (past S34 frozen job=562), guestc loop=2311; only final two records
`stalled=1` at shutdown (normal stop after main stops), final `stopped=1`, no
caps. Diag 5,802 B `DACB73D8069942777456EF7BA9C13AEE13D83912909E32C295B8260B242EAB5A`
exact header, 100 records #0..#99, ends `#99 VERDICT value=1 extra=0`. Non-
restarting `netloader --restore` (`recovery-20261216-155708-28vq`) ok=true
state=netloader-ready ready=true canTransfer=true screen=home inputCleared=true
uptimeSeconds=177465 continuous (from 177379; +86 s), restartAuthorized=false;
no close-app needed. Delayed locked retrieval `attempt-2` (1 s delay) SHA-
identical snapshot/diag to immediate. Evidence under
`out/native/evidence/session35/` (attempt-1, attempt-2, run-summary, timeline,
identity/audits, disasm, stage diff, scan JSON, tests).

**CmdType77/89 audit (separate, not fixed).** Independent all-level scan
(`cmd77_89_scan.json`): 36 level command blocks; 0x4D=169, 0x4E=63, 0x4F=94,
0x59=6 only in WEIGHT_FOR_IT indices 5/8/11/14/17/20; INTRO has 7x 0x4E
(indices 235/300/324/387/390/393/397) and zero 0x4D/0x4F/0x59. Confirmed BE
bitfield semantics vs LE layout in `include/structs.h:375-392,406-439` and
`overlay2_725D10.c:2095-2275`; not causal for frame-562 script 33; R59 remains
open. Residual unguarded direct grid indexing in `overlay2_707310.c:2697-2772`
condition helpers recorded as R60 (latent, not on proven path); do not bundle.

**ECC record.** `general` (external research/pin verification; mkst/sssv PR
#141/commit 7150b024 moved EU guard under BUGFIX; recompiled desktop also lacks
guard; licensing notes), `code-explorer` (independent entity/collision audit
confirming chain and 707310 latent sites), `architect` (observer termination
analysis; core-0 starvation concern and observed 68-record/cadence facts;
reconciled with 2 s exception-handler window), `tdd-guide` (no blocking;
negative-control signature, production-path fidelity/caller scope, unresolved
symbols, residual sites), `cpp-reviewer` (blocking CMake mandatory staged file
fixed in 2b17906; manifest/default staging, hardening, R60/docs findings),
`verification-loop` skill (build/types/lint/tests/security/diff evidence
discipline), TDD workflow skills loaded. Disagreement recorded: architect ranked
core-0 starvation/process suspension above silent exception; our timing
reconciliation favors fault+2 s handler for S34 but terminal mechanism remains
UNKNOWN/SUPPORTED, not hardware-observed crash. No push/release/milestone
closure; global config unchanged.

**Evidence.** `out/native/evidence/session35/` (artifact identity/audits,
markers, disasm, stage diff, run result, ready/restore, immediate+delayed raw
logs, timeline/summary, tests, scan JSON, investigation notes).

## Next action (one)

Build and audit a fresh production (`DIAGNOSTIC=OFF`) candidate carrying the
same `CmdType61` fix and deleted-entity collision guard, then run one bounded
60 s hardware validation with a post-run screenshot/gameplay check to close the
remaining N08 visual/gameplay verification gap (currently NOT VERIFIED). Keep
R56/R59/R60 separate; no restart under D-79. Evidence under
`out/native/evidence/session35/`.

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
