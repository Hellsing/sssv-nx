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
deferred by owner, **N08 first native hardware frame NOT achieved (no visible
content proven).**

Session 19 (2026-12-15, starting HEAD
`c85311a4c67661d819495f1ab32b4294d048bac9` clean; pins clean) made one bounded
hardware experiment with the unchanged frozen candidate
`out/native/build-m04a-shadertrace/sssvnx-native.nro` (build
`m04a-shadertrace-20261214`, NRO
`7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D`,
12,357,688 B; on-card SHA matched) as run `nxlink-20261215-101135-6sda`
(started 10:11:35Z, timed out 10:13:06Z after 90,294.55 ms; nxlink exit 1,
`timedOut=true`, `processLeaked=false`, `inputCleared=true`, verdict FAIL
`timeout`).

**Hardware result.** The first native F3DEX task now completed the whole
shader/draw/present path. Live output and ordered trace markers:
`worker_create_result rc=0x0`, `worker_start_result rc=0x0`/`worker_entry`,
`uam_init_return`, `deko3d: renderer initialized`, `deko3d: uam ready`,
`deko3d: swapchain 1280x720`;
`SSSV_NATIVE_GFX_TASK seq=1 microcode=f3dex bytes=208 packets=28 used_words=98
sprite_draws=0 sprite_rects=0 arena_peak=98`; `PUMP call=2 enter`; stage
markers through `interp_run_enter`;
`program_create_enter id0=0000000010000108 id1=fffffffffffe0320`; Prism
vertex/fragment build (template 11,099 B, GLSL 1,319 B / 2,704 B); cache
misses for `./cache/dksh/09951b75d302c1fc.dksh` (vertex) and
`ebd7882902d57461.dksh` (fragment); worker job receipt;
`uam_compile_return stage=vertex ok=1 ms=55.3 dksh_bytes=768` and
`stage=fragment ok=1 ms=133.6 dksh_bytes=1536`; result publish/receive; cache
writes; DKSH loads 768/1536 ok;
`shader_program_valid id0=0000000010000108 id1=fffffffffffe0320 valid=1
vs_bin=768 fs_bin=1536`; `first_game_draw_enter recording=1 have_prog=1
valid=1 tris=2` and `first_game_draw_return tris=2`; `interp_run_return`;
ImGui shader pair 401/228 B compiled (54.6 / 53.8 ms, 768 B each); GPU
`gpu_submit_enter/return`, `gpu_present_enter slot=0`/`return`,
`gpu_endframe_return`; `PUMP call=2 rc=1`; durable diag
`#66 FIRST_GRAPHICS_PRESENT value=1 extra=0`. The first task is a valid draw
and a returned present, not visible content: `sprite_draws=0` on all logged
tasks, no `SSSV_NATIVE_GFX_SPRITE_PRESENTED`, and pre-close captures were
uniform black (`before-101318-887380.jpg` 22,161 B SHA
`711B4760...12529`, mean RGB 0/0/0, uniformApprox true, distinctColors 1).
Source check in pinned `mkst/sssv` `1ed404c` `src.us/overlay1_6384F0.c`: state
0 calls `black_out_screen`, and the normal title sprite branch requires
`10 < D_80299E08_63D4A8 < 249` (lines 893-894).

The app did not exit: task logging is capped at 8 (`GFX_TASK seq=1..8`), 10
`ImportTexture` null-tile warnings appeared, then stdout ended at
`SSSV_NATIVE_PUMP idle=3 return`; no 10 s `PROGRESS`, RESULT or APP_EXIT. The
remaining stall is after the first presented frames and is not localized.
No new crash/fatal report (fatal newest mtime 1796973392).

**Evidence and cleanup.** Immediate runner diagnostic capture was HTTP 404
for both logs (preserved in `result.json`). Verified non-restarting
`close-app` (`recovery-20261215-101317-n64z`) succeeded: two black
screenshots, HOME, active, X, dialog, A, verified HOME frame 156,268 B SHA
`61CF1626...44981`, `state=closed`, `inputCleared=true`, uptime 70,436 s.
Locked post-close read recovered `native-diag.log` 3,991 B SHA
`E219EE23D82B234BEEE1A18B383496B2EA99FC4FD6E62BA7D9F5EEC00270D4E3` (67
records `#0..#66`, ends `FIRST_GRAPHICS_PRESENT value=1`) and
`native-boot.log` 2,669 B SHA
`688A9D785B5904CB2290807A8D78E9619DC8D28415A61A64EAA4E389AF964828`
(42 records, ends `MAIN_ENTER`); exact BUILD/RUN. Live stdout 17,367 B SHA
`F259A6A0B7EF67146531A8BB37CE5EFCCCE441EB8CF14E671848F957AE25A2C8`,
stderr 0 B. Non-restarting `netloader --restore`
(`recovery-20261215-101347-qbsa`) verified HOME, tapped A, returned
`state=netloader-ready`, `canTransfer=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 70,466 s. Final status uptime 70,475 s, battery
95 %, charging false; lock absent, no nxlink process, port 28771 free; no
restart (uptime chain 70,327 -> 70,436 -> 70,466 -> 70,475 s continuous);
no input plan, ROM or save transfer; isolated `/switch/sssvnx-hil/` cwd kept
existing saves untouched (R48 remains open). Console left verified
Sphaira/netloader-ready.

**Confirmed UAM linkage defect and production fix.** Compared
`out/native/build-m04a-drawtrace`, `build-m04a-shadertrace` and
`build-m04a-drawtrace-prodcheck` objects/ELFs/maps with devkitA64 binutils:
drawtrace/prodcheck rename list 3,578 entries, 644/696 `.group` signatures
prefixed, 52 local `_ZN...D5Ev` signatures unprefixed; 39 of those collide
with the 485 linked `libEGL.a` members (20 members; full archive has 42/52
in 22 members). Linker discarded UAM's duplicate groups; old ELF
`uamp__ZTVN7nv50_ir13DominatorTreeE` slots +0x10/+0x18 are both zero while
UAM's DominatorTree destructors are absent; `uamp__ZN7nv50_ir8FunctionD1Ev`
executes `delete domTree` through a virtual deleting-destructor slot
(`ldr x1,[x0]; ldr x1,[x1,#8]; blr x1`) with x1=0 (branch to address 0, not a
libEGL destructor call). Shadertrace has 3,630 renames, 696/696 groups
prefixed, vtable slots +0x10/+0x18 = 0x6b9c60 (`uamp...D1Ev/D2Ev`) and
0x6b9c80 (`uamp...D0Ev`). The shadertrace candidate changed both the link fix
and trace instrumentation, so causality for the hardware success is not
isolated by that run alone.

`switch/native/CMakeLists.txt` confirmed production defect:
`SSSVNX_STAGE_LUS` defaulted OFF and was forced ON only for
`SSSVNX_NATIVE_DIAGNOSTIC`, so diagnostic-OFF production builds used the
pinned checkout and old `nm --defined-only -g` rule. Fixed by splitting the
checked-in patches into mandatory `lus-native-uam-isolation.patch` and
diagnostic-only `lus-native-shader-trace.patch`; `stage_lus.py` now requires
isolation always, adds trace only with diagnostic, verifies exact hashes and
uses separate default staging dirs (`out/native/deps/lus-staged-prod` and
`-diag`). The isolation patch derives the rename list from the union of
defined external symbols (`nm --defined-only`, including lowercase GNU unique
`u/v/w` and `n`) and actual private COMDAT `.group` signatures from
`readelf -W --section-groups`, excluding public `^_ZN3uam`. New
`audit_uam_isolation.py` inspects real objects/ELF and runs as a POST_BUILD
gate; it FAILS on drawtrace/prodcheck baselines and PASSes on shadertrace.
Public `uam::init/compile/shutdown` remain unprefixed; pinned checkouts remain
clean. TDD RED test commit `866c234`; GREEN implementation commit `3bbe2a2`.

**Fresh builds (verified, not deployed).**
- Production `out/native/build-m04a-uamiso-prod` (build
  `m04a-uamiso-prod-20261215`, diagnostic OFF): NRO
  `2BB30DB024FB6871AF75111CC8B4C3E7B6A9AB532126C94A6FF7A648F4978955`
  12,337,208 B; ELF
  `9AB9F5412BD5005E64E1B057C3EB411C0EDBF2E215C4254F0AD1F0A6ED6A3103`
  26,955,904 B; map
  `C4C53ED06079739C5C20E209894CDBBAE37B11D2CC53DDF99F9764D6F85ADF1D`
  14,742,225 B; build log SHA
  `FBFB5A20C5015E1F7DE4F9CF930AA02FD4BB3F987A975CE685019A41A5737C44`;
  isolation-only manifest, switch.cmake SHA `fe344bc1...8488d7`, pinned
  gfx_deko3d.cpp SHA `2ed9fd88...a68e21`, no trace define/markers; UAM
  audit PASS (vtable slots 0x6b6820/0x6b6840), link audit PASS bytes
  14,577,491, artifact audit PASS errors=0 (`mapped=0xf78000`, rela 74, relr
  804/30,893), `nm -u` 0.
- Diagnostic `out/native/build-m04a-uamiso-diag` (build
  `m04a-uamiso-diag-20261215`, diagnostic ON): NRO
  `8D8EB5F77E4A4FEBBC8EF740DAF6EEFE779192709BDE68ABA3ED845BE2C87D88`
  12,357,688 B; ELF
  `772124B42D7951B1AF4605117A7C9F5A105FB2D95FD6D3523D0654F871B2E50B`
  27,575,336 B; map
  `D10CC3D55ABF30B9E0B1D81F8FF3B817A72F04F6BB24A7763B4C1024EB990DB5`
  14,770,913 B; build log SHA
  `8B3C9B1624BC5E2F27DF5BE703FFAFE52EEB1B9F245747B1059AF37549C7500B`;
  isolation+trace manifest, gfx SHA `69dc8c31...3cead5e`, compile define
  `SSSVNX_NATIVE_SHADER_TRACE=1`; UAM audit PASS (vtable slots
  0x6b9c60/0x6b9c80), link audit PASS bytes 14,605,873, artifact audit PASS
  errors=0 (`mapped=0xf7e000`, rela 74, relr 805/30,978), `nm -u` 0.
- Frozen `build-m04a-shadertrace` artifacts re-hashed unchanged. No legacy
  Recompile/RT64 file touched.
Host verification: test_lus_stage + real-object audit 15 tests OK; full
Python discovery 36 OK; HIL offline 71 OK; self-check 31/31; native C++
suites 19/19 = 1,520 checks/0 failures, rom_identity 11/0.

Known open items in `docs/RISKS.md`: **R47** language capacity mismatch;
**R48** native cwd-relative save path outside isolated policy; **R49**
zero-message stale offsets; **R50** residual post-first-present timeout
(after `PUMP idle=3 return`, no 10 s PROGRESS/RESULT/APP_EXIT; exact inner
operation unknown; candidate changed link+trace; no visible content). Pinned
upstream structural defects remain (ignored `threadStart` Result, unbounded
condition-variable wait with borrowed source, no shutdown/cancel). Do not add
a timeout while worker borrows `mJobSource`; do not tune priorities on
speculation. Legacy frozen Recompile/RT64 oracle untouched.

## Next action (one)

Establish non-restarting readiness (`python tools/hil/switch_hil.py ready
--no-reboot --timeout 180`; console is verified netloader-ready; **never
restart under D-79**; stop/report if safe readiness cannot be established).
If positive (`canTransfer=true`; do not re-probe), run exactly one bounded
hardware experiment of the fresh production isolation-only artifact
`out/native/build-m04a-uamiso-prod/sssvnx-native.nro`
(`2BB30DB024FB6871AF75111CC8B4C3E7B6A9AB532126C94A6FF7A648F4978955`, build
`m04a-uamiso-prod-20261215`, no trace markers) from isolated
`/switch/sssvnx-hil/sssvnx-native-uamiso-prod.nro` with exact `--sha256
2BB30DB024FB6871AF75111CC8B4C3E7B6A9AB532126C94A6FF7A648F4978955`, args
`--seconds=60 --stall-seconds=30` (no `--rom` override), `--log-path
/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input
plan, no ROM/save transfer, no retry. Prediction: it reaches
`FIRST_GRAPHICS_PRESENT`/a valid draw without trace instrumentation and then
shows whether the post-present timeout is independent of tracing; falsified
if it stalls/crashes before `FIRST_GRAPHICS_PRESENT` (isolation alone
insufficient/instrumentation causal) or exits cleanly. Preserve immediate and
post-close logs; on timeout use verified non-restarting `close-app` then
locked delayed read; never restart; claim no visible frame/title without
independent visual evidence.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`.
The owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path. Session 19 used `ready --no-reboot --timeout
180` (`ok=true`, `canTransfer=true`, `restartAuthorized=false`), one bounded
`nxlink-run --no-restore`, verified non-restarting `close-app`, locked delayed
reads, and non-restarting `netloader --restore`; **no restart was performed**
(uptime continuous 70,327 -> 70,475 s). Console is left verified
Sphaira/netloader-ready.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.**
  D-79; automatic recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL; metadata-only `hash_file` under lock
  is permitted (compare returned hash locally; server ignores `expected`).
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure`.
- Both native diagnostic logs can be HTTP 404 immediately and become readable
  later; they may remain invisible until the hung app is closed via verified
  non-restarting `close-app`. Re-read exact approved paths under explicit
  `hil.device_lock` after closure; preserve initial 404 evidence.
- `--no-restore` skips netloader restoration but still captures diagnostics
  and clears input. A clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT
  status=clean`; exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot do not identify foreground or
  sleep state and never authorize restart. A hung foreground project NRO may
  be closed only through the verified non-restarting `close-app` path.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
