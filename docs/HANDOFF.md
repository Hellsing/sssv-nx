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
big-endian `G_VTX` tail-byte defects and built the production candidate
`out/native/build-m04a-ov2-gfxfix-s27` (NOT DEPLOYED before session 28).
**Session 28 ran that unchanged Session-27 production candidate once on
hardware: it reproduced the Session-25 boundary exactly (overlay 0/level 36
enter+return, two six-DMA texture sequences, final line 594
`SSSV_NATIVE_WARN token_low_pointer host=0xeec30a0 token=0x20220000`, 90.91 s
timeout, no RESULT/APP_EXIT/PROGRESS/fatal, no restart). Session 28 built and
audited a diagnostics-only candidate `out/native/build-m04a-ov2-diags28`
(NOT DEPLOYED) that adds guarded reload-branch/frame and bounded
sequence-correlated task/draw-stage/GPU-pipeline markers to localize the
post-reload main-thread block.** N08 visible/pixel evidence for the trademark
was captured in-window in session 21, but named human panel evidence is NOT
OBSERVED and the level-frame stall remains unlocalized. Open risks: R47, R48,
R49, R50, R51, R52, R53; signed left-shift UB in pinned `mtx.c` remains
reported but unfixed (out of scope).

## Session 28 (2026-12-15, hardware baseline validation + diagnostics-only candidate; no restart/deployment)

Starting HEAD `6486493e9d8ef6478d45ecf940d9005f031a0442` clean. Code commits:
`f8957a5` (session-28 diagnostic RED tests), `817eb24` (assertion literal fix),
`b5c7ef6` (guarded reload/pipeline diagnostic markers), `9fc6498`/`2467b17`/
`0aeacc3` (review-hardening RED/contract tests), `253a71e` (hardening), plus
the docs/README commit. Pins verified clean: `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream
`a4dbfe40e205bd804c76db62227e94f6d5858a9b`. Frozen S25 NRO
`BB1D4B23...BD28`, S26 NRO `C72D801D...5708`, S27 NRO `88761137...0292`/
ELF `63D8F350...3958`/map `34A2B4FC...C176`/NACP `2E7FD5E0...C950` re-hashed
unchanged.

**Hardware (one bounded run; no restart; no input/ROM/save transfer).**
Effective HIL config came from `%LOCALAPPDATA%\sssvnx-hil\hil-config.json` and
its token file; legacy secrets absent; `HIL_SWITCH_HOST`/`HIL_SWITCH_TOKEN`/
`CONFIG_PATH` unset. Read-only status: uptime 106,962 s, battery 77% charging,
firmware 22.5.0/Atmosphere 1.12.2/version 1.6.0; auth-check enforced 401/200.
`ready --no-reboot --timeout 180` (`recovery-20261215-202205-oxxh` at
2026-12-15T20:22:05Z) returned `ok=true`, `canTransfer=true`,
`alreadyReady=true`, `state=netloader-ready`, `elapsedMs=112`, UDP reply
`626f6f746e78`, `restartAuthorized=false`.

The unchanged Session-27 production NRO
`out/native/build-m04a-ov2-gfxfix-s27/sssvnx-native.nro`
(`8876113763D6AA0CAB7439F1717E0AE52A2C70A38374F1A7358DCDC793990292`, 13,533,240
B) was launched once as `nxlink-20261215-202219-3iut` (remote
`/switch/sssvnx-hil/sssvnx-native-s27.nro`, args
`--seconds=60 --stall-seconds=30`, log-path
`/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input
plan). On-card SHA matched. Result: `verdict=FAIL failureCategory=timeout`,
`elapsedMs=90911.38`, `nxlink exit=1`, `timedOut=true`, `processLeaked=false`,
`run_marker_seen=true`, `inputCleared=false` (`/input/clear` HTTP 500 rc
`0x1c24ca`). Live stdout 44,701 B SHA
`214A29C020320425B45114E0C955CCDEA2E2102E2940B2CE65C6BE45BC4D9C38` (594 lines)
reproduced the Session-25 timeline (only build/timestamps/run-id/heap pointers
and concurrent main/guest line interleaving differed): overlay-1 238 sprite
frames frame=11..248, overlay load=0, `TEXT language=2 messages=215`,
`LEVEL enter/return level=36`, first six DMA tokens, `Path thingies: 22
(1100).`, token_low_pointer `host=0xeeff9d0 token=0x20180000`, second
Bank/six-DMA sequence, final line 594 token_low_pointer `host=0xeec30a0
token=0x20220000`. No PROGRESS/PRECHECK/RESULT/APP_EXIT/FATAL/LEVEL fail/DMA
reject and no level frame. Outcome **C. BASELINE_REPRODUCED**.

Immediate `native-diag.log` HTTP 404; `native-boot.log` stale session-19
2,669 B `688A9D78...4828`. Non-restarting `close-app`
(`recovery-20261215-202400-xoq2`) failed closed `screen-unverified` after
black frames and one HOME (screenshot 22,161 B `711B4760...2529`), input clear
failed. Delayed locked read: diag HTTP 404, boot stale same hash; crash/fatal
listings succeeded and hold only old entries (newest mtime 1796973392); status
uptime continuous 106,963 -> 107,074 -> 107,085 -> 107,098 s; battery 78%;
device lock absent, nxlink gone, port 28771 free; no restart.

**Source findings.** Pinned `overlay2_6A6500.c:295-304` is the reload branch:
`load_data_section(D_803F2D50.segment)`,
`load_level_texture_data(D_803F2D50.segment, D_803F2D50.textureBank)`,
`load_water_texture()`, clear `unk27`/`unk2D`, optional
`set_tv_mode_widescreen()` (not taken here: `D_803F6704=0`). The first
Bank/6-DMA sequence is inside `load_level_data` -> `.dat` section
(staged `overlay2_72C680.c:938`); the second is the `:297` call to
`load_level_texture_data` (`Bank - 0 Texture - 0` at staged :373, six
`SSSV_NATIVE_DMA` logs in `sssv_level_copy_rom_span` :291 emitted **before**
`dma_read`; `load_water_texture` at staged `sssv/init.c:45-51` emits no log).
`token_low_pointer` is warning-only (`gfx_token.c:158-163`) and returns a
registered token; the 0x3c930 host-pointer spacing matches half the
`gFrameContext` size (0x79260), consistent with two successive FrameContexts
(exact field unproven). Production `SSSV_NATIVE_GFX_TASK` is capped at 8
tasks (consumed by title), `OVERLAY_FRAME` enter/return one-shots consumed by
id=1, `GFX_SPRITE_LIST/PRESENTED` only print when `sprite_draws != 0`, and
`GFX_STAGE` is one-shot consumed by the first title draw. Absence of
PROGRESS/PRECHECK/RESULT plus the 60 s deadline/30 s stall checks running only
after `sssv_native_game_run_frame()` returns means the main thread is blocked
inside a single pump call (most plausibly `RenderJob` ->
`DrawAndRunGraphicsCommands`: Fast3D interpreter/texture/deko3d/GPU/shader
path; watchdog blind spot), not an idle guest-side loop.

**Diagnostic implementation (diagnostics-only; production path unchanged).**
`transform_overlay2_frame_diag` now adds guarded, frame-ordinaled markers
around the exact reload branch (`reload_begin`,
`reload_load_data_section_enter/return`,
`reload_load_level_texture_data_enter/return`,
`reload_load_water_texture_enter/return`, `reload_state_clear`,
`reload_tv_widescreen_enter/return`, `reload_complete`) and bounded
`frame_exit` (reason terminal/end, only `reload != 0` or `frame <= 4`; also
terminal early return). Reload begin re-arms the GFX tracker. `gfx_submit.cpp`
tracks a bounded budget `kDiagOverlay2MaxTrackedTasks=8` per arm via
`DiagOverlay2BeginTask()` and carries a diagnostic-only
`SssvNativeGfxJob.diag_overlay2_tracked` field through the bridge; worker
markers `TASK_ENTER`, `IDLE_WAIT_ENTER/RETURN`, `TRANSLATE_ENTER/RETURN`,
`SUBMIT`, `WORKER_RETURN`; main markers `DEQUEUED`, `RENDER_ENTER`, `DRAW`,
all 12 `STAGE` markers through `DrawFirstFrameInstrumented`/
`RunInstrumentedDrawStages`, `DRAW_RETURN`, `PRESENT`, and `SCHED_DONE`
(weak `sssv_native_gfx_diag_overlay2_scheduler_done(int posted)` declared in
`gfx_bridge.h`, null-checked wrapper in `libultra_compat.c`, pending seq
consumed/cleared on send success/failure; stored only when `job_rc == 0`).
Worker markers use stdout only; durable diag writers remain main-thread only.
Production still calls `Fast3dWindow::DrawAndRunGraphicsCommands` directly;
new markers are present in diag28 ELF and absent from production S27 ELF
(`out/native/evidence/session28/marker-presence.txt`).

**TDD/verification.** RED `f8957a5` 6 failures/22 tests; GREEN `b5c7ef6`
22/22; review hardening RED/align `9fc6498`/`2467b17`/`0aeacc3` -> GREEN
`253a71e` 24/24 targeted tests; dispatch `1,1,0,0` production+diagnostic
PASS. Final verification: full Python discovery **124 tests OK**; 19 native
host suites **1,664 checks / 0 failures**; host ASan suites pass (level_compat
1254/0 canary+ASan; level_loader 163/0 + 161/0; RNC all 508 blobs 2045/0
canary+ASan; first_load 7/0 + 6/0; dma_reject 4/0 + 19/0; Pos 71/0 both;
MtX 295/0 both); `rom_identity_test` 11/0; Dan host 4697/0; overlay2 consumer
473/0; HIL offline **80 OK**; self-check **31/31**; target prod+diag
`-fsyntax-only` rc=0. UBSan not rerun (no production change). A separate
diagnostic `LINK_GAME=OFF` platform link-check build
`out/native/build-m04a-diag-offcheck-s28` (`m04a-diag-offcheck-20261215-s28`,
fresh stages `sssv-diag-offcheck-s28`/`lus-staged-offcheck-s28`/
`imgui-staged-offcheck-s28`, seed ImGui) linked successfully to
`native/sssvnx-native.elf` (SHA
`A32DE47BAB50E8E2935FB22625F11DB525EF5D37DBB4421AEC0AD2950559DDB4` 24,403,160 B;
map `695A4EEA...71DB` 14,307,272 B; weak `scheduler_done` symbol absent as
expected): `audit_link --phase platform --with-lus 1` PASS bytes=14,148,146;
`audit_uam_isolation --expect-trace any` PASS 12/0 (shader_trace=1,
gfx_stage=0 because gfx_submit.cpp is not linked in platform builds). Its
existing post-build `--expect-trace on` gate then failed only on the missing
game-only `gfx_stage` marker, so no offcheck NRO/NACP was produced and this
is a non-candidate link check (no artifact profile audit possible without
NRO).

**ECC and reviews.** search-first, deep-research (pinned local sources +
fetch not needed beyond primary GitHub docs; Firecrawl/Exa unavailable),
architect, code-explorer (three parallel source agents: overlay reload map,
token/GFX marker audit, libultraship GPU boundary), tdd-guide/tdd-workflow,
general runtime/HIL investigation, cpp-reviewer, code-reviewer, and
verification-loop applied; global config unchanged. cpp-reviewer and
code-reviewer both found High: diagnostic `LINK_GAME=OFF` had a strong
undefined symbol to `sssv_native_gfx_diag_overlay2_scheduler_done` (fixed with
weak declaration + null-check wrapper; verified by the offcheck link build
above); Medium: unbounded terminal frame_exit
(fixed bound), stale SCHED_DONE after failed completion send (fixed posted
status/consume-clear), test gaps (fixed guard/gating/budget/header tests),
docs missing (fixed); Low: peeked/reused sequence correlation and test
text-only gaps (fixed by job field + tests). All substantiated findings
resolved.

**Fresh diagnostics-only candidate (NOT DEPLOYED).**
`out/native/build-m04a-ov2-diags28` (`m04a-ov2-diag-20261215-s28`, stages
`out/native/staged/sssv-ov2-diags28`,
`out/native/deps/lus-staged-diags28`,
`out/native/deps/imgui-staged-diags28`; `LINK_GAME=ON`,
`OVERLAY2_LINKED=ON`, `DIAGNOSTIC=ON`, `EARLY_BOOT_DIAGNOSTIC=OFF`):
NRO `7C12FF8B5847F6D1C22DB0464290E13F101EF5EDAB4CF16537A54D5835CA8C4C`
13,545,528 B; ELF
`A492F426C3461F1623AC72A12908083F8AAE41CAFEDED23BA98B231226C0A25A` 34,444,592
B; map `A1640824EA9C5FA0435DE16E6A5313CFFC8208EF8387389A49A6636474E7D193`
16,482,859 B; NACP `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242`.
`audit_link` PASS bytes=16,292,894; UAM isolation PASS 13/0 trace present
(UAM vtable slots 0xc787e8 +0x10/+0x18 = 0x781a20/0x781a40; FunctionD1Ev
0x707f50; 3630 renames; 696 group signatures); `audit_artifact` full-native
PASS errors=0 `nro_bytes=13545528 mapped=0x1171000 rela=638 relr_entries=984
relr_targets=32736`; `aarch64-none-elf-nm -u` 0; incremental build no work.
First configure failed only because the offline ImGui seed was omitted (log
`diags28-build-failed-seed.log` preserved; generated failed stage removed);
seeded fresh build exit 0 (`diags28-build.log`) and final reconfigure/rebuild
exit 0 (`diags28-build-final.log`). Evidence/logs under
`out/native/evidence/session28/`. No deployment, push, release or milestone
closure.

## Next action (one)

After non-restarting foreground/readiness recovery on the console (do not
restart under D-79; current foreground is black/screen-unverified after
session-28 close-app failed), run exactly one bounded hardware run of the
Session-28 diagnostics-only candidate
`out/native/build-m04a-ov2-diags28/sssvnx-native.nro`
(`7C12FF8B5847F6D1C22DB0464290E13F101EF5EDAB4CF16537A54D5835CA8C4C`, build
`m04a-ov2-diag-20261215-s28`) from isolated save cwd `/switch/sssvnx-hil/`
with `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, no
input/ROM/save; collect the reload-branch/frame/task/stage markers to
localize whether the main thread blocks in `load_data_section`,
`load_level_texture_data`, `load_water_texture`, overlay-2 frame completion,
translation, dequeue, renderer draw stages (interpreter/texture/shader/UAM/GPU)
or presentation. Falsified by crash/fatal, invalid DMA, readiness/transfer
failure, or markers showing the stall precedes overlay-2 frame completion; do
not deploy production changes or attribute hang causality without runtime
evidence.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 28 performed one
bounded non-restarting readiness probe, one unchanged Session-27 production
run, and one close-app attempt (failed closed `screen-unverified`); no restart
occurred. The owner confirmed hardware was powered on and reachable and
directed closing a blocking foreground app first; close-app was attempted
non-restartingly.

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
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
