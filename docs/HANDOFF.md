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

**Do not run more console tests now.** The owner explicitly stopped testing.
The frozen `m04-title-play-20261212-1` log and the owner's screenshot are the
next inputs. Do not claim the owner's screenshot was inspected; it is
owner-held. Do not claim gameplay-progress persistence, stable gameplay, audio
or original-speed performance.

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

## What changed this session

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

- **Post-input freeze** - root cause not localized; no more console testing.
- **Stable first gameplay** - only a few seconds of owner-observed control;
  no stable playable level.
- **Performance** - ~9 guest polls/s vs the original rate; the transition is
  very slow. No optimisation attempted.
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

**One action:** inspect the owner's screenshot and replay the same isolated
save/title/menu/level sequence on the pinned desktop `SSSVRecompiled.exe`
(`build-m02`) under a debugger to localize the freeze, host-only. If it freezes,
capture the guest thread stacks. Do not resume console testing without owner
approval. Do not patch game state or force progression.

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
