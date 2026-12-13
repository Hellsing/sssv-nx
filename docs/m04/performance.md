# M04 performance recovery - working record (2026-12-12)

> **Correction 2026-12-13 (read before using this record).** The 2026-12-12
> measurements below are valid as **wall-time** observations, but the
> interpretation "CPU-side work inside `send_dl`" is **withdrawn**. `send_dl`
> contains `framebufferGraphicsWorker->execute(); wait();` and
> `copyNativeToRAM()`; the interval can be CPU recording, a blocking fence wait,
> or GPU execution. The suggested `dlCpuProfiler` parse/finalize split was also
> invalid: the profiler ends inside `State::fullSync` and spans parse,
> `checkRDRAM` and most of fullSync including the GPU path.
>
> Phase II replaces that plan with explicit nested slots and a timestamp query
> pool. Host artifact NRO `563E9D6D...` is built and frozen; the baseline
> hardware run (2026-12-13) measured a steady level `send_dl` of **188.8 ms**,
> a **180.7 ms** GPU fence wait, 64.6 ms synchronous framebuffer GPU and
> 63.6 ms presentation GPU, with **<3% CPU work** inside `send_dl`. A controlled
> render-to-RAM-off diagnostic reached ~58 ms / 13-14 DL/s (3.2x) but is **not
> production** and still cannot reach 30/s. The authoritative new record is
> [`performance-dl1.md`](performance-dl1.md) §10. The sections below are
> retained as the 2026-12-12 evidence and are not rewritten.

- **Status:** host-side preparation complete; **hardware measurement awaits
  explicit owner reauthorization**. No console operation was performed for this
  task.
- **Owner priority:** restore original SSSV game speed before further extended
  gameplay or freeze-reproduction campaigns.
- **Starting HEAD:** `3ef92673aa8183ca39b10cdd362c18ea5611c068` (clean).
- **Source checkpoints:** `599de86` (instrumentation + R33), `8596fc1` (perf-line
  format fix), `9bdb701` (screen-skip candidate opt-in). Artifact identity below.
- **Classification:** M04 integration priority. This is not an M10 optimisation
  campaign and does not change official M04 acceptance.

---

## 1. Original-speed reference (source-supported)

The pinned matching decompilation is `mkst/sssv` at
`e02cd903909083ad03d18253f7c7c4b37f4b7e4d`. `src.us/core/thread6.c` establishes
the original cadence:

- thread 6 receives a scheduler client message per retrace (`osCreateScheduler`
  with retrace count 1);
- a controller read and game update run only when
  `D_80152EBC < 2 && phi_s1 == 0 && D_80204292 >= gFrameStepDivisor`;
- `gFrameStepDivisor = 1` in the title/menu path (`thread6.c`,
  `overlay1_6384F0.c`, menu cases in `overlay2_7A0DA0.c`);
- gameplay transitions set `gFrameStepDivisor = 2` (`overlay2_7A0DA0.c`,
  `load_smashing_start` and the mission/menu transition cases), i.e. **30 game
  updates/s** for gameplay and **60/s** for title/menu;
- `D_80152EBC` counts submitted frames and is decremented by the scheduler swap
  message, so a slow graphics path directly reduces game-update throughput.

This is a scene-specific reference, not a universal 60 FPS target.

The pinned desktop build is `..\SSSV-upstream\build-m02\SSSVRecompiled.exe`
(18,162,176 B, 2026-10-12 19:12). Its recorded configuration is **not**
original-quality rendering: `graphics.json` has `ar_option=Expand`,
`hr_option=Clamp16x9`, `msaa_option=MSAA2X`, `res_option=Auto`,
`rr_option=Display`, `sssv_2d_sprite_upscaling=Upscaled`. It is therefore used
only as the same-recompiled-code host path, not as a rendering baseline. The
cadence reference above is source-derived and does not depend on that
configuration.

The disposable test save source is the local desktop save
`%LOCALAPPDATA%\SSSVRecompiled\saves\sssv.n64.us.1.0.bin`:
512 B, SHA-256 `2713D2A6B806A9D76EA6A28C4D3F32424F6B510426B43493BC222D0C78C4FB8F`,
`unk8=0`, `lang=2`. A copy is staged at
`out/m04/perf-save/sssv.n64.us.1.0.bin` (gitignored, local-only); the production
save is not read, copied or modified by this task.

---

## 2. Baseline evidence already on record (frozen run 5)

Artifact `F0D463FDE9FC98F99C902AE548F7AC814DF667FF01933D1018BB401EBCFD1073`
(source `f6c6a30`), run `m04-title-play-20261212-1`:

| Measurement | Value |
|---|---|
| Host VI | 117,610 events / 1,961.4 s = **60.0/s** |
| Guest input polls | 14,079 in 1,717.5 s (before the freeze) |
| Display lists | 14,075 `send_dl` + 14,075 ucode hits = **one per guest update** |
| Title gate | 102,475 ms (first presentation) |
| Title timer timeout | gate -> `intro 3 -> 1` at 300,758 ms = **198.3 s** for a 1,885-tick timer |
| Original title timeout | 1,885 / 60 Hz = **31.4 s** |
| Title slowdown | **6.3x slower** than the source cadence |
| First level | 1,072,708 ms; level active to 1,716,277 ms |
| In-level polls | 9,794 -> 14,055 over 640.5 s = **6.65 updates/s** |
| Original gameplay cadence | 30/s (divisor 2) |
| Gameplay slowdown | **4.5x slower** than the source cadence |
| Freeze | polls stop at 14,079 / 1,717,549 ms; VI and timer heartbeat continue |

The title sequence loops by design (the 1,885-tick title timer expired before
the owner pressed Start), so the 1,037.6 s "second gate" is not a performance
measurement. The 102.4 s first gate matches the bounded run 4 result (104.7 s).

Frozen run 4 (`4AE6948D...`) shows the same state-dependent range at the title
(5 s windows 2.3-19.8 updates/s) and reaches `level=1` at 257.8 s; its 480 s
bound is clean. Run 5's 5 s windows span 0.4-19.8/s including startup; the
recurring 10.0/s mode is at most 30 s consecutive, not a long plateau. In the
last 1.27 s before the freeze the count jumps from 14,055 to 14,079
(**18.9 polls/s**), so the freeze is not a simple monotonic slowdown into zero.
These are state-specific guest-update rates, not FPS. The 6.3x/4.5x figures come
from the pre-correction artifact, which wrote three log lines per display list
through an unbuffered SD file; treat them as an upper bound on the deficit
until the new `[perf]` artifact is measured.

The host timer heartbeat (`gfx=`) is ~62/s and is **not** a frame rate; the
`[diag]` `vi=` counter is the host VI rate. Neither is guest FPS.

---

## 3. Build and configuration verification (host)

Actual compile commands from `out/m04-perf-build/compile_commands.json`:

| Unit | Effective flags |
|---|---|
| `ultramodern/src/events.cpp` | `-O2 -g -DNDEBUG -std=c++20 -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE` |
| `RecompiledFuncs/funcs_0.c` | `-O2 -g -DNDEBUG -std=gnu17 ... -fno-strict-aliasing` |
| `RT64 hle/rt64_state.cpp` | `-O2 -g -DNDEBUG -std=gnu++17 ...` |
| `sssvnx-game src/main.cpp` | `-O2 -g -DNDEBUG -std=gnu++20 ...` |
| `src/runtime_adapter.cpp` | same as `main.cpp` |

`CMAKE_BUILD_TYPE=RelWithDebInfo`; no sanitizer, `-O0`, or assertion-enabled
production unit was found. `NDEBUG=1` is a target definition for the game,
runtime and RT64 units. This rules out an unoptimised/debug production build as
the primary cause.

Effective RT64 configuration in `switch/game/src/runtime_adapter.cpp`
(`setApplicationUserConfig` plus deterministic overrides):

- resolution `Manual`, multiplier **1** (original internal scale);
- `downsampleMultiplier=1`, antialiasing `None`, internal colour `Standard`;
- filtering `Nearest`, display buffering `Triple`;
- `refreshRate` comes from the Runtime config (`Original` in the tested runs);
- frame interpolation is not enabled (`targetRate=0` with `Original` refresh);
- `renderToRAM` is left at the pinned RT64 default (`true`); it is **not**
  disabled, because SSSV uses framebuffer-dependent effects;
- developer mode is false; no diagnostic readback buffer in the performance
  configuration.

The stage-0 pipeline-cache evidence remains the T05 measurement (614,552 B;
first pipeline 2.5-3.35 ms vs 6.718 s); this revision has no production Vulkan
pipeline-cache integration. Cold-start shader cost is reported separately from
steady-state cadence.

---

## 4. Host-side corrections in the tested artifact

Artifact **NRO `A7F2568D...`**, ELF `4BE582BB...`, map `BC09A88D...`, built from
`3076df8` with the pinned inputs (Runtime `ca568b6` + patches `0001`-`0005`,
RT64 `9166076` + Switch patches `0001`-`0002`, driver `FF65A74B...`, DXC/shaders
per T06).

1. **R33 fail-closed save isolation.** `switch/game/src/save_path.{h,cpp}`;
   `--save-folder` is created and write-probed before `recomp::start`; the
   entrypoint re-checks the Runtime's actual path and refuses to enter the game
   on a mismatch. Host fixture `tools/m04/save_path_test.cpp`: 20/20 PASS.
2. **Runtime patch 0005** (`docs/m03/patches/0005-...patch`): counts pending
   `ScreenUpdateAction`s and can skip a stale one when a newer one is already
   queued. **Default off**; `--perf-screen-skip=on` is the A/B candidate. It
   never skips `SpTaskAction`, VI/AI messages or SP/DP completions. The newest
   screen update still calls `update_screen()`.
3. **Low-overhead `[perf]` line, once per ~1 s.** Real `send_dl` and
   `update_screen` wall time (including RT64 backpressure), task counts, ucode
   hits/misses, pending/max/dropped screen updates, workload/present cursors,
   swapchain size/rate, shader count and resolution multiplier. Two RT64 patch
   0002 counters split the time inside the workload and present barrier spins
   (`wl_wait_ms`, `pr_wait_ms`); `pr_rate` is the measured present rate, not the
   swapchain target. Pattern adapted from RaceWave46-Switch `d55ef4b`
   `src/rt64_renderer.cpp` (`Wr64SwitchPerfState` /
   `wr64_switch_perf_publish`, verified from the pinned raw source).
4. **Bounded per-task logging.** The first four tasks keep the full
   identity/ucode lines; steady state logs only `[perf]`. The old artifact wrote
   43,083 lines (3.3 MB) in 1,961 s, including three lines per display list,
   through an unbuffered SD file and the nxlink stream.

---

## 5. Measured A/B (2026-12-12, artifact `A7F2568D...`)

Four hardware runs, same NRO/save/input; all `RESULT: PASS`, `failures=0`,
`forced=0`, `grace=0`, `APP_EXIT=clean`, on-card hash match. Full table:
`out/frozen/m04-perf-20261212/hardware-results.md`.

| Scene | Skip | DL/s | DL ms mean / median | Screen calls/s | Screen ms | wl wait | pr wait | pend | dropped/s | Presents/s |
|---|---|---|---|---|---|---|---|---|---|---|
| title | off | 10.44 | 87.3 / 83.7 | 63.5 | 0.198 | 0 | 0 | 4.37 | 0 | 9.87 |
| title | on | 10.36 | 87.3 / 84.7 | 20.9 | 0.213 | 0 | 0 | 4.36 | 42.2 | 9.83 |
| level/menu | off | 10.81 | 124.0 / 153.3 | 65.8 | 1.29 | 0 | 1.08 | 10.15 | 0 | 10.29 |
| level/menu | on | 10.76 | 131.8 / 159.0 | 21.5 | 4.82 | 0 | 4.60 | 9.56 | 44.2 | 10.24 |

The title game-update rate from the game's own timer is **9.863/s (off)** and
**9.860/s (on)** — identical. The steady level tail is ~6 display lists/s with
~150-160 ms per display list in both arms.

**Conclusion (2026-12-12, corrected 2026-12-13):** the ScreenUpdateAction
backlog is not the bottleneck. The gfx thread drains ~60 updates/s at ~0.2 ms
each; skipping 30-44/s changes neither the display-list rate nor the game speed.
Neither barrier spin is material (`wl_wait=0`, `pr_wait` ≤ ~4.6 ms vs 150 ms of
`send_dl`). The guest waits for `dp_complete`, which is sent only after
`send_dl` returns. **`send_dl` wall time dominates**, but the earlier claim that
this is "CPU-side work" is withdrawn: the interval contains a synchronous GPU
submit and fence wait plus the native copy. The reference skip is **refuted for
this build and must stay off**.

Cold start is separate: the first display list took 21.6-21.8 s in all four
runs (uber-pipeline creation). That is not steady-state gameplay.

**Next measurement (superseded 2026-12-13):** the `dlCpuProfiler` average cannot
split parse/finalize because it ends inside `fullSync` and spans the GPU path.
The replacement is the 48-slot `[r64]`/`[r64fb]` measurement in
[`performance-dl1.md`](performance-dl1.md) §4 and the single prepared hardware
run in §7. Do not enable the skip again as a performance fix.

---

## 6. Hardware experiment method (executed 2026-12-12)

Shortest meaningful windows; one artifact; exclusive device lock; no
unbounded run; no `--seconds=0`. Executed 2026-12-12 after explicit owner
authorization; the four actual runs and the measured table are in
`out/frozen/m04-perf-20261212/hardware-results.md`.

| Run | Purpose | Args |
|---|---|---|
| R1 | Title baseline, skip off | `--seconds=150 --no-readback --task-grace=0 --save-folder=m04-perf-20261212 --perf-screen-skip=off --run-id=m04-perf-title-off-<stamp>` |
| R2 | Title candidate, skip on | same + `--perf-screen-skip=on --run-id=m04-perf-title-on-<stamp>` |
| R3 | Gameplay baseline, skip off | state-guided Start at `TITLE_GATE_OPEN`, 300 s, `--perf-screen-skip=off --run-id=m04-perf-play-off-<stamp>` |
| R4 | Gameplay candidate, skip on | same + `--perf-screen-skip=on --run-id=m04-perf-play-on-<stamp>` |

Both scenes are measured in both arms: a title-only result does not establish
the state the owner actually plays, and a gameplay run gated on title
improvement would be circular. The existing `tools/m04/title_gate_run.py` gains
a `--screen-skip on|off` argument so the same state-guided input drives R3/R4.
The title runs need only the neutral-stick pre-attach; gameplay uses the
existing `TITLE_GATE_OPEN` trigger.

Record for every run: run order (warm/cold), NRO/ELF/map hashes and on-card
hash, patch 0005/RT64 0002 hashes, Runtime/RT64 pins, save hash + folder, exact
argv, read-only SD free space and any available clock/temperature observation,
and the `[perf]`/`[diag]` window boundaries. Do not change clocks, voltage or
fan state. A single R1/R2 pair is not enough for a small effect; if the delta is
within noise, repeat with reversed order.

Analysis:
- `pend`/`pmax_t`: queue backlog. `drop_n`/`drop_t`: skipped updates.
- `screen_n + drop_n` vs 60/s: whether the gfx thread drains the VI producer.
- `dl_n` skip on vs off: whether the skip changes guest throughput.
- `wl_wait_ms`/`pr_wait_ms`: barrier backpressure vs CPU/GPU work.
- `pr_rate`: measured presents/s, not `swap@rate`.
- Title timer and level `[diag]` polls: the scene-specific game-speed ratio.
- `screen_ms` excludes skipped updates; `pr_wait_ms` is divided by processed
  updates and is therefore an upper bound on the per-present wait.

Recovery uses the existing HOME/close/netloader path; no raw TCP; input is
cleared after every run. The disposable save is uploaded to
`/switch/sssvnx-game/saves/m04-perf-20261212/sssv.n64.us.1.0.bin` and its hash
verified; the production save path is rejected by the prepared runner.

Acceptance is measured against the source cadence (60 title/menu, 30 gameplay),
not host VI and not input polls alone. Guest FPS is never derived from host VI.

---

## 7. Disposition

| Item | Status |
|---|---|
| PERF-0 safe baseline | R33 fixed and host-tested 20/20; hardware isolation path used; production save untouched |
| PERF-1 reference | source-supported: 60 updates/s title/menu, 30/s gameplay; title timer 1,885 ticks = 31.4 s |
| PERF-2 configuration | build `-O2 -DNDEBUG`; RT64 1x/None/Original confirmed; logging bounded; no unoptimised production unit |
| PERF-3 critical path | **PASS for wall-time localization (corrected 2026-12-13):** `send_dl` wall time dominates (~87 ms title, ~150 ms level); `wl_wait=0`; `screen_ms≈0.2`; `pr_wait≤4.6`. The CPU/blocking/GPU split was **not** measured; `send_dl` contains the synchronous framebuffer submit/fence. Phase II instrumentation NRO `563E9D6D...` is host-ready; hardware NOT PERFORMED |
| PERF-4 correction | **candidate refuted:** the reference stale-screen-update skip changes neither `dl_n` nor the title/level rate; it must stay off. No confirmed correction yet |
| PERF-5 original speed | **NOT ACHIEVED:** title 9.86/s vs 60/s (~6.1x slow); steady level ~6/s vs 30/s (~5x slow) |
| PERF-6 pacing | **PARTIAL:** no persistent stutter observed in the short windows; cold-start first DL 21.6-21.8 s; all four runs clean |
| PERF-7 rendering/gameplay | **PASS within tested scope:** real title/menu/level, four clean runs, no Vulkan/device-loss failures reported |
| PERF-8 persistence/lifecycle | **PASS within tested scope:** all four `RESULT: PASS`, `APP_EXIT=clean`, `forced=0`, `grace=0`, HIL PASS, on-card hash match |
| PERF-9 evidence/reviews | artifact/run evidence frozen; required ECC reviews obtained; provenance/repro section recorded |
| Gameplay freeze | not investigated in this phase; remains unresolved and separate |
