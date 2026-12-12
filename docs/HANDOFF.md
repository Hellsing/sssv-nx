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

The owner has made **performance recovery** the immediate M04 priority. A
four-run hardware A/B on artifact `A7F2568D...` is complete: the reference
stale-screen-update skip is **refuted** (title 9.863/s off vs 9.860/s on;
level ~6/s both), while the CPU-side `send_dl` cost dominates (~87 ms title,
~150 ms level). Original speed is **not** restored.

## M04 performance recovery (2026-12-12, host-side only)

| Item | Value |
|---|---|
| Source checkpoint | `9bdb701` (instrumentation `599de86`, format fix `8596fc1`) |
| Artifact | NRO `A7F2568D4E210FDC9B3E6BEE44B92783D1A881F90DFE10555694F8914354526D` |
| ELF / map | `4BE582BBFD8428D92D4F5A420BE9F90FA350ECD043DDB72460375D03E1C7557A` / `BC09A88DEC0F75FB755E546DE813EEC7B61D0C8D32B8B2B0D113DF03C4B817BC` |
| Runtime | `ca568b6` + patches `0001`-`0005`; patch 0005 SHA-256 `B893F510...` |
| RT64 / driver | `9166076`; Option P `FF65A74B...` |
| Test save | 512 B `2713D2A6...`, staged `out/m04/perf-save/` (gitignored) |
| Frozen evidence | `out/frozen/m04-perf-20261212/` |
| Record | [`m04/performance.md`](m04/performance.md), [`m04/performance-report.md`](m04/performance-report.md) |

Baseline from frozen run 5: title timer 198.3 s vs the source 31.4 s (6.3x
slow); in-level 6.65 updates/s vs 30/s (4.5x slow). The title/menu source
cadence is 60 updates/s (`gFrameStepDivisor=1`), gameplay 30/s (divisor 2).
Host VI and input polls are not FPS.

The artifact is `-O2 -DNDEBUG` throughout; RT64 is original scale (1x), no MSAA,
Original refresh and no interpolation. It adds R33 fail-closed save isolation,
one-second `[perf]` counters, bounded per-display-list logging and Runtime patch
`0005` (reference stale-ScreenUpdateAction skip) **default off**.
`--perf-screen-skip=on` is the same-artifact A/B candidate. It never skips a
display list, VI/AI message or SP/DP completion.

Prepared and executed first hardware experiment: four runs on the exact NRO,
same save, title and gameplay both arms. All `RESULT: PASS`, `failures=0`,
`forced=0`, `grace=0`, `APP_EXIT=clean`, on-card hash match. The A/B measured:
title 9.863/s (skip off) / 9.860/s (on); level ~6/s both; `screen_ms≈0.2 ms`,
`pend≈4/10`, `wl_wait=0`. The skip is refuted and stays off. The dominant path
is CPU-side `send_dl` (~87 ms title, ~150 ms level). Full table:
`out/frozen/m04-perf-20261212/hardware-results.md`.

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
action and a few seconds of player control are real; the remaining blocker is
the **post-input guest freeze**, not the title/menu gate.

**Do not run more console tests now.** The four-run A/B authorization was
consumed and is complete. A further short `dlCpuProfiler` run needs a new
explicit authorization. The A/B **refuted** the opt-in screen-update skip
(title 9.863/s off vs 9.860/s on; level ~6/s both); keep it off and do not
claim it fixed anything. The frozen `m04-title-play-20261212-1` log and the
owner's screenshot remain the freeze inputs. Do not claim the owner's
screenshot was inspected; it is owner-held. Do not claim gameplay-progress
persistence, stable gameplay, audio or original-speed performance.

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
   path is CPU-side `send_dl` (~87 ms title, ~150 ms level). Hardware evidence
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

- **Performance is not restored** - the A/B is complete and the skip is
  refuted. Title 9.86/s vs 60/s (~6.1x slow); steady level ~6/s vs 30/s
  (~5x slow). The dominant path is CPU-side `send_dl` (~87 ms title, ~150 ms
  level), not the action queue, present wait or logging. Do not claim a fix.
- **Post-input freeze** - root cause not localized; no more console testing.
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

**One action:** split the dominant `send_dl` wall time with RT64's existing
`State::dlCpuProfiler` average in the `[perf]` line, then run one short (120 s)
level window on the same artifact/save to confirm whether display-list
parse/finalize is the whole cost. If parse dominates, test one bounded
interpreter-only optimization as a single variable; if not, measure
fullSync/texture/framebuffer finalization. Keep `--perf-screen-skip` off. The
new short run needs a fresh hardware authorization; the four-run A/B
authorization was consumed.

## Control-plane rules

- **Owner stopped console testing.** Do not use the HIL, nxlink, or the console
  unless the owner explicitly reauthorizes it.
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
