# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route, production path since ADR 0004
/ D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL 5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 36 (2026-12-16 UTC): **PARTIAL/PASS with explicit visual limitation**.
Starting HEAD `3756a63f88c943b1d635ecefdcce2e65414f19a6` clean; pins verified
clean and unchanged. Independent verification confirmed the Session-35
deleted-collision guard evidence (artifact hashes, negative-control UBSan,
guarded host 75/0, target disassembly, hardware run `nxlink-20261216-155557-ox92`
PASS/clean 60 s with 2,411 frames, 0 failed). Built fresh production
(DIAGNOSTIC=OFF) baseline `out/native/build-m04a-prod-baseline-s36`
(`m04a-prod-baseline-20261216-s36`): all audits PASS, `nm -u` 0, UAM isolation
13/0 trace absent, no snapshot/guest/LUS trace markers, collision guard and
CmdType61 target ABI verified, manifest 637 data/77 include/31 code files with
staged collision.c. Added guarded multi-stage in-window observer
(`tools/hil/observe_production.py`, `production_run.py`) reusing the existing
`run_nxlink` conditional/device lock/screenshot safeguards; one bounded hardware
run `nxlink-20261216-163433-puil` PASS 60 s (`RESULT: PASS`,
`APP_EXIT=clean`, 2,791 presented frames, 0 failed, progress 10..50 s, on-card
SHA matched, no crash/fatal, no restart) captured trademark (byte-identical to
Session 21 valid capture), post-562 `CH 0` broadcast card, and post-transition
newscaster broadcast scene. The overlay-2 intro window was NOT captured because
the observer's transition predicate saw the early title overlay `load=1`
before overlay `load=0`; fixed with RED/GREEN host tests in `a02cde8` (including
replay of the actual run log) but NOT redeployed (assignment permits one
bounded deployment only). Visual correctness remains **NOT VERIFIED** (partial
observations only; overlay-2 DMA intro and PRESS START title not captured; no
same-scene reference; no human panel observation). Console restored
non-restartingly via `netloader --restore` `recovery-20261216-163631-8tpq`
(state `netloader-ready`, screen home, inputCleared, uptime 179,827 s
continuous from 179,704 s; no restart).

CmdType77 investigation completed and fixed host/target-side: original ROM
MIPS assembly at `execute_entity_command` (ROM 0x727AB8; cases 0x4D/0x4E/0x4F)
and pinned IDO 5.3 probe confirm byte6 bits7..3 signed `unk6.unk0`, bit2
`unk5`, bit1 `unk6`, bit0 `pad7`; byte7 bits7..3 unsigned `unk7.unk0`, bits2..0
`unk7.unk5`. Current LE layout was verified wrong in the production baseline
ELF disassembly. INTRO's seven `0x4E` commands were independently verified at
global indices 235, 300, 324, 387, 390, 393, 397 using local ROM-derived data
and the production decoder (payloads recorded in evidence); static CFG
reachability covers all seven under branch outcomes, actual runtime execution
is UNKNOWN (no command-level trace), and CmdType77 is DISPROVEN as causal for
the frame-562 script-33 path. TDD RED `8d44a22` failed 21398-check host test
with 3862 failures (direct b6 252/256, b7 254/256 mismatches; 0 true specials,
24 false specials) -> GREEN `d0daae6` PASS 21398/0 (post-review hardened
fixture PASS 21391/0); negative control `--legacy-cmd77` FAIL 3863 (21391
checks). Exact-anchor transform
`transform_cmd77_little_endian` reverses only the byte6/byte7 declarations in
staged LE `structs.h` (pad7, unk6, unk5, s8 unk0:5; unk5:3, unk0:5),
preserving size 8, alignment 1, offsets, signedness, raw decoder bytes (decoder
`level_compat.c` mask unchanged), with LE-only ABI asserts and fail-closed
drift tests. Target devkitA64 GCC object bytes (`F8 78 87 25`, `08 FF 00 15`)
and getter disassembly (`sbfx #3,#5`, `ubfx #2,#1`, `#1,#1`, `and #1`,
`ubfx #56,#3`) verified. Separate corrected candidate
`out/native/build-m04a-cmd77-s36` (`m04a-cmd77-20261216-s36`, DIAGNOSTIC=OFF,
OVERLAY2_LINKED=ON, LINK_GAME=ON): NRO `0B07F0562C4E4BCC9D8C90FFCA1439BC35507942FBCDE2DE9B1E84A17DE38FB7`, ELF `7407A21B1ED625EF5EF7CF4595C0BD152C7E062FA55680A5976A0F3B844C6955`, map
`C2FBE87037D58A7CAF23157DA9E81A7FE7D412F9C024F2E81B476339F1089DAF`, NACP `2E7FD5E0F88A100DD4693321802AB2EFF9003807EE331D5DAD5FB7C10B72C950`, build log `2A78A91F872A3A9CC322B52263B10CBC2C05A0445CE356C28B3B675B9F02387D`; audits `AUDIT phase=native result=PASS map=sssvnx-native.map bytes=16281903`,
`AUDIT isolation result=PASS checks=13 failures=0; diagnostic_trace_markers_absent shader_trace=0 gfx_stage=0`, `AUDIT profile=full-native result=PASS errors=0 nro_bytes=13525048 mapped=0x116c000 rela=638 relr_entries=984 relr_targets=32735`, `nm -u` 0; manifest pin 1ed404c data_files=637 include_files=77 code_files=31 collision_in_code_files=true; target
disasm: check_collision_against_animals_6C8C7C guard 0x1bf2e0 ldrsh w3,[x0,#312]; mov w4,#0x7fff; cmp w3,w4; b.eq; execute_entity_command cases: sbfx #19,#5 / ubfx bits from corrected byte6/7 positions (no and #0x1f cmp #0xf); baseline ELF had and #0x1f cmp #0xf sbfx #16,#5 ubfx #24,#5; NOT DEPLOYED. `CmdType89` remains open under R59; R56
(scorpion pointer narrowing), R60 (residual 707310 sentinel indexing), audio
limitation and N08 (visual/gameplay acceptance) remain open.

## Next action (one)

With fresh owner authorization for the next supervised hardware iteration (no
restart), run one bounded 60 s validation of the separate corrected candidate
`out/native/build-m04a-cmd77-s36` (NRO `0B07F0562C4E4BCC9D8C90FFCA1439BC35507942FBCDE2DE9B1E84A17DE38FB7`) using the fixed
`tools/hil/production_run.py` multi-stage observer, verify all four in-window
captures (trademark, overlay-2 DMA intro, post-562, post-transition/title),
and compare against the original N64/desktop oracle; do not close N08 until
the overlay-2 and title scenes have matching visual evidence and human
observation. Keep CmdType89/R56/R60 separate; no restart under D-79.

## Session 36 evidence

Under `out/native/evidence/session36/`: `session36-summary.json`,
`research-and-ecc.md`, `visual-analysis.md`, all test/audit logs, baseline
identity/hashes/marker scan, hardware run copy (`hardware/`), ready/restore
JSON, CmdType77 RED/GREEN/negative logs, target probe, and corrected candidate
audits. Baseline build ID `m04a-prod-baseline-20261216-s36`; corrected build ID
`m04a-cmd77-20261216-s36`. ECC used: parallel read-only investigations A-D (`general` x3,
`code-explorer`), external research (BattleShip, mkst/sssv, mkst/esa,
harbourmasters/shipwright, Shipwright-NX, libultraship-nx), and reviewers
`cpp-reviewer`, `tdd-guide`, `code-reviewer`; conflicts resolved by source/ROM
and executable tests (see `research-and-ecc.md`).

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
