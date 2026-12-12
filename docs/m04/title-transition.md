# M04-T01 continuation - title transition, first menu action and first player control

- **State:** `PARTIAL` (2026-12-12). Genuine title exit, game-overlay load,
  first menu action and a few seconds of owner-observed player control are
  proven. The owner-supervised session then froze. **M04 stays `ACTIVE`; T01
  stays `PARTIAL`; T02 is not accepted.**
- **Scope:** localize the title-to-menu blocker, correct the diagnostic oracle,
  and reach a genuine menu/level under owner control. No game state was
  patched, no transition was forced, and no renderer/input architecture was
  changed.
- **Non-goals:** full playthrough, performance optimisation, audio, hotplug,
  production driver readiness, publication.

---

## 1. Corrected title-state semantics

The previous oracle was wrong in three ways:

1. `gIntroSceneState` is **u8**, not s16. The old reads `256`/`512` were the
   byte values `1`/`2` (`0x0100`/`0x0200` with a zero next byte), not scene
   256/512.
2. `gOverlayState == 4` is a transient handoff. thread7 writes it; thread6
   consumes it at the next loop top and rewrites it to `2`
   (`src.us/core/thread6.c:279-281`, the `case 4` in the overlay-state switch,
   not the message-type switch at 368-372). A periodic external sampler can
   miss it; its absence is not proof that no overlay transition happened.
3. The overlay request is `D_80152E90` (`gCurrentOverlay`), and the title-exit
   sequence is `intro 3 -> 10 -> gIntroTransitionPending -> D_80152E90=0`.

Verified symbols (US 1.0 datasyms plus matching decomp `mkst/sssv e02cd903`):

| Symbol | Guest address | Width | Owner |
|---|---|---|---|
| `gIntroSceneState` | `0x80299DFC` | u8 | overlay1 data |
| `D_80299E08_63D4A8` scene frame | `0x80299E08` | u16 | overlay1 data |
| `D_80299E1C_63D4BC` title timer | `0x80299E1C` | u16 | overlay1 data |
| `D_80299E04_63D4A4` re-entry guard | `0x80299E04` | u8 | overlay1 data |
| `D_80299FF8_63D698` logo skip | `0x80299FF8` | s8 | overlay1 data |
| `gIntroTransitionPending` | `0x80299E24` | s8 | overlay1 data |
| `D_8029A00C_63D6AC` countdown | `0x8029A00C` | u8 | overlay1 data |
| `D_8029A020_63D6C0` boot spin | `0x8029A020` | u8 | overlay1 data |
| `gOverlayState` | `0x80204284` | s16 | main |
| `gAttractModeState` | `0x80204288` | s8 | main |
| `D_80152E90` / `gCurrentOverlay` | `0x80152E90` | s8 | main |
| `D_80152E9C` transition timer | `0x80152E9C` | s16 | main |
| `D_80152EBC` pending frames | `0x80152EBC` | u16 | main |
| `gEepromGlobal` | `0x8023F2A0` | 0x40 | main |
| `gInitialisationState` | `0x803C0422` | u8 | overlay2 BSS |
| `gOverlayMenuState` | `0x803F6680` | 0x37 | overlay2 BSS |
| `D_803C0426` / `D_803C042A` | `0x803C0426` / `0x803C042A` | s16 | overlay2 BSS |
| `gInputMode` | `0x803E1BC0` | s16 | overlay2 BSS |
| `gGameState` | `0x803F2D30` | 0x20 | overlay2 BSS |
| `gUiFlowState` | `0x803F2D10` | 4 | overlay2 BSS |

Overlay ranges: overlay1 data `0x80299730..0x80302D20`, overlay1 BSS
`0x80302E60..0x803B05A0`; overlay2 data `0x803A04E0..0x803BACD0`, overlay2 BSS
`0x803C0420..0x803FDEC0`. Reading an overlay-owned variable while the other
overlay owns that memory is meaningless; the diagnostic gates every read on
`D_80152E90` and the running state.

## 2. Source-level title path

`src.us/overlay1_6384F0.c`, `render_title_screen_frame()`:

- case 3 (title screen) at line 1245; `PRESS START` drawn at 1294-1297;
- the genuine exit gate at 1514-1517:
  `START_BUTTON && gIntroSceneState == 3 && D_8029A00C == 0 && D_8029A020 == 0`;
- on the gate: `play_sound_effect` (1518), `start_sequence_volume_fade` (1519),
  **`func_8012A400()` (1520)**, `func_80298F1C_63C5BC` (1521),
  `gIntroSceneState = 10`, `D_8029A00C = 32` (1522-1525);
- case 10 (1416-1425) counts `D_8029A00C` down to zero then sets
  `gIntroTransitionPending = 1`;
- `render_intro_overlay_frame_63BF88()` (1561-1589) sets `D_80152E90 = 0` and
  `gOverlayState = 4` when pending.

`src.us/core/thread6.c`:

- `thread6_loop()` 4->2 rewrite (368-372);
- thread6/thread7 handshake: request on `D_80291060`, response on
  `D_80291078` (330-331, 385-408);
- `func_8012A400()` (411-422) performs up to four **blocking** `osRecvMesg`
  calls on `D_8028D060` and then clears `D_80152EBC`. It is also called from
  overlay2 (`6A6500.c:49`, `84`, `398`; `7A0DA0.c:280`; `72C680.c:980`), so the
  menu/pause/save path can use the same blocking receive.

`src.us/overlay2_6A6500.c` (the game/menu overlay, overlay id 0):

- returns to overlay1 with `gOverlayState = 3; D_80152E90 = 1` at 329-330,
  341-342, 359-360;
- pause-menu Start path at 70-77; attract exit at 100-104; menu code at 106-113;
  `D_803C0426` transition counters at 314-331.

## 3. Effective upstream integration

The pinned SSSV_Recomp `a4dbfe4` patches
`render_intro_overlay_frame_63BF88` (`patches/graphics_patches.c:725-760`).
The patch calls the unpatched `render_title_screen_frame(gFrameContextPtr)` and
the unpatched `func_8012A400()` through it; it only adds the widescreen/border
work and sets `gCurrentOverlay=0`/`gOverlayState=4` when pending. The desktop
project does **not** patch `func_8012A400`, `thread6`, `osCreateScheduler`,
`osScAddClient`, `osRecvMesg`, or the SI/SP/DP event path.

The local Switch ELF contains `render_intro_overlay_frame_63BF88`,
`render_title_screen_frame`, `func_8012A400`, `func_8012A588`,
`osCreateScheduler`, `osScAddClient` and `thread6_loop`; the runtime patch table
registers the same patch set. No missing original title/overlay/scheduler
mechanism was found. The old blocker was the wrong oracle plus the run window,
not a missing desktop patch.

## 4. Decisive hardware evidence

Frozen evidence: `out/frozen/m04-t01-title-20261212/`.

### 4.1 Bounded title/menu run `m04-title-gate-20261212-4`

Artifact `m04-title-diag-1`, NRO
`4AE6948DE4CBCA46B062353F39906A3E0EE074CDD2771CF4E3791321D67A1672`.
480 s, isolated completed-intro save, `--task-grace=0`.

| Event | Log evidence |
|---|---|
| Attract overlay loaded | `TITLE_OVERLAY t_ms=37774 cur=0 ov=2` |
| Return to intro overlay | `TITLE_OVERLAY t_ms=99391 cur=1 ov=5` |
| Title scenes | `INTRO_SCENE 0->5` at 99484 ms; `5->3` at 104724 ms |
| Genuine title gate | `TITLE_GATE_OPEN t_ms=104724 intro=3 count=0 spin=0 conn=1` |
| Start accepted | `pad=1000`, `intro 3->10`, `count=32` at 105148 ms |
| Overlay0 first observed | `TITLE_OVERLAY t_ms=107541 cur=0 ov=2`; `load_overlay(0)` completion is not logged. The robust execution proof is `level=1` at 257823 ms |
| Owner input | A at 233414 ms, B at 238139 ms, A at 256839/257624 ms |
| First level | `level 0->1` at 257823 ms; `imode=0` (`INPUT_MODE_USER`) |
| Run 4 control | Start/B/A/B at 358641/360374/361755/362456 ms with `m2d=0`, level 1; the run survived to the 480 s bound |
| Exit | `RESULT: PASS ... forced=0 grace=0 how=clean`; `APP_EXIT=clean` |

The owner reports this state was still a slow transition, not yet playable.

### 4.2 Owner-supervised run `m04-title-play-20261212-1`

Artifact `m04-nowatchdog-1`, NRO
`F0D463FDE9FC98F99C902AE548F7AC814DF667FF01933D1018BB401EBCFD1073`,
`--seconds=0`, isolated save. The owner operated the console.

| Event | Log evidence |
|---|---|
| Title gates | gate opens at 102475, 568975 and 1037591 ms. The first two title scenes time out naturally (`3->1` at 300758; `3->10` at 760491). The third gate is the owner-driven one |
| Owner title input | A at 1065723 ms was incidental; Start at 1066866 ms (`pad=1000`) triggered `intro 3->10`, `count=32`. The physical attribution is **owner-reported**; style `0x3` includes `NpadFullKey`, so the log cannot distinguish physical from virtual |
| Overlay0 first observed | `TITLE_OVERLAY t_ms=1069241 cur=0 ov=2`; first `TITLE_DIAG` sample `t_ms=1071307`. Load completion is not logged |
| First level | A at 1072507 ms; first `level=1` at 1072708 ms; `m2d=0` at 1073075 ms. The 1517473 ms sample is a later B press with level already 1. Owner-reported selection of the first save; the log proves `level 0->1` and `INPUT_MODE_USER` |
| Player control | Owner: controlled the main character for a few seconds. Level 1 remained active for ~645 s before the freeze; the owner reports the control and the frozen screen |
| Freeze | last guest poll `t_ms=1717549 polls=14079 level=1 imode=0 m2d=1 pad=8000`; no further guest polls. The freeze follows a later menu/pause-state A (`m2d=1`), not the first level A press |
| Host alive | `[diag] host t_ms=1961438 polls=14079 vi=117610 gfx=121624`; VI/gfx continue |
| Shutdown | none; no `RESULT`/`APP_EXIT`; the host nxlink capture was terminated after testing stopped |

The last display list's `cached=` pair is `0014E300/0015C750`; the task
`ucode/ucode_data` remains `0014F1D0/0015D710`. `cached` is a pointer pair, not
a changed RSP ucode. No RSP/audio change is inferred. The owner took a
screenshot of the frozen screen; it is owner-held and was not inspected by the
agent.

## 5. Freeze localization

Confirmed: guest input polling stops (`polls=14079`) while the host VI and
`update_gfx` heartbeats continue (`vi` and `gfx` increase). This is a **guest
thread stall**, not a host renderer/VI stop. The last state is level 1,
`INPUT_MODE_USER`, `m2d=1`, last guest pad A.

Hypotheses (not proven, no console testing authorized):

- thread6 blocked on `D_80291078` while thread7 blocks in a save/pause/menu/
  overlay function reached by the later A press (`m2d` 0 -> 1);
- a scheduler-message wait (`func_8012A400` or the client queues) with no
  matching message;
- a save write or overlay load inside the pause/menu transition.

The old `func_8012A400` candidate remains a candidate, not a cause. The evidence
does not permit a root-cause claim.

## 6. Continuation predicates

| Predicate | Status | Evidence |
|---|---|---|
| J1 - verified transition semantics | **PASS** | matching decomp + datasyms; corrected widths/ownership; title gate lines 1514-1517 |
| J2 - earliest blocker localization | **PARTIAL** | old s16 oracle and the run window were localized; the 15 s grace harness failure is separated from game behavior; the title gate is at 104.7 s. But run 4 also changed the save input (isolated desktop save `unk8=0` vs the old production save `unk8=1`), so the previous blocker is not fully single-variable |
| J3 - reference-based correction | **PASS (patch-set / diagnostic)** | desktop patch set compared; the same `render_intro_overlay_frame_63BF88` patch is selected; no missing original title/overlay/scheduler mechanism. The corrections are diagnostic/runner only; this is not a freeze fix |
| J4 - genuine title exit | **PASS** | run 4 injected Start at the gate; run 5's owner-reported Start at 1066866 ms triggers `3->10`, count 32, then overlay0. The preceding A is incidental; the physical attribution is owner-reported |
| J5 - genuine overlay transition | **PASS** | `cur 1->0` first observed at 107541 / 1069241 ms; overlay0 content and `level=1` execute; no forced entrypoint. The first samples are not load-completion timestamps |
| J6 - interactive menu | **PASS** | owner-reported selection of the first save; the log proves `level 0->1` and `imode=0` (`INPUT_MODE_USER`); run 5 also returns to the title via overlay2 (`cur=1 ov=5` at 1032175 ms) |
| J7 - first interactive gameplay | **PARTIAL** | level initialized and the owner controlled the character for a few seconds; the session then froze after a later A with `m2d=1` (menu/pause state); no stable playable run |
| J8 - regression/lifecycle | **PARTIAL** | bounded run 4 clean PASS/forced=0/grace=0/0 Vulkan errors; run 5 froze with no `APP_EXIT`, no result.json and no HIL verdict. Run 4's post-run netloader restore reported `ready=false` (`no-netloader`) |
| J9 - evidence/reviews | **PARTIAL** | four specialist reviews completed (`architect`, `cpp-reviewer`, `code-reviewer`, `security-reviewer`); findings recorded in the final report; evidence frozen; commits local; run 4 ELF/map binary gap; no on-card hash for run 5; owner screenshot owner-held; I0-I9 matrix absent; docs corrections applied |

**I0-I9:** the matrix named in the continuation brief is not present anywhere in
the repository or frozen evidence. It could not be updated without inventing
definitions. This is a documentation gap for the next session.

**Official M04:** `ACTIVE`. T01 `PARTIAL`; T02 evidence is strong (bounded clean
run) but not owner-accepted; M04 is not `DONE`.

## 7. Next exact action

**Host-only:** inspect the owner's screenshot to classify the frozen scene, then
replay the same isolated save and title/menu/level sequence on the pinned
desktop `SSSVRecompiled.exe` (`build-m02`) under a debugger. If it freezes,
capture the guest thread stacks; if not, the defect is Switch-specific timing,
audio or renderer behavior. Do not resume console testing without owner
approval. Do not patch game state or force progression.

## 8. Evidence identity

| Item | Value |
|---|---|
| Source HEAD at freeze | `04b3119` (the tested `main.cpp` is `f6c6a30`; host-tool fixes and docs follow after testing; nothing pushed) |
| Run 4 artifact | NRO `4AE6948D...`; ELF/map **not preserved**; post-run netloader restore `ready=false` |
| Run 5 artifact | NRO `F0D463FD...`; ELF `7523A7BB...`; map `F483C518...`; no on-card post-run hash and no `APP_EXIT` |
| Frozen directory | `out/frozen/m04-t01-title-20261212/` |
| Frozen hashes | see `SHA256SUMS.txt` |
| Owner screenshot | owner-held; not inspected |
