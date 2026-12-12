# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`**, **HIL `OPERATIONAL`**.

M03 is formally closed: the native SSSV game renders and presents on the
Switch, the save write succeeds, and the owner accepted the demonstrated
integration scope. M04 is now runtime bring-up. Native controller input is
integrated and hardware-proven: the game accepted port 0, and the full digital
and analog matrix appeared in `gControllerPads[0]`. The game reaches its title
and attract demo (`overlay 1<->2`, `level 0->36`) but has not entered the
game-select menu (`gOverlayState=4`) or a player-controlled level. That
title-to-menu gate is the current blocker.

## Final persistence artifact

| Item | SHA-256 |
|---|---|
| Final NRO `t06-save-1` | `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` |
| Matching ELF | `515178861898176EB14099D6DC822607BB66A15BFC679B4EC55774E149A48DC4` |
| Matching map | `C973FDD3CF7B7D1E33AA59A6B0C1B3A229059BBBE6EBACDF297BE851A60DB3FE` |
| Scratch patch 0004 | `E158A63E58A4349F961000E6C546D1F56E38C27C18DC334F45895DD4E18A7296` |

Four same-artifact hardware runs, all `RESULT: PASS`, `failures=0`,
`forced=0`, `grace=0`, `APP_EXIT=clean`, HIL verdict PASS, on-card NRO hash
match:

- `t06-save-diag-first-20261211-2350` - isolated Runtime persistence,
  first/replacement/backup/short-primary/drain, 23/0;
- `t06-save-diag-verify-20261211-2353` - new process, same folder,
  cross-process load of payload C (`DFB9495AF1FB86C2`), 13/0;
- `t06-save-game-r1-20261211-2355` - real game, 120 s; creates a 512-byte
  production save; `[save] primary_size=512 backup_size=0`;
- `t06-save-game-r2-20261211-2357` - repeat; loads the save, no new write, same
  `RESULT: PASS`.

Frozen evidence: `out/frozen/m03-t06-save-20261212/` (NRO/ELF/map/NACP, patch,
host fixture, four runs, extracts, `SHA256SUMS.txt`). Full record:
[`m03/t06/persistence.md`](m03/t06/persistence.md). T06 A-H history remains
[`m03/t06/final-report.md`](m03/t06/final-report.md) section 21; the new
reconciliation note is section 22.

## M04 input artifact (in progress)

| Item | Value |
|---|---|
| Build ID | `m04-input-1` |
| Build directory | `out/m04-input-build` |
| NRO | `EC06695170430466892EBB167028E3AD3129C225D660CCBD393EC6C13C538E92` (18,985,016 B) |
| ELF / map / NACP | `35B5E816...BA7A` / `288F8291...08E7` / `A06EFB7D...37E6` |
| Host mapping fixture | `tools/m04/input_map_test.cpp`, 46/46 PASS |
| Runtime callbacks | `poll_input`, `get_input`, `get_connected_device_info` |
| Mapping | A/B, ZL->Z, Plus->Start, L/R, D-Pad, left stick, right stick C-buttons (0.5), `Pak::None` |
| App exit | Minus+ZR held 20 game polls; both unmapped as game controls |
| Guest diagnostic | read-only `gControllerConnected` `0x802912D8`, `gControllerPads[0]` `0x802910E8`, and game-state symbols (no writes) |
| Hardware status | **PARTIAL** - detection, digital and analog PASS; title/menu/level blocked. 10 runs all `RESULT: PASS`/`failures=0`/clean, 0 Vulkan errors |
| Frozen host/build evidence | `out/frozen/m04-t01-20261212/` (source `e849341`, `SHA256SUMS.txt`) |
| Frozen hardware evidence | `out/frozen/m04-t01-20261212-hardware/` (10 runs, plans, `SHA256SUMS.txt`) |
| Diagnostic artifact | `974E7359...` (intro/EEPROM detail); one 300 s PASS run, no menu; `out/frozen/m04-t01-20261212-diag/` |
| Known limit | SSSV caches controller presence at its one `osContInit`; hotplug recovery not claimed |

## The one thing to know

**Do not reintroduce the dummy fill, the 3.52 MiB readback buffer, or
`std::filesystem::copy_file` into the save/config finalize path.** The empty
dummy is the reference-port correction; the readback buffer exhausts memory and
hangs teardown; `copy_file` is unusable on this libnx/libstdc++ combination.
The game's genuine VI (framebuffers `0x400`/`0x25C00`, 16-bit) presents
successfully.

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira
emits `Connected` immediately after `accept()` and then blocks in `recvall()`;
the installed `recvall()` treats a zero-length read as progress and spins.
Readiness is the bounded native nxlink transaction. UDP discovery is advisory
and one-shot. After an app exit, use `nxlink-run --ensure` (or the existing
`ensure_netloader` helper) to restore Sphaira's NXLink receiver; the plain
`netloader --restore` can fail while a foreground app owns the panel.

**The HIL game folder is write-only for ROM and saves.** Only
`/switch/sssvnx-game/boot.log` and the NRO are readable; `.z64` and `saves/`
are rejected. Do not weaken this.

## Artifact identity (historical + current)

| Item | SHA-256 |
|---|---|
| Current persistence NRO | `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` |
| Current persistence ELF | `515178861898176EB14099D6DC822607BB66A15BFC679B4EC55774E149A48DC4` |
| Panel-observed T06 NRO | `2C2A4CA243AE39722E34DD307C3C1F213C632F71056EC8EC9B2B966042C554F7` |
| Final fixed-source T06 NRO | `F14EEB734942FA5D5B4A0EF831D5CA6A545C30B24E3EF8EB63D4ECA3BAC92650` |
| Final fixed-source T06 ELF | `25978CC0AAB06C235AF5BE5CFBB2A44EDA3547CE6F99E35DF7D07789955B5A92` |
| Panel-observed ELF | `B7963E33D8449D343952F9109A2ABB3B2CC97D4A0CF8499724795900A4802528` |
| Historical T06 diagnostic NRO | `3D613325CF82047A5B8B4AF96E7CE6AC2F8D0873AEC0A6B009787BC2188D7D6F` |
| Frozen no-readback control | `3823021CE2BFD25261A2B15E0DFE2354D6280C984535E99654F3FD2A923E357F` |
| Counters-only run artifact | `FFA1B1B34C48106C8599265893C513BAB585A82A52F633EF490D041AC451E2B4` |
| Full VI trace run artifact | `C300E76C20CC01A97B6A4A6A18580B3D6075360C4103993FDC73CF5D3C4E67E0` |
| T05 frozen frame NRO | `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193` |

Frozen paths:

- `out/frozen/m04-t01-20261212/` - M04 host/build evidence (artifact,
  fixture, build log, failed hardware attempts, `SHA256SUMS.txt`).
- `out/frozen/m04-t01-20261212-hardware/` - M04 ten hardware runs, plans,
  logs, screenshots, `SHA256SUMS.txt`.
- `out/frozen/m04-t01-20261212-diag/` - intro/EEPROM diagnostic artifact and
  one 300 s run, `SHA256SUMS.txt`.
- `out/frozen/m03-t06-save-20261212/` - current persistence artifact, patch,
  four runs, extracts, host fixture, `SHA256SUMS.txt`.
- `out/frozen/m03-t06-20261212/` - T06 rendering/presentation history.
- `out/frozen/m03-t06-20261211/` - historical T06 failure/readback evidence.
- `out/frozen/m03-t05b-t05c-20261211/` - T05 frozen artifacts.

## What changed this session

1. Blind-resumed at `79285e107d63903ee6897fb03d3a01f7273768be`, clean tree.
2. Closed M03-T07 with the owner's explicit acceptance. Recorded the accepted
   scope and exclusions, the absence of a mandatory readback predicate, and the
   unchanged ADR 0003A/0003B/Option P state. Opened M04 with its official
   `MASTER_PLAN` criterion preserved.
3. Reference-first input analysis: pinned Runtime input callbacks and `osCont*`
   path, libnx `pad.h`/`pad.c`, RaceWave46-Switch `src/wr64_input.cpp`,
   BM64Switch `src/game/input.cpp`, and the original SSSV desktop mapping plus
   the matching decomp controller flow.
4. Implemented the minimal native input adapter and host mapping fixture. The
   fixture passes 46/46. The production adapter is initialized before
   `recomp::start`, owns one `PadState`, and the thread-6 callbacks are
   serialized by its mutex.
5. Built `m04-input-1` and ran ten hardware sessions on the same artifact:
   native detection, guest `gControllerConnected=1`, full digital matrix and
   analog cardinal/diagonal/release PASS; all runs clean with 0 Vulkan errors.
   The game still does not enter the game-select menu or a player-controlled
   level. Frozen both host/build and hardware evidence.
6. Built diagnostic artifact `974E7359...` with `gIntroSceneState`,
   `gIntroTransitionPending` and `gEepromGlobal.unk8` reads. One 300 s run:
   EEPROM is initialized (`unk8=1`, lang=2), intro raw values change after
   Start, but no `gOverlayState=4`. The symbol semantics are not yet verified;
   frozen `out/frozen/m04-t01-20261212-diag/`.

## What is not done

- **M04-T01 menu/level** - `gOverlayState=4`, a confirmed menu action, level
  entry and player control are not achieved. Start/A reach the guest pad; the
  title/attract state cycles and guest polling stops after some transitions.
  The exact gate is not localized and no state was patched.
- **Physical-controller observation** - all injected input came through the HIL
  virtual FullKey pad; a named owner observation is required for a physical
  claim. The console also reported an active handheld source.
- **M04-T02** - the 60 s/threads/VI/timers/clean-log evidence is strong
  (including 240 s runs), but M04 is not closed and the owner has not accepted.
- **Hotplug** - SSSV caches its controller bitmap once; no recovery is claimed.
- **Game-progress persistence** - not demonstrated; only the disposable Runtime
  round trip and game save creation/load are proven.
- **GPU readback** - not used; the 3.52 MiB buffer hangs teardown.
- **Desktop save regression** - NOT PERFORMED.
- **KSEG1/KSEG2 alias analysis** - NOT PERFORMED; the 64 MiB layout is unchanged.
- **Build provenance** - inputs are existence-checked, not hash-checked.
- **C4/C3/C6/C8 production items** - deferred; ADR 0003B stays PROPOSED.
- **Adapter publication gate** - `runtime_adapter.{h,cpp}` adapted from
  RecompFrontend (no root licence). Local-only; do not push.
- **Audio, performance, M05/M06** - not started.

## Immediate next action

**One action:** verify the `gIntroSceneState`/`gIntroTransitionPending` symbol
locations and widths against the pinned decompilation and the title scene state
machine, then use the frozen `974E7359...` diagnostic artifact on one bounded
300 s run to localize why `gOverlayState=4` is never reached. Do not patch game
state or force progression.

## Control-plane rules

- B-only wake; never use HOME as a wake button; never double-A after an app exit
  without a dialog.
- After an app exit, Sphaira may be suspended; close (`HOME` -> `X` -> `A`) and
  launch fresh (`A`), then probe. `nxlink-run --ensure` automates the bounded
  path; it still assumes the selected HOME tile is Sphaira.
- The console sleeps at HOME after ~1 min; injected input cannot wake a sleeping
  panel. `reboot-unlock` + `keep-alive` cover the awake window.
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
