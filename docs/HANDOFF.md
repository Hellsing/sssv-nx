# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE`**. **HIL is OPERATIONAL.**
**V01–V06 PASS**, **SPIR-V 62/62 valid**, and the C3/C5/C6 evidence is now
measured on hardware (Option P NVK 25.0.7, FW 22.5.0 / Atmosphère 1.12.2):

- **C3 pipeline cache: measured.** 5 fresh-process samples per A/B/D; C runs
  5 destroy/recreate rounds; 8 genuine RT64 uber states. A: state0 6.718 s,
  states1–7 ~2.11 s. B: state0 ~6.72 s, states1–7 0.043–0.051 ms. D: 614,552 B
  loaded in ~0.27 ms, state0 2.5–3.35 ms, 8/8 feedback hits. Cache 614,552 B /
  4 object records; every scenario/state readback identical.
- **C5: order-B soak PASS.** 110/110 and 1000/1000 iterations; app-owned peak
  46,144 B → 0 B. Order-A control **NOT PERFORMED**; driver heap reports zero
  despite `VK_EXT_memory_budget`, so no driver-level leak claim.
- **C6: PASS (scoped).** 3 non-default spec states raw vs respv-baked readbacks
  identical, pixel `(255,0,0,7)`; all 6 optimized blobs match host SHA and pass
  `spirv-val`; TextureDecodeCS matches a derived oracle for
  RGBA16/IA16/IA8/I8/I4/IA4/RGBA32. CI/TLUT and production RGBA8 output are
  **not tested**.
- **C8: 62/62** (56 RT64 + 6 frontend) under `vulkan1.0 + scalar-block-layout`.
- **C7: NOT PERFORMED.** The attempt stopped at the T05b seam: `Application::setup`
  creates an SDL2 window + swapchain, plume Vulkan has no `__SWITCH__` swapchain
  arm, and it loads through volk. See `docs/m03/t05/c7-boundary.md`. C7 is not
  waived.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.

## The one thing to know

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira emits
`Connected` immediately after `accept()` and then blocks in `recvall()`; the
installed `recvall()` treats a zero-length read (peer closed) as progress and
spins forever. Readiness is the bounded native nxlink transaction. The UDP
discovery (`nxboot` → `bootnx` on 28771) is **advisory and one-shot**.

After an Application exits, Sphaira is usually suspended at HOME and a resumed
instance does **not** restart its receiver. The working recovery is:
`HOME` (if needed) → `X` → capture the close dialog → `A` → `A` to launch
Sphaira fresh → UDP probe. Do not press A twice at the HOME menu blindly; the
first A confirms the close, the second launches the selected tile.

## What changed this session

1. **C3/C5/C6 fixture** `switch/experiments/rt64-perf/` on the frozen V03/V04
   device/layout builders, with shared `raster_fixture`, genuine re-spirv, and
   a loaderless pipeline-cache/memory-budget extension in `rt64-vk`.
2. **C3:** scenarios A/B/C/D, 32 MiB bound, `VK_INCOMPLETE` re-query, header
   vendor/device/UUID checks, meta schema/probe/pin/shader-SHA/size/SHA-256,
   atomic replace, rejection before the driver sees a blob.
3. **C5:** 10/100/1000 staged churn, real RT64 sets, TextureDecodeCS, fence
   completion, readback every 50, resources-before-pool teardown.
4. **C6:** re-spirv analysis/repeat timing, raw vs baked pipelines, 7-format
   texture oracle, host re-spirv cross-check and `spirv-val`.
5. **C8:** 6 frontend modules validated; 62/62 total.
6. **HIL:** runner now requires `APP_EXIT=clean` and accepts `sha256` or `hash`
   from `/files/hash`; perf NRO logs `SELF_SHA256` and `ARGV`; teardown happens
   before `RESULT`; `/switch/sssvnx-perf/` is an approved HIL prefix.
7. **Governance:** ADR 0003B C3/C5/C6/C7/C8 rows updated, C7 amendment and
   boundary recorded; acceptance §7 restoration rows corrected; PROGRESS
   decisions D-37–D-39 added.

## What is not done

- **C7 RT64 frame** — NOT PERFORMED; needs T05b (volk/loaderless seam, headless
  Switch application window, `VK_NN_vi_surface` swapchain). C7 is not waived.
- **C4 production driver** — Option P is the owner-selected **experimental**
  dependency only. Production provenance, deterministic rebuild, source-build
  and release conditions remain open.
- **ADR 0003A/0003B acceptance** — owner decision.
- **C5 order-A control** — not performed by instruction; the soak does not
  prove or regress the order-A defect.
- **C6 CI/TLUT and production RGBA8 decode** — not tested; the pinned shader
  declares `Rgba32f` while production binds RGBA8 (format mismatch).
- **Clocks** — not read; all C3/C5/C6 times are configuration-specific.
- **F3DEX/S2D/S2DEX** — NOT VERIFIED.

## Immediate next action

**One action:** request the smallest T05b authorization (headless Switch RT64
window + `VK_NN_vi_surface` swapchain + volk/loaderless seam) and keep C7 open.
Do not start T06/M04, do not accept ADR 0003A/0003B, and do not rename the
C3/C6 fixtures as an RT64 frame.

## Control-plane rules

- B-only wake; never use HOME as a wake button; never double-A after an app exit
  without a dialog.
- After an app exit, Sphaira may be suspended; close (`HOME` → `X` → `A`) and
  launch fresh (`A`), then probe.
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
