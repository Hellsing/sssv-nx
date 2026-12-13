# M04 performance recovery III - native single-pass rendering (2026-12-13)

- **Status:** implementation complete on the host; hardware measurement follows
  in section 8. Original speed remains **BLOCKED** until the measured numbers in
  section 9 say otherwise.
- **Scope:** remove the redundant second full-scene render while keeping
  `framebuffer.renderToRAM = true`, the genuine native framebuffer render, the
  per-frame colour/depth copy and the original VI semantics; then dispose of the
  RT64 idle-work workaround and establish the actual shader path.
- **Starting HEAD:** `06e2ccaac3526827faee1c7f5136836f8b7a1525` (clean tree).
- **Not** a new renderer, not a driver change, not a master-plan replacement.

---

## 1. What the previous phase established

Baseline artifact `563E9D6D...`, run `m04-dl1-20261213-2`, steady level
170-182 s: `send_dl` **188.8 ms**, `framebufferGraphicsWorker->wait()`
**180.7 ms**, native framebuffer GPU **64.6 ms**, workload-renderer GPU
**63.6 ms**, CPU inside `send_dl` ~4-5 ms (<3 %). The interpreter exclusive cost
is 2.3 ms. The dominant path is the synchronous GPU fence wait behind two full
scene renders. Detail: [`performance-dl1.md`](performance-dl1.md) §10.

The render-to-RAM-off diagnostic (`EB808729...`) reached ~58 ms / 13-14 DL/s but
is **not** production: the original transition reads the colour framebuffer from
RDRAM and can read it on the first frame after its trigger.

---

## 2. Verified RT64 source facts (pinned `9166076c...`)

All line numbers refer to the staged tree `out/rt64-frame-sp/src`.

| Fact | Evidence |
|---|---|
| The pinned switch is a plain macro default | `hle/rt64_workload_queue.cpp:25` `#define ENABLE_HIGH_RESOLUTION_RENDERER 1` |
| The whole body of `threadRenderFrame` is inside it | opens at `:319`, closes at `:902`; declaration `:314-317` |
| Workload administration is **outside** it | `renderThreadLoop` `:919-1215` |
| The present dependency is satisfied outside it | `ext.presentQueue->waitForPresentId(workload.presentId)` `:945`; present release `:1165-1167` `threadAdvanceWorkloadId` |
| Barrier and config advancement are outside it | `threadConfigurationValidate()` `:1203`, `threadAdvanceBarrier()` `:1205-1207` |
| Frame matching only runs with a target rate or RT | `requiresFrameMatching = (targetRate > 0) || raytracingEnabled` `:1014`; `Original` refresh means `targetRate = 0` `:252-255` |
| Texture-cache lock is balanced inside the skipped body | `incrementLock()` `:660`, `decrementLock()` `:929` (both inside `threadRenderFrame`); `State::fullSync` has its own balanced pair `hle/rt64_state.cpp:1679/1756` |
| `viewRDRAM` is a default-false public atomic | `hle/rt64_present_queue.h:52` |
| `viewRDRAM` skips the render-target lookup | `hle/rt64_present_queue.cpp:165` `if (!viewRDRAM) viFb = fbManager.find(...)` |
| The RDRAM path uploads `Present::storage` 1:1 | `rt64_present_queue.cpp:241-278`: scratch framebuffer, `readChangeFromBytes(..., G_IM_FMT_RGBA, present.storage.data(), ...)`, `copyFromChanges` |
| `Present::storage` is the guest-visible RDRAM framebuffer | `hle/rt64_state.cpp:2115-2122`: `memcpy(present.storage.data(), &RDRAM[screenFbAddress], screenFbBytes)` for `screenFbSiz >= G_IM_SIZ_16b` |
| Early present is disabled when `viewRDRAM` is set | `rt64_state.cpp:1958`, `:2044` `presentEarly = !viewRDRAM && ...` |
| A present is still queued for the RDRAM view | `rt64_state.cpp:2126` advances on `viDifferent \|\| fbChangesMade \|\| screenChangesMade` |
| Idle work defaults **on** upstream | `common/rt64_user_configuration.cpp:87` `idleWorkActive = true`; applied to `idleActive` on the first config update `rt64_workload_queue.cpp:300` |
| Idle thread submits a 1x1x1 compute and waits | `rt64_workload_queue.cpp:1217-1261` |
| Specialized shaders use precompiled SPIR-V + `respv`, not DXC, on Switch | `render/rt64_raster_shader_cache.cpp:9, 81-91` (compiler only under `_WIN32`), `render/rt64_raster_shader.cpp:101-138` (`respv::Optimizer::run` -> `createShader`) |
| Selection is per draw with an ubershader fallback | `render/rt64_framebuffer_renderer.cpp:1610-1620` |

---

## 3. Why `viewRDRAM` alone is not the change

`PresentQueue::threadPresent` reads `viewRDRAM`; `WorkloadQueue` does not. With
`viewRDRAM = true` but the high-resolution renderer still enabled, RT64 would
render the scene twice **and** present the RDRAM copy. The candidate therefore
needs both switches together:

```
framebuffer.renderToRAM = true          (unchanged, RT64 default)
PresentQueue::viewRDRAM = true          (existing RDRAM presentation path)
secondary full scene render             disabled through the existing
                                        ENABLE_HIGH_RESOLUTION_RENDERER block
internal resolution 1x, MSAA None, Original refresh, no interpolation
```

---

## 4. Implementation

### 4.1 RT64 patch `0004-rt64-single-pass-candidate.patch`

SHA-256 `37DAB9899D2F682DCCB9E9E9CDB0175A1ACF8AF60C1A9F2649636602C67B6675`.

1. `ENABLE_HIGH_RESOLUTION_RENDERER` is now wrapped in `#ifndef`, so the
   upstream default stays `1` and a build definition can select `0`
   (`-DENABLE_HIGH_RESOLUTION_RENDERER=0`).
2. A one-shot run-time selection of the same removal:
   `sssvnx_rt64_set_single_pass(bool)` is accepted only **before** the render
   threads start (`WorkloadQueue::setup` sets `g_sssvnx_render_threads_started`);
   a later call is ignored. There is no mid-session switch.
3. `threadRenderFrame` returns immediately when the mode is set. Everything
   outside the `#if` block in `renderThreadLoop` still runs: workload-id
   advancement, barrier cursor, configuration validation, present dependency and
   slot release.
4. `sssvnx_rt64_high_resolution_renderer_compiled()` reports the macro actually
   compiled into the binary.
5. The existing RDRAM present path is guarded against an empty `Present::storage`
   buffer (a visible VI that is not a 16/32-bit framebuffer). It keeps the
   previous target instead of reading a null pointer; the SSSV 16-bit VI never
   takes this branch.
6. Measurement-only counters (below). No ordering, lifetime or rendering change
   happens unless the mode is selected.

### 4.2 Adapter (`switch/game/src/runtime_adapter.{h,cpp}`)

- `--perf-single-pass=on|off` (default off) and `--perf-idle-work=on|off`
  (default on, upstream behaviour).
- The mode is decided before `Application::setup()`; `viewRDRAM` is set
  immediately after a successful setup and before the first display list.
- **Fail-closed compatibility check**: single-pass is rejected (and logged) if
  the configuration is not `Manual` resolution with multiplier 1,
  `downsampleMultiplier` 1, `Antialiasing::None`,
  `InternalColorFormat::Standard`, `RefreshRate::Original` and developer mode
  off. A rejected request keeps the full renderer, which can always display.
- `userConfig.idleWorkActive` is set from the command line before setup, so the
  existing configuration path applies it; the effective value is published.

### 4.3 Runner (`tools/m04/title_gate_run.py`)

`--single-pass on|off` and `--idle-work on|off` are forwarded to the application
argv and recorded in `title_gate_summary.json`.

---

## 5. Instrumentation added

New read-and-reset slots in the existing patch-0003 mechanism (no new logging in
the hot path):

| Slot | Meaning |
|---|---|
| `WL_RENDER_N` | actual secondary full-scene renders |
| `WL_SKIP_N` | workloads that skipped the secondary render |
| `IDLE_N`, `IDLE_NS` | artificial idle submissions and their fence wait |
| `PRESENT_N`, `PRESENT_NS` | VI present events processed and their wall time |
| `PRESENT_RDRAM_N` | presents served by the RDRAM storage path |
| `SCREEN_COPY_N` | `updateScreen` storage copies (VI visible) |
| `SCREEN_CHANGE_N` | copies whose content hash changed |
| `SCREEN_NONZERO_N`, `SCREEN_SAMPLE_N` | non-zero samples of exactly the bytes the RDRAM path uploads (1024 samples) |
| `SHADER_SUBMIT_N` | unique specialized shader descriptions queued |
| `SHADER_CREATED_N` | specialized pipelines created |
| `RASTER_SPEC_DRAW_N`, `RASTER_UBER_DRAW_N` | raster draws by actual pipeline selection |

`[perf]` gains `sp=` (effective single-pass), `vr=` (effective `viewRDRAM`),
`idl=` (effective idle-work config) and `hrr=` (compiled high-resolution
renderer). `[r64fb]` gains `wlr_n wls_n idle_n idle_ms prs_n prs_ms prd_n scr_n
scr_chg scr_nz sh_sub sh_new dspec dube`.

GPU timestamp validity rules from `performance-dl1.md` §4.1 still apply
(`gpu_n == rs_n`, no `vkGetQueryPoolResults failed`).

---

## 6. Invariants the candidate must keep

- `r2r_n == fs_n`, `ext_n == 0` (renderToRAM stays the effective global default).
- `rs_n > 0` and `gpu_n == rs_n` (the genuine native framebuffer render runs).
- `wlr_n == 0`, `wls_n` tracks the workload count, `wl_gpu_n == 0` (the secondary
  scene render is gone from GPU execution).
- `prd_n == prs_n` (every present uses the RDRAM path).
- `scr_nz > 0` and `scr_chg` advancing (the presented bytes have content and
  change).
- No `VK_ERROR_DEVICE_LOST`, no new Vulkan error, `APP_EXIT=clean`, `failures=0`.
- Title gate -> Start -> overlay0 -> `level=1` still reached.

---

## 7. Decision rules

1. The secondary render is **proven removed** only with `wlr_n == 0` and
   `wl_gpu_n == 0` while `wls_n` equals the workload count.
2. The native render is **proven retained** only with `rs_n > 0` and a valid
   `gpu_n`.
3. A speed result is reported as the measured game-update ratio against the
   source cadence (60 title/menu, 30 gameplay); never from host VI or present
   counts.
4. Idle work is judged by a controlled comparison on the same artifact. If it
   does not help, it is not kept.
5. Shader-path conclusions require `dspec`/`dube` and the created count, not the
   `ENABLE_OPTIMIZED_SHADER_GENERATION` macro alone.

---

## 8. Hardware plan (bounded, same artifact)

| Run | Arguments | Purpose |
|---|---|---|
| R1 | `--perf-single-pass=off --perf-idle-work=on` | full-renderer reference on this artifact |
| R2 | `--perf-single-pass=off --perf-idle-work=off` | idle-work lever alone |
| R3 | `--perf-single-pass=on --perf-idle-work=off` | single-pass candidate |
| R4 | only if R3 needs confirmation | repeat the best correct configuration |

Same ROM revision, same disposable save `2713D2A6...`, same isolated folder,
same state-guided runner, 300 s watchdog, `/switch/sssvnx-perf/`, handheld.

---

## 9. Measured results (hardware, 2026-12-13)

All runs used artifact `C07DF972...`, the disposable save `2713D2A6...`, the
isolated folder `m04-sp-20261213`, the state-guided runner, `/switch/sssvnx-perf/`
and a handheld console. Every run that reached its watchdog ended
`RESULT: PASS`, `APP_EXIT=clean`, `failures=0`, on-card hash match, netloader
restored. Evidence: `out/frozen/m04-sp-20261213/runs/`.

| Run | Configuration | Outcome |
|---|---|---|
| R1 | full renderer, idle on | clean; title 94.4 s, level 106.5 s |
| R2 | full renderer, **idle off** | **FAIL** - GPU stall, guest stopped at 205 s, console needed a hard power cycle |
| R3 | single-pass, idle on | clean exit, but guest stalled at the title exit |
| R3b | single-pass, idle on (repeat) | clean; level 100.6 s, played to 295 s |
| R4 | single-pass, idle on, 200 s, owner watching | clean exit; guest stalled at the title exit; owner reports a frozen/black screen |

### 9.1 Invariants (single-pass runs)

| Invariant | R3 / R3b / R4 |
|---|---|
| `sp=1`, `vr=1`, `idl=1`, `hrr=1`, `rtram=1` | yes, from the `[perf]` mode fields |
| secondary scene render gone | `wlr_n = 0`, `wls_n > 0`, `wl_gpu_ms = 0` |
| native framebuffer render retained | `rs_n > 0`, `exec_n = rs_n`, `gpu_n = rs_n` |
| RDRAM VI path used | `prd_n = prs_n` (e.g. 960/961) |
| presented bytes have content | `scr_nz ≈ 0.936-1.000` |
| render-to-RAM contract | `r2r_n = fs_n`, `ext_n = 0` |
| Vulkan | no device loss, no new error |

### 9.2 Title (matched scene family, medians over all title windows)

| Metric | R1 full renderer | R3 single-pass |
|---|---|---|
| `dl_ms` | 52.48 | **35.03** |
| display lists/s | 19.05 | **28.55** |
| native render GPU | 19.29 ms | 19.25 ms |
| secondary render GPU | 18.54 ms | **0** |
| fence wait | 48.23 ms | 31.36 ms |
| presents via RDRAM | 0 / 986 | **960 / 961** |

The native render is unchanged; the whole gain comes from removing the second
pass and its queue share.

### 9.3 Level (R3b versus R1)

| Metric | R1 (106.5-295 s) | R3b (100.6-295 s) |
|---|---|---|
| `dl_ms` median | 152.28 | **83.78** |
| display lists/s from the median | 6.57 | **11.94** |
| native render GPU | 58.54 ms | 52.55 ms |
| secondary render GPU | 57.58 ms | 0 |

R3b's healthy windows run at **6.7-29 ms per display list (20-28 DL/s)**, i.e.
at or near the 30/s source cadence. The level median is dragged down by
periodic heavy effect batches: a single display list with 54-56 framebuffer
pairs takes ~1.8 s of GPU time and ~3.0 s of fence wait. The per-pair cost is
unchanged - R1 shows ~33 ms per pair for 8-pair batches, R3b shows ~33 ms per
pair for 54-pair batches - only the batch size grew. Do not present the
level-wide median as steady-state speed.

### 9.4 Defect: guest stall at the title exit

| Run | `TITLE_GATE_OPEN` | `intro 3->10` | last guest poll | state at the stall |
|---|---|---|---|---|
| R3 | 78.667 s | 78.958 s | 1120 at 80.167 s | `intro=10 count=1` |
| R4 | 78.748 s | 79.222 s | 1123 at 80.431 s | `intro=10 count=1` |
| R3b | 89.084 s | 89.376 s | continues to 3789 | reached `level=1` at 100.570 s |
| R1 (full) | 94.446 s | 94.959 s | continues to 3068 | reached `level=1` at 106.477 s |

In R3/R4 the guest stops submitting display lists 1.2-1.9 s after the title
exit, at the same guest state. The host side stays healthy: the gfx thread keeps
processing ~61 screen updates/s, `pend` is 0, the present rate is 0 only because
no new VI state is queued, and the application still exits cleanly at its
watchdog. This is a **blocked guest**, not a crash and not a GPU hang.

R3b shows the same state passes through normally, so the stall is **timing
dependent (2 of 3 single-pass runs)**. It is attributed to the candidate because
the full-renderer configuration passed this exact state in R1 today and in every
earlier run recorded in this project, while single-pass is the only changed
variable. The precise blocked call is **not localized**; no guest state was
patched, and the full-renderer path was not altered.

### 9.5 Idle work (PERF-SP4)

R2 is the controlled comparison: same artifact, save and input, only
`--perf-idle-work=off`. Title windows were identical to R1 (e.g. 19.05 vs 19.05
DL/s), so the flag was active and inert while the GPU was saturated. After the
heavy phase began the GPU degraded: `screen_ms` 0.2 -> 8.7/15.7 ms, display-list
spikes of 517-674 ms, then 3.2 s and 6.5 s display lists, guest polls stopped at
205 s, and the OS stopped answering HOME. Recovery required a hard power cycle.
Full record: `out/frozen/m04-sp-20261213/incident-r2-idle-off-freeze.md`.

**Disposition:** keep the upstream `idleWorkActive = true`. The desktop
workaround is load-bearing on this handheld NVK configuration. In single-pass
mode the idle thread becomes much more active (up to ~800 submissions/s of
~0.26 ms because the workload worker is free); that is recorded as an
inefficiency, not a correctness problem, and is not a reason to disable it.

### 9.6 Shader path (PERF-SP5)

Whole-run counters on R1 (`C07DF972...`, full renderer): 74 unique specialized
descriptions submitted, **1** pipeline created, 552 draws (0.04 %) using the
specialized pipeline and 1,412,804 draws (99.96 %) on the ubershader. The single
creation happened in the cold-start window; submissions continued for the whole
run and never produced a second pipeline, so the one compilation thread stalls
inside its second attempt. The split between `respv::Optimizer::run` and
`vkCreateGraphicsPipelines` is **not measured**, so no fix is proposed and no
specialized-shader performance is claimed. The ubershader fallback is correct.

---

## 10. Disposition

| Predicate | Status | Evidence |
|---|---|---|
| PERF-SP1 existing mechanism integration | **PASS** | patch 0004; `sp/vr/hrr/idl` reported per window; `ENABLE_HIGH_RESOLUTION_RENDERER` block is the only thing removed |
| PERF-SP2 single full-scene render | **PASS** | `wlr_n=0`, `wls_n>0`, `wl_gpu=0`, `rs_n>0`, `gpu_n=rs_n`, `prd_n=prs_n` |
| PERF-SP3 framebuffer correctness | **PARTIAL / REGRESSION** | RDRAM path and content proven (`prd_n=prs_n`, `scr_nz≈1`), but the guest stalls at the title exit in 2 of 3 runs and no owner observation of the level in single-pass exists |
| PERF-SP4 idle-work disposition | **PASS** | R2 controlled comparison; keep idle work on; incident record |
| PERF-SP5 shader path disposition | **PARTIAL** | usage established (0.04 % specialized); compilation stall precisely documented, not fixed |
| PERF-SP6 original-speed recovery | **PARTIAL / BLOCKED** | title 19.05 -> 28.55 DL/s (1.5x); level 6.57 -> 11.94 DL/s overall with healthy windows at 20-28 DL/s; still below 30/s and not shippable |

**Native single-pass rendering: PARTIAL.** The mechanism is correct and
materially faster, but the title-exit stall is a progression regression and
blocks acceptance. **Original game speed: BLOCKED.** M04 remains `ACTIVE`.

---

## 11. Next exact action (superseded by §12 — see there)

1. ~~Localize the title-exit stall~~ **Done in §12: root-caused to the guest
   drain `func_8012A400` zeroing `D_80152EBC` with a frame in flight; the
   smallest accounting correction is verified in a local diagnostic artifact.**
2. Only after that, re-measure the level with matched level-relative windows and
   decide whether the heavy multi-pair batches need their own treatment.
3. Separately, instrument the shader compilation attempt (pop -> `respv` ->
   `vkCreateGraphicsPipelines`) before proposing any specialized-shader change.
   The read-only audit in §12.4 already shows `waitForAll` is unreachable here.
4. Do not re-test `--perf-idle-work=off`.

---

## 12. Title-exit stall: reproduced and localized (2026-12-13, later session)

Full record: [`transition-trace.md`](transition-trace.md). Frozen:
`out/frozen/m04-sp-trace-20261213/`.

### 12.1 Instrumentation

Runtime patch `0006` (`E1FE0DF2…BCD5FA`) adds a bounded transition trace: message
queues (dispatch, acknowledgement, scheduler client, `sc->cmdQ`, `sc->interruptQ`,
PI completion, SI event), SI round trip, graphics task boundaries
(`TASK_ENQ`/`TASK_DEQ`/`SP_GFX`/`DP_GFX`/`DL_IN`/`DL_OUT`), overlay PI DMA, and a
60 Hz raw guest-state line. Marking is lock-free and performs no I/O; the ring is
dumped once after the window. Off by default; `--trace-transition=on` arms it.

### 12.2 Runs (same save `2713D2A6…`, isolated folder, handheld, idle work on)

| Run | Configuration | Outcome |
|---|---|---|
| r5 | single-pass, trace v1 | passed to gameplay |
| r6 | single-pass, trace v2 | passed to gameplay |
| r7 | single-pass, trace v3 | **STALL** `D_80152EBC=65534`, overlay not yet switched |
| r8 | **full renderer** (control) | passed |
| r9 | single-pass, trace v4 | **STALL** `D_80152EBC=65535`, overlay switched |
| r10 | single-pass, trace v5 | **STALL** `D_80152EBC=65535`, overlay switched |
| r11b | single-pass, gate-armed trace, baseline accounting | **STALL** wrap at 79692; no level; `dl_n=0` to the watchdog |
| r12 | same, local guest accounting correction | **PASS through the title exit**; overlay 2 at 80300, level 1 at 90005, `imode=0` |

All runs `APP_EXIT=clean`, `forced=0`, `grace=0`, on-card hash match, netloader
restored. The runner reports `verdict: PASS` for stalled runs too; that verdict
is a launch/identity/exit predicate, not a progression predicate.

### 12.3 Root cause (corrected 2026-12-13, later)

The earlier "four starts for three posts" reading is **withdrawn**. It counted
only posts inside the trace window; the 79927 start is a pre-window fc1 post,
and the repeating `8019E728`/`80162B38` pointers are the two double-buffered
FrameContexts, not duplicate generations. The runtime is balanced (four `ENQ` =
four `DEQ` = four `SP_GFX` = four `DP_GFX`).

The failing agent is the guest title-exit drain `func_8012A400`, called on the
title-screen Start press. It consumes up to four client-queue messages, breaks
on the first type-2 done, and then executes an unconditional
`D_80152EBC = 0` without inspecting `curRSPTask`, `curRDPTask` or the gfx list.
A gate-armed run (`m04-sp-drain-r11b-20261213-1`) observed the drain receiving
**four retrace messages and zero done messages** (78364/78381/78397/78414) while
an fc0 frame task was still in flight; the zeroing discarded that frame's
increment. The counter then read 0 with one frame outstanding, the gate admitted
a third task (reusing the live fc1 OSScTask and display list), and the last
legitimate done wrapped 0 → 65535 at 79692.

The smallest correction — subtract the type-2 completions the drain actually
consumed instead of zeroing — was verified in a local diagnostic artifact
(`m04-sp-drain-r12-fix-20261213-1`): the counter stays 1 after the same
four-retrace drain, no wrap occurs, the title exit completes (overlay 2 at
80300) and level 1 is reached at 90005 with `imode=0` and healthy `dl_n`. The
correction is **not committed**: it is generated game code, outside this
repository's permitted content.

### 12.4 Disposition

| Item | Status |
|---|---|
| Stall reproduced under instrumentation | **PASS** — 3 of 6 bounded runs |
| Blocked-call hypothesis | **REFUTED** — the guest is gated, not blocked |
| Runtime completion accounting | **BALANCED** — one SP and one DP per dequeued task |
| Duplicate graphics-task start | **REFUTED** — 4 starts = 4 accepted posts (one pre-window) |
| Early-SP candidate / patch 0007 | **REJECTED** — cannot affect the guest zero store; the reference publishes SP before `send_dl` deliberately |
| Root cause | **FOUND** — `func_8012A400` zeroes `D_80152EBC` with a frame in flight (four retraces, no done) |
| Shader cache as a cause | **REFUTED for this build** — `waitForAll` unreachable (`State::inspect` is compiled out on Switch, no `set_graphics_config` caller), worker cannot block the guest |
| Source fix | **CORRECTED & VERIFIED LOCALLY; NOT LANDED** — guest-code accounting patch; owner decision on a game-code `RECOMP_PATCH` required |
| Single-pass candidate | **PARTIAL** — the mechanism is explained and the correction works, but it is not shippable without the game patch; full renderer remains the baseline |

