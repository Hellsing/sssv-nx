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
deferred by owner, **N08 first native hardware frame NOT achieved.**

Session 18 (2026-12-14, hardware + host) executed exactly one bounded run of
the unchanged reviewed candidate `out/native/build-m04a-drawtrace`
(`m04a-drawtrace-20261214`, NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`,
12,345,400 B) as `m04a-drawtrace-20261214-2133-1`. Because native EEPROM
`./default.sav` is cwd-relative and existing `/switch/sssvnx-game/default.sav`
was not explicitly designated disposable, the unchanged NRO was deployed to
the approved isolated directory
`/switch/sssvnx-hil/sssvnx-native-drawtrace.nro`; live `ARGV0` and LUS
`Reading archive: sdmc:/switch/sssvnx-hil/.` confirmed cwd isolation, leaving
existing native/legacy saves untouched (R48 remains open for normal game-dir
deployment). Args were `--seconds=60 --stall-seconds=30` + run ID once, no
`--rom=`, no input plan, timeout 90 s, `--no-restore`, no ROM/save transfer;
on-card SHA matched local. Started 21:33:04Z, timed out 21:34:35Z at
90,195.09 ms (`nxlink` exit 1, `timedOut=true`, `processLeaked=false`,
`inputCleared=true`, failure `timeout`, no RESULT/APP_EXIT).

The run confirmed INFO logging (`SSSV_NATIVE_LUS_LOGGING level=info
diagnostic=1`), `deko3d: renderer initialized`, **`deko3d: uam ready`**
(22:33:12.637), `deko3d: swapchain 1280x720`, the full title/language path
(`SSSV_NATIVE_TEXT language=2 messages=20`, `OVERLAY_FRAME return id=1`), the
first genuine F3DEX task (`GFX_TASK seq=1 microcode=f3dex bytes=208 packets=28
used_words=98 sprite_draws=0 sprite_rects=0 arena_peak=98`), `PUMP call=2
enter`, and one-shot draw-stage markers through `mouse_start_enter/return`,
`gui_start_enter/return`, `interp_start_enter/return`, `interp_run_enter`.
Then only `ImportTexture: null texture address for tile 0 (both TMEM slots
empty)` and `deko3d: shaders/deko3d/default.shader.glsl not in the archives,
using the built-in template` appeared (22:33:16.221), followed by no
`deko3d: compiled vertex/fragment shader` line, no `interp_run_return`, no
`FIRST_GRAPHICS_PRESENT`, progress, RESULT or APP_EXIT. No new crash/fatal.
The first task has `sprite_draws=0`; Sprite2D on-console execution remains
unvalidated and no frame/title/content is claimed.

Immediate and pre-close delayed diagnostic reads (21:34:48Z) returned HTTP
404. Verified non-restarting `close-app` (`recovery-20261214-213454-k4k6`)
succeeded (verified HOME frame 156,973 B SHA
`C8882329D5F9E9E252A263D727523BB301033DAB9C48D13AF12DC3C60BEFB3BB`;
state=closed, ok=true, inputCleared=true, uptime 24,934 s). A lock-protected
post-close read at 21:35:02Z recovered both logs with exact BUILD/RUN:
`native-diag.log` 3,568 B SHA
`F058BFE4A515B36CD50C591441F152F7E9A2C6C21904BE8E4362E7236DD4CB57`
(61 records `#0..#60`, ends `FIRST_GRAPHICS_STAGE value=6 extra=0` =
`interp_run_enter`) and `native-boot.log` 2,628 B SHA
`77934F903E5AE0803022F04D2FC5471C2131B942373ADD8EA9AE0FC7FFD9AE43`
(42 records, ends `MAIN_ENTER`). Non-restarting `netloader --restore`
(`recovery-20261214-213526-r3fu`) verified HOME, tapped A, and restored
`state=netloader-ready`, `canTransfer=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 24,966 s. Uptime chain 24,773 -> 24,807 -> 24,934
-> 24,954 -> 24,966 s is continuous; no restart occurred. Console is left in
verified Sphaira/netloader-ready foreground; no ROM/save transfer or legacy
save access occurred.

**Analysis / new blocker.** `deko3d: uam ready` proves the shader worker
thread started, entered `Run()` and completed `uam::init(true)`; the unchecked
`threadStart` Result failure mode was not this run's cause (although the
structural defect remains). The first task reached `CreateProgram` ->
`BuildShader` -> `LoadTemplate` fallback inside `Interpreter::Run`; the stall
is narrowed to between that template warning and the first shader
compile-result log: prism load/process, shader cache lookup/queue, worker
wake/scheduling (priority 0x3B/core -2), `uam::compile`, or result
publication/receipt remain indistinguishable. No simple timeout is safe with
the pinned borrowed job-source pointer and non-cancellable UAM compiler.

**Confirmed UAM linkage defect and correction.** Deep post-run audit found
the pinned rename pipeline (`libultraship-nx/cmake/dependencies/switch.cmake`)
used `nm --defined-only -g`, omitting 52 local COMDAT group signature symbols
(`_ZN...D5Ev`). 39/52 collide with loaded `libEGL.a` members; 123 UAM
destructor symbols were dropped and 34 UAM vtables had zero virtual-destructor
slots, including a concrete zero-call in `uamp__ZN7nv50_ir8FunctionD1Ev`
(`delete domTree`) on the `nv50_ir_generate_code` cleanup path. The tested
drawtrace artifact retains this defect; causality for the hang is unproven
(no crash report). New candidate fixes it through a checked-in LF patch and
staged libultraship clone.

**Focused implementation (not deployed).** New
`switch/native/patches/lus-native-shader-trace.patch` (15,018 B LF, SHA-256
`C563EC38C0FB196B9CD968E788978A5DF513758529053F142D5F803E8C9E547D`) targets
`cmake/dependencies/switch.cmake` and `src/fast/backends/gfx_deko3d.cpp`.
`switch.cmake` uses `nm --defined-only` with uppercase-global or `n` local
COMDAT signatures while keeping `grep -v '^_ZN3uam'` and
`objcopy --redefine-syms` (3,578 -> 3,630 renames; all 696 `.group` signatures
prefixed `uamp_`; public `uam::init/compile/shutdown` preserved).
`gfx_deko3d.cpp` adds compile-time-gated bounded stderr markers under
`SSSVNX_NATIVE_SHADER_TRACE=1` (diagnostic builds only) around worker
create/start/entry, uam init return, prism build/template/load/process, shader
get/cache lookup/hit/miss/job queue/wait/receive/cache write, worker job
received, UAM compile enter/return, result publish, DKSH load/program valid,
first game draw, and first-frame GPU acquire/submit/present/endframe. No
timeouts, SD writes, threads or shader replacements were added; production
builds keep pinned clean libultraship source and compile markers out.
`switch/native/tools/stage_lus.py` stages a disposable LF clone at exact pin,
verifies patch hash/CR/targets, exact patched file SHA-256s, and restricts the
stage dir to repo `out/`; `out/native/deps/lus-staged/manifest.json` records
staged `switch.cmake` SHA `675ACBEE...797C`, `gfx_deko3d.cpp` SHA
`69DC8C31...AD5E`.

TDD: `test_lus_stage.py` 8 tests OK; RED commits `9f92533` (trace) and
`86aec9a` (COMDAT) -> GREEN `fb046d0` and `2477401`; hardening/test commits
`4b4821f` and `2a276c5`. Host final: 19 native C++ suites **1,520/0**,
`rom_identity_test` 11/0, validator 21 OK, HIL offline 71 OK, self-check
31/31. New candidate **built/audited but NOT DEPLOYED**:
`out/native/build-m04a-shadertrace` (build `m04a-shadertrace-20261214`, source
`2477401` plus test/hardening commits on base `f721e8c`): NRO
`7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D`
(12,357,688 B), ELF
`254A9A45F37B007A9D9DC1A16459D615B2E05BED3E260A2FF30F319BB192A152`
(27,575,248 B), map
`A239B44B21DA765C24380F7A71A4B42671D243A995CF45685589C057BBC65210`
(14,770,913 B), NACP `A319F8C6...B378`, manifest
`1B8D9223903F5A056E340D02B2D0A28B082C32AFCF3F3F3076C9635124576A18`
(5,931 B); build log SHA
`8357934504EF9C93980BC2C5AABE76CE45023CFCA1172728B091CD79E245A7D5`
(190,593,126 B); full-native artifact audit PASS errors=0
(`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805
relr_targets=30978`), link audit PASS bytes=14,605,873, `nm -u` 0; NRO has 42
`SSSV_NATIVE_SHADER_TRACE` format strings; UAM rename 3,630 lines incl 52
`D5Ev`, 696/696 groups `uamp_`; new ELF restores DominatorTree destructors and
vtable slots (remaining 2 zero slots are Value/CodeEmitter, already zero in
original `uam_all.o` inline-empty abstract base vtables). **No second
hardware launch in session 18.** N08 remains **OPEN**.

Known open items in `docs/RISKS.md`: **R47** language capacity mismatch;
**false-positive rendering risk** (pinned `DrawTriangles` skips draws when
`curProg->valid` is false while `EndFrame`/`RenderJob` may still report a
returned/presented frame; no invalid-shader error occurred in session 18;
failure propagation through task/run-verdict contracts is not yet implemented;
never treat `FIRST_GRAPHICS_PRESENT` as proof of correct pixels);
**R48** native cwd-relative save path outside isolated policy (session 18 used
isolated `/switch/sssvnx-hil/` cwd; normal game-dir deployment still
unprotected; HIL write guard lacks explicit default.sav deny); **R49**
zero-message stale offsets (US unaffected); **payload-boundary limitation**
(decode validates allocation 40,400 not actual 8,000 B decompressed length);
**R50** first-draw stall narrowed to prism/cache/worker-scheduling/UAM
compile/publication-receipt after `uam ready`; new shadertrace candidate not
deployed. Residual review notes: trace markers in a few places print stderr
while holding `mMutex` (diagnostics-only; async logger may interleave), and
CMake's `SSSVNX_STAGE_LUS` cache option can show OFF while diagnostic
builds force effective staging (always verify build log/compile_commands).
Legacy frozen Recompile/RT64 oracle untouched.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`.
The owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path. Session 18 used `ready --no-reboot --timeout
180` (`ok=true`, `canTransfer=true`, `restartAuthorized=false`), one bounded
`nxlink-run --no-restore`, verified non-restarting `close-app`, delayed reads,
and non-restarting `netloader --restore`; **no restart was performed** (uptime
continuous 24,773 -> 24,966 s). Console is left verified Sphaira/netloader-ready;
Sphaira restoration was performed non-restartingly.

## Session 18 evidence and console state

- **Starting HEAD** `f721e8cc9eb1468e5695e1b5342bf72592897de8` clean; source
  commits `9f92533` -> `fb046d0` -> `86aec9a` -> `2477401` -> `4b4821f` ->
  `2a276c5` plus docs commit; pins clean (`mkst/sssv` `1ed404c...09e3`,
  `libultraship-nx` `90af8e5...a4bc`, Shipwright `ac8b23a...80ac`); frozen
  artifacts unchanged.
- **Preflight:** auth 401/200; FW 22.5.0 / Atmosphere 1.12.2 /
  sys-autopilot 1.6.0; battery 67 %, charging true; uptime 24,773 s
  (`out/hil/evidence/session18-preflight/status-before.json`); read-only
  screenshot 156,910 B `3AA0F957...BE4B`; lock absent/port 28771 free/no
  nxlink; metadata-only ROM hash under lock matched local
  `b125bf0d...ba473`/8,388,608; baseline logs matched session 17
  (`048C...AC77`, `BE62...2E89`); newest crash/fatal mtime 1796973392.
  `ready --no-reboot --timeout 180` at 21:32:47Z: ok=true, canTransfer=true,
  state=netloader-ready, reply `626f6f746e78`, input cleared, uptime 24,807 s.
- **Run:** `m04a-drawtrace-20261214-2133-1`, remote
  `/switch/sssvnx-hil/sssvnx-native-drawtrace.nro`, on-card SHA matched local
  `591F161A...8072`, args `--seconds=60 --stall-seconds=30` + run ID once,
  timeout 90 s, `--no-restore`, no input/ROM/save; live stdout 6,583 B SHA
  `C4C74249...7D7B`; stderr 0 B; result.json 4,096 B SHA `5D521B0F...96F3`.
- **Diagnostics:** immediate/pre-close 404; post-close locked read at
  21:35:02Z recovered `native-diag.log` 3,568 B `F058BFE4...CB57` (61 records,
  ends `FIRST_GRAPHICS_STAGE value=6 extra=0`) and `native-boot.log` 2,628 B
  `77934F90...AE43` (42 records, ends `MAIN_ENTER`); `post-close-read.json`
  501 B `FFE370C2...6800`; `delayed-read-attempts.txt` 639 B
  `AD883691...B145`. No new crash/fatal/fatal_errors (newest mtime
  1796973392 = `2026-12-11T07:16:32Z`).
- **Recovery/restore:** `close-app` result `recovery-20261214-213454-k4k6`
  (result 2,372 B `BCD69A82...E2A9`; close output 2,374 B `76033571...CD8C`;
  verified HOME frame 156,973 B `C8882329...B3BB`; prior active 164,929 B
  `7A61C52D...34D2`; dialog 89,500 B `0058303F...E2DD`; state=closed,
  inputCleared=true, uptime 24,934 s); `netloader --restore`
  `recovery-20261214-213526-r3fu` (state=netloader-ready, canTransfer=true,
  restartAuthorized=false, inputCleared=true, uptime 24,966 s, before frame
  157,318 B `E3280E77...EF71`). Final status uptime 24,954 s, battery 68 %,
  charging true, lock absent/port 28771 free/nxlink gone. Console verified
  netloader-ready/Sphaira. No restart, no ROM/save transfer, legacy save
  untouched.
- **UAM linkage audit:** tested drawtrace rename list 3,578 globals (3 public
  `uam::` API unrenamed); deeper audit found 52 local `_ZN...D5Ev` signatures
  omitted; 42/52 in libEGL archive, 39 loaded; 123 UAM destructors missing;
  34 zero UAM vtable dtor slots; concrete zero-call in
  `uamp__ZN7nv50_ir8FunctionD1Ev` (`delete domTree`). New staged patch fix
  verified locally: 3,630 rename lines (52 `D5Ev`), 696/696 group signatures
  prefixed `uamp_`, 0 undefined Mesa/GLSL refs; new ELF 184 UAM destructor
  symbols vs 73 old, DominatorTree D1/D2/D0 and vtable slots restored;
  remaining 2 zero vtable slots (`Value`/`CodeEmitter`) already zero in
  original `uam_all.o` (inline-empty abstract base virtual destructors).

## Next action (one)

Establish non-restarting readiness (`python tools/hil/switch_hil.py ready
--no-reboot --timeout 180`; console is verified netloader-ready; **never
restart under D-79**; stop/report if safe readiness cannot be established). If
positive (`canTransfer=true`; do not re-probe), run exactly one bounded
hardware experiment of the fresh-context-reviewed, not-yet-deployed candidate
`out/native/build-m04a-shadertrace/sssvnx-native.nro`
(`7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D`, build
`m04a-shadertrace-20261214`, unchanged; no rebuild) to isolated remote
`/switch/sssvnx-hil/sssvnx-native-shadertrace.nro` (preserves
`/switch/sssvnx-game/default.sav`; cache stays isolated), fresh unique run ID,
exact `--sha256 7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D`,
args `--seconds=60 --stall-seconds=30` (no `--rom=`),
`--log-path /switch/sssvnx-game/native-diag.log`, host timeout 90 s,
`--no-restore`, no input plan, no ROM/save transfer, no retry. Expect INFO
`deko3d: renderer initialized`/`uam ready` and ordered
`SSSV_NATIVE_SHADER_TRACE ...` markers; use the last trace marker to identify
the exact inner blocker, then apply the smallest reviewed correction. Preserve
immediate/post-close logs; if hung use verified non-restarting `close-app` then
locked delayed read; claim no frame/title/visible content without hardware
evidence. Do not deploy a second candidate in that next session before
evidence.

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
  later; sessions 16–18 showed they may remain invisible until the hung app is
  closed via verified non-restarting `close-app`. Re-read exact approved paths
  under explicit `hil.device_lock` after closure; preserve initial 404
  evidence.
- `--no-restore` skips netloader restoration but still captures diagnostics
  and clears input. A clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT
  status=clean`; exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot do not identify foreground or
  sleep state and never authorize restart. A hung foreground project NRO may
  be closed only through the verified non-restarting `close-app` path.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
