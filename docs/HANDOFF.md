# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`**, **HIL `OPERATIONAL` but owner-directed testing STOPPED**.

M03 is formally closed. M04 is runtime bring-up. The title-to-menu blocker is
now **closed as a blocker**: the genuine title gate, title exit, game-overlay
load, first owner-selected save/level and a few seconds of owner-controlled
player movement are proven. The remaining M04-T01 blocker is a **post-input
guest freeze** in the owner-supervised run. The official M04 stability/log
predicate is strong but not owner-accepted.

The owner has made **performance recovery** the immediate M04 priority. Phase II
(2026-12-13) localized the dominant cost: a steady heavy level `send_dl` of
188.8 ms with a **180.7 ms GPU fence wait**, a 64.6 ms synchronous native
framebuffer render, a 63.6 ms second scene render for presentation, and <3 % CPU
inside `send_dl`. Phase III implemented the **single-pass candidate** through the
existing RT64 mechanisms and measured it on hardware.

**Result: the mechanism is verified and materially faster, and the title-exit
wrap is now explained.** The second full-scene render is gone from GPU execution
and the VI is presented from the guest-visible RDRAM framebuffer. Title
throughput rose from 19.05 to 28.55 display lists/s with the native render
unchanged; the level rose from 6.57 to 11.94 DL/s overall with healthy windows
at 20-28 DL/s. The guest's title-exit stall is **not** a renderer defect: the
guest drain `func_8012A400` zeroes `D_80152EBC` with a frame in flight, and the
lost increment eventually wraps the counter. A local accounting correction
prevents the wrap and restores progression in a diagnostic artifact, but it is
generated game code and is not landable without an owner decision. Single-pass
is therefore **PARTIAL**; original speed remains **BLOCKED**.

**2026-12-13 (later): the stall is root-caused and the smallest correction is
verified locally.** It is **not a blocked call** and **not a duplicate graphics
start**. A gate-armed trace shows the guest title-exit drain `func_8012A400`
consuming four retrace messages and zero done messages, then executing its
unconditional `D_80152EBC = 0` while an fc0 frame is still in flight. The lost
increment lets the frame gate admit a third outstanding task (reusing the live
fc1 OSScTask and display list), and the last legitimate done wraps
`0 → 65535` at 79692. The runtime is balanced (one SP + one DP per accepted
task); the earlier "4 starts for 3 posts" omitted the pre-window post and
treated the two double-buffered display-list pointers as duplicates. **Patch
0007 is rejected.** The smallest correction — subtract the type-2 dones the
drain consumed instead of zeroing — was verified in local artifact
`F738106C…`: counter 1 after the same drain, no wrap, overlay 2 at 80300,
level 1 at 90005, `imode=0`, `RESULT: PASS`/clean/on-card match. The correction
is **generated game code and is not committed**; the pinned code was restored
and baseline `7659E1FA…` reproduced exactly. Record:
[`m04/transition-trace.md`](m04/transition-trace.md); frozen
`out/frozen/m04-sp-drain-20261213/`.

A second, independent finding: **RT64's idle GPU work must stay enabled.** The
controlled idle-off run degraded into 3.2 s and 6.5 s display lists, the guest
stopped at 205 s and the OS stopped answering HOME; the console needed a hard
power cycle. Do not retest that arm.

## M04 performance phase III (2026-12-13, host + hardware)

| Item | Value |
|---|---|
| Artifact | NRO `C07DF97253CA641FD4F726089B1348FB2A663EC51D24D8B0C80090DDD9A33BC5` |
| ELF / map | `1A4A7439058F8D13E3994E5EA0724BAA45AF77638B54CDD548CC62AC233F3E53` / `555AA4ED606F819BB5F2FBF4BE77524624BBB2E2413C6A082D421512318690C7` |
| RT64 patch 0004 | `37DAB9899D2F682DCCB9E9E9CDB0175A1ACF8AF60C1A9F2649636602C67B6675` (staged `out/rt64-frame-sp/src`, all four patches) |
| Runs | R1 `m04-sp-r1-20261213-1` (full, idle on) · R2 `m04-sp-r2-20261213-1` (idle off, **hang**) · R3 `m04-sp-r3-20261213-1` (single, stall) · R3b `m04-sp-r3b-20261213-1` (single, passed) · R4 `m04-sp-r4-20261213-1` (single, stall, owner watching) |
| Record | [`m04/single-pass.md`](m04/single-pass.md) |
| Frozen | `out/frozen/m04-sp-20261213/` (artifact, host patch/build logs, all runs, incident) |

Verified invariants in single-pass mode: `sp=1 vr=1 rtram=1`, `wlr_n=0`,
`wls_n>0`, `wl_gpu=0`, `rs_n>0`, `gpu_n=rs_n`, `prd_n=prs_n`, `scr_nz≈1`.

| Metric (medians) | full renderer | single-pass |
|---|---|---|
| title `dl_ms` / DL/s | 52.48 / 19.05 | **35.03 / 28.55** |
| title native GPU / second render GPU | 19.29 / 18.54 ms | 19.25 / **0** |
| level `dl_ms` / DL/s | 152.28 / 6.57 | **83.78 / 11.94** |
| level native GPU / second render GPU | 58.54 / 57.58 ms | 52.55 / **0** |

The level median is dominated by heavy effect batches: 54-56 framebuffer pairs
in one display list at ~1.8 s GPU and ~3.0 s wait (~33 ms/pair, the same per-pair
cost R1 shows for 8-pair batches). Healthy windows run at 6.7-29 ms per display
list (20-28 DL/s), i.e. near the 30/s source cadence.

**Defect:** in R3 and R4 the guest stops 1.2-1.9 s after `intro 3->10` at
`intro=10 count=1`; `pend=0`, host VI continues at ~61/s, no new presents, clean
exit. R3b passes the same state. Timing dependent, 2 of 3. The blocked guest call
is **not localized**; the next action is guest-side transition markers.

**Shader path:** 74 unique specialized descriptions submitted, **1** pipeline
created, 552 of 1,413,356 raster draws (0.04 %) specialized. The compilation
thread stalls after its first pipeline; the `respv` vs `vkCreateGraphicsPipelines`
split is not measured. Do not claim specialized-shader performance.

## M04 performance phase II (2026-12-13, host + hardware)

| Item | Value |
|---|---|
| Baseline artifact | NRO `563E9D6D7D0743D42C1959A026AD2E6A6F89517E554302203ACCD9465309B201` |
| Baseline ELF / map | `69A1E4D38EDAB1649A38EC2D194AB82710105DE915BF70D9A7D5320CA11EEDC8` / `A438B3510CFD497AD989154B8233B7CB9A68A91BC778515BCBE62F55BD836A43` |
| Diagnostic artifact | NRO `EB8087293897377AA7FE8E99E8FE31688653D4426383524F222AA056D2C23196` (render-to-RAM off; **not production**) |
| Diagnostic ELF / map | `4117DC5B97603A1BBAE52C270706E98C4F5D279F4E20EEA107C3B158A395881D` / `90D8BCDF68911098C89E47D571EFDA2982056849AAF186F20AC5C736EC8A14FD` |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |
| RT64 staged tree | `out/rt64-frame-dl1/src`; patches 0001 `c640ba59...`, 0002 `e66d9e83...`, 0003 `11187d83...` |
| Baseline run | `m04-dl1-20261213-2`, `RESULT: PASS`, `APP_EXIT=clean`, on-card match |
| Diagnostic run | `m04-dl1-r2roff-20261213-1`, `RESULT: PASS`, `APP_EXIT=clean`, on-card match |
| Record | [`m04/performance-dl1.md`](m04/performance-dl1.md) §10 |
| Frozen evidence | `out/frozen/m04-dl1-20261213/` (host) and `out/frozen/m04-dl1-hw-20261213/` (both runs) |

**Measured baseline (render-to-RAM on), steady level 170-182 s:** `send_dl`
**188.8 ms**, `framebufferGraphicsWorker->wait()` **180.7 ms**, synchronous
native framebuffer GPU **64.6 ms**, presentation render GPU **63.6 ms**, CPU
inside `send_dl` ~4-5 ms (<3%), native copy 1.2 ms. The old "CPU-side
`send_dl`" claim is **refuted**.

**Controlled diagnostic (render-to-RAM off, not production):** ~58 ms and
**13-14 DL/s** in the heavy scene (3.2x), but still ~2x short of 30/s. The
remaining `nonrd_ms` ~55 ms is a synchronous upload wait behind the 53 ms
presentation render on the single NVK queue. The per-frame colour copy is
required because the original transition CPU read can occur on the first frame
after its trigger; do not ship this diagnostic.

The new `[r64]` line reports `ip_ms/ip_x_ms/cr_ms/fs_ms` and the fullSync
subphases. The `[r64fb]` line reports render-synchronize
`setup/record/cmde/upw/exec/wait/query/gpu/ncopy`, trailing vs in-loop batches,
per-DL framebuffer-pair and sync counts, copied bytes and the asynchronous
workload render. Overlapping intervals must not be summed; the relationships
are in `performance-dl1.md` §4.

Baseline from frozen run 5: title timer 198.3 s vs the source 31.4 s (6.3x
slow); in-level 6.65 updates/s vs 30/s (4.5x slow). The title/menu source
cadence is 60 updates/s (`gFrameStepDivisor=1`), gameplay 30/s (divisor 2).
Host VI and input polls are not FPS.

The previous artifact `A7F2568D...` is `-O2 -DNDEBUG` throughout; RT64 is
original scale (1x), no MSAA, Original refresh and no interpolation. It adds
R33 fail-closed save isolation, one-second `[perf]` counters, bounded
per-display-list logging and Runtime patch `0005` (reference
stale-ScreenUpdateAction skip) **default off**. `--perf-screen-skip=on` is the
same-artifact A/B candidate. It never skips a display list, VI/AI message or
SP/DP completion.

Prepared and executed first hardware experiment: four runs on `A7F2568D...`,
same save, title and gameplay both arms. All `RESULT: PASS`, `failures=0`,
`forced=0`, `grace=0`, `APP_EXIT=clean`, on-card hash match. The A/B measured:
title 9.863/s (skip off) / 9.860/s (on); level ~6/s both; `screen_ms≈0.2 ms`,
`pend≈4/10`, `wl_wait=0`. The skip is refuted and stays off. The dominant path
is `send_dl` wall time (~87 ms title, ~150 ms level); the **CPU/GPU split was
not measured** and the old "CPU-side" label is withdrawn (2026-12-13). Full
table: `out/frozen/m04-perf-20261212/hardware-results.md`.

## Current M04-T01 state

| Item | Value |
|---|---|
| Bounded title/menu run | `m04-title-gate-20261212-4`, NRO `4AE6948DE4CBCA46B062353F39906A3E0EE074CDD2771CF4E3791321D67A1672` |
| That run's result | `RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`, `APP_EXIT=clean`, 0 Vulkan errors |
| Title gate | `TITLE_GATE_OPEN t_ms=104724`, `intro=3`, `count=0`, `spin=0`, `conn=1` |
| Title exit | Start `pad=1000`, `intro 3->10`, count 32 at 105148 ms; overlay0 first observed at 107541 ms; `level=1` at 257823 ms |
| First menu action | Owner A/B at 233/256.8 s; `level 0->1` at 257.8 s; `imode=0` (`INPUT_MODE_USER`) |
| Owner-supervised run | `m04-title-play-20261212-1`, NRO `F0D463FDE9FC98F99C902AE548F7AC814DF667FF01933D1018BB401EBCFD1073` |
| Owner-supervised result | Gate opened at 1037591 ms; A at 1065723 ms was incidental; Start at 1066866 ms triggered `intro 3->10`; overlay0 first observed at 1069241 ms; owner A at 1072507 ms; first `level=1` at 1072708 ms and `m2d=0` at 1073075 ms. The owner controlled the main character for a few seconds. Guest polls then froze at 1717549 ms (`polls=14079`, `level=1`, `imode=0`, `m2d=1`, last pad A) while host VI/gfx continued. No `APP_EXIT`; no clean shutdown |
| Owner screenshot | Owner-held; the agent has **not** inspected it |
| Freeze root cause | **Not localized.** `func_8012A400` remains a candidate only, not a cause |
| Frozen evidence | `out/frozen/m04-t01-title-20261212/` (`SHA256SUMS.txt`, artifact, run logs, result/summary) |
| Full record | [`m04/title-transition.md`](m04/title-transition.md) |

The old `gOverlayState=4` oracle is **wrong**. `gIntroSceneState` is u8 at
`0x80299DFC`; scene 3 is the title. `gOverlayState=4` is consumed by thread6 at
the next loop top (`thread6.c:279-281`) and rewritten to 2. The title exit is
`intro 3 -> 10 -> gIntroTransitionPending -> D_80152E90=0`.

## Final persistence artifact (M03, unchanged)

| Item | SHA-256 |
|---|---|
| Final NRO `t06-save-1` | `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` |
| Matching ELF | `515178861898176EB14099D6DC822607BB66A15BFC679B4EC55774E149A48DC4` |
| Matching map | `C973FDD3CF7B7D1E33AA59A6B0C1B3A229059BBBE6EBACDF297BE851A60DB3FE` |
| Scratch patch 0004 | `E158A63E58A4349F961000E6C546D1F56E38C27C18DC334F45895DD4E18A7296` |

Four same-artifact hardware runs, all `RESULT: PASS`, `failures=0`,
`forced=0`, `grace=0`, `APP_EXIT=clean`, HIL verdict PASS, on-card NRO hash
match. Frozen `out/frozen/m03-t06-save-20261212/`; record
[`m03/t06/persistence.md`](m03/t06/persistence.md).

## Artifact identity (M04 + historical)

| Item | SHA-256 |
|---|---|
| M04 nested-timing NRO | `563E9D6D7D0743D42C1959A026AD2E6A6F89517E554302203ACCD9465309B201` |
| M04 nested-timing ELF | `69A1E4D38EDAB1649A38EC2D194AB82710105DE915BF70D9A7D5320CA11EEDC8` |
| M04 nested-timing map | `A438B3510CFD497AD989154B8233B7CB9A68A91BC778515BCBE62F55BD836A43` |
| M04 perf NRO | `A7F2568D4E210FDC9B3E6BEE44B92783D1A881F90DFE10555694F8914354526D` |
| M04 perf ELF | `4BE582BBFD8428D92D4F5A420BE9F90FA350ECD043DDB72460375D03E1C7557A` |
| M04 perf map | `BC09A88DEC0F75FB755E546DE813EEC7B61D0C8D32B8B2B0D113DF03C4B817BC` |
| M04 perf NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |
| M04 title/menu NRO (run 4) | `4AE6948DE4CBCA46B062353F39906A3E0EE074CDD2771CF4E3791321D67A1672` (ELF/map **not preserved**) |
| M04 no-watchdog NRO (run 5) | `F0D463FDE9FC98F99C902AE548F7AC814DF667FF01933D1018BB401EBCFD1073` |
| M04 no-watchdog ELF | `7523A7BB5CF2BE473834727024D42F3C9AFC6DAF3032D83C27347DA3A2066394` |
| M04 no-watchdog map | `F483C518C5C346FF6A2E2841D782E65497901AE2EF13B10F46B4E800453FC65E` |
| M04 input NRO | `EC06695170430466892EBB167028E3AD3129C225D660CCBD393EC6C13C538E92` |
| M04 input ELF / map / NACP | `35B5E816...BA7A` / `288F8291...08E7` / `A06EFB7D...37E6` |
| Isolated completed-intro save | `2713D2A6B806A9D76EA6A28C4D3F32424F6B510426B43493BC222D0C78C4FB8F` (512 B, desktop-generated; production save untouched) |
| Persistence NRO | `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` |
| Panel-observed T06 NRO | `2C2A4CA243AE39722E34DD307C3C1F213C632F71056EC8EC9B2B966042C554F7` |
| Final fixed-source T06 NRO | `F14EEB734942FA5D5B4A0EF831D5CA6A545C30B24E3EF8EB63D4ECA3BAC92650` |
| T05 frozen frame NRO | `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193` |

Frozen paths:

- `out/frozen/m04-dl1-hw-20261213/` - both hardware runs (baseline and
  render-to-RAM-off diagnostic), raw logs, results, analysis, `SHA256SUMS.txt`.
- `out/frozen/m04-dl1-20261213/` - nested-timing host artifact, production
  patch set, build log, `SHA256SUMS.txt`; the same NRO was hardware-tested (see
  the `m04-dl1-hw-20261213/` freeze).
- `out/frozen/m04-perf-20261212/` - performance-recovery artifact, build log,
  patch 0005, SHA256SUMS. **Not hardware-tested.**
- `out/frozen/m04-t01-title-20261212/` - corrected title/menu/player-control
  evidence, frozen artifact, run logs, `SHA256SUMS.txt`.
- `out/frozen/m04-t01-20261212/`, `...-hardware/`, `...-diag/` - earlier M04
  input and diagnostic evidence.
- `out/frozen/m03-t06-save-20261212/` - M03 persistence baseline.
- `out/frozen/m03-t06-20261212/`, `m03-t06-20261211/` - T06 history.
- `out/frozen/m03-t05b-t05c-20261211/` - T05 artifacts.

## The one thing to know

**The old `gOverlayState=4` oracle is wrong; do not resurrect it.**
`gIntroSceneState` is u8, scene 3 is the title, and the exit is
`intro 3 -> 10 -> pending -> D_80152E90=0`. The title exit, overlay load, menu
action and a few seconds of player control are real.

**The title-exit wrap is the guest's `func_8012A400`, not the runtime.** That
title-screen Start handler drains up to four client messages (breaking on the
first type-2 done) and then zeroes `D_80152EBC` unconditionally. When the drain
sees four retraces and no done while a frame is in flight, the increment is
lost; the gate then admits a third task and the last legitimate done wraps the
counter. The runtime publishes one SP and one DP per accepted task. Do **not**
pursue patch `0007` (early SP publication): it cannot affect the guest zero
store and removes the intended SP/DP overlap. The verified correction is a
guest accounting change (subtract the drained dones); it is **not committed**
because it is generated game code.

**Do not claim original speed, stable gameplay, audio or gameplay-progress
persistence.** Single-pass remains `PARTIAL`; the full renderer is the shippable
baseline. RT64 idle work must stay enabled (the idle-off run hung the console).

**`send_dl` wall time is not proof of CPU work.** The function contains
`framebufferGraphicsWorker->execute(); wait();` and copies native framebuffers
into RDRAM. The 2026-12-13 instrumentation separates those costs; the old
"CPU-side `send_dl`" and `dlCpuProfiler` parse/finalize wording is **withdrawn**.
`dlCpuProfiler` ends inside `fullSync` and is inclusive by construction.

**Do not reintroduce the dummy fill, the 3.52 MiB readback buffer, or
`std::filesystem::copy_file` into the save/config finalize path.** The empty
dummy is the reference-port correction; the readback buffer exhausts memory and
hangs teardown; `copy_file` is unusable on this libnx/libstdc++ combination.

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira
emits `Connected` immediately after `accept()` and then blocks in `recvall()`;
the installed `recvall()` treats a zero-length read as progress and spins.
Readiness is the bounded native nxlink transaction. UDP discovery is advisory
and one-shot. After an app exit, use the existing netloader restore path.

**The HIL game folder is write-only for ROM and saves.** Only `boot.log` and
the NRO are readable in the intended policy; `.z64` and `saves/` are rejected.
Do not weaken this.

## What changed this session (2026-12-13, host-only nested timing)

1. Blind-resumed at `b17f1bf` (clean) and verified the pinned RT64,
   N64ModernRuntime and SSSV_Recomp revisions.
2. Found that the production game build could not be re-staged from the tracked
   patch set: `patches/0001` (probe-enabled) breaks `0002`'s context, and the
   clean 0001 used by the frozen `A7F2568D...` build was uncommitted. Rebuilt a
   production set under `patches-production/`; its staged tree is byte-identical
   to `out/rt64-frame-final/src` and to `out/rt64-frame-perf/src` after 0002.
3. Added RT64 patch 0003: 48 read-and-reset slots for interpreter,
   checkRDRAM/upload, fullSync subphases, render-synchronize
   setup/record/submit/fence-wait/GPU/native-copy, trailing vs in-loop batches,
   and per-DL pair/sync counts. Added a second `[r64]`/`[r64fb]` line pair to
   the existing one-second publisher; no per-command logging.
4. Verified the original framebuffer contract: all CPU-visible color accesses
   are title/transition/level-load events (R1-R4, W1-W4); depth has no verified
   consumer but aliases the `0x80100000` scratch/geometry area. `renderToRAM`
   remains the global default `true`; SSSV emits no `G_EX_SETRENDERTORAM`.
5. Built NRO `563E9D6D...` / ELF `69A1E4D3...` / map `A438B351...` with 0
   errors, all relevant units `-O2 -g -DNDEBUG`; froze it under
   `out/frozen/m04-dl1-20261213/`.
6. Ran the prepared baseline (`m04-dl1-20261213-2`) and the controlled
   render-to-RAM-off diagnostic (`m04-dl1-r2roff-20261213-1`, NRO
   `EB808729...`). Both `RESULT: PASS`, `APP_EXIT=clean`, on-card hash match,
   netloader restored. Baseline steady level 188.8 ms / 5.0 DL/s with a
   180.7 ms fence wait and <3% CPU; diagnostic ~58 ms / 13-14 DL/s.
7. Applied `cpp-reviewer`, `architect`, `code-reviewer` and `security-reviewer`
   findings: split query readback from native copy, added fullSync tail and
   signed residuals, split trailing from in-loop render batches, clamped copy
   extents, deleted the copyable scope timer, fixed pool-failure detection, and
   corrected the persistent docs' `send_dl`/`dlCpuProfiler` claims.
8. Added an opt-in `--perf-render-to-ram=off` diagnostic switch (default on =
   production behavior) and a runner option. The diagnostic is **not** a
   production configuration; the per-frame colour copy is required.

## What changed this session (2026-12-12, host-only performance recovery)

1. Blind-resumed at `3ef9267`, verified the pinned dependency revisions and the
   actual compile commands. Every game/runtime/RT64 unit is `-O2 -DNDEBUG`; the
   adapter already forces original scale (1x), no MSAA, Original refresh.
2. Characterized the baseline from frozen run 5: title timer 198.3 s vs 31.4 s
   (6.3x slow), in-level 6.65 updates/s vs 30/s (4.5x slow). Title/menu source
   cadence 60/s, gameplay 30/s. No FPS is derived from VI or input polls.
3. Fixed R33: `--save-folder` is created and write-probed before
   `recomp::start`; the entrypoint re-checks the Runtime path and refuses to
   enter the game on failure. Host fixture 20/20.
4. Added one-second `[perf]` counters (send_dl/update_screen wall time, counts,
   queue cursors, pending/max/dropped screen updates, shader count) and bounded
   the per-display-list logging (the old run wrote 43,083 lines / 3.3 MB).
5. Implemented Runtime patch `0005` (reference stale-ScreenUpdateAction skip)
   **default off**; `--perf-screen-skip=on` is the same-artifact A/B candidate.
6. Built and froze NRO `A7F2568D...` / ELF `4BE582BB...` / map `BC09A88D...`
   under `out/frozen/m04-perf-20261212/`.
7. Owner authorized the four-run A/B. All four runs passed cleanly; the
   reference screen-update skip is refuted and stays off. The dominant measured
   path is `send_dl` wall time (~87 ms title, ~150 ms level); the CPU/GPU split
   was not measured and the old "CPU-side" label is withdrawn. Hardware evidence
   is frozen under `out/frozen/m04-perf-20261212/runs/`.

### Previous session (title/menu/level)

1. Blind-resumed at `e2d3319`, clean tree; verified the real HEAD and the local
   reference checkouts.
2. Corrected the title oracle: `gIntroSceneState` u8, overlay-ownership gating,
   title gate lines 1514-1517, title exit sequence, and the thread6 4->2
   rewrite. Added `TITLE_DIAG`, `TITLE_GATE_OPEN`, `INTRO_SKIP_READY`,
   `TITLE_OVERLAY`, `TITLE_EXIT_PENDING` and `MENU_ENTERED` at the guest input
   boundary, plus a host liveness heartbeat.
3. Added isolated `--save-folder` and used a genuine desktop-generated
   completed-intro save; the production save was never touched.
4. Built `m04-title-diag-1` (`4AE6948D...`). Run
   `m04-title-gate-20261212-4` proved the title gate at 104.7 s, Start
   acceptance, `intro 3->10`, overlay0 at 107.5 s, owner A/B input, level 0->1,
   `INPUT_MODE_USER`, and a clean `RESULT: PASS`/`forced=0`/`grace=0` exit.
5. Built `m04-nowatchdog-1` (`F0D463FD...`) after the 480 s bound interrupted
   the slow transition. Run `m04-title-play-20261212-1`: the title gate opened
   at 1037.6 s, Start at 1066.9 s, overlay0 was first observed at 1069.2 s,
   and the first `level=1` was at 1072.7 s. The owner controlled the character
   for a few seconds; guest polls froze at 1717.5 s while host VI/gfx
   continued. No `APP_EXIT`; the owner stopped testing.
6. Froze the evidence under `out/frozen/m04-t01-title-20261212/`; no push.

## What is not done

- **Performance is not restored** - phase III verified the single-pass
  mechanism and measured title 19.05 -> 28.55 DL/s and level 6.57 -> 11.94 DL/s
  (healthy windows 20-28 DL/s), but a guest stall at the title exit blocks
  acceptance. The render-to-RAM-off diagnostic remains withdrawn. Do not claim
  original speed.
- **Single-pass title-exit stall** - root-caused to `func_8012A400` zeroing
  `D_80152EBC` with a frame in flight (four retraces, no done); the local
  accounting correction prevents the wrap and reaches overlay 2/level 1. The
  correction is generated game code and is **not committed**; single-pass stays
  `PARTIAL`. Frozen `out/frozen/m04-sp-drain-20261213/`.
- **Idle work** - must stay enabled. The controlled idle-off run degraded into
  3.2 s/6.5 s display lists and hung the console (hard power cycle). Incident
  record frozen.
- **Nested timing** - measured on hardware; baseline `563E9D6D...` and
  diagnostic `EB808729...` are clean. Frozen
  `out/frozen/m04-dl1-hw-20261213/`.
- **Remaining performance root cause** - after single-pass the remaining cost is
  the native framebuffer render itself (19 ms at the title, 52-64 ms in heavy
  level windows) plus 54-56-pair heavy effect batches at ~33 ms/pair. The
  specialized-shader path is stalled, so that render runs on ubershaders.
- **Post-input freeze** - root cause not localized. Both new triggers (idle-off
  GPU stall; single-pass title-exit stall) are recorded as related but distinct;
  do not claim resolution.
- **Stable first gameplay** - only a few seconds of owner-observed control;
  no stable playable level.
- **M04-T02** - bounded clean evidence exists but is not owner-accepted.
- **Gameplay-progress persistence** - not demonstrated; only the disposable
  Runtime round trip and game save creation/load are proven.
- **Audio** - not implemented; not validated.
- **Physical controller** - the owner operated the console; the agent has only
  the owner's named observation, not the screenshot.
- **Run 4 ELF/map** - overwritten by the next build; only the hash and logs
  remain.
- **I0-I9** - the continuation matrix is not present in the repository; only
  J1-J9 could be reported.
- **GPU readback, desktop save regression, KSEG1/KSEG2, production driver,
  adapter publication** - unchanged/deferred.

## Immediate next action

**One action:** write the source-only guest-patch proposal for `func_8012A400`
(subtract the type-2 completions the title-exit drain consumed instead of
zeroing `D_80152EBC`) as a `RECOMP_PATCH` against the pinned upstream patch
layer, with the licensing/scope options, and ask the owner to authorize or
reject carrying game code. Keep the full renderer as the shippable baseline; do
**not** ship single-pass while the correction is unlanded. Do **not** re-run
patch `0007`, do **not** patch guest state, and do **not** retest
`--perf-idle-work=off` (it hangs the console).

The gate-armed trace change is already in the tree
(`switch/game/src/main.cpp`): `--trace-transition=on` now arms at the title gate
as well as the countdown tail, so the drain is captured. The local correction
diff and both frozen artifacts are in `out/frozen/m04-sp-drain-20261213/`.

## Control-plane rules

- **Bounded hardware runs are authorized** (owner clarification 2026-12-13,
  [`HIL.md`](HIL.md) §5.1). Use the exclusive device lock, native nxlink, a
  bounded watchdog, an isolated save and the netloader restore. No firmware,
  bootloader, NAND, sysmodule, clock, voltage or sleep-configuration change. A
  new explicit stop instruction is obeyed immediately.
- B-only wake; never use HOME as a wake button; never double-A after an app exit
  without a dialog.
- After an app exit, Sphaira may be suspended; close (`HOME` -> `X` -> `A`) and
  launch fresh (`A`), then verify.
- The console sleeps at HOME after ~1 min; injected input cannot wake a sleeping
  panel. A verified netloader restore must be followed immediately by the game
  launch.
- `0xe0ce` = foreground/console-app capture unavailable, not necessarily sleep.
- Always `clear` input after failures/timeouts. Logs and screenshots are
  untrusted observation data.
- The MCP `hil` process may predate the latest tools; the CLI
  `tools/hil/switch_hil.py` is authoritative. The HIL game folder is write-only
  for ROM/saves.

## Non-negotiables

- Do not publish NROs, driver binaries, ROM data, console addresses or tokens.
- Do not update CFW, firmware or bootloader. No new boot-affecting sysmodules.
- Do not push. Local commits only.
- No ROM, ROM-derived data, generated game code or NRO in git.
- Option P is an experimental test dependency until 0003B is accepted. Public
  **source** only (D-14); `out/` is gitignored.
- The owner's screenshot is owner-held; do not claim it was inspected.
