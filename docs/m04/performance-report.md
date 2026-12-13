# M04 performance recovery - final report (2026-12-12)

This report follows the owner's required structure. It is evidence-based: every
number below comes from a recorded command, log or frozen file. Where a check
was not performed it says so.

> **Correction 2026-12-13.** The 2026-12-12 numbers remain valid as wall-time
> measurements, but two interpretations in this report are superseded:
> (1) "CPU-side `send_dl`" is withdrawn — `send_dl` contains
> `framebufferGraphicsWorker->execute(); wait();` and `copyNativeToRAM()`, so the
> interval can be CPU recording, a blocking fence wait, or GPU execution;
> (2) `dlCpuProfiler` cannot split parse from finalize — it starts in
> `Interpreter::processDisplayLists` and ends inside `State::fullSync` after the
> GPU render. The replacement measurement is
> [`performance-dl1.md`](performance-dl1.md); host artifact NRO `563E9D6D...`
> is built, and the baseline hardware run (2026-12-13) measured a steady level
> `send_dl` of **188.8 ms** with a **180.7 ms** GPU fence wait and **<3% CPU**
> work; a controlled render-to-RAM-off diagnostic reached ~58 ms / 13-14 DL/s
> but is **not production** and still cannot reach 30/s. The replacement
> measurement is [`performance-dl1.md`](performance-dl1.md) §10.

> **Phase III addendum 2026-12-13.** The single-pass candidate was implemented
> through the existing RT64 mechanisms and measured on hardware. The second
> full-scene render is gone and the VI is presented from the guest-visible RDRAM
> framebuffer; title throughput rose 19.05 -> 28.55 display lists/s and the level
> 6.57 -> 11.94 DL/s overall (healthy windows 20-28 DL/s). A **guest stall at the
> title exit** in 2 of 3 single-pass runs blocks acceptance, and the controlled
> idle-work-off run hung the console. See [`single-pass.md`](single-pass.md) for
> the full record, the predicate matrices and the next action. Original game
> speed remains **BLOCKED**; the native single-pass work is **PARTIAL**.

---

## 1. Repository state

| Item | Value |
|---|---|
| Starting HEAD | `3ef92673aa8183ca39b10cdd362c18ea5611c068` (clean) |
| Final source HEAD for the tested artifact | `3076df8cab6550adc10df1ae7b30943bd282be89` |
| Earlier checkpoints | `599de86` (instrumentation + R33), `8596fc1` (perf format fix), `9bdb701` (skip opt-in) |
| Documentation/report commit | `e4839d4d28d93714bfce5135f9536afc22c1908f` (this report; later docs-only commits do not change the tested source) |
| Branch | `main` |
| Working tree | clean after the evidence commit |
| Push | **none**; all commits are local |

No legitimate newer commit was reset. M03 remains `DONE`; M04 remains `ACTIVE`.
Performance recovery was executed as the owner-authorized M04 integration fix,
not as M09 activation.

---

## 2. Hardware authorization and safety

- The previous session was explicitly stopped from console testing. The owner
  was asked once for a bounded performance A/B and **authorized the four-run
  A/B** (title and gameplay, skip off/on).
- Initial console state: Atmosphère 1.12.2 / FW 22.5.0, battery 100 %, SD free
  13.1 GB, Sphaira NXLink receiver reported active. The frozen game from the
  previous session was no longer foreground. No reboot, firmware, bootloader,
  sysmodule, clock, voltage or sleep setting was changed.
- Every run used the existing exclusive `hil.device_lock`, native `nxlink`,
  the isolated save folder `m04-perf-20261212`, bounded 150/300 s watchdogs,
  input cleanup and netloader restoration. No `--seconds=0` was used.
- R33 fail-closed save isolation is in the tested artifact. The production
  save path was never read, hashed, written or used as a fallback. The
  disposable save was re-uploaded and hash-verified before each run.
- All four runs: `RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`,
  `APP_EXIT=clean`, HIL verdict PASS, on-card NRO SHA-256 match.

---

## 3. Original-speed reference

The pinned matching decompilation is `mkst/sssv`
`e02cd903909083ad03d18253f7c7c4b37f4b7e4d`.

- `src.us/core/thread6.c`: thread 6 receives a scheduler client message per
  retrace (`osCreateScheduler(..., 1)`); an update runs only when
  `D_80152EBC < 2 && phi_s1 == 0 && D_80204292 >= gFrameStepDivisor`.
- `src.us/overlay1_6384F0.c` sets `gFrameStepDivisor = 1`; title/menu = 60
  updates/s.
- `src.us/overlay2_7A0DA0.c` sets `gFrameStepDivisor = 2` on level load /
  smashing start; gameplay = **30 updates/s**. Pause/menu cases return to 1.
- The title timer `D_80299E1C` increments once per title update and triggers at
  1,885, i.e. 31.4 s at the source cadence.

The pinned desktop build `..\SSSV-upstream\build-m02\SSSVRecompiled.exe`
(18,162,176 B) runs the same recompiled code path, but its recorded
`graphics.json` is **not** original-quality (`Expand`, `Clamp16x9`, MSAA2X,
`Auto` resolution, `Display` refresh, upscaled 2D). It is therefore a host
path, not a rendering baseline. The cadence reference above is source-derived
and does not depend on that configuration.

Methodology: compare scene-specific guest updates against 60/30, using the
game's own title timer and the `[perf]` display-list rate; never derive FPS from
host VI or input polls.

---

## 4. Effective initial build configuration

From `out/m04-perf2-build/compile_commands.json` and `CMakeCache.txt`:

| Unit group | Effective flags |
|---|---|
| Game bootstrap / adapter | `-O2 -g -DNDEBUG -std=gnu++20 -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE` |
| Runtime `ultramodern`/`librecomp` | `-O2 -g -DNDEBUG -std=c++20` + the same AArch64 flags |
| Generated `funcs_*.c` | `-O2 -g -DNDEBUG -std=gnu17 -fno-strict-aliasing` |
| RT64 / plume Vulkan | `-O2 -g -DNDEBUG -std=gnu++17` |

No sanitizer, `-O0`, assertion-enabled, or debug production unit was found.
`NDEBUG=1` is a target definition for the game, runtime and RT64. This rules
out an unoptimised/debug production build as the cause.

---

## 5. Initial RT64 configuration

`switch/game/src/runtime_adapter.cpp` pins:

- resolution `Manual`, multiplier **1** (original internal scale);
- `downsampleMultiplier=1`; antialiasing `None`; internal colour `Standard`;
- filtering `Nearest`; display buffering `Triple`;
- refresh rate from the Runtime config (`Original` in all runs);
- no frame interpolation (`targetRate=0`);
- `framebuffer.renderToRAM` left at the RT64 default `true` (SSSV uses
  framebuffer-dependent effects; it was not disabled);
- developer mode false; no diagnostic readback buffer.

The output swapchain is 1280x720 (`swap=1280x720@60`); this is the output
target rate, not a measured frame rate. No unnecessary internal scaling, MSAA,
or interpolation was active.

---

## 6. Reference-first findings

| Reference | Revision / path | Verified behavior | Adopted / rejected |
|---|---|---|---|
| RaceWave46-Switch | `d55ef4b` `src/rt64_renderer.cpp` | `Wr64SwitchPerfState` / `wr64_switch_perf_publish`: relaxed atomics per event, one aggregated line per ~1 s | Adopted the aggregation pattern; no Wave Race rendering features |
| DK64Recomp-NX | `c8d12fe` `switch/patches/n64modernruntime.patch` | pending screen-update counter, `dk64nx_claim_screen_update`, early present, VSync placement | Only the pending-counter/skip concept; the vsync/early-claim/two-pass machinery was rejected (different renderer) |
| MegaMan64Recomp-NX | `3970135` `switch/patches/runtime-switch.patch` | pending counter, `fetch_sub(1) > 1` stale-update skip, enqueue after `update_vi` | Adopted the counter/skip semantics and the pending-counter placement; rejected the VI-ordering change because RT64 interpolation is off at `Original` refresh. **The skip was refuted on hardware and remains off** |
| BM64Switch | `41ae393` `lib-patches/N64ModernRuntime-switch.patch` | role-based thread name/priority/core placement | Inspected; **not applied** because no measured contention justified it |
| N64ModernRuntime | `ca568b6` `ultramodern/src/events.cpp` | one gfx thread consumes ScreenUpdateAction + SpTaskAction FIFO; `sp_complete` before the DL, `dp_complete` after; VI/AI messages are generated on the VI thread | Preserved. Patch 0005 only skips redundant ScreenUpdateActions; no task/message/completion is skipped |
| RT64 | `9166076` `hle/rt64_state.cpp`, `rt64_present_queue.cpp`, `rt64_workload_queue.cpp` | `updateScreen` advances a present only when VI/framebuffer state changed; workload/present rings are 4; render/present wait on fences | Preserved. Diagnostic patch 0002 only times the existing barrier spins |
| libnx | `v4.12.0` `nx/source/runtime/newlib.c` | pthreads are created at priority `0x3B`, ideal core `-2`, then allowed on the process core mask (`svcGetInfo(InfoType_CoreMask)`) | Verified; no universal Core-0 pinning. No scheduler change was made |

---

## 7. Baseline performance measurements

### 7.1 Frozen pre-correction run (source `f6c6a30`, NRO `F0D463FD...`)

| Measurement | Value |
|---|---|
| Host VI | 117,610 / 1,961.4 s = 60.0/s |
| Guest polls | 14,079 before the freeze at 1,717.5 s |
| Display lists | 14,075 `send_dl` = one per guest update |
| Title gate | 102,475 ms |
| Title timer | 1,885 ticks / (300,758 - 102,475) ms = 9.5/s; original 31.4 s, measured 198.3 s = **6.3x slow** |
| Steady level | 6.65 updates/s vs 30/s = **4.5x slow** |
| Presentation | host VI 60/s; no guest-FPS claim |

This run wrote 43,083 log lines (3.3 MB) through an unbuffered SD file.

### 7.2 Measured artifact `A7F2568D...` (source `3076df8`)

| Scene | Skip | DL/s | DL ms mean / median | DL max | Screen calls/s | Screen ms | wl wait | pr wait | pend | dropped/s | Presents/s |
|---|---|---|---|---|---|---|---|---|---|---|---|
| title | off | 10.44 | 87.3 / 83.7 | 106.6 | 63.5 | 0.198 | 0 | 0 | 4.37 | 0 | 9.87 |
| title | on | 10.36 | 87.3 / 84.7 | 105.3 | 20.9 | 0.213 | 0 | 0 | 4.36 | 42.2 | 9.83 |
| level/menu | off | 10.81 | 124.0 / 153.3 | 482.5 | 65.8 | 1.285 | 0 | 1.08 | 10.15 | 0 | 10.29 |
| level/menu | on | 10.76 | 131.8 / 159.0 | 586.8 | 21.5 | 4.819 | 0 | 4.60 | 9.56 | 44.2 | 10.24 |

Title game rate from the game's own timer: **9.863/s (off)** and **9.860/s
(on)**. Steady level tail: ~150-160 ms per display list, ~6/s, in both arms.
Cold start: the first display list took 21.6-21.8 s (uber-pipeline creation),
reported separately. Frame-time percentiles beyond mean/median/max were not
measured; no p95 is claimed.

Game-speed ratios at the tested artifact: title 9.86/60 = **0.164x** (~6.1x
slow); steady level ~6/30 = **0.20x** (~5x slow).

---

## 8. Runtime action queue analysis

- `ScreenUpdateAction` pending: ~4 at the title, ~10 at level; maximum
  1,301-1,305 is the startup backlog during the 21.6 s first display list.
- The gfx thread processed ~60 screen updates/s at ~0.2 ms each; the VI
  producer was drained. No starvation of display lists by the queue was
  demonstrated.
- The reference skip dropped 30-44 updates/s when enabled, but `dl_n`, the
  title rate and the level rate were unchanged (title 9.863 vs 9.860/s;
  level ~6/s both). **The reference correction is not applicable as a
  performance fix for RT64 and stays off.**
- No SpTaskAction, VI/AI message, SP/DP completion or framebuffer operation is
  skipped by patch 0005. Its newest screen update still calls `update_screen`.

---

## 9. Thread scheduling analysis

Measured on hardware (read-only, no priority/affinity change):

| Role | CPU at log | Core mask | Ideal | Priority |
|---|---|---|---|---|
| timer | 1 | `0x7` | -1 | 44 (`0x2C`) |
| VI | 2 | `0x7` | -1 | 59 (`0x3B`) |
| guest | 2 | `0x7` | -1 | 59 (`0x3B`) |
| gfx | 1 | `0x7` | -1 | 59 (`0x3B`) |
| process core mask | — | `0x7` | — | — |

This confirms libnx 4.12.0 already allows all three application cores and the
Runtime's `set_native_thread_priority` is a no-op. No role-specific reference
policy (DK64/MegaMan/BM64) was applied: the measured `send_dl` cost scales with
display-list complexity and is not a fixed scheduling stall, and no direct
per-thread CPU-time contention measurement was available. Applying a policy
without that evidence would be guesswork.

---

## 10. RT64 queue and synchronization analysis

- Workload barrier spin per display list: **0.00 ms** in every window.
- Present barrier spin: 0 at title; ~1.08 ms (skip off) / ~4.60 ms (skip on) per
  processed update at level. Even the larger value is ~3 % of the 150 ms
  `send_dl`, not the gate.
- Workload ring occupancy at level: `wl=id/3/1` (two free slots); the gfx
  thread is ahead of the GPU, not blocked.
- No active-waiting correction was made; none was justified by the measured
  time.

---

## 11. Shader and pipeline analysis

- Cold start: the first display list blocks ~21.6-21.8 s in
  `shaderUber->waitForPipelineCreation()` / pipeline compilation. This is
  consistent with the historical T05 eight-uber-pipeline aggregate (~22 s).
- Warm scenes: no repeated multi-second shader stalls in any of the four runs;
  `shaders=1` (the ubershader path; no specialized pipeline churn observed).
- No production Vulkan pipeline-cache integration exists in this revision. The
  historical 614,552 B cache measurement remains a T05 result, not a current
  gameplay benchmark.
- No cache correction was implemented in this task; it would not address the
  steady ~150 ms CPU `send_dl` cost.

---

## 12. Framebuffer and GPU analysis

- `framebuffer.renderToRAM` was left at the pinned default `true`; SSSV's
  framebuffer-dependent effects are preserved. No original framebuffer
  operation was disabled.
- `send_dl` wall time is the measured dominant interval. The workload thread is
  asynchronous and the gfx thread does not wait on the workload ring, but
  `send_dl` itself performs `framebufferGraphicsWorker->execute(); wait();` and
  copies native framebuffers to RDRAM. The 150 ms therefore **cannot** be called
  CPU-side work (corrected 2026-12-13); GPU timestamps were not captured in this
  A/B, and no GPU-bottleneck claim is made either.
- No render-target, texture-filter, MSAA or resolution change was made.

---

## 13. Audio/RSP and diagnostic overhead

- Audio: not measured in this task; no audio callback was added or removed.
  The previous "aspMain cached interpreter pointer" hypothesis remains
  disproven and was not reopened.
- Diagnostics: the old artifact wrote 43,083 lines (3.3 MB) in 1,961 s through
  an unbuffered SD file. The tested artifact bounds per-task logs and writes
  one `[perf]` line per second. The title/level rates with the skip on and off
  are identical, so logging is not a variable between the A/B arms; the
  historical→new comparison is confounded and is not used to claim a logging
  speed-up. No error reporting, APP_EXIT accounting or save-error reporting
  was removed.

---

## 14. Confirmed root cause

**Dominant measured interval:** `send_dl` wall time inside RT64 on the single
Runtime gfx thread (corrected 2026-12-13).

- Title: ~87 ms per display list → ~10.4 updates/s (measured title rate
  9.86/s).
- Steady level: ~150-160 ms per display list → ~6 updates/s.
- `wl_wait=0` excludes the workload-ring barrier; `screen_ms≈0.2 ms` excludes
  the ScreenUpdateAction queue; `pr_wait≤4.6 ms` is small; presents keep up
  with the display-list rate. It does **not** exclude the framebuffer worker's
  own fence wait inside `send_dl`.
- The Runtime sends `dp_complete()` only after `send_dl` returns, so the guest
  cannot run the next update earlier.

**Confirmed contributing factors:** none with a measured material share. The
screen-update queue, present queue, logging and workload barrier are excluded
by the A/B. The internal split of `send_dl` (CPU recording vs
`framebufferGraphicsWorker->wait()` vs GPU execution vs native copy vs
interpreter) is **not measured** in this report; phase II
([`performance-dl1.md`](performance-dl1.md)) is the replacement experiment. No
claim that the CPU or the GPU is the bottleneck is made here.

---

## 15. Implemented corrections

| Change | Files / functions | Reason | Predicted effect | Actual effect |
|---|---|---|---|---|
| R33 fail-closed save isolation | `switch/game/src/save_path.{h,cpp}`, `main.cpp` `PrepareIsolatedSaveFolder`, entrypoint check | R33: a creation failure was logged but gameplay continued | Refuse an invalid destination before the game entrypoint | Host fixture 20/20; four hardware runs used the isolated folder; production save untouched |
| Runtime patch 0005 (default off) | `docs/m03/patches/0005-...patch`, `events.cpp` pending counter + skip | Reference backlog correction | Faster guest progress if the queue starved display lists | **No effect**: title 9.863 vs 9.860/s; level ~6/s both; skip stays off |
| One-second `[perf]` counters | `runtime_adapter.cpp` `PerfPublish`, `nx_log.h` attributes | Localize the critical path | Bounded measurement overhead | `dl_ms`, `screen_ms`, `pend`, `drop`, `pr_rate`, `wl_wait_ms`, `pr_wait_ms` recorded |
| RT64 patch 0002 wait counters | `switch/experiments/rt64-frame/patches/0002-...`, staged `out/rt64-frame-perf` | Separate work from barrier backpressure | Two `steady_clock` reads per queue advance | `wl_wait=0`; present wait small |
| Bounded per-display-list logging | `runtime_adapter.cpp` | Remove 42k-line hot-path logging | Fewer SD/nxlink writes | No measured rate change; logging is not the bottleneck |
| Thread placement evidence | `main.cpp` `LogThreadPlacement`, `[diag] host` counters | Record actual masks/priorities | Read-only | Masks `0x7`, priorities 44/59; no change made |

No correction was reverted. The skip is implemented but disabled and is not
claimed as a fix.

---

## 16. Final performance comparison

| Configuration | Scene | Guest rate | Source cadence | Ratio | Presents/s | DL ms (median) | Screen ms | Cold start |
|---|---|---|---|---|---|---|---|---|
| Source reference | title/menu | 60/s | 60/s | 1.0x | — | — | — | — |
| Source reference | gameplay | 30/s | 30/s | 1.0x | — | — | — | — |
| Frozen `F0D463FD` (pre-fix) | title | 9.5/s | 60/s | 0.16x | host VI 60 | — | — | ~20 s stall |
| Frozen `F0D463FD` | level | 6.65/s | 30/s | 0.22x | host VI 60 | — | — | — |
| `A7F2568D` skip off | title | 9.86/s | 60/s | 0.164x | 9.87 | 83.7 | 0.20 | 21.6 s first DL |
| `A7F2568D` skip on | title | 9.86/s | 60/s | 0.164x | 9.83 | 84.7 | 0.21 | 21.7 s first DL |
| `A7F2568D` skip off | level | ~6/s steady | 30/s | ~0.20x | 5.8-10.3 | 153.3 | 1.29 | — |
| `A7F2568D` skip on | level | ~6/s steady | 30/s | ~0.20x | 5.8-10.2 | 159.0 | 4.82 | — |

The improvement over the frozen artifact is within scene/measurement noise
(title gate 94.0 s vs 102.5 s is a startup/attract-phase difference, not a
steady-rate gain). The skip changes nothing. Original speed remains
**BLOCKED**.

---

## 17. Owner-visible improvement

- Rendering configuration is original-quality: internal 1x, 1280x720 output,
  no MSAA, Original refresh, no interpolation.
- Game responsiveness is not restored; the owner-visible speed is still far
  below original. No owner observation of this artifact was requested or
  fabricated.
- No owner-visible stutter assessment is claimed beyond the clean runs and the
  measured cadence.

---

## 18. Gameplay freeze disposition

- The previous freeze was **not reproduced** in the four bounded runs. All four
  reached the title; the gameplay runs reached `level=1`; all exited cleanly.
- The freeze remains **unresolved and separate**. The performance A/B is not a
  freeze fix and does not localize it. `func_8012A400`, `D_80291078` and
  `D_8028D060` remain hypotheses only. The owner's screenshot remains
  owner-held and was not inspected.

---

## 19. Native game regression

| Predicate | Result |
|---|---|
| Title gate / exit | Reached in all four runs; `TITLE_GATE_OPEN` at ~94.0 s; `INTRO_SCENE 3 -> 10` after Start |
| Game-select / level | R3/R4 reached `level=1`; the state-guided A taps and overlay transition were recorded |
| Input | Neutral-stick pre-attach; `INPUT_MODE_USER`; no input cleanup failure. Stray Start pulses ended the title windows early in R1/R2 and are recorded |
| Rendering | Real display lists, F3DEX ucode hits, 1x RT64 output; no rendering change |
| Vulkan | No `VK_ERROR_DEVICE_LOST` or new Vulkan error appeared in the logs; the trace build was off, so no counter claim |
| Save | Isolated save uploaded/verified before each run; production save untouched; a post-run game-progress persistence check was not performed |
| Shutdown | All four `APP_EXIT=clean`, `forced=0`, `grace=0`, `failures=0` |
| HIL | All four verdict PASS, on-card NRO hash match, input cleared, netloader restored |

---

## 20. Hardware run table

| Run ID | NRO SHA-256 | Configuration | Save | Scene | Interval | Outcome | APP_EXIT | HIL |
|---|---|---|---|---|---|---|---|---|
| `m04-perf-title-off-20261212-1` | `A7F2568D...` | `m04-perf-2`, skip off, 150 s | `2713D2A6...` | title | 94.0-137.5 s | PASS | clean | PASS |
| `m04-perf-title-on-20261212-1` | `A7F2568D...` | `m04-perf-2`, skip on, 150 s | `2713D2A6...` | title | 94.0-109.3 s | PASS | clean | PASS |
| `m04-perf-play-off-20261212-1` | `A7F2568D...` | `m04-perf-2`, skip off, 300 s | `2713D2A6...` | level/menu | 106-295 s | PASS | clean | PASS |
| `m04-perf-play-on-20261212-1` | `A7F2568D...` | `m04-perf-2`, skip on, 300 s | `2713D2A6...` | level/menu | 106-295 s | PASS | clean | PASS |

No Vulkan device loss, no save failure, no forced/grace exit, no failure count
in any run.

---

## 21. ECC reviews

| Agent | Material findings | Resolution |
|---|---|---|
| `architect` | `screen_ms`/`dl_ms` conflate work and barrier wait; presentEarly is false; skip may perturb VI history; add wait counters; `screen_n` is the falsification test | Added RT64 patch 0002 wait counters; measured `wl_wait=0`; documented interpolation invariant; skip refuted |
| `cpp-reviewer` | Format/argument UB in the first perf draft (fixed by `8596fc1`); skip can defer presents indefinitely under a pathological producer/consumer imbalance; save-path OS error/close not propagated; unguarded queue-cursor reads; forced-publish window edge; duplicated failure accounting; missing includes | Format fixed; save-path error/close fixed; cursor reads now under owning mutexes; forced publish fixed; accounting cleaned; includes added. The skip is default off and the enqueue-failure counter leak remains an outstanding low-risk finding |
| `code-reviewer` | The perf evidence predated the commit; the first skip default-on design had no baseline; the repro was a mixed build; stray `end()` file; rate ranges overclaimed; A/B confounders (input/order/cache/`screen_n` post-skip/`swap@rate`) | Skip made opt-in; four-run A/B executed; clean repro section-checked; stray file removed; rate ranges corrected; A/B confounders recorded; `drop_n`/`pr_rate` added |
| `security-reviewer` | Patch 0005 lacked the GPL-3.0 §5(a) header/registration; R33 metadata read before path check; save-path symlink residual | Header + deps.lock/licensing registration added; path check before hash; symlink residual documented as unreachable on Horizon/FAT |

Outstanding review items: the enqueue-failure sticky counter (skip is off, so
no current behavior impact), the exact internal split of `send_dl` (phase II
host-ready; see [`performance-dl1.md`](performance-dl1.md)), and the unrelated
freeze.

---

## 22. Frozen evidence

`out/frozen/m04-perf-20261212/`:

- `artifact/sssvnx-game-m04-perf-2-A7F2568D.nro` (NRO `A7F2568D...`),
  matching ELF `4BE582BB...`, map `BC09A88D...`, NACP `A06EFB7D...`.
- `host/0005-runtime.patch` (`893B18A5...`), `host/0002-rt64.patch`
  (`E66D9E83...`), `host/rt64-stage.json`, `host/build-primary.log`,
  `host/save_path_test.out` (20/20), `host/save_path_test.exe`.
- `hardware-results.md` and `runs/` with all four run directories, logs,
  `result.json` and `title_gate_summary.json`.
- `SHA256SUMS.txt` (29 files).

Clean rebuild `out/m04-perf2-repro`: `.text`, `.data`, `.rodata`,
`.data.rel.ro`, `.bss`, the linker map and every code/data section are
byte-identical. The NRO differs in exactly 40 bytes: two copies of the 20-byte
GNU build-id, which changes because `.debug_line_str` records a different build
directory. No byte-identical NRO claim is made.

---

## 23. Acceptance matrices

| Predicate | Status |
|---|---|
| PERF-0 safe baseline | **PASS** - R33 fixed; production save untouched; authorization respected; artifacts preserved |
| PERF-1 original-speed reference | **PASS** - source-supported 60/30 cadence; title timer 31.4 s |
| PERF-2 effective configuration | **PASS** - `-O2 -DNDEBUG`, 1x/None/Original, no interpolation; logging bounded |
| PERF-3 critical-path localization | **PASS for wall-time localization (corrected 2026-12-13)** - `send_dl` wall time dominates; queue/present/workload barrier excluded; the CPU/fence-wait/GPU split is **not** measured |
| PERF-4 reference-based correction | **PARTIAL / REFUTED** - the reference skip was implemented and measured; it does not improve throughput. No confirmed correction yet |
| PERF-5 original game speed | **FAIL / BLOCKED** - title 0.164x, level ~0.20x |
| PERF-6 frame pacing/responsiveness | **PARTIAL** - clean short windows, no persistent stutter observed; cold-start 21.6-21.8 s; speed not restored |
| PERF-7 rendering/gameplay regression | **PASS within tested scope** - real title/menu/level, no rendering change, no device loss |
| PERF-8 persistence/lifecycle | **PASS within tested scope** - four clean exits, HIL PASS, on-card match, isolated save |
| PERF-9 evidence/reviews | **PASS** - artifact/run evidence frozen; required reviews obtained; no push |

Official M04 status: **ACTIVE**. No official predicate is marked DONE by this
report.

---

## 24. Licensing and publication

- New source: `switch/game/src/save_path.{h,cpp}`, instrumentation in
  `runtime_adapter.cpp`/`main.cpp`, the host fixture, the RT64 patch 0002 and
  Runtime patch 0005.
- Runtime patch 0005 carries the GPL-3.0 §5(a) header and is registered in
  `docs/deps.lock.md` and `docs/licensing/position.md`. RT64 patch 0002 is a
  diagnostic-only patch against MIT RT64; the pinned revision and stage
  manifest are recorded.
- No ROM, ROM-derived data, generated game code, NRO/ELF/map, driver archive,
  save file, console address/token or device-specific cache was committed.
  `out/` remains gitignored.
- **Nothing was pushed.** `origin/main` is unchanged. The
  `runtime_adapter.{h,cpp}` publication gate remains in force.

---

## 25. Final technical disposition

| Item | Disposition |
|---|---|
| Original game speed | **BLOCKED** (title 0.164x, level ~0.20x) |
| Frame pacing | **PARTIAL** (clean short windows; cold start ~22 s; not original) |
| Native input | **Retained** (no change; `INPUT_MODE_USER`, four clean runs) |
| Original rendering | **Retained within tested scope** (1x/None/Original; no framebuffer semantics change) |
| Gameplay freeze | **Not reproduced in four bounded runs; unresolved and separate** |
| M03 | **DONE** |
| M04 | **ACTIVE** (T01 partial/freeze open; T02 not accepted; T04 partial) |

---

## 26. Next exact executable task (superseded 2026-12-13)

1. The 2026-12-12 plan to add `State::dlCpuProfiler.average()` is **withdrawn**:
   the profiler ends inside `State::fullSync` and includes the GPU path.
2. The replacement is RT64 patch 0003 and the 48 `[r64]`/`[r64fb]` slots in
   [`performance-dl1.md`](performance-dl1.md). Host artifact NRO `563E9D6D...`
   is built and frozen under `out/frozen/m04-dl1-20261213/`.
3. Ask the owner once for fresh explicit authorization for the single prepared
   300 s state-guided run (title before `TITLE_GATE_OPEN` + level tail,
   isolated save, skip off). Then classify with the pre-registered §7.3 rule
   and require `gpu_n == rs_n` before any GPU-time claim.
4. Do not implement an optimization before that classification. Do not enable
   `--perf-screen-skip`; it is refuted.
5. Keep the freeze investigation separate; the performance work did not address
   it.

---

## 27. Phase III predicate matrices (2026-12-13)

The authoritative record is [`single-pass.md`](single-pass.md); this section is
the official matrix update required by the phase III mission.

### 27.1 PERF-0 through PERF-9

| Predicate | Status | Evidence |
|---|---|---|
| PERF-0 safe baseline | **PASS** | isolated save verified before every run; production save untouched; patch 0004 inert unless selected; R2 incident recovered with a hard power cycle and recorded |
| PERF-1 original-speed reference | **PASS** | source cadence unchanged: 60 title/menu, 30 gameplay |
| PERF-2 effective configuration | **PASS** | `-O2 -DNDEBUG`; 1x / None / Original / no interpolation; `sp/vr/hrr/idl` published per window |
| PERF-3 critical-path localization | **PASS** | native render and second render separated; after single-pass the native render is the remaining scene cost |
| PERF-4 reference-based correction | **PARTIAL** | single-pass is a real, measured correction (title 1.5x); it is not shippable because of the title-exit stall |
| PERF-5 original game speed | **BLOCKED** | title 28.55/s vs 60/s; level 11.94 DL/s vs 30/s overall (healthy windows 20-28/s) |
| PERF-6 frame pacing/responsiveness | **PARTIAL** | clean exits in R1/R3/R3b/R4; R3b healthy windows at 20-28 DL/s; periodic 1.8 s heavy batches; no p95 claim |
| PERF-7 rendering/gameplay regression | **REGRESSION in single-pass** | guest stalls at the title exit in 2 of 3 single-pass runs; full renderer clean |
| PERF-8 persistence/lifecycle | **PARTIAL** | all completed runs `RESULT: PASS`, `APP_EXIT=clean`, on-card match, netloader restored; R2 required a physical power cycle and is **not** a pass |
| PERF-9 evidence/reviews | **PASS** | artifact, patch, build logs, five run directories and the incident are frozen under `out/frozen/m04-sp-20261213/` |

### 27.2 PERF-DL1 through PERF-DL5

| Predicate | Status | Evidence |
|---|---|---|
| PERF-DL1 accurate nested timing | **PASS** | `gpu_n == rs_n` in every accepted window; no `vkGetQueryPoolResults failed` line |
| PERF-DL2 dominant internal cost | **PASS** | native batch GPU 52-64 ms in heavy windows; second render now 0 |
| PERF-DL3 framebuffer contract | **PARTIAL** | `r2r_n = fs_n`, `ext_n = 0`, `prd_n = prs_n`, `scr_nz ≈ 1`; no owner observation of the level in single-pass |
| PERF-DL4 reference-based optimization | **PARTIAL** | existing-mechanism correction implemented and measured; not accepted |
| PERF-DL5 original-speed recovery | **BLOCKED** | see PERF-5 |

### 27.3 PERF-SP1 through PERF-SP6

| Predicate | Status | Evidence |
|---|---|---|
| PERF-SP1 existing mechanism integration | **PASS** | macro overridable with upstream default; one-shot selection before the render threads; `viewRDRAM`; `hrr=1`; counters |
| PERF-SP2 single full-scene render | **PASS** | `wlr_n=0`, `wls_n>0`, `wl_gpu=0`, `rs_n>0`, `gpu_n=rs_n`, `prd_n=prs_n` |
| PERF-SP3 framebuffer correctness | **PARTIAL / REGRESSION** | path and content proven; transition stall 2 of 3; no owner-observed level in single-pass |
| PERF-SP4 idle work disposition | **PASS** | keep enabled; controlled idle-off run hung the console |
| PERF-SP5 shader path disposition | **PARTIAL** | 1 of 74 descriptions compiled; 0.04 % specialized draws; stall documented, not fixed |
| PERF-SP6 original-speed recovery | **PARTIAL / BLOCKED** | title 1.5x; level healthy windows near 30/s but overall median 11.94/s; not shippable |

### 27.4 Separately reported statuses

| Item | Status |
|---|---|
| Original game speed | **BLOCKED** |
| Native single-pass rendering | **PARTIAL** (mechanism verified; title-exit stall blocks acceptance) |
| Framebuffer correctness | **PARTIAL / REGRESSION** (path and content proven; guest progression regression) |
| Specialized-shader support | **BLOCKED** (compilation stalls after the first pipeline) |
| Frame pacing | **PARTIAL** |
| Gameplay freeze | **Reproduced with new triggers; not resolved** |
| M03 | **DONE** |
| M04 | **ACTIVE** |
