# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE`**, **T05b evidence complete
(amended)**. **HIL is OPERATIONAL.** The evidence is in
`docs/m03/t05b/final-report.md` §17,
`docs/m03/t05b/present-and-pipeline-evidence.md` and
`docs/m03/t05b/runtime-renderer-context.md`.

- **Direct presentation is measured, not inferred:** the final frame artifact
  `AC0742F5…` records **100/100 successful `vkQueuePresentKHR`** calls, 0
  failures, 0 skips, image ring 0/1/2 (34/33/33), **100 GPU readback copies and
  100 host maps**, one swapchain creation, zero recreations and clean
  destruction. The 3/10/100-frame runs pass 36/58/328 checks; the textured quad
  passes 33/0.
- **The eight uber pipelines are proven through the application:** all eight
  `RasterShaderUber` states are created during `Application::setup` (mask
  `0xFF`, 8 records, one creation thread). State 0 is selected and executed by
  the textured quad. The first creation costs ~7.41 s and each of the next
  seven ~2.11 s, consistent with C3's 6.718 s first-pipeline median and ~2.11 s subsequent states.
- **Runtime `RendererContext` integration (T05b scope amendment):** the final
  runtime artifact `8998809B…` passes adapter-mode textured **27/0**, full
  `init_events` + `submit_rsp_task` + SP/DP dispatch **20/0**, and a
  fail-closed `InvalidGraphicsAPI` partial-init test **3/0**. This enters RT64
  through the real Runtime factory and `send_dl`, not
  `Application::processDisplayLists` directly.
- **C7 is PARTIAL — all code-path links measured; the only remaining C7
  predicate is physical panel observation.** In-app capture returns `0xe0ce`.
  C4 remains the owner's, C3 the production cache is not implemented, C5 order-A
  is not tested, C6 YUV/32-bit non-RGBA is not tested, C8 clocks/full content is
  open. **ADR 0003A remains accepted route-only; ADR 0003B remains PROPOSED.**
  T06/M04 is not started.
- **CI8 terminology corrected:** CI4 selects a 4-bit palette bank; CI8 directly
  indexes the 256-entry TMEM TLUT. There is no separate CI8 palette-bank
  feature.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.
Run `git log -1` for the exact final HEAD.

## The one thing to know

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira emits
`Connected` immediately after `accept()` and then blocks in `recvall()`; the
installed `recvall()` treats a zero-length read (peer close) as progress and
spins forever. Readiness is the bounded native nxlink transaction. The UDP
discovery (`nxboot` → `bootnx` on 28771) is **advisory and one-shot**.

`tools/hil/switch_hil.py nxlink-run ... --ensure` is the routine bring-up. It is
bounded, clears input in `finally`, caps HOME at one press, and requires a
non-black capture before X/A. It still assumes the selected HOME tile is
Sphaira; it is not tile identification.

## Artifact identity

| Item | SHA-256 |
|---|---|
| final frame NRO | `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193` |
| final runtime NRO | `8998809B08947A54EE80DB72268F7E1057A2100931CF918E9CFDDF604775CF8E` |
| platform patch | `4DA2F3161CA1EFFD56742091D0ECA4A9B72DAF7ECD3EF2B0576D288034D5226E` |
| corrected decode SPIR-V | `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED` |
| historical two-frame NRO | `3AEFA93B869EB5C8DE7016B27AA161D6D88FD90CD8DBD5C7943376385B5FA4E9` |

Frozen paths:

- `out/frozen/m03-t05b-t05c-20261211/` — final frame/runtime NRO/ELF/map,
  patch, stage manifest, CMake cache, SHA256SUMS and the eight run directories.
- `out/frozen/m03-t05b-acceptance-20261211/` — previous T05b 3/10/100/textured
  and C6 runs (historical).
- `out/frozen/m03-t05b-20261211-rt64frame/` — historical two-frame artifact.

The fill-only NRO `CC0E8248…` remains lost.

## What changed this session

1. Added `src/t05b_probe.{h,cpp}` and patched the actual RT64/plume call sites
   for present, acquire, skip, swapchain, readback and uber pipeline events.
2. Removed the app-thread swapchain `resize()` race; the present thread is the
   sole swapchain owner and the prior duplicate creation is gone.
3. Confirmed `presentWait = false` removes only a host throttle: acquire,
   semaphores, fences, the present ring and the 3-image ring still bound the
   queue.
4. Implemented `SwitchRT64Context` from the pinned frontend `RT64Context`,
   with MI_INTR/DPC storage, `get_vi_regs()` binding, deterministic config,
   idempotent shutdown and fail-closed partial init.
5. Added the Runtime adapter, full-dispatch and fail-init fixtures; defined the
   three librecomp symbols and the two missing Switch thread hooks in a
   fixture-only glue TU.
6. Reused the exact synthetic F3DEX content through a shared
   `synthetic_content.cpp`.
7. Corrected CI8 terminology and updated the ADRs, milestone and T05b report.
8. Ran ECC `architect` and `cpp-reviewer` reviews; fixed the MI_INTR null-write,
   swapchain race, teardown order, acquire-index-on-failure, pipeline-probe
   generation and dispatch pipeline-wait issues.

## What is not done

- **C7 physical panel** — one owner observation or a written waiver. In-app
  capture returns `0xe0ce`; this is a capture limitation, not proof of no image.
- **C4** — production driver choice/provenance/source build/licence consequence.
- **C3** — production pipeline cache, byte-stability, thread-count comparison.
- **C5** — order-A control and a reviewed regression fixture.
- **C6** — YUV and 32-bit non-RGBA. (CI8 palette selection is withdrawn.)
- **C8** — clocks, full F3DEX/S2D/S2DEX content, failing-artifact retention.
- **Build hardening** — fail closed on a dirty RT64 tree/unexpected files, pin
  DXC/NVK/55 shader hashes, `-ffile-prefix-map`.
- **Readback hardening** — noncoherent readback memory is still not handled
  explicitly; the readback extent now fails closed on a mismatch.
- **HIL `--ensure`** — still assumes the selected HOME tile is Sphaira.
- **Licensing (public-push gate)** — `runtime_adapter.cpp` is adapted from
  `RecompFrontend` (`recompui/src/renderer/rt64_render_context.cpp`), whose
  repository has no root licence file. The commits are local; **do not push
  this file publicly** until the owner records a licence decision or the
  adapter is rewritten clean-room. The platform hardware evidence is unaffected.
- **T06/M04** — not started and not authorized. When authorized, the first
  task is the Horizon RDRAM allocation branch in `recomp::start` (the current
  `sys/mman.h` shim fails every mapping), then the production link, real ucode
  hash match and first game display list. The T05b adapter is only a
  feasibility base; see the T05b→T06 ownership note in
  `docs/m03/t05b/runtime-renderer-context.md` §10.

## Immediate next action

**One action:** the owner observes the frozen **textured one-frame** artifact
(`AC0742F5…`, `--textured --frames=1`) on the physical panel:
red/green/blue/white quad on black at 1280×720, held during the ~10 s `+` exit
window. Or record an explicit written waiver of the C7 panel predicate. No code
change, no driver change, no ADR 0003B acceptance. T06/M04 requires a separate
explicit owner authorization after that decision.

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
