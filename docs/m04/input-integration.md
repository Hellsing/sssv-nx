# M04-T01 - native controller input integration

- **State:** implementation complete; hardware detection, digital and analog
  delivery **PASS** on artifact `EC066951...`; title/menu/level progression was
  **reached 2026-12-12** (see §9 and `title-transition.md`); the post-input
  guest freeze is open.
- **Scope:** replace the `Device::None` stub and the Plus-only `UpdateGfx`
  exit with a minimal libnx `PadState` adapter behind the pinned Runtime's
  existing `osCont*` controller services.
- **Non-goals:** SDL2/libultraship, a generic controller framework, a second SI
  subsystem, rumble fidelity, multiplayer, remapping UI, motion controls.

---

## 1. Exact starting blocker

At M03 HEAD `79285e1`:

- `switch/game/src/main.cpp` registered only
  `input_callbacks.get_connected_device_info = GetConnectedDeviceInfo`.
- `GetConnectedDeviceInfo` returned `{Device::None, Pak::None}` for every port.
- `poll_input`, `get_input` and `set_rumble` were null.
- `UpdateGfx` owned a separate `PadState` on the main thread and used the Plus
  button to request application quit.

The Runtime therefore reported pattern `0` at `osContInit`. SSSV's
`init_controllers()` (defined in `src.us/core/thread9.c`, called from the
guest thread-6 boot at `thread6.c:222`) counted zero controllers,
set `gControllerConnected = 0` (`src.us/core/thread6.c:222-234`), drew
"CONTROLLER NOT CONNECTED" every frame (`thread6.c:333,469-481`) and never
called `osContStartReadData` again because the call is gated on
`gControllerConnected != 0` (`thread6.c:315`). `PRESS START` is also gated on
the same flag (`src.us/overlay1_6384F0.c:1294-1297`). This is a one-shot cache;
the exact first `osContInit` must see player one.

---

## 2. Pinned Runtime contract (verified source)

| Item | Evidence |
|---|---|
| Callback signatures | `ultramodern/include/ultramodern/input.hpp:27-56` |
| `osContInit` -> `get_connected_device_info` | `ultramodern/src/input.cpp:58-94` |
| `osContStartReadData` -> `poll_input` | `input.cpp:107-116` |
| `osContGetReadData` -> `get_input` + `convert_to_n64_range` | `input.cpp:131-173` |
| Guest byte-order write | `librecomp/src/cont.cpp:45-60` |
| SI completion | `ultramodern/src/events.cpp:573-575`, `mesgqueue.cpp:75-143` |
| `OSContStatus` reversed layout | `ultramodern/include/ultramodern/ultra64.h:241-246` |

`osContGetReadData_recomp` writes the button with `MEM_H(6*controller+0)`, the
stick bytes with `MEM_B(+2/+3)` and `err_no` with `MEM_B(+4)`, only when the
Runtime returned `err_no == 0`. The game reads the same fields (`thread6.c:320-326`).

`Device::Controller` sets pattern bit 0 and `err_no=0`; `Pak::None` only clears
the `CONT_CARD_ON` status bit. SSSV counts pattern + `errno` only
(`thread9.c:67-73`), so `Pak::None` does not block controller acceptance.

---

## 3. Reference-first findings

| Repository | Revision | Path / function | Verified behavior | Adopted / rejected |
|---|---|---|---|---|
| `N64Recomp/N64ModernRuntime` | `ca568b6ad79b9029d14077f0c3ffa757727c5559` + patches `0001`-`0004` | `ultramodern/include/ultramodern/input.hpp`; `ultramodern/src/input.cpp`; `librecomp/src/cont.cpp` | Four callbacks; `osContInit` queries presence; `osContStartReadData` polls; `osContGetReadData` gets buttons/normalized axes and converts to the N64 octagon; guest write is byte-order-correct | **Adopted as the only contract.** No duplicate SI/controller subsystem |
| `1weell/RaceWave46-Switch` | `d55ef4b9691529d694fe7357a4e8508e1b4e204e` (`switch-port`) | `src/wr64_input.cpp` (`initialize`, `poll`, `get`, `get_connected_device_info`) | Initialize before `recomp::start`; register all four callbacks; mutex around shared input; `get` rejects unassigned ports; connected info reports virtual ports; documents cached `osContInit` | **Pattern adopted:** init early, register existing callbacks, protect state, guest semantics. **Rejected:** Wave Race multiplayer assignment, aggregation, achievements, menus |
| `paulodiasred/BM64Switch` | `41ae3937a72963cc666fb9661bf82d9d7efe88a6` | `src/game/input.cpp` (`recomp::poll_inputs`, `get_input_digital`, `controller_axis_state`, `get_connected_device_info`) | SDL controller state, normalized axes (`1/32768`), digital threshold `0.5`, unconditional virtual player-one + RumblePak | **Adopted:** threshold and state patterns. **Rejected:** SDL2 dependency, unconditional virtual presence, RumblePak advertisement |
| `switchbrew/libnx` | `v4.12.0` (installed `4.12.0-1`) | `nx/include/switch/runtime/pad.h`; `nx/source/runtime/pad.c`; `services/hid.h` | `padConfigureInput`, `padInitializeDefault` (No1+Handheld), `padUpdate`, `padIsNpadActive`, `padIsHandheld`, `padGetStyleSet`, `padGetButtons`, `padGetStickPos`; stick range `JOYSTICK_MAX 0x7FFF`, x+ right, y+ up | **Adopted as the native mechanism.** No raw HID shared memory, no extra polling thread |
| `Cellenseres/SSSV_Recomp` | `a4dbfe40e205bd804c76db62227e94f6d5858a9b` | `lib/RecompFrontend/recompinput/src/input_mapping.cpp:37-63`; `lib/RecompFrontend/recompinput/src/profiles.cpp:374-414`; `src/main/main.cpp:99-111,1043-1048` | Desktop default: A=SOUTH, B=WEST, L=left shoulder, R/Z=triggers, Start=Start; C buttons = right-stick axes at 0.5 with digital alternates; single-player mode reports Controller+RumblePak; `get_n64_input` always returns true and clamps axes | **Adopted:** N64 masks, normalized axes, C-button threshold, `get_input` always-success behavior for port 0. **Diverged:** Switch A/B label mapping (not SDL positional), `Pak::None` |
| `mkst/sssv` | `e02cd903909083ad03d18253f7c7c4b37f4b7e4d` (`master`, CC0-1.0; reference clone, read-only) | `src.us/core/thread6.c`, `thread9.c`, `src.us/sssv/player_input.c`, `input.c`, `include/structs.h`, `include/variables.us.h` | One `osContInit`; cached `gControllerConnected`; no-controller overlay; `PRESS START` gate; `osContSetCh(1)`; guest reads pad 0; symbol widths/offsets | **Used as the matching-decompilation reference** for the one-shot presence requirement and diagnostic widths. No decomp code is copied |

Licensing: the Runtime is GPL-3.0; libnx is ISC. RaceWave/BM64/SSSV_Recomp
sources were read as behavior references only; no code is copied into this
repository. BM64 has no root licence file at the pinned revision, so it is
reference-only. The new adapter/map/fixture are original project code.

---

## 4. Native architecture

Files:

- `switch/game/src/native_input.h` - adapter interface.
- `switch/game/src/native_input.cpp` - libnx `PadState`, snapshot, logging,
  exit request.
- `switch/game/src/native_input_map.h` - pure button/axis mapping (host-testable).
- `switch/game/src/main.cpp` - registers the three Runtime callbacks, initializes
  before `recomp::start`, consumes the quit request in `UpdateGfx`.
- `switch/game/CMakeLists.txt` - adds `native_input.cpp`.
- `tools/m04/input_map_test.cpp` - host mapping fixture.

Initialization order:

```
main()
  applet / socket / log / ROM validation
  sssvnx::input::Initialize()      <-- padConfigureInput + padInitializeDefault + first padUpdate
  build callbacks
  recomp::start()
    game thread -> SSSV entrypoint -> thread6 -> init_controllers()
      osContInit -> get_connected_device_info(0) -> refresh padUpdate -> Device::Controller / None
    thread6 loop -> osContStartReadData -> poll_input -> padUpdate
                  osContGetReadData -> get_input -> coherent snapshot
  UpdateGfx (main thread) -> ConsumeQuitRequest() only
```

Thread ownership:

- `init_controllers()` is defined in `src.us/core/thread9.c` but is called from
  the guest thread-6 boot (`thread6.c:222`); `osContInit`, `osContStartReadData`
  and `osContGetReadData` therefore all execute on the same guest thread 6.
  They are serialized with each other.
- `update_gfx` runs on the thread that called `recomp::start` (the native main
  thread), concurrently with the game thread.
- Under the pinned call sites, the thread-6 callbacks are the only post-startup
  `padUpdate` callers; the adapter mutex also covers any unexpected caller.
  `UpdateGfx` never touches `PadState` and consumes only an atomic quit request.
- A mutex protects the coherent snapshot. The quit request is `std::atomic_bool`.

Controller selection:

- Guest port 0 = player one, from `padInitializeDefault` (No1 + Handheld).
- Guest ports 1-3 are unassigned (`Device::None`, `get_input` false).
- Presence is the active libnx style set; none is fabricated.
- `Pak::None` is reported. No rumble is advertised.
- `padInitializeDefault` ORs buttons across its selected sources; sticks use the
  first non-zero source. No `padInitializeAny` and no multiplayer assignment.

Disconnect behavior:

- `get_connected_device_info(0)` reports `None` if no source is active at that
  instant. This preserves correct disconnected startup behavior.
- After the game has cached presence, `get_input(0)` returns `true` with a
  neutral sample when no pad is active. This prevents the Runtime wrapper from
  skipping the guest write and leaving stale buttons/sticks. It does not
  advertise presence by itself. At the read layer the Runtime therefore reports
  `err_no=0` with zero buttons/sticks for that frame; presence remains owned by
  `get_connected_device_info`, which still returns `None` at the next query.

Shutdown/exit:

- **Plus is N64 Start** and is delivered unchanged.
- Application exit is **Minus+ZR held for 20 consecutive input polls**. At the
  expected 40-60 game polls/s this is roughly 0.3-0.5 s; the exact rate has not
  been measured on hardware.
  Both bits are unmapped as game controls.
- The request calls `ultramodern::quit()` from `UpdateGfx`; the watchdog remains
  the bounded fallback. A forced/grace exit is never counted as a pass.

---

## 5. Final mapping

| N64 control | Switch input |
|---|---|
| A | A |
| B | B |
| Z | ZL |
| Start | Plus |
| L | L |
| R | R |
| C-Up / C-Down / C-Left / C-Right | Right stick up/down/left/right at `|axis| >= 0.5` |
| D-Pad Up/Down/Left/Right | D-Pad |
| Analog stick | Left stick, normalized `x/32767`, `y/32767` |
| Application exit | Minus+ZR held (not a game control) |

Differences from the desktop default: the desktop maps SDL `SOUTH` to N64 A and
`WEST` to N64 B (positional Xbox layout). On Switch this adapter uses the
physical A/B labels, which matches the N64 face-button geometry. `ZR`, `X`, `Y`,
stick clicks and Minus are deliberately unmapped. No remapping UI in this task.

Analog:

- libnx range is `[-0x7FFF, 0x7FFF]`, x+ right, y+ up.
- Normalize by `/32767.0f` and clamp to `[-1, 1]`.
- Per-axis deadzone `0.08`, rescaled by `(v - sign*deadzone)/(1-deadzone)`
  (upstream RecompFrontend pattern).
- The Runtime's existing `convert_to_n64_range()` performs the only N64
  octagon conversion. No second scaling or inversion.
- C-buttons use the raw normalized right stick at `0.5`; both axes may activate
  on a diagonal. Release is level-based, no synthetic repeat.

---

## 6. Guest-path verification

Source evidence:

- `get_connected_device_info` -> `__osContGetInitData` -> pattern bit + type +
  err_no (`input.cpp:58-94`).
- `osContInit_recomp` copies the pattern through `MEM_B` (`cont.cpp:15-26`);
  the status pointer is the guest pointer translated by `TO_PTR`.
- `osContGetReadData_recomp` writes guest pad fields with `MEM_H`/`MEM_B`
  (6-byte stride) only on `err_no == 0` (`cont.cpp:45-60`).
- SSSV reads `gControllerPads[0]` and copies button/stick fields into
  `gControllerInput` / `gAnimalState` (`thread6.c:320-326`,
  `src.us/sssv/input.c:20-35`, `player_input.c:8-98`).

The adapter logs, per event, the raw HID mask, the N64 mask, raw axes,
normalized axes, and the predicted N64 stick from the Runtime's own
`convert_to_n64_range()`. It does not write guest memory and does not use raw
RDRAM offsets.

A separate narrow diagnostic in `main.cpp` reads the real US 1.0 symbols with
the Runtime's `MEM_*` macros and logs changes only. Addresses come from
`SSSVRecompSyms/sssv.us.datasyms.toml`; widths/fields come from the matching
decompilation `mkst/sssv` `e02cd903` (`include/structs.h`,
`include/variables.us.h`):

| Symbol | Guest address | Width / field | Source |
|---|---|---|---|
| `gControllerConnected` | `0x802912D8` | `s16` | datasyms |
| `gControllerPads[0]` | `0x802910E8` | `u16`/`s8`/`s8`/`u8` (6-byte pad) | datasyms `D_802910E8` + `mkst/sssv` `symbol_addrs.us.txt:703` + `OSContPad` |
| `gUiFlowState.unk0` | `0x803F2D10` | `s8` | `structs.h` `UiFlowState` |
| `gOverlayState` | `0x80204284` | `s16` | `variables.us.h:240` |
| `gAttractModeState` | `0x80204288` | `s8` | `variables.us.h:241` |
| `gInputMode` | `0x803E1BC0` | `s16` | `variables.us.h:487` |
| `gGameState.level` | `0x803F2D38` | `s16` at struct offset 8 | `structs.h:113-121` |
| `gGameState.unk4` | `0x803F2D34` | `s16` at struct offset 4 | `structs.h:113-121` |
| `gCurrentAnimalIndex` | `0x803D5534` | `s16` | `variables.us.h:447` |

These reads are read-only. They **record raw values**; a correlation with a
logged input is evidence that the game state moved at that time, not proof that
the input alone caused it. They do not patch or force progression.

---

## 7. Host fixture

`tools/m04/input_map_test.cpp`, built with the host clang-cl:

```powershell
cmd /c "call <vcvars64.bat> && clang-cl /nologo /std:c++20 /EHsc /O2 /W4 \
  /Fe:out\m04\input_map_test.exe tools\m04\input_map_test.cpp"
out\m04\input_map_test.exe
```

Result: `M04-INPUT-MAP: PASS checks=46 failures=0`.

Coverage: neutral, every mapped button, unmapped buttons, Minus+Plus Start,
Minus+ZR exit bits unmapped, D-Pad, full left/right/up/down, clamp, center
noise, deadzone inside/outside with a hard-coded expectation, diagonal, release,
C-button threshold and diagonal double activation, repeated/held-level
semantics, the exit-combo threshold/cap/reset, and the style-set presence rule.

This fixture proves mapping only. It is not physical-controller or guest
evidence. Not covered by the fixture: `GetInput`'s neutral-on-disconnect path,
the quit-request thread plumbing, and the read-only guest diagnostics; those are
exercised only by the runtime/hardware runs.

---

## 8. Hardware evidence

### 8.1 Artifact under test

| Item | Value |
|---|---|
| Build ID | `m04-input-1` |
| Source HEAD at build | `e849341f8bb842fe07a2976b285112125dd31374` (production code) |
| Build directory | `out/m04-input-build` (tested NRO restored from the freeze) |
| NRO | 18,985,016 B, SHA-256 `EC06695170430466892EBB167028E3AD3129C225D660CCBD393EC6C13C538E92` |
| ELF | `35B5E816642CFB829C5AED973A5C34DC9EE7576FC216C48297BC18E0E65DBA7A` |
| Map | `288F8291BAA305269D770316BC32687E6A59D92A7E57B10E0C5BA01CD1B208E7` |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |
| Runtime pin | `ca568b6` + patches `0001`-`0004` |
| RT64 / driver | `9166076` / Option P `FF65A74B...` |

### 8.2 Hardware setup and recovery

The first two nxlink attempts failed before any game run: `ensure_netloader`
returned `no_netloader` (`out/hil/runs/m04-detect-20261212-1/result.json`) and a
direct transaction returned `connect_failed`
(`out/hil/runs/m04-detect-20261212-2/result.json`). After an owner-authorized
restart and the existing Sphaira/NXLink recovery path, the receiver answered
and the actual transaction ran. Ten game runs completed. No file-browser launch
or alternate input path was used.

### 8.3 Controller detection and guest acceptance

Every run logged:

```text
[input] native adapter initialized: connected=1 source=handheld+npad1 style=0x00000003 attr=0x00000003 handheld=1 npad1=1
[input] connected_device_info controller=0 -> Controller pak=None (ports 1-3 unassigned)
[input] guest controller: connected=1 pad0 button=0x0000 stick=(0,0) err=0
```

`style=0x3` is `NpadFullKey | NpadHandheld`. The console had a physical handheld
source and the sys-autopilot `hiddbg` virtual FullKey pad on No1; the injected
test input came through the virtual pad. No owner-observed physical button
press is claimed. The game's own `gControllerConnected` read as 1, so the
one-shot `osContInit` accepted the controller.

### 8.4 Digital delivery

Each press was produced by the HIL virtual pad and read back from the guest
`gControllerPads[0]`:

| Input | HID mask | N64 mask | Guest button |
|---|---|---|---|
| A | `0x0000000000000001` | `0x8000` | `0x8000` |
| B | `0x0000000000000002` | `0x4000` | `0x4000` |
| Z (ZL) | `0x0000000000000100` | `0x2000` | `0x2000` |
| Start (Plus) | `0x0000000000000400` | `0x1000` | `0x1000` |
| L | `0x0000000000000040` | `0x0020` | `0x0020` |
| R | `0x0000000000000080` | `0x0010` | `0x0010` |
| D-Pad Up | `0x0000000000002000` | `0x0800` | `0x0800` |
| D-Pad Down | `0x0000000000008000` | `0x0400` | `0x0400` |
| D-Pad Left | `0x0000000000001000` | `0x0200` | `0x0200` |
| D-Pad Right | `0x0000000000004000` | `0x0100` | `0x0100` |
| C-Up | right stick `+y` | `0x0008` | `0x0008` |
| C-Down | right stick `-y` | `0x0004` | `0x0004` |
| C-Left | right stick `-x` | `0x0002` | `0x0002` |
| C-Right | right stick `+x` | `0x0001` | `0x0001` |

Every press also logged the release back to `0x0000`. Plus/Start did not exit
the application.

### 8.5 Analog delivery

| Input | Raw left stick | Normalized | N64 stick | Guest stick |
|---|---|---|---|---|
| Full right | `(26213, 0)` | `(0.7826, 0)` | `(64, 0)` | `(64, 0)` |
| Full left | `(-26213, 0)` | `(-0.7826, 0)` | `(-64, 0)` | `(-64, 0)` |
| Full up | `(0, 26213)` | `(0, 0.7826)` | `(0, 64)` | `(0, 64)` |
| Full down | `(0, -26213)` | `(0, -0.7826)` | `(0, -64)` | `(0, -64)` |
| Diagonal up-right | `(19660, 19660)` | `(0.5652, 0.5652)` | `(55, 55)` | `(55, 55)` |
| Released | `(0, 0)` | `(0, 0)` | `(0, 0)` | `(0, 0)` |

These values come from the Runtime's existing `convert_to_n64_range()`; no
separate conversion was applied. The right-stick C-buttons used the documented
0.5 threshold.

### 8.6 Game-state progression

The read-only guest state moved under genuine input:

```text
initial:    overlay=1 attract=0  level=0  animal=0
after demo: overlay=2 attract=10 level=36 animal=0
after Start/A sequence: overlay=2 attract=10 level=36 animal=9
then:       overlay=1 attract=0  level=36 animal=9
```

Start and A were delivered to the guest pad in every case. The attract demo
loaded level 36 and ran; the game returned to the title/overlay 1. The
game-select overlay (`gOverlayState=4`) was never observed, no confirmed menu
action was recorded, and no original level was entered under player control.

### 8.7 Earliest remaining blocker

After returning to `overlay=1`, repeated Start/A presses reached the guest pad
but did not produce `gOverlayState=4`. In the longest runs, guest input polling
also stopped after a transition (no later `guest controller` samples),
consistent with a loading/transition gate that outlasted the run. The exact
cause is **not localized**. Candidates are the intro-state gate
(`gIntroSceneState` / `gIntroTransitionPending`), the EEPROM/save state, or a
transition longer than the run window. No gameplay state was patched and no
progression was forced.

A follow-up diagnostic artifact `974E7359...` added read-only
`gIntroSceneState`, `gIntroTransitionPending` and `gEepromGlobal.unk8` reads.
One 300 s run (`m04-diag-20261212-1`) was `RESULT: PASS`, clean, 0 Vulkan
errors. It read `eeprom_unk8=1`, `lang=2` (EEPROM initialized), and raw
intro/trans values `0/0 -> -21431/25 -> 256/0 -> 512/0` after Start; the symbol
widths/semantics are **not verified**, so these values are exploratory only.
`gOverlayState=4` was still not reached. Frozen
`out/frozen/m04-t01-20261212-diag/`.

> **Superseded 2026-12-12:** the title/menu/level blocker is closed by §9 and
> `title-transition.md`. The old `gOverlayState=4` oracle and the unverified
> s16 intro reads are withdrawn; `gIntroSceneState` is u8 and scene 3 is the
> title. The remaining blocker is the post-input guest freeze.

### 8.8 Run table

| Run | Seconds | Input plan | Result |
|---|---|---|---|
| `m04-detect-20261212-3` | 60 | neutral attach | PASS; detection + guest acceptance |
| `m04-start-20261212-2` | 60 | Start @30 s | PASS; Start in guest pad; state 1->2 |
| `m04-menu-20261212-1` | 100 | Start @45/55, A @60/65 | PASS; state 2->1; no menu |
| `m04-menu-20261212-2` | 110 | Start @60/70, A @75/80, Start @85 | PASS; state 2->1; no menu |
| `m04-menu-20261212-3` | 150 | Start @100/115, A @120/125, Start @135 | PASS; later inputs not guest-sampled |
| `m04-analog-20261212-1` | 70 | right/up/C-Up/C-Right | PASS; guest stick/buttons exact |
| `m04-analog-20261212-2` | 60 | left/down/diagonal | PASS; guest stick exact |
| `m04-buttons-20261212-1` | 65 | B/Z/L/R/D-Pad/C-Down/C-Left | PASS; guest masks exact |
| `m04-level-20261212-1` | 240 | Start @60/80, A @90/100 | PASS; no menu/level beyond attract/title |
| `m04-startrep-20261212-1` | 240 | Start @60/100/140/180, A @200 | PASS; inputs delivered; no `overlay=4` |
| `m04-diag-20261212-1` | 300 | Start @120/180/240, A @200 | PASS on `974E7359...`; EEPROM initialized; intro raw changes; no menu |

All ten `EC066951...` runs: `RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`,
`APP_EXIT=clean`, zero Vulkan/device-loss matches, save primary 512 B with no
new write. The `974E7359...` diagnostic run has the same clean result. Full logs
and screenshots: `out/frozen/m04-t01-20261212-hardware/` and
`out/frozen/m04-t01-20261212-diag/`.

Known limitation: SSSV caches presence once; a pad absent at the first
`osContInit` is not recoverable in-session and hotplug is not claimed.

---

## 9. Continuation - title transition and first gameplay (2026-12-12)

The title-to-menu blocker is **closed as a blocker**. `gIntroSceneState` is u8
at `0x80299DFC`, scene 3 is the title, and `gOverlayState=4` is consumed by
thread6 immediately; the old oracle was wrong. Bounded run
`m04-title-gate-20261212-4` recorded the genuine title gate at 104.7 s, Start
acceptance, `intro 3 -> 10`, overlay0 load at 107.5 s, owner A/B menu input,
`level 0 -> 1`, `INPUT_MODE_USER` and a clean `RESULT: PASS`/`forced=0`/
`grace=0`/`APP_EXIT=clean` exit. Owner-supervised run
`m04-title-play-20261212-1` reached the title gate by the owner's physical
A+Start, loaded overlay0/level 1, and the owner controlled the main character
for a few seconds before the guest froze (polls stop at 14079 while host VI/gfx
continue; no `APP_EXIT`). The freeze root cause is not localized. Full record:
[`title-transition.md`](title-transition.md). Frozen evidence:
`out/frozen/m04-t01-title-20261212/`. The owner stopped console testing; the
next step is host-only freeze analysis.
