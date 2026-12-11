# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE`**, **T05b `WIP`**. **HIL is
OPERATIONAL.** The recovery checkpoint is `docs/m03/t05b/recovery-20261211.md`.

- **Genuine RT64 on hardware:** the pinned RT64 `9166076` `Application::setup`
  succeeds on the Switch VI surface; F3DEX fill and triangle frames render,
  present and read back correctly. Artifact
  `3AEFA93B869EB5C8DE7016B27AA161D6D88FD90CD8DBD5C7943376385B5FA4E9`,
  `RESULT: PASS checks=14 failures=0` in run `t05b-20261211-1722`.
- **Deterministic rebuild:** re-staging the pinned source and the tracked patch
  reproduces `3AEFA93B…` byte-for-byte. The tested NRO, ELF and map are frozen
  under `out/frozen/m03-t05b-20261211-rt64frame/`.
- **Third present is open:** a third render frame stalls at
  `frame2-shifted: waitForPresentId begin`. Source hypothesis:
  `PresentQueue::threadPresent` sets `framesToPresent` from
  `InterpolatedFrameCounters::count`, which stays `0` under
  `UserConfiguration::RefreshRate::Original` with raytracing disabled; once
  `presentFb->interpolationEnabled` turns true, `notifyPresentId()` is never
  reached. Confirm with instrumentation before changing lifecycle code.
- **Texture decode:** the corrected `TextureDecodeCS` SPIR-V is
  `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED`
  (`[[vk::image_format("rgba8")]]`); the hardware RGBA8 oracle and CI/TLUT
  cases are not yet re-run.
- **Textured RT64 draw:** not implemented yet. The current fixture only does a
  fill and a shaded triangle.
- **C7 is PARTIAL, not closed.** The two-frame run proves image content and a
  successful RT64/VI lifecycle up to the second present; it does not prove
  three-frame progress, physical presentation, texture decode through the
  production cache, or stability.
- **ADR 0003A** is authorized for route-only acceptance but acceptance has not
  been recorded. **ADR 0003B remains PROPOSED.**

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.
Recovery HEAD: `d06ec52e7524f619d7cccd2347300100848d8de8` plus the T05b WIP
checkpoint commit on top.

## The one thing to know

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira emits
`Connected` immediately after `accept()` and then blocks in `recvall()`; the
installed `recvall()` treats a zero-length read (peer close) as progress and
spins forever. Readiness is the bounded native nxlink transaction. The UDP
discovery (`nxboot` → `bootnx` on 28771) is **advisory and one-shot**.

For routine deployment use `tools/hil/switch_hil.py nxlink ... --ensure`; it
brings Sphaira's receiver up from any capturable state using observed
screenshots and the bounded UDP answer, then the nxlink upload is the real gate.

## Artifact identity

| Item | SHA-256 |
|---|---|
| tested two-frame NRO | `3AEFA93B869EB5C8DE7016B27AA161D6D88FD90CD8DBD5C7943376385B5FA4E9` |
| matching ELF | `4FF282D09BFC49423AA6E5AF386F7510D9961DC2EA981BF4042B8408DE46E406` |
| corrected TextureDecodeCS SPIR-V | `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED` |
| traced platform patch | `C17881B5FB8E66D7E06807A0DEE61FCDD0C7BB198E047F897F196FEEE0F6D848` |

The earlier fill-only NRO
`CC0E82489EABFE8B8EDC72AB940A2384DBFCC0768D2448DBC57579EE2F8CA9EA` was
**overwritten and is lost**; no matching ELF is claimed.

## What changed this session

1. Recovered the working tree and process state after context exhaustion; no
   background build was running and the device lock was free.
2. Froze the tested artifact, ELF, map, traced patch, stage manifest, live log
   and run record under `out/frozen/m03-t05b-20261211-rt64frame/`.
3. Verified the corrected decode shader against the reported SHA-256.
4. Confirmed the `--ensure` HIL path, the `/switch/sssvnx-t05b/` write prefix
   and the durable/root log fallbacks.
5. Recorded the recovery state in `docs/m03/t05b/recovery-20261211.md` and
   updated `PROGRESS.md` / this file. No milestone acceptance recorded.

## What is not done

- **Third-present deadlock** — root cause confirmation and correction.
- **3 / 10 / 100-frame stages** — not run; the two-frame limit is diagnostic
  only and is not an acceptable final lifecycle.
- **RGBA8 decode oracle** — seven formats against the corrected shader, plus
  CI4/CI8/TLUT fixtures, expected 8-bit outputs and tolerances.
- **First textured RT64 draw** — RGBA16 texture through image setup, tiles,
  TMEM load, TextureCache/TextureDecodeCS, raster draw, VI present and readback.
- **Physical presentation evidence** — `RenderHookDraw` capture is image content
  before the PRESENT barrier, not proof of `vkQueuePresentKHR` display.
- **Diagnostic trace separation** — 21 unconditional trace sites remain in the
  patch; move behind a compile-time facility or an optional patch before the
  final artifact.
- **ECC reviews** — `cpp-reviewer`, `code-reviewer`, `cpp-build-resolver` and
  `architect` are being run this session; findings must be dispositioned.
- **C4 production driver** — Option P remains experimental.

## Immediate next action

**One action:** run the frozen `3AEFA93B…` NRO again with a fresh run ID under
the exclusive device lock (`--ensure`, native nxlink, live log) and require the
same 14/0 result. Then instrument the third present with bounded,
mutex-protected snapshots of `framesToPresent`, `frameCounters.count`,
`available`, `presented`, `interpolatedFramesIndex`, the queue cursors and
`presentId` before changing any code.

## Control-plane rules

- B-only wake; never use HOME as a wake button; never double-A after an app exit
  without a dialog.
- After an app exit, Sphaira may be suspended; close (`HOME` → `X` → `A`) and
  launch fresh (`A`), then probe. `--ensure` automates this but the dialog
  capture is still required.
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
