# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE` ? T05 `CLOSED`,
T06 `COMPLETE (official A?H)`**, **M04 `PENDING`**, **HIL `OPERATIONAL`**.

**The native SSSV game now renders and presents on the Switch.** The
reproducible `VK_ERROR_DEVICE_LOST` was the **pre-game dummy workload fill**,
not the game's 16-bit VI. The desktop frontend fills a 320x240 RGBA16 dummy
framebuffer from `send_dummy_workload`; on NVK that creates overlapping 241-row
dummy framebuffers at `0x700000`/`0x725800` before the game owns the VI. The
correction is the reference Switch port's empty implementation
(`RaceWave46-Switch`, branch `switch-port`, revision `d55ef4b`,
`src/rt64_renderer.cpp`, `RT64Context::send_dummy_workload`). The Runtime's
dummy VI still presents the RDRAM snapshot; the game's genuine VI and
framebuffers are unaffected.

Panel-observed artifact `2C2A4CA243AE39722E34DD307C3C1F213C632F71056EC8EC9B2B966042C554F7`
(`out/t06-final-build`) and final fixed-source artifact
`F14EEB734942FA5D5B4A0EF831D5CA6A545C30B24E3EF8EB63D4ECA3BAC92650`
(`out/t06-final2-build`, `SSSVNX_T06_TRACE=OFF`):

- `2C2A4CA2...`: three same-artifact 120 s runs (`t06-final-r1`, `t06-final-r2`,
  `t06-panel-observe-20261212-2212`) with **1250 / 1092 / 1262 real F3DEX
  `send_dl` tasks**, **0 `vkQueueSubmit`/`vkWaitForFences` failures**, and
  **`SHUTDOWN: clean` / `APP_EXIT=clean`** (`forced=0`, `grace=0`);
- `F14EEB73...`: four same-artifact 120 s runs (`t06-final2-r1`,
  `t06-final2-r2`, `t06-final2-panel`, `t06-final2-panel2`) with **1297 / 1254 /
  1295 / 1278 real tasks**, 0 Vulkan errors and the
  same clean markers. This is the source-matched artifact after the
  diagnostic readback lifetime fix and the `--task-grace=0` parser fix;
- counter runs: **569/569** and **1181/1181** acquire/present successes,
  0 device lost (`t06-gamecounts-a`, `t06-gamevi-a`);
- the owner observed native game rendering on the physical panel in
  `t06-panel-observe-20261212-2212` (artifact `2C2A4CA2...`): game output
  starts after ~25 s, a persistent "Controller not connected" overlay is at
  the top, rendering is slow/stuttering, **no artifacts**. The owner confirmed the **same behavior** on the final fixed-source artifact `F14EEB73...` in run `t06-final2-panel2-20261212`. The rendering path is unchanged between the two artifacts (only diagnostic readback teardown, parser and
  trace caps changed). This is an observation, not a GPU readback or a
  pixel-perfect claim.

**The save-file write still fails.** `saves/sssv.n64.us.1.0.bin` fails to
write, so `failures=1` and the app prints `RESULT: FAIL`; persistence is not
claimed. **Readback is not used as evidence:** the 3.52 MiB buffer is diagnostic-only
and defaults **off**; the readback runs hung around teardown and mapped zero
bytes. The final source leaks the buffer rather than destroying it after the
device, so the old use-after-free cannot occur. T06's
rendering/VI/presentation/shutdown evidence is complete without readback.

Full record: [`m03/t06/final-report.md`](m03/t06/final-report.md) ?21.
Frozen: `out/frozen/m03-t06-20261212/` (final artifact, runs, owner
observation) and `out/frozen/m03-t06-20261211/` (historical failure record).

## The one thing to know

**Do not reintroduce the dummy fill or the 3.52 MiB readback buffer into the
production path.** The empty dummy is the reference-port correction; the
readback buffer exhausts memory and hangs teardown. The game's genuine VI
(framebuffers `0x400`/`0x25C00`, 16-bit) presents successfully. The remaining
failure is the save write, not rendering.

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira
emits `Connected` immediately after `accept()` and then blocks in `recvall()`;
the installed `recvall()` treats a zero-length read as progress and spins.
Readiness is the bounded native nxlink transaction. UDP discovery is advisory
and one-shot.

**The HIL game folder is write-only for ROM and saves.** Only
`/switch/sssvnx-game/boot.log` and the NRO are readable; `.z64` and `saves/`
are rejected. Do not weaken this.

## Artifact identity

| Item | SHA-256 |
|---|---|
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

- `out/frozen/m03-t06-20261212/` ? final NRO/ELF/map/nacp, the
  `t06-final-r1/r2` and `t06-panel-observe` runs, counter runs, the failing
  control reproductions, `SOURCE_COMMIT.txt`, `SHA256SUMS.txt`, owner
  observation, and the continuation patch.
- `out/frozen/m03-t06-20261211/` ? historical T06 failure/readback evidence.
- `out/frozen/m03-t05b-t05c-20261211/` ? T05 frozen artifacts.

## What changed this session

1. Reproduced the frozen control's failure 3/3 and rebuilt a trace-off control
   that failed identically.
2. Localized the trigger to the pre-game dummy fill; tested and discarded the
   `updateScreen` `workloadMutex` lock; confirmed the trace/logging variants
   only shift timing/layout.
3. Adopted the reference Switch port's empty `send_dummy_workload`; the game
   then processed 428-1297 real F3DEX tasks per run and presented all VIs.
4. Added the gated T06 submit/present trace diagnostics and the
   `--task-grace` run-bound override; the production build remains trace-off.
5. Obtained seven same-artifact clean shutdown runs (three panel artifact,
   four final artifact) and the owner's physical-panel observation of native
   game rendering on both the panel artifact and the final artifact.
6. Confirmed the readback buffer is unsafe at this memory budget; readback is
   not used as evidence.
7. Ran the mandated ECC specialist reviews (architect, cpp-reviewer,
   code-reviewer, security-reviewer); findings and dispositions are in the
   final report ?21.

## What is not done

- **Save-file writes** ? still fail; next persistence task. Do not claim
  persistence.
- **GPU readback** ? not performed; the 3.52 MiB buffer hangs teardown.
  G-render evidence is the owner panel observation plus successful game VI
  presents, not a GPU readback.
- **KSEG1/KSEG2 alias analysis** ? NOT PERFORMED; the 64 MiB layout is
  unchanged.
- **Build provenance** ? inputs are existence-checked, not hash-checked; the
  artifact hashes are recorded but source-to-binary reproducibility is not yet
  proven.
- **C4/C3/C6/C8 production items** ? deferred; ADR 0003B stays PROPOSED.
- **Adapter publication gate** ? `runtime_adapter.{h,cpp}` is adapted from
  RecompFrontend (no root licence). Local-only; do not push.
- **M04/M05** ? PENDING; no gameplay, performance or visual-equivalence claim.

## Immediate next action

**One action:** investigate the save-write failure in the isolated
`sdmc:/switch/sssvnx-game/saves/` path (open/`copy_file` semantics on Horizon)
and, only if it is a newlib filesystem limitation, add the smallest verified
Switch-specific finalize path. Do not claim persistence until a save writes and
a reload reads back. This is a separate persistence task; T06's rendering and
shutdown evidence is complete.

## Control-plane rules

- B-only wake; never use HOME as a wake button; never double-A after an app exit
  without a dialog.
- After an app exit, Sphaira may be suspended; close (`HOME` → `X` → `A`) and
  launch fresh (`A`), then probe. `--ensure` automates this but still assumes
  the selected tile.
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
