# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE`**, **T05b evidence complete
(WIP)**. **HIL is OPERATIONAL.** The full evidence report is
`docs/m03/t05b/final-report.md`.

- **Genuine RT64 on hardware:** the pinned RT64 `9166076` Application renders,
  presents and reads back. The final artifact `1F17C801…` passes **3 / 10 / 100
  consecutive frames** (16/37/307 checks, 0 failures) with changing deterministic
  content, ring reuse, expected readbacks and clean teardown.
- **First real textured RT64 draw:** a synthetic 16×16 RGBA16 texture with four
  8×8 colour regions goes through `G_SETTIMG`, `G_SETTILE`, `G_LOADBLOCK`,
  `G_SETTILESIZE`, `G_TEXTURE`, TextureCache/TextureDecodeCS, textured raster and
  VI present. The GPU readback shows red/green/blue/white with correct
  orientation (13/0 checks).
- **Third-present root cause:** NVK advertises `VK_KHR_present_wait` but
  `vkWaitForPresentKHR` did not return for the third present even with the
  100 ms timeout used by `VulkanSwapChain::wait()`. The present thread blocked
  before `vkQueuePresentKHR`. Fixed by reporting `presentWait = false` on the
  Switch capability; no RT64 queue logic, counter forcing, sleep or VI event
  was changed.
- **C6 RGBA8 decode:** the corrected `TextureDecodeCS`
  `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED`
  (`[[vk::image_format("rgba8")]]`) passes **11 formats / 39 checks / 0
  failures**: the seven direct-colour formats plus CI4 palette 0/1 and CI8
  RGBA16/IA16 TLUT. YUV and CI8 palette selection are not tested.
- **ADR 0003A is ACCEPTED route-only** (2026-12-11). **ADR 0003B remains
  PROPOSED.**
- **C7 is PARTIAL, not closed.** Missing: runtime `RendererContext` glue, the
  eight uber pipelines proven through the application, and physical panel
  assertion. The `RenderHookDraw` capture is pre-PRESENT image content.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.
Recovery checkpoint: `8eafb7b`. T05b code/docs commit:
`7147e94`. The documentation tip is the commit containing this line; run
`git log -1` for the exact final HEAD.

## The one thing to know

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira emits
`Connected` immediately after `accept()` and then blocks in `recvall()`; the
installed `recvall()` treats a zero-length read (peer close) as progress and
spins forever. Readiness is the bounded native nxlink transaction. The UDP
discovery (`nxboot` → `bootnx` on 28771) is **advisory and one-shot**.

`tools/hil/switch_hil.py nxlink-run ... --ensure` is the routine bring-up. It is
now bounded, clears input in `finally`, caps HOME at one press, and requires a
non-black capture before X/A. It still **assumes the selected HOME tile is
Sphaira**; it is not tile identification.

## Artifact identity

| Item | SHA-256 |
|---|---|
| final frame NRO | `1F17C8018D1166A5C1E456890E265F8F814C9CF3B9D045946BADDB00055D176E` |
| final C6 perf NRO | `3B66764705FCE0790B45178B0F8AFA454A2ECA5E76D21B240019D2E4521A9CE5` |
| platform patch | `D42ED0A442D6C36F7FBEBE0E76EE7185F0FE791E45A823FA473591B6498463CB` |
| corrected decode SPIR-V | `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED` |
| historical two-frame NRO | `3AEFA93B869EB5C8DE7016B27AA161D6D88FD90CD8DBD5C7943376385B5FA4E9` |

Frozen paths:

- `out/frozen/m03-t05b-20261211-rt64frame/` — historical two-frame NRO/ELF/map,
  traced patch, run `t05b-20261211-1722`.
- `out/frozen/m03-t05b-acceptance-20261211/` — final frame 3/10/100/textured
  runs, final C6 NRO/ELF/map, patch, stage manifest, SHA256SUMS.

The fill-only NRO `CC0E8248…` was overwritten and is **lost**.

## What changed this session

1. Recovered the tree, froze the tested artifact and proved exact repeatability
   (`3AEFA93B…`, 14/0 in `t05b-repeat-20261211-1820`).
2. Root-caused the third-present stall to `vkWaitForPresentKHR` and applied the
   Switch present-wait capability quirk.
3. Added `--frames=N` and a bounded present wait; removed the `#if 0` frame
   limit; fixed the clipped-triangle oracle.
4. Added the RGBA16 textured draw and GPU region oracle.
5. Corrected the C6 fixture to RGBA8 output, added CI4/CI8/TLUT, and passed
   39/0 on hardware.
6. Gated the 21 trace sites behind `SSSVNX_T05B_TRACE` (default off) and
   generated the final platform patch.
7. Hardened `--ensure` and added `input_cleared` to the required run checks.
8. Recorded the ECC reviews (refuted deadlock hypothesis, build/link findings,
   staging/evidence findings, architect C7 verdict), accepted ADR 0003A
   route-only, and updated the notices/milestone docs.

## What is not done

- **C7 completion** — runtime `RendererContext` glue, eight uber pipelines
  proven through the application, physical panel assertion.
- **C4** — production driver choice/provenance/source build/licence consequence.
- **C3** — production pipeline cache, byte-stability, thread-count comparison.
- **C5** — order-A control and a reviewed regression fixture.
- **C6** — YUV, 32-bit non-RGBA, CI8 palette selection (pinned shader limitation).
- **C8** — clocks, full F3DEX/S2D/S2DEX content, failing-artifact retention.
- **Build hardening** — fail closed on a dirty RT64 tree/unexpected files, pin
  DXC/NVK/55 shader blob hashes, add `-ffile-prefix-map`.
- **Readback hardening** — derive the copy extent from the source texture and
  handle noncoherent readback memory explicitly.
- **HIL `--ensure`** — still assumes the selected HOME tile is Sphaira.

## Immediate next action

**One action:** add a present-result counter (log `vkQueuePresentKHR` outcomes
for the final artifact) and enumerate the eight uber pipelines created through
`ShaderLibrary`/`RasterShaderCache` during the textured frame, so C7's present
and pipeline predicates have direct evidence. Do not start T06/M04, do not
accept 0003B, and do not change the driver.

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
  `tools/hil/switch_hil.py` is authoritative.

## Non-negotiables

- Do not publish NROs, driver binaries, ROM data, console addresses or tokens.
- Do not update CFW, firmware or bootloader. No new boot-affecting sysmodules.
- Do not push. Local commits only.
- Option P is an experimental test dependency until 0003B is accepted. Public
  **source** only (D-14); `out/` is gitignored.
