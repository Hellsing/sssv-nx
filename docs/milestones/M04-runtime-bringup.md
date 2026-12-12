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
| M04-T01 hardware | **BLOCKED 2026-12-12** - console slept at HOME with no controller; physical wake/controller needed. No game run |

---

## Tasks

| ID | Task | Depends on | Autonomy |
|---|---|---|---|
| T01 | Native controller input through the existing Runtime callbacks | M03 | **ACTIVE** - owner-authorized gameplay-enabling prerequisite |
| T02 | Official 60 s stability + threads/VI/timers evidence + clean `nxlink` log | T01 | agent, hardware |
| T03 | M04 closure record and owner acceptance | T01/T02 | user accepts |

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
- Controller present at the one `osContInit` SSSV performs is reported as
  `Device::Controller`; absent is `Device::None`.
- Digital buttons, D-Pad, and C-buttons reach the real game.
- Left-stick normalized axes use libnx's x+right / y+up range and the Runtime's
  existing N64 conversion, with no double scaling.
- Plus is N64 Start; it no longer exits the application. The documented exit
  shortcut is Minus+ZR held; both are unmapped as game controls.
- `Pak::None` is reported; no unsupported accessory is advertised.
- No new controller polling thread and no SDL2/libultraship dependency.

**Evidence.** Host mapping fixture; hardware logs with controller source,
style, HID/N64 masks and normalized axes; screenshots/owner observation of the
opening transition; guest-path source evidence (`thread6.c` caching,
`librecomp/src/cont.cpp` byte-order write).

**Frozen evidence (host/build, 2026-12-12).** Source commit `e849341f...`;
artifact NRO `EC066951...`; `out/frozen/m04-t01-20261212/` contains the
NRO/ELF/map/NACP, host fixture and output, build log, failed hardware run
records and `SHA256SUMS.txt`. **No game run / hardware PASS is contained in
it.**

**Known limitation.** SSSV caches its controller bitmap once in
`init_controllers()` (`src.us/core/thread6.c`), and only calls
`osContStartReadData` when `gControllerConnected != 0`. A controller connected
after that first query cannot be guaranteed to recover the game session; hotplug
recovery is therefore **not claimed** in T01. The pad must be awake and
connected before the game's title boot. If the game cached "disconnected",
`poll_input` never runs, so the Minus+ZR exit shortcut is also unavailable in
that session; the watchdog/HOME path remains.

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

---

### T03 - Closure

**Scope.** Update `PROGRESS.md`, `HANDOFF.md`, this file, `milestones/index.md`,
risks and evidence references; freeze the exact artifact identity; present the
M04 acceptance record to the owner. No new master plan and no parallel progress
document.

**Acceptance.** Every official predicate has a real path or pasted output; the
owner accepts; `git status --short` is clean after the closing commit.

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
