# M04 performance recovery II - nested display-list timing (2026-12-13)

- **Status:** host instrumentation and two bounded hardware runs complete.
  Baseline is clean; the render-to-RAM-off run is a controlled **diagnostic**,
  not production. Original speed remains **BLOCKED**.
- **Purpose:** localize the dominant phase inside `send_dl`; then test the
  smallest source-supported lever. The baseline shows the dominant cost is the
  GPU fence wait, not CPU work; the diagnostic confirms the lever but cannot
  reach 30/s and violates the per-frame colour-copy contract.
- **Official M04 status:** `ACTIVE`. Original speed remains **BLOCKED**. This is
  a diagnostic phase, not a production correction.

---

## 1. Repository and dependency state

| Item | Value |
|---|---|
| Starting HEAD | `b17f1bfedfc43cf164804ebeafe99ea5057766ed` |
| Working branch | `main` |
| RT64 pin | `9166076c81de25c45b6f87eda32c83a4e627d0b2` (`Cellenseres/rt64`, MIT) |
| N64ModernRuntime pin | `ca568b6ad79b9029d14077f0c3ffa757727c5559` + patches 0001-0005 |
| SSSV_Recomp pin | `a4dbfe40e205bd804c76db62227e94f6d5858a9b` |
| Matching decompilation | `mkst/sssv` `e02cd903909083ad03d18253f7c7c4b37f4b7e4d` |
| ROM | local US 1.0, XXH3-64 `912a068aadb0d0c5`; never committed |
| Driver | Option P `nvk-switch-mesa-25.0.7-r1`, archive SHA `FF65A74B...` |

The previous tested tree `out/rt64-frame-perf/src` (artifact `A7F2568D...`) is
RT64 plus patches 0001 + 0002. The new tree `out/rt64-frame-dl1/src` is the same
content plus patch 0003. The production patch set and its provenance are in
[`switch/experiments/rt64-frame/patches-production/README.md`](../../switch/experiments/rt64-frame/patches-production/README.md).

---

## 2. Instrumented artifact (host build, not hardware-tested)

| Item | SHA-256 |
|---|---|
| NRO | `563E9D6D7D0743D42C1959A026AD2E6A6F89517E554302203ACCD9465309B201` |
| ELF | `69A1E4D38EDAB1649A38EC2D194AB82710105DE915BF70D9A7D5320CA11EEDC8` |
| Linker map | `A438B3510CFD497AD989154B8233B7CB9A68A91BC778515BCBE62F55BD836A43` |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |

- Build tree: `out/m04-dl1-build`, build ID `m04-dl1`,
  `CMAKE_BUILD_TYPE=RelWithDebInfo`.
- Staged RT64: `out/rt64-frame-dl1/src`, manifest hashes
  `0001 c640ba59...`, `0002 e66d9e83...`, `0003 11187d83...`.
- All game/runtime/RT64/adapter units use `-O2 -g -DNDEBUG`; no sanitizer,
  `-O0`, or assertion-enabled production unit.
- The instrumentation adds 48 read-and-reset atomic slots, about 60
  steady-clock reads per display list, and one 2-query timestamp pool with two
  timestamps per synchronous framebuffer batch. No lock, allocation, or logging
  was added to the hot path. The measured numbers are measured **under this
  instrumentation**; they are not a byte-for-byte continuation of `A7F2568D...`.
- Host build result: `265/265` targets linked, 0 errors. The only warnings are
  pre-existing RT64 warnings.

---

## 3. Verified call path and profiler semantics

```
guest thread                gfx thread (Runtime)
```
- `Application::processDisplayLists(..., isHLE=true)` calls
  `Interpreter::processDisplayLists`.
- `Interpreter::processDisplayLists` starts `state->dlCpuProfiler`, calls
  `State::checkRDRAM()`, then interprets the GBI command stream. `G_FULLSYNC`
  (`0xE9`) calls `State::fullSync()`.
- `State::fullSync` ends and logs `dlCpuProfiler` before submitting the
  workload. It restarts the profiler after advancing the workload queue.
- Therefore `dlCpuProfiler.average()` is an **inclusive cross-boundary
  interval**, not an exclusive interpreter measurement. It spans the tail of the
  previous fullSync, the interpreter parse, `checkRDRAM`, and most of the next
  `fullSync`, including the GPU render/fence. It cannot split parse from
  finalize. The previous M04 next-action text that proposed using it this way
  was wrong; this record corrects it.
- `State::fullSync` contains, in order: `flush()`,
  `submitFramebufferPair()`, tile validation/shader submission, draw-data and
  transform uploads, RSP processing, `waitForPipelineCreation()`, optional
  render-to-RDRAM target preparation, per-framebuffer-pair
  `renderAndSynchronize()` batches, `textureCache->evict()`, `hashTracking()`,
  material/light finalization, workload advance, and the tail.
- `renderAndSynchronize` records a command list, calls
  `framebufferGraphicsWorker->execute()`, then `framebufferGraphicsWorker->wait()`
  (a real fence wait), then `Framebuffer::copyNativeToRAM()` (map + memcpy to
  RDRAM). The GPU timestamps bracket the command list; the readback is after the
  existing fence and adds no new wait.
- SSSV emits exactly one `G_FULLSYNC` and one `G_ENDDL` in `end_display_lists`
  (`../SSSV-upstream/patches/graphics_patches.c:781-782`), reproducing the
  original `gDPFullSync` (`thread6.c:433`). One fullSync per display list is the
  expected invariant, verified at run time by `fs_n` vs `ip_n` vs `dl_n`.
- `presentEarly` is **not active**: RT64's default presentation mode is
  `SkipBuffering`, and the pinned Runtime never calls `enable_instant_present()`
  (the adapter's hook is dead code in this build). This matters because the
  `updateScreen(entry.vi, true)` path inside `fullSync` is therefore not taken.

---

## 4. Nested timing slots (`[r64]` / `[r64fb]`)

All slots are relaxed `std::atomic<uint64_t>`; the gfx thread writes all except
the workload slots, which the workload thread writes. The adapter reads and
resets every slot once per ~1 s. Window-boundary partials are possible (one
sample), which is recorded rather than hidden.

### 4.1 Relationships (do not sum overlapping intervals)

- `INTERP` (inclusive) contains `CHECKRDRAM` and `FULLSYNC`; the two children are
  disjoint. `ip_x_ms = (INTERP - CHECKRDRAM - FULLSYNC)` is the interpreter/GBI
  residual. It is printed signed; a negative value would reveal a child outside
  the interpreter scope.
- `CHECKRDRAM` contains `CHECKRDRAM_UPLOAD` when framebuffers changed;
  `cr_ms` is per check, `cr_up_ms` is per actual upload, `cr_fb`/`cr_mb` are per
  check.
- `FULLSYNC` contains `FS_PRE`, `FS_TILEVALIDATE`, `FS_UPLOAD`, `FS_PIPELINE`,
  then either (`FS_TARGETPREP` + `FS_FBLOOP` + ...) or `FS_NONRDRAM`, then
  `FS_EVICT`, `FS_HASH`, `FS_MATERIALS`, `FS_SUBMIT`, `FS_TAIL`.
- `FS_FBLOOP` contains every `FS_TILES` interval, every in-loop `RS_*`
  interval, the mid-loop `renderSetup()` calls, and the trailing
  `renderAndSynchronize`. It is a top-level term for the fullSync residual, not
  a summable sibling of `RS_*`.
- `RS` contains `RS_SETUP` (which contains the nested `RS_TEXWAIT`),
  `RS_RECORD`, `RS_CMDEND`, `RS_UPLOADWAIT`, `RS_EXECUTE`, `RS_WAIT`,
  `RS_QUERY`, and `RS_NATIVECOPY`. `RS_WAIT` is the fence wait; `RS_GPU` is the
  GPU timestamp interval and is not additive with the wait. `RS_WAIT - RS_GPU`
  approximates queue backlog plus signal latency.
- `RS_TAIL` is the trailing end-of-frame batch; `inloop_ms` is derived from
  `RS` minus `RS_TAIL` over the mid-frame batches. `fb_dl` and `sync_dl` are
  framebuffer pairs and mid-frame syncs per display list.
- `other_ms` is the signed fullSync residual after the top-level terms. It is
  not a phase and does not include the nested RS/TILES that are already inside
  `loop_ms`.
- `rs_n = sync_n + fs_n` is expected in the render-to-RDRAM case; `exec_n` should
  equal `rs_n`; `gpu_n == rs_n` is required before making a GPU-time claim.
- `[r64fb]` `wl_wall_ms` is the workload thread's inclusive interval (record +
  submit + fence wait); it is not pure CPU recording.
- `cr_mb` is an approximation from `Framebuffer::RAMBytes`, not the exact
  uploaded byte range. The exact native-copy bytes are `cmb`/`dmb`.
- GPU timestamp validity: Plume's `queryResults()` does not request
  `VK_QUERY_RESULT_WAIT_BIT`; on failure it prints
  `vkGetQueryPoolResults failed` and leaves the previous result array in place.
  Require `gpu_n == rs_n` **and** no such failure line before using `gpu_ms`. A
  zero/absent timestamp is excluded by the strict `ts[1] > ts[0]` check, so
  `gpu_n = 0` means unavailable, not "the GPU did no work".

### 4.2 Denoising and distributions

The adapter prints per-second windows. Only `dl_ms` and `screen_ms` have a max;
the new phases are means. The analysis must therefore use multiple consecutive
windows in one steady scene, not a single window. The first window contains the
cold ubershader pipeline wait (`pipe_ms` of ~21.6 s) and is reported separately.

---

## 5. Original framebuffer contract (verified source)

All CPU-visible framebuffer accesses found in the pinned decompilation are
**transition/menu/title/level-load events**, not steady gameplay. Color is the
real contract; depth has no verified consumer but is entangled with scratch
memory.

### 5.1 CPU color reads

| ID | Site | What it reads | When |
|---|---|---|---|
| R1 | `overlay1_6384F0.c:1313` -> `overlay1_63C310.c:72` `func_80298F1C_63C5BC` | current 320x240 RGBA16 framebuffer -> `D_80302E88+0x62000` (newscaster tile) | title attract timer expiry (`intro 3 -> 10`) |
| R2 | `overlay1_6384F0.c:1521` -> same function | `gFrameContext[D_80152EB8 ^ 1].framebuffer` | title Start press |
| R3 | `core/thread6.c:446` | `memcpy_sssv(src, dst, len)` with `src = gFrameContext[D_80152EB8].framebuffer` (the last rendered image) | every 16-step blackout fade start (`D_80152E9C == 1`), after `func_8012A400()` drains DP completion |
| R4 | `overlay2_6A6500.c:86-89` | same framebuffer-to-framebuffer copy | `LEVEL_PROGRESS_FLAG_64` mission brief |
| R5 | `overlay2_72C680.c:426` | `gFramebuffer` used as compressed level-data staging, not as a framebuffer | level load |
| R6 | `overlay2_72C680.c:1070,1090` | `gFramebuffer` read as collision data after `UnpackRNC` | level load |

### 5.2 CPU color writes

| ID | Site | What it writes | When |
|---|---|---|---|
| W1 | `buffers/main_51D0.c:5-7` | bzero both framebuffers | boot |
| W2 | `overlay2_72C680.c:985-988` | bzero both, then `osViBlack(0)` | level init/transition |
| W3 | R3/R4 destinations | the alternate framebuffer | transitions |
| W4 | `overlay2_72C680.c:1060` | `UnpackRNC` collision data into `gFramebuffer` | level load |

### 5.3 Depth

`gDepthImage` is `0x80100000`; the same address is the game's general
scratch/geometry area (`buffers/unpack.c:4`, `core/segments.c:19,31,45,59`,
`overlay2_7558F0.c:185`, `terrain_map.c:33`). No CPU depth-value read, no depth
texture sample, and no depth combiner use was found. Whether the live level
geometry occupies the first `0x25800` bytes that the RDP depth fill rewrites is
**unresolved**. Do not remove the depth copy on current evidence.

### 5.4 The real ordering contract

`func_8012A400()` (`thread6.c:411-422`) drains the scheduler queue until it sees
a type-2 DP-completion message. The CPU reads R2, R3 and R4 happen immediately
after that drain. The Runtime sends `dp_complete` only after `send_dl` returns,
and RT64's copy-back happens inside `send_dl`. Therefore the color copy must be
complete **before `dp_complete` is delivered**. It is not "every DL because the
renderer wants it"; it is "every frame the guest may read next, and the guest
gives no notice".

### 5.5 Effective render-to-RAM

`State::fullSync` uses

```
extendedRenderToRAMSet ? (extended.renderToRAM != 0)
                       : ext.emulatorConfig->framebuffer.renderToRAM
```

SSSV emits no `G_EX_SETRENDERTORAM` (verified by grep over the pinned patches);
`extended.renderToRAM` stays `UINT8_MAX`; `EmulatorConfiguration` defaults
`framebuffer.renderToRAM = true`; the adapter does not override it. The runtime
proof is `ext_n == 0` and `r2r_n == fs_n` in `[r64fb]`.

`copyWithGPU` is already `true`; it is not a new lever. `syncRequired` can still
be set by framebuffer format changes and tile-copy requirements, so more than one
synchronous batch per display list is possible. `sync_dl` and `tailb_ms` vs
`inloop_ms` measure exactly that.

### 5.6 What suppressing render-to-RAM would break

The title news transition (R1/R2), every scene-change blackout fade (R3), the
mission-brief swap (R4), the fallback present path when RT64 has no tracked GPU
framebuffer, and CPU-to-GPU propagation (W2/W4) because `rdramCheckPending` is
set only inside the `renderToRDRAM` branch. A production correction would have
to keep render-to-RAM at the R1-R4 boundaries and decouple `rdramCheckPending`
from the copy-back before suppressing any steady-state copy. No such correction
is implemented or authorized.

---

## 6. Reference comparison (RaceWave46-Switch)

Verified at `d55ef4b9691529d694fe7357a4e8508e1b4e204e`:

- Its `send_dl` is the same `rsp->reset()` -> `loadUCodeGBI()` ->
  `processDisplayLists()` sequence.
- Its RT64 fork keeps the same `renderToRDRAM` selection, the same
  `framebufferGraphicsWorker->execute(); wait();`, and the same
  `copyNativeToRAM` map/memcpy loop.
- It has **no** timestamp query in the synchronous framebuffer path. Its
  `render_cpu_ms`/`render_gpu_ms` telemetry is the asynchronous presentation
  render, using the same Plume timestamp pool as our pinned RT64.
- It adds Wave Race-specific rendering and an optional UI-filter uploader wait;
  its numbers are therefore not a numeric baseline for SSSV.
- Conclusion: RaceWave46 is a structural reference for the call path and the
  telemetry pattern only. It does not provide a fix for the synchronous copy.

Hardware evidence for the timestamp mechanism: the M03 V03/V04 probes measured
`timestampPeriod = 1.000 ns` and GPU timestamp queries on this Switch/NVK
(`docs/m03/t05/v03-v04-hardware-results.md:149`). The pinned workload path
already uses the same query pool calls.

---

## 7. The one pre-registered hardware experiment

**Authorization:** the four-run A/B authorization was consumed on 2026-12-12.
This run needs fresh explicit owner authorization. No console operation was
performed for this record.

### 7.1 Run

| Field | Value |
|---|---|
| Run ID | `m04-dl1-20261213-1` |
| Artifact | NRO `563E9D6D...` (full hash above) |
| Console NRO path | `/switch/sssvnx-dl1/sssvnx-game.nro` |
| Save | 512 B `2713D2A6B806A9D76EA6A28C4D3F32424F6B510426B43493BC222D0C78C4FB8F` |
| Save folder | isolated `m04-dl1-20261213` |
| Args | `--seconds=300 --no-readback --task-grace=0 --save-folder=m04-dl1-20261213 --perf-screen-skip=off` |
| Input | existing state-guided `TITLE_GATE_OPEN` Start and bounded A taps; no random input |
| Bound | 300 s application watchdog, host timeout bounded; no `--seconds=0` |

Command (after authorization and with the existing HIL/nxlink runner):

```
python tools/m04/title_gate_run.py \
  --nro out/m04-dl1-build/game/sssvnx-game.nro \
  --remote /switch/sssvnx-dl1/sssvnx-game.nro \
  --run-id m04-dl1-20261213-1 \
  --seconds 300 \
  --save-local out/m04/perf-save/sssv.n64.us.1.0.bin \
  --save-remote /switch/sssvnx-game/saves/m04-dl1-20261213/sssv.n64.us.1.0.bin \
  --save-folder m04-dl1-20261213 \
  --expected-nro-sha256 563E9D6D7D0743D42C1959A026AD2E6A6F89517E554302203ACCD9465309B201 \
  --screen-skip off
```

The runner's actual argv and on-card hash are authoritative; the command above
is the prepared form and must be re-read against `--help` before use.

### 7.2 Scene windows

- **Title:** windows before `TITLE_GATE_OPEN` (about 100 s in the previous run),
  excluding the first cold-start window (`pipe_ms` large).
- **Level:** windows after the first `level=1` and `m2d=0` in `TITLE_DIAG`,
  excluding transition/terminal/menu windows. Record the guest state per window;
  do not label a mixed window "level".
- Do not compare the title timer across this run and the previous artifact; this
  run localizes, it does not establish a before/after speed delta.

### 7.3 Pre-registered decision rule

Validate the sample counts first:

1. `ip_n` and `fs_n` track `dl_n` (allow one boundary sample).
2. `r2r_n == fs_n` and `ext_n == 0`; otherwise the effective render-to-RAM is not
   the assumed global default.
3. `exec_n == rs_n`; `gpu_n == rs_n` before any GPU-time claim.
4. If `gpu_n < rs_n` or `vkGetQueryPoolResults failed` appears in the log, mark
   GPU time **UNAVAILABLE** and do not classify GPU execution versus wait.

A phase is **dominant** only if its per-display-list mean is at least 50% of the
steady-level `dl_ms` and the same ordering appears in the majority of steady
windows. The signatures are:

| Observation | Classification |
|---|---|
| `rs_wait + rs_gpu` accounts for most of `fs_ms`, with `rs_wait >> rs_gpu` | fence wait / queue backlog / driver latency |
| `rs_gpu` large and `rs_wait ≈ rs_gpu` | GPU execution |
| `rs_rec` large | CPU command recording |
| `rs_copy` large | CPU map/memcpy readback |
| `ip_x_ms` large | interpreter/GBI handlers |
| `cr_ms` large | RDRAM hashing/upload at display-list start |
| `pipe_ms` large | pipeline readiness (cold only expected) |
| `mat_ms`, `tiles_ms`, `up_ms` large | per-call CPU finalization/upload work |

If no phase reaches 50% and many phases are uniformly inflated, report that as
"no dominant phase; possible preemption/contention" rather than choosing one.

### 7.4 Claims this run cannot support

- "CPU-side `send_dl` dominates" or "the GPU is excluded". `send_dl` contains a
  synchronous GPU submit and fence wait; only the nested counters can split it.
- "`dlCpuProfiler` proves parse dominates." It is inclusive by construction.
- "`renderToRAM`/fullSync dominates" from a large `loop_ms`; `loop_ms` contains
  the nested RS and tile intervals.
- Summing overlapping intervals as if independent.
- GPU time when `gpu_n < rs_n`.
- Steady-state title numbers that include the cold pipeline wait.
- A "level" number from a window whose guest state is not recorded.
- A before/after speed improvement, a production fix, original-speed recovery,
  or a freeze fix. This run is diagnostic only.
- Any depth-copy removal claim while the `0x80100000` alias is unresolved.

---

## 8. Acceptance predicates (diagnostic)

| Predicate | Status after host work | Required next evidence |
|---|---|---|
| PERF-DL1 accurate nested timing | **Host-ready; hardware NOT PERFORMED** | one authorized run with `ip_n/fs_n` counts and valid `gpu_n` |
| PERF-DL2 dominant internal cost | **NOT PERFORMED** | the run above, analyzed with the decision rule |
| PERF-DL3 framebuffer contract | **PARTIAL (source-verified)** | depth/geometry alias investigation; runtime `ext_n`/`r2r_n` confirmation |
| PERF-DL4 reference-based optimization | **NOT STARTED** | only after DL2; no correction is implemented |
| PERF-DL5 original-speed recovery | **BLOCKED** | measured correction and regression; not this run |

PERF-0/1/2/3/9 remain as recorded on 2026-12-12; PERF-3's wording is corrected
here: `send_dl` wall time dominates, but CPU versus blocking/GPU is not yet
classified. PERF-4 remains refuted/off. PERF-5 remains BLOCKED. M04 stays
`ACTIVE`.

---

## 9. Next exact action (superseded by the measured results in section 10)

1. Freeze this host artifact and the production patch set (done in
   `out/frozen/m04-dl1-20261213/`).
2. Ask the owner **once** for fresh explicit authorization for the single
   bounded run in section 7.
3. On authorization, execute only that run, collect `[perf]`/`[r64]`/`[r64fb]`
   and the guest-state windows, and apply the section 7.3 rule.
4. Do not implement a correction before that classification. Do not reopen the
   screen-update skip, the VI backlog, or the freeze campaign.

---

## 10. Measured results (2026-12-13, hardware)

Both runs used the same isolated save, the same state-guided runner, 300 s
watchdog, `--no-readback --task-grace=0 --perf-screen-skip=off`, and the
approved `/switch/sssvnx-perf/` destination. Both ended `RESULT: PASS`,
`APP_EXIT=clean`, `failures=0`, on-card hash match, input cleared, netloader
restored. The console was on battery (`charging=false`, 89% before the run), so
the GPU was in its handheld power state; no clock or power setting was changed.

### 10.1 Baseline (render-to-RAM on)

Run `m04-dl1-20261213-2`, NRO `563E9D6D...`. Title gate 94.2 s; first
`level=1` 105.8 s.

| Window | `dl_ms` | DL/s | `fs_ms` | `wait_ms` | `gpu_ms` | `wl_gpu_ms` | `wl_wall_ms` | CPU residual | `ncopy_ms` |
|---|---|---|---|---|---|---|---|---|---|
| title 40-90 s | 54.4 median | ~15.4 | 53.2 | 43.2 | 21.0 | 20.1 | 33.3 | `ip_x` 1.1 | 0.92 |
| level 170-182 s | **188.8** | **5.0** | 186.1 | **180.7** | 64.6 | 63.6 | 104.9 | `ip_x` 2.3 | 1.19 |

Steady-level detail (11 consecutive windows): `setup` 0.47 ms (`texw` 0), `rec`
0.64 ms, `exec` 0.08 ms, `query` 0.01 ms, `tiles` 0.20 ms, `hash` 0.13 ms,
`mat` 0.17 ms, `tail` 0.50 ms, `cr` 0.37 ms, `fb_dl` 2.0, `sync_dl` 0,
`r2r_n=fs_n`, `ext_n=0`, `gpu_n=rs_n`, no `vkGetQueryPoolResults` failure.
CPU work inside `send_dl` is ~4-5 ms of the 188.8 ms frame (<3%).

### 10.2 Diagnostic (render-to-RAM off, not production)

Run `m04-dl1-r2roff-20261213-1`, NRO `EB808729...`, `rtram=0`. This is a
**controlled diagnostic**, not a production configuration. The source-verified
guest contract requires the per-frame colour copy: the transition read happens
after a DP drain and can occur on the first frame after the trigger, so a
lazy/selective enable would read a stale RDRAM framebuffer. The diagnostic
therefore proves the lever but cannot be shipped as-is.

Title gate 63.2 s; first `level=1` 73.7 s. The guest progressed through the
same state path (`intro 3`, overlay0, `level=1`, `INPUT_MODE_USER`).

| Window | `dl_ms` | DL/s | `fs_ms` | `nonrd_ms` | `wl_gpu_ms` | `wl_wall_ms` | CPU residual | `rs_n`/`r2r_n` |
|---|---|---|---|---|---|---|---|---|
| level 90-250 s | **58.2 median / 48.0 mean** | **12 median / 16 mean** | 54.8 | ~55 in heavy windows | 53.4 | 88.1 | `ip_x` 2.2 | 0 / 0 |

The last two full windows were `dl_n=13-14` at `dl_ms=57-60`; the best lighter
window reached 30 DL/s at `dl_ms=2.57` (not the heavy scene). The heavy-level
frame improved from **188.8 ms to ~58 ms (3.2x)** and the heavy-scene DL rate
from **5.0/s to ~13-14/s (2.6-2.8x)**. It remains **below the 30/s target**.

### 10.3 Interpretation

- The synchronous native framebuffer render was the largest single term in the
  baseline: its GPU interval is **64.6 ms**, and the fence wait includes the
  previously queued presentation render (**63.6 ms**) plus queue/scheduling
  overhead. `wait_ms` 180.7 ms is not CPU work.
- CPU recording, interpretation, hashing, texture/tile upload and the native
  copy together are ~4-5 ms. The old "CPU-side `send_dl`" claim is **refuted**.
- Disabling the native render removes that term and the frame falls to the
  presentation/upload path. The remaining `nonrd_ms` ~55 ms is a synchronous
  upload command-list wait behind the presentation render on the single NVK
  graphics queue; it is not upload CPU work. `wl_gpu` ~53 ms is the
  presentation render itself.
- Even the maximum render-to-RAM suppression cannot reach 30/s in this
  handheld configuration: the presentation/upload path alone is ~55-60 ms
  (~17/s) before other frame costs. The remaining deficit is the
  presentation/queue path and the GPU power state, not the framebuffer copy.

### 10.4 Disposition

| Predicate | Result |
|---|---|
| PERF-DL1 accurate nested timing | **PASS** - valid sample counts, `gpu_n==rs_n`, no query failures |
| PERF-DL2 dominant internal cost | **PASS** - `framebufferGraphicsWorker->wait()` / serialized GPU work, not CPU |
| PERF-DL3 framebuffer contract | **PARTIAL** - source-verified; per-frame colour copy is required; diagnostic confirms but is not production |
| PERF-DL4 reference-based optimization | **PARTIAL** - diagnostic lever measured (3.2x heavy-scene); no production correction; the diagnostic breaks the contract |
| PERF-DL5 original-speed recovery | **BLOCKED** - ~13-14/s diagnostic, target 30/s; presentation/queue floor remains |

### 10.5 Next correction candidate

The next source-supported candidate is **not** a lazy render-to-RAM policy. It
is an existing renderer path that preserves the per-frame copy: present the VI
framebuffer from RDRAM (`PresentQueue::viewRDRAM`) so the asynchronous
presentation pass does not render the same scene a second time. This is an
existing RT64 path, not a new renderer. It must be tested as a separate
diagnostic with visual verification (the in-app capture limitation means an
owner observation or a post-exit/next-run capture is required). Before that,
repeat the baseline and diagnostic on the charger/dock to separate the handheld
GPU clock from the architecture cost; the current runs are handheld-only.

Do not ship the render-to-RAM-off diagnostic. Do not remove the per-frame
colour copy without a proven one-frame-lookahead signal; the original
transition read can occur on the first frame after the trigger.

