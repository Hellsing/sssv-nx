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
**Session 29 used both authorized hardware runs (no restart): fixed the
autonomous non-restarting HIL recovery path, localized the overlay-2 stall
exactly with the step trace, proved the cause is an N64 KSEG pointer mask in
`sssv/hilites.c`, fixed it and two same-class sites in staging
(`347ff2a` -> `7a6d5ab`), and built/audited the fresh diagnostics candidate
`out/native/build-m04a-ov2-ksegfix` (NOT DEPLOYED).** N08 remains open; the
overlay-2 level-frame stall cause is now confirmed and fixed on the host but
not yet hardware-validated on the new candidate. Open risks: R47, R48, R49,
R50, R51, R52, R53, R54; signed left-shift UB in pinned `mtx.c` remains
reported but unfixed (out of scope).

## Session 29 (2026-12-15, hardware-first debugging; two bounded runs, no restart)

Starting HEAD `12fd6d654d595661acbd7cdb5446aad7eb9c4a3f` clean. Pins verified
clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`. Frozen Session-28
candidate `out/native/build-m04a-ov2-diags28/sssvnx-native.nro`
(`7C12FF8B5847F6D1C22DB0464290E13F101EF5EDAB4CF16537A54D5835CA8C4C`,
13,545,528 B) re-hashed unchanged. Both authorized hardware runs were used;
no further console runs were made after them; no restart, no reboot/power
cycle, no ROM/save transfer, no sysmodule/firmware/clock/config change.

**HIL recovery defect and fix (no restart).** Every cleanup detached the HDLS
virtual pad, and the first button report after a cold re-attach could be lost;
early `close-app` attempts failed closed on unreadable/black frames. Fixed
with TDD regression tests in `tools/hil/recovery.py`/`test_recovery.py`:
neutral zero-duration left-stick warm report + 1.0 s settle before the first
recovery tap, `input_warm` reset on detach, and transient cleanup retries
(`5e2afc4`, `c4aef50`; full HIL offline suite **91 tests OK**). Fresh CLI
processes (not the stale running MCP server) verified autonomous recovery:
`close-app` `recovery-20261215-220202-99jm` (`ok=true`, `state=closed`,
`screen=home`, `inputCleared=true`, 3.66 s; active -> warm neutral-stick ->
X -> dialog -> A -> home), `ready` `recovery-20261215-220254-n41l` (`ok=true`,
`canTransfer=true`, `state=netloader-ready`, `screen=home`, uptime 113,012 s),
and post-run `close-app` `recovery-20261215-221026-0gxt` (`ok=true`,
`state=closed`, `screen=home`, `inputCleared=true`, 4.71 s; black -> warm HOME
-> active -> X -> dialog -> A -> home). All non-restarting; uptime continuous.
State-changing HIL calls in this session used `python tools/hil/switch_hil.py`;
the running MCP adapter still holds pre-fix modules until its operator
restarts it.

**Hardware run 1 (primary, frozen Session-28 candidate).** Readiness
`recovery-20261215-213926-eh73` (`ok=true`, `canTransfer=true`,
`state=netloader-ready`, `screen=home`, uptime 111,604 s, battery 98%,
`restartAuthorized=false`). Unchanged diags28 NRO (local/on-card SHA
`7C12FF8B...8C4C` matched) as `nxlink-20261215-213936-a9fu` from isolated
`/switch/sssvnx-hil/` (`/switch/sssvnx-hil/sssvnx-native-s28diag.nro`), args
`--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`,
timeout 90 s, `--no-restore`, no input/ROM/save. Result: timeout 90,183.23 ms,
nxlink exit 1, `timedOut=true`, `processLeaked=false`, `inputCleared=true`,
verdict FAIL `timeout`; stdout 61,032 B (805 lines, SHA
`54AA5AB3F30EF85B417416398EB174405736A092822D4A2013E68269248D9176`), stderr
0 B; no RESULT/APP_EXIT/PROGRESS/FATAL. It reproduced the post-reload
overlay-2 boundary through `interp_run_enter` and shader programs valid (last
line 805 `shader_program_valid ... id0=0000000080000801
id1=ffffffffffff0020`), with masked-pointer warnings
`token_low_pointer host=0x11529e0 token=0x20180000` and
`host=0x11160b0 token=0x20220000` differing by `0x3c930` (native
`sizeof(FrameContext)`). Immediate and delayed `native-diag.log` HTTP 404;
`native-boot.log` stale session-19 `688A9D78...4828`; crash/fatal listings
old only. Pre-fix non-restarting `close-app`
`recovery-20261215-215224-yvxc` failed closed `screen-unverified` on black
frames; the recovery fix above then closed it non-restartingly.

**Hardware run 2 (step-trace candidate, final run).** Fresh diagnostics-only
build `out/native/build-m04a-ov2-step29` (`m04a-ov2-step29-20261215`; NRO
`33B6162ED01482384950E1B0CBB7E378599DAC43E744BCE4A936C94F92D8BBEF`,
13,566,008 B) ran unchanged as `nxlink-20261215-220303-sdz9`
(`/switch/sssvnx-hil/sssvnx-native-s29trace.nro`, on-card SHA matched) with
the same args/timeout/`--no-restore`. Result: timeout 90,184.19 ms, nxlink
exit 1, `timedOut=true`, `processLeaked=false`, `inputCleared=true`, verdict
FAIL `timeout`; stdout 96,794 B (1,349 lines, SHA
`7A006F6D2C4E794C1F1796C3FF61CFD4D306DD87431786623E589F74C3DC180E`), stderr
0 B; no RESULT/APP_EXIT/PROGRESS/FATAL. Trace: `run_enter` ->
`run_startframe_enter` -> deko3d fence wait/acquire returned
(`frame=261 slot=1`) -> startdraw/clear returned -> `run_loop_enter`; two
shader programs valid; VBO draw `ok=1`; I8 32x32 texture upload `ok=1`; 8
triangle entries; 524 `SSSV_NATIVE_INTERP_TRACE` + 20
`SSSV_NATIVE_DK_TRACE`; 153 `step`, 153 `run_step_call`, 152
`run_step_done`. Final line 1349:
`SSSV_NATIVE_INTERP_TRACE step n=76488 ptr=0x7f5ba6f00 op=0x03 depth=2
w0=03840010 w1=15faba00`, with no `run_step_done`. Opcode `0x03` is F3DEX
`G_MOVEMEM`, index `0x84` (`G_MV_LOOKATX`), length `0x10`; `0x15faba00` is
exactly the host registered by warning 715 (`host=0x15faba00
token=0x20180000`), and warning 741 `host=0x15f6f0d0 token=0x20220000`
differs by `0x3c930`. Both are masked `&lookAts[0]` pointers of the two
frame contexts (`0x7f5faba00` and `0x7f5f6f0d0`, masked with N64
`0x1FFFFFFF`). `native-diag.log` HTTP 404; `native-boot.log` stale
`688A9D...4828`; no new fatal/crash; post-run status uptime 113,117 s
continuous, battery 100%, `controllerAttached=false`; fatal listing count 1
(old only), crashes count 44 with only old report
`01796973393_0100000000000023.log`. The hung foreground was closed
non-restartingly by `recovery-20261215-221026-0gxt`; no restart.

**Confirmed root cause and fix.** Pinned `src.us/sssv/hilites.c:24-25` passes
`(s32)&gDisplayListContext->lookAts[gDisplayListContext->usedHilites] &
0x1FFFFFFF` to `gSPLookAtX/Y` (an N64 KSEG-to-physical mask). On LP64
AArch64 the mask strips the high host bits, yielding the unmapped low value
`0x15faba00`; the compat macro interns it as a host pointer and the
interpreter's `GfxSpMovememF3d` reads 12 bytes from it inside `gfx_step`.
Execution stops synchronously before `run_step_done`, matching the hung
foreground with no new fatal/crash report. The same masked-pointer pattern
was found in `src.us/sssv/teleporters.c:452` (`gSPVertex` mask) and
`src.us/sssv/animals/tortoise.c:379` (`gDPSetTextureImage` mask). Fixed via
TDD RED `347ff2a` -> GREEN `7a6d5ab`: `stage_game_sources.py` stages exact
one-match transforms for all three files (full live host pointers,
fail-closed drift guards), `CMakeLists.txt` makes all three staged files
mandatory, `manifest.code_files` records them, and
`switch/native/tests/test_kseg_pointer_staging.py` adds 4 tests. The first
candidate build then failed because staged `sssv/animals/tortoise.c` uses the
quoted sibling `tortoise.h`; follow-up TDD `7be8de3` -> `70d01c9` copies the
unchanged header next to the staged source and asserts it in the staging CLI
test, after which the candidate build completed. Final native
Python discovery **129 tests OK**; HIL offline **91 tests OK**.

**Fresh fix candidate (NOT DEPLOYED).**
`out/native/build-m04a-ov2-ksegfix` (build
`m04a-ov2-ksegfix-20261215`, fresh stage
`out/native/staged/sssv-ov2-ksegfix`, LUS
`out/native/deps/lus-staged-diags29`, ImGui
`out/native/deps/imgui-staged-step29`; `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`,
`DIAGNOSTIC=ON`, `EARLY_BOOT_DIAGNOSTIC=OFF`): NRO
`897393E5DC5BC1DEC1E7BB3A1C1C3A66B01DDBED2D5F26552A80274454ECD2C7` (`13566008` B); ELF
`A3630A4B560A1B10A372ED76761E83E2843571E1F2235F4418C914C21DFE6257` (`34466632` B); map
`C5B0DD3B6E164BD2BF3103282FF5EFF27F29DA196B89064657F6BC18A30493FE` (`16485528` B); NACP
`A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242` (16,384 B). Build/audit results: `audit_link PASS
bytes=16295525`; UAM isolation PASS 13/0 trace present
(`UAM vtable slots 0xc7d7e8 +0x10/+0x18 = 0x785080/0x7850a0; FunctionD1Ev 0x70b5b0; 3630 renames; 696 group signatures`); `audit_artifact --profile full-native
--expect-build-id m04a-ov2-ksegfix-20261215` PASS errors=0
`nro_bytes=13566008 mapped=0x1176000
rela=638 relr_entries=984
relr_targets=32737`; `aarch64-none-elf-nm -u` 0; staged
sources contain no `0x1FFFFFFF`; new `add_hilite` disassembly calls
`sssvnx_gfx_token_from_ptr` without the `and #0x1fffffff` mask
(`out/native/evidence/session29/ksegfix-disasm-add_hilite.txt`). Session-29
candidate `build-m04a-ov2-step29` and frozen Session-28 candidate unchanged.
No deployment, push, release, or milestone closure.

## Next action (one)

After non-restarting readiness/foreground recovery on the console (D-79: never
restart; current foreground was closed to HOME by the post-run CLI close-app;
the running MCP adapter is stale, so use `python tools/hil/switch_hil.py`),
run exactly one bounded hardware run of the unchanged Session-29 fix candidate
`out/native/build-m04a-ov2-ksegfix/sssvnx-native.nro`
(`897393E5DC5BC1DEC1E7BB3A1C1C3A66B01DDBED2D5F26552A80274454ECD2C7`, build `m04a-ov2-ksegfix-20261215`) from isolated save
cwd `/switch/sssvnx-hil/` with `--seconds=60 --stall-seconds=30`, log path
`/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no
input/ROM/save; expect execution past the `hilites.c` G_MOVEMEM LOOKATX
(`interp_run_enter` continues beyond step 76488 with no masked
`token_low_pointer` from `lookAts` and no stop at that command), reaching the
next overlay-2 frame/stage or next exact blocker. Falsified by crash/fatal/
invalid DMA/timeout before or at the former LookAt command, or a clean failure
claim without hardware markers; do not rebuild/retry in the same run and do
not claim a visible level frame until evidence shows it.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 29 used only
non-restarting HIL readiness, two bounded runs, and non-restarting close-app;
no restart occurred (uptime continuous through both runs, 111,604 -> 113,117
s). The owner also explicitly required autonomous recovery after the earlier
sleep/wake; the warm-HDLS fix restored that without restarting.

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
