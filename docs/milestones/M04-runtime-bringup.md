# M04 - Runtime bring-up

- **State:** `ACTIVE` - opened 2026-12-12 by owner acceptance of M03.
- **Gate type:** hardware boot + bounded stability + clean `nxlink` log.
- **Owner:** agent for T01-T03; user for physical controller observations and
  final acceptance.
- **Official acceptance (unchanged, from `MASTER_PLAN.md`):**
  > Game boots past `recomp_entrypoint` on hardware; threads/VI/timers stable
  > >=60 s; clean `nxlink` log.
- **Evidence predecessor:** M03 `DONE`; final M03 artifact
  `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B`.

---

## Why this milestone exists

M03 proved the real SSSV entrypoint executes and the game's F3DEX/VI output is
presented on the physical panel. M04 makes that execution a stable, inspectable
runtime: controller input reaches the original game, the app survives the
official 60 s window with its threads/VI/timers intact, and the live `nxlink`
log is clean enough to diagnose the next blocker.

M04 is **runtime bring-up**, not first playable and not a renderer comparison.
A controller that works does not close M04 by itself; the official stability
and log predicates still have to be measured on the accepted artifact.

---

## Starting state - measured 2026-12-12

| Item | Value |
|---|---|
| Starting HEAD | `79285e107d63903ee6897fb03d3a01f7273768be` |
| Branch / tree | `main`, clean |
| M03 | `DONE` (owner acceptance recorded 2026-12-12) |
| Runtime pin | `ca568b6ad79b9029d14077f0c3ffa757727c5559` + patches `0001`-`0004` |
| RT64 pin | `9166076c81de25c45b6f87eda32c83a4e627d0b2` |
| Driver | Option P `nvk-switch-mesa-25.0.7-r1`, `libvulkan.a` `FF65A74B...` |
| Accepted M03 artifact | NRO `7D754719...`, ELF `51517886...`, map `C973FDD3...` |
| Controller state at M03 | `GetConnectedDeviceInfo` returned `None`; the game drew "CONTROLLER NOT CONNECTED" |
| M04-T01 implementation | `switch/game/src/native_input.{h,cpp}` + pure map header; host fixture 46/46 |
| M04-T01 artifact | NRO `EC066951...8E92`, ELF `35B5E816...BA7A`, map `288F8291...08E7` |
| M04-T01 hardware | **PARTIAL 2026-12-12** - native detection, guest acceptance, digital and analog delivery PASS; title/menu/level progression blocked. 10 runs, all `RESULT: PASS`/`failures=0`/clean, 0 Vulkan errors |

---

## Tasks

| ID | Task | Depends on | Autonomy |
|---|---|---|---|
| T01 | Native controller input through the existing Runtime callbacks | M03 | **PARTIAL** - detection, digital and analog PASS; title gate/exit, menu/level and a few seconds of owner-controlled movement reached; post-input freeze remains |
| T02 | Official 60 s stability + threads/VI/timers evidence + clean `nxlink` log | T01 | agent, hardware |
| T03 | M04 closure record and owner acceptance | T01/T02 | user accepts |
| T04 | Performance recovery: restore the source cadence and frame pacing | M03/T01 | **PARTIAL** - single-pass verified and faster; title **19.05 -> 28.55 DL/s**, level **6.57 -> 11.94 DL/s**. The title-exit wrap is root-caused to the guest drain `func_8012A400` zeroing `D_80152EBC` with a frame in flight; patch `0007` is rejected; the local accounting correction prevents the wrap and reaches level 1 but is game code and is not committed. 30/s still ~2x away |

T01 is the Technical Lead's immediate priority because the missing controller
is the first visible blocker to interacting with the game. It is a prerequisite
for useful M04 evidence, not a replacement for the official M04 predicates.

---

### T01 - Native controller integration

**Scope.** A small libnx adapter owns one `PadState`, is initialized before
`recomp::start()`, and supplies the pinned Runtime's existing `poll_input`,
`get_input` and `get_connected_device_info` callbacks. Guest port 0 is player
one; ports 1-3 stay unassigned. The Runtime's own `osCont*` services and
`convert_to_n64_range()` remain the only controller/N64 conversion path.

**Acceptance.**
- **PASS** - Controller present at the one `osContInit` SSSV performs is
  reported as `Device::Controller`; absent is `Device::None`.
- **PASS** - Digital buttons, D-Pad, and C-buttons reach the real game.
- **PASS** - Left-stick normalized axes use libnx's x+right / y+up range and the
  Runtime's existing N64 conversion, with no double scaling.
- **PASS** - Plus is N64 Start; it does not exit the application. The documented
  exit shortcut is Minus+ZR held; both are unmapped as game controls.
- **PASS** - `Pak::None` is reported; no unsupported accessory is advertised.
- **PASS** - No new controller polling thread and no SDL2/libultraship
  dependency.
- **PASS** - Opening-screen/menu progression: the genuine title gate is reached,
  Start is accepted, `intro 3 -> 10` runs, overlay0 loads, and an
  owner-selected first save/level is observed.
- **PARTIAL** - Actual level entry and player control: level 1 initializes under
  `INPUT_MODE_USER` and the owner controlled the main character for a few
  seconds; the session then froze. Stable playable gameplay is **not**
  established.

**Evidence.** Host mapping fixture; hardware logs with controller source,
style, HID/N64 masks and normalized axes; screenshots/owner observation of the
opening transition; guest-path source evidence (`thread6.c` caching,
`librecomp/src/cont.cpp` byte-order write).

**Frozen evidence (host/build, 2026-12-12).** Source commit `e849341f...`;
artifact NRO `EC066951...`; `out/frozen/m04-t01-20261212/` contains the
NRO/ELF/map/NACP, host fixture and output, build log, failed hardware run
records and `SHA256SUMS.txt`.

**Hardware result (2026-12-12).** `out/frozen/m04-t01-20261212-hardware/`
contains ten runs on the same artifact. Detection: `source=handheld+npad1`,
style `0x3`, Runtime port 0 `Controller`, guest `gControllerConnected=1`.
Digital matrix: A/B/Z/Start/L/R/D-Pad/C-Up/C-Down/C-Left/C-Right all appeared in
`gControllerPads[0]` with the expected masks and released to zero. Analog matrix:
left/right/up/down/diagonal/release produced the expected N64 and guest stick
bytes through `convert_to_n64_range()`. Plus remained Start and did not exit.
All runs: `RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`,
`APP_EXIT=clean`, zero Vulkan/device-loss matches, save primary 512 B with no
new write.

**Not achieved (superseded 2026-12-12).** At the time of the ten-run input
campaign, a confirmed game-select menu or an original level under player control
was not observed. The continuation result below reached both; the old
`gOverlayState=4` oracle was wrong. The remaining blocker is the post-input
guest freeze, not the title/menu gate.

**Diagnostic follow-up (2026-12-12).** Artifact `974E7359...` added read-only
`gIntroSceneState`, `gIntroTransitionPending` and `gEepromGlobal.unk8` reads.
One 300 s run: `RESULT: PASS`, clean, 0 Vulkan errors; `eeprom_unk8=1`,
`lang=2` (EEPROM initialized); raw intro/trans values changed after Start
(`0 -> -21431/25 -> 256/0 -> 512/0`) but their symbol widths/semantics are not
verified; `gOverlayState=4` was still not reached. Frozen
`out/frozen/m04-t01-20261212-diag/`. Historical; the continuation result below
verifies the symbol layout and the title transition. Do not patch state.

**Known limitation.** SSSV caches its controller bitmap once in
`init_controllers()` (defined in `src.us/core/thread9.c`, called from the
thread-6 boot at `thread6.c:222`), and only calls
`osContStartReadData` when `gControllerConnected != 0`. A controller connected
after that first query cannot be guaranteed to recover the game session; hotplug
recovery is therefore **not claimed** in T01. The pad must be awake and
connected before the game's title boot. If the game cached "disconnected",
`poll_input` never runs, so the Minus+ZR exit shortcut is also unavailable in
that session; the watchdog/HOME path remains.

**Continuation result (2026-12-12).** The title oracle was corrected:
`gIntroSceneState` is u8 at `0x80299DFC`, scene 3 is the title, and
`gOverlayState=4` is consumed by thread6 at the next loop top
(`thread6.c:279-281`; it is not a menu oracle). Overlay-owned reads are gated on
`D_80152E90` and the running state. Bounded run `m04-title-gate-20261212-4` (NRO `4AE6948D...`, 480 s,
isolated completed-intro save) recorded `TITLE_GATE_OPEN` at 104.7 s, Start
acceptance, `intro 3 -> 10` with countdown 32, overlay0 at 107.5 s, owner A/B
input at 233/256.8 s, `level 0 -> 1`, `INPUT_MODE_USER`, and a clean
`RESULT: PASS`/`failures=0`/`forced=0`/`grace=0`/`APP_EXIT=clean` exit with zero
Vulkan errors. The run's ELF/map were overwritten by the next build; the NRO
hash and logs remain. Owner-supervised run `m04-title-play-20261212-1`
(NRO `F0D463FD...`, `--seconds=0`) reached the title gate at 1037.6 s; the
owner's A at 1065.7 s was incidental; Start at 1066.9 s triggered `3 -> 10`;
overlay0 was first observed at 1069.2 s; the owner's A at 1072.5 s gave the
first `level=1` at 1072.7 s and `m2d=0` at 1073.1 s; the owner controlled the
main character for a few seconds. The level remained active for ~645 s; guest
polls then froze at 1717.5 s (`polls=14079`, `level=1`, `imode=0`, `m2d=1`,
last pad A) while host VI/gfx continued; there is no `APP_EXIT`. The owner took a
screenshot of the frozen screen (owner-held, not inspected by the agent) and
stopped console testing. The freeze root cause is **not localized**;
`func_8012A400` remains a candidate only. Frozen evidence:
`out/frozen/m04-t01-title-20261212/`. Full record:
[`../m04/title-transition.md`](../m04/title-transition.md).

---

### T02 - Official M04 stability and log evidence

**Scope.** Run the actual native game artifact with the accepted renderer,
driver, save baseline and controller path for the official window. Record:

- real entrypoint execution and continued F3DEX/VI work;
- thread/VI/timer liveness over >=60 s;
- complete live `nxlink` log (not a post-hoc SD copy);
- Vulkan error/device-loss status;
- save-operation status;
- controlled shutdown / `APP_EXIT`;
- `forced` / `grace` / `failures` accounting and HIL verdict.

**Acceptance.** The official M04 definition of done is met on the named
artifact, or the earliest blocker is recorded precisely with evidence. A
forced or grace exit is not a pass. A controller-only result is not a pass.

**Evidence collected 2026-12-12.** Ten runs on `EC066951...`, including 60 s,
65 s, 70 s, 100 s, 110 s, 150 s and 240 s sessions: every one
`RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`, `APP_EXIT=clean`, zero
Vulkan/device-loss matches, save primary 512 B with no new write. This is strong
evidence for the official 60 s/threads/VI/timers/clean-log predicate. M04 is not
closed and the owner has not accepted. The title-to-menu blocker is now closed:
bounded run `m04-title-gate-20261212-4` is clean (`RESULT: PASS`, `forced=0`,
`grace=0`, `APP_EXIT=clean`, zero Vulkan errors) after the genuine title exit and
overlay load. The new M04-T01 blocker is the **post-input guest freeze** in
`m04-title-play-20261212-1`, which has no `APP_EXIT` and is not a stability pass.

---

### T03 - Closure

**Scope.** Update `PROGRESS.md`, `HANDOFF.md`, this file, `milestones/index.md`,
risks and evidence references; freeze the exact artifact identity; present the
M04 acceptance record to the owner. No new master plan and no parallel progress
document.

**Acceptance.** Every official predicate has a real path or pasted output; the
owner accepts; `git status --short` is clean after the closing commit.

---

### T04 - Performance recovery (owner-priority integration fix)

**Scope.** The current native game runs at roughly 6.3x (title) and 4.5x
(gameplay) the original wall-clock duration. Restore the source cadence before
another extended gameplay or freeze campaign. This is **not** an M09
optimisation campaign and does not replace the official M04 predicates.

**Reference.** Pinned decompilation `mkst/sssv` `e02cd903`:
`thread6.c` gates an update on `D_80152EBC < 2`, `phi_s1 == 0` and
`D_80204292 >= gFrameStepDivisor`; title/menu use divisor 1 (60/s), gameplay
transitions use divisor 2 (30/s) in `overlay2_7A0DA0.c`. No universal FPS
target.

**Host-side deliverables (2026-12-12).**

- R33 fail-closed `--save-folder` (`save_path.{h,cpp}`, host fixture 20/20).
- Build/config audit: all game/runtime/RT64 units `-O2 -DNDEBUG`; RT64 internal
  scale 1x, MSAA none, original refresh, no interpolation, renderToRAM kept.
- One-second `[perf]` counters (send_dl/update_screen time, task counts, queue
  cursors, pending/max/dropped screen updates, shader count).
- Per-display-list logging bounded; the old run wrote 43,083 lines in 1,961 s.
- Runtime patch `0005` implements the reference stale-ScreenUpdateAction skip,
  **default off**, `--perf-screen-skip=on` for the same-artifact A/B.
- Artifact NRO `6D93E97E...`, ELF `6F26D63B...`, map `87748F17...`; frozen
  `out/frozen/m04-perf-20261212/`.

**Hardware result (2026-12-12, artifact `A7F2568D...`).** Four runs, same save
and artifact: title skip off/on and level/menu skip off/on. All
`RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`, `APP_EXIT=clean`, on-card
hash match. Title game rate 9.863/s (off) vs 9.860/s (on); steady level ~6/s in
both. `screen_ms≈0.2 ms`, `pend≈4` title / `~10` level, `wl_wait=0`,
`pr_wait≤4.6 ms`. **The reference stale-screen-update skip is refuted and
stays off.** The dominant measured interval is `send_dl` wall time (~87 ms
title, ~150 ms level), after which `dp_complete` releases the guest. The
CPU/fence-wait/GPU split was **not** measured; the earlier "CPU-side" wording is
withdrawn. Original speed is **not** achieved: title ~6.1x and level ~5x slower
than the source cadence.
Full table: [`../m04/performance.md`](../m04/performance.md) and
`out/frozen/m04-perf-20261212/hardware-results.md`.

**Phase II hardware result (2026-12-13).**

- Baseline NRO `563E9D6D...` (run `m04-dl1-20261213-2`): steady level
  `send_dl` **188.8 ms**, `framebufferGraphicsWorker->wait()` **180.7 ms**,
  synchronous native framebuffer GPU **64.6 ms**, presentation render GPU
  **63.6 ms**, CPU work inside `send_dl` ~4-5 ms (<3%). The old "CPU-side"
  wording is refuted.
- Controlled render-to-RAM-off diagnostic NRO `EB808729...` (run
  `m04-dl1-r2roff-20261213-1`): ~58 ms / **13-14 DL/s** (3.2x), but **not
  production**; the per-frame colour copy is required and 30/s remains ~2x
  away. The remaining ~55 ms is a synchronous upload wait behind the 53 ms
  presentation render on the single NVK queue.
- Both runs `RESULT: PASS`/`APP_EXIT=clean`/on-card match, netloader restored.
  The console was handheld on battery. Next: docked/charging baseline +
  diagnostic, then the existing `PresentQueue::viewRDRAM` presentation
  diagnostic with visual verification. Frozen `out/frozen/m04-dl1-hw-20261213/`.
- The old `dlCpuProfiler` plan is withdrawn because that profiler is inclusive.

**Phase III root cause and correction (2026-12-13, later).**

The title-exit stall is **not** a renderer defect and **not** a duplicate
graphics-task start. The runtime publishes one SP and one DP per accepted task;
the earlier "4 starts for 3 posts" omitted a pre-window post and treated the two
double-buffered display-list pointers as duplicate generations. A gate-armed
trace (`m04-sp-drain-r11b-20261213-1`, baseline `7659E1FA...`) observed the guest
title-exit drain `func_8012A400` consuming **four retrace messages and zero done
messages**, then executing its unconditional `D_80152EBC = 0` while an fc0
frame was still in flight. The lost increment let the frame gate admit a third
task (reusing the live fc1 OSScTask/display list) and the last legitimate done
wrapped `0 -> 65535` at 79692.

Patch `0007` (move the graphics SP publication after `send_dl`) is **rejected**:
it cannot affect the guest zero store and removes the intended SP/DP overlap
used by the reference. The smallest correction - subtract the type-2 dones the
drain consumed instead of zeroing - was verified in local artifact
`F738106C...` (run `m04-sp-drain-r12-fix-20261213-1`): counter 1 after the same
drain, no wrap, overlay 2 at 80300, level 1 at 90005, `imode=0`, `dl_n` 4-30 to
200 s, `RESULT: PASS`/clean/on-card match. The correction is generated game code
and is **not committed**; the pinned generated code was restored and the
baseline reproduced exactly. Single-pass stays `PARTIAL`; the full renderer
stays the shippable baseline. Record:
[`../m04/transition-trace.md`](../m04/transition-trace.md); frozen
`out/frozen/m04-sp-drain-20261213/`.

**Evidence.** [`../m04/performance.md`](../m04/performance.md),
[`../m04/performance-dl1.md`](../m04/performance-dl1.md),
[`../m04/transition-trace.md`](../m04/transition-trace.md), frozen artifacts and
run logs.

---

## Non-goals

- Full gameplay completion (M06) and full playthrough (M08).
- Renderer correctness comparison against desktop (M05).
- Audio integration, performance optimisation, overclocking, production driver
  readiness, publication, or optional gameplay modifications.
- Claiming hotplug, all controller types, rumble/pak fidelity, or
  game-progress persistence without specific evidence.

---

## Risks specific to M04

| Risk | Mitigation | Evidence needed |
|---|---|---|
| SSSV caches controller presence once | Initialize HID before `recomp::start`; refresh at `get_connected_device_info`; document hotplug limit | Game no longer reports "CONTROLLER NOT CONNECTED" with a source present at boot |
| HIL virtual controller is not a physical controller | Record source/style for every run; distinguish HIL injection from owner observation | Owner physical observation if a physical controller is used |
| `PadState` touched from two threads | Pinned call sites are all guest thread 6; the adapter mutex serializes `padUpdate`/snapshot, and the gfx thread only consumes a quit flag | `cpp-reviewer` review + hardware run |
| Plus/Start conflict | Plus is Start; exit is Minus+ZR held; both exit bits are unmapped as game controls | Start reaches the game; app stays alive |
| 60 s stability not measured | T02 run with live log | `nxlink` log + liveness counters |

---

## Phase III performance result (2026-12-13)

The single-pass renderer candidate was implemented through the existing RT64
mechanisms (patch `0004`: overridable `ENABLE_HIGH_RESOLUTION_RENDERER` with the
upstream default unchanged, one-shot pre-thread-start selection,
`PresentQueue::viewRDRAM`, `renderToRAM` kept) and measured on hardware with a
matching full-renderer baseline.

Verified: the secondary full-scene render is absent from GPU execution
(`wlr_n = 0`, `wls_n > 0`, `wl_gpu = 0`), the native framebuffer render is
retained (`rs_n > 0`, `gpu_n = rs_n`), every present uses the RDRAM path
(`prd_n = prs_n`) and the presented bytes have content (`scr_nz ≈ 1`). Title
throughput rose 19.05 -> 28.55 display lists/s with the native render unchanged;
the level rose 6.57 -> 11.94 DL/s overall with healthy windows at 20-28 DL/s.

**Not accepted:** the guest stalls at the title exit (`intro 3->10`,
`intro=10 count=1`) in 2 of 3 single-pass runs while the host renderer stays
healthy and the application exits cleanly. The blocked call is not yet
localized; guest-side transition markers are the next action.

**Idle work:** the controlled idle-off run degraded into 3.2 s and 6.5 s display
lists, the guest stopped at 205 s and the OS stopped answering HOME; a hard power
cycle was required. RT64 idle work stays enabled.

**Specialized shaders:** 74 unique descriptions submitted, 1 pipeline created,
0.04 % of raster draws specialized. The compilation thread stalls after its first
pipeline; no specialized-shader performance is claimed.

M04 remains `ACTIVE`. Original game speed remains `BLOCKED`. Record:
[`../m04/single-pass.md`](../m04/single-pass.md); frozen evidence:
`out/frozen/m04-sp-20261213/`.

## Title-exit stall: failing edge verified (2026-12-13, later session)

Runtime patch `0006` adds a bounded, in-memory, I/O-free transition trace (message
queues, SI round trip, graphics task boundaries, overlay PI DMA, 60 Hz raw guest
state), armed only by `--trace-transition=on`. Six bounded runs on the trace
artifact family reproduced the stall three times.

The stall is **not a blocked call**. `D_80152EBC` (u16, `thread6.c:33`) wraps to
65535/65534 because the guest scheduler starts one more graphics task than thread
6 posts (four `TASK_ENQ` for three `sc->cmdQ` posts) and posts one extra done
message; the runtime side is balanced (one `SP_GFX` and one `DP_GFX` per dequeued
task). The recompiled gate at `0x80129FB8`/`0x80129FBC` (`lhu` then a signed
`slti 2`) then closes `thread6.c:313`'s frame path permanently: no poll, no
display list, host VI continues, clean watchdog exit.

The mechanism that duplicates the start is **open**; the leading candidate is the
runtime's early SP completion at `TASK_DEQ`. No source fix was landed. Next:
patch `0007` (move the graphics SP completion after `send_dl`) as a separate
diagnostic artifact, predicate `TASK_ENQ == posts` and bounded `D_80152EBC`.
Record: [`../m04/transition-trace.md`](../m04/transition-trace.md); frozen
`out/frozen/m04-sp-trace-20261213/`. Single-pass remains **PARTIAL**; the full
renderer remains the shippable baseline.
