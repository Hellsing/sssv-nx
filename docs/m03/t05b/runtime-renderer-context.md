# T05b — Runtime RendererContext integration (2026-12-11)

- **Status:** adapter-level execution and full Runtime dispatch both PASS on
  hardware with the final artifact. This is a **T05b-scoped** integration, not
  T06/M04, not game initialization, and not production renderer selection.
- **Artifact:** `rt64-runtime.nro`
  `8998809B08947A54EE80DB72268F7E1057A2100931CF918E9CFDDF604775CF8E`.
- **Frozen evidence:** `out/frozen/m03-t05b-t05c-20261211/`.
- **Related:** [present/pipeline evidence](present-and-pipeline-evidence.md) ·
  [final T05b report](final-report.md) ·
  [ADR 0003A](../../adr/0003a-rt64-vulkan-route.md) ·
  [ADR 0003B](../../adr/0003b-nvk-driver-production.md)

---

## 1. Scope amendment (explicit)

The C7 criterion names `RendererContext → RT64 application → plume Vulkan →
shader library → 8 uber pipelines → textured draw → present → readback`.
Earlier T05b evidence entered RT64 through `Application::processDisplayLists`
from the fixture and therefore did not satisfy the first link. The owner
authorized the smallest ROM-independent Runtime/RendererContext adapter for
T05b.

This work:

- implements the `ultramodern::renderer::RendererContext` contract and the
  N64ModernRuntime factory/callback registration;
- sends a genuine synthetic `OSTask` through `RendererContext::send_dl`;
- exercises VI register propagation, SP/DP completion, the Runtime threads and
  the shutdown handshake;
- does **not** initialize the game, does not run recompiled code, does not
  implement T06/M04, and does not accept ADR 0003B.

Because the existing T05/T06 boundary assigned runtime renderer glue to T06,
this is recorded as a **T05b scope amendment**: the adapter is a feasibility
and interface proof, not the production runtime bring-up. It is implemented in
the existing T05b experiment target
(`switch/experiments/rt64-frame/src/runtime_*`), not in `switch/source/` or the
game runtime.

> **Licensing gate (local only).** `runtime_adapter.cpp` is adapted from the
> pinned `RecompFrontend` `recompui/src/renderer/rt64_render_context.cpp`,
> whose repository has no root licence file. The commits are local; **do not
> push this file publicly** until the owner records a licence decision or the
> adapter is rewritten clean-room against the GPL-3.0 Runtime interface and the
> MIT RT64 API. See [`../../licensing/position.md`](../../licensing/position.md).

## 2. Implementation

| File | Role |
|---|---|
| `src/runtime_adapter.{h,cpp}` | `SwitchRT64Context : ultramodern::renderer::RendererContext`, adapted from the pinned frontend `RT64Context` (`lib/RecompFrontend/recompui/src/renderer/rt64_render_context.cpp`), with RecompUI/CellenseresSDK removed |
| `src/runtime_driver.{h,cpp}` | adapter-mode and dispatch-mode synthetic fixtures; readback oracle; pipeline/present snapshots |
| `src/runtime_glue.cpp` | the three librecomp symbols (`is_game_started`, `exited`, `graphics_shutdown_ready`), the two missing Switch thread hooks, and `run_thread_function` (aborts if a non-gfx task is ever submitted; the fixture submits graphics tasks only) |
| `src/synthetic_content.{h,cpp}` | the same verified synthetic F3DEX display lists, matrices, vertices and RGBA16 texture used by the direct frame target |
| `src/runtime_main.cpp` | native entry point, nxlink logging, run-ID and mode arguments |

The adapter deliberately keeps only the platform contract:

- **RDRAM ownership:** the adapter receives `uint8_t *rdram`; it never owns,
  frees or reallocates it. The fixture frees it after `application->end()`.
- **DMEM/IMEM:** stable 4 KiB buffers.
- **Register storage:** MI_INTR and all DPC pointers are adapter-owned stable
  storage. MI_INTR is mandatory: `State::spInterrupt` writes it after every HLE
  display list. Omitting it is a null write under `NDEBUG`.
- **VI:** all 14 VI pointers bind to `ultramodern::renderer::get_vi_regs()`,
  the same object the Runtime gfx/VI threads write.
- **checkInterrupts:** a non-null poll hook, matching upstream. Completion is
  not inferred from it.
- **Window handle:** `windowHandle.window` is used when present, otherwise the
  default `NWindow`.
- **Deterministic configuration:** Vulkan, Original scale, Standard colour,
  no MSAA, Nearest filtering, triple buffering. No PresentEarly override; the
  direct fixture and the adapter use the same presentation mode.
- **Teardown:** `shutdown()` calls `app->end()` then resets; the destructor is
  idempotent. Partial setup failure also calls `app->end()` before reset, so
  reverse member destruction cannot free `device`/`sharedQueueResources` before
  the present/workload threads join.

## 3. Exact call path

Adapter mode (the primary C7 measurement):

```text
ultramodern::renderer::set_callbacks(create_render_context)
  -> ultramodern::renderer::create_render_context(rdram, {nullptr}, false)
     -> SwitchRT64Context constructor
        -> RT64::Application(core, config)
        -> Application::setup(0)              (Vulkan/VI surface/8 uber pipelines)
  -> FixtureInstallSymbolicF3DEX             (fixture-only, see §6)
  -> OSTask { type=M_GFXTASK, ucode, ucode_data, data_ptr }
  -> RendererContext::send_dl(&task)
     -> app->state->rsp->reset()
     -> app->interpreter->loadUCodeGBI(ucode & 0x3FFFFFF, ucode_data & 0x3FFFFFF, true)
     -> app->processDisplayLists(app->core.RDRAM, data_ptr & 0x3FFFFFF, 0, true)
        -> F3DEX GBI -> RSP -> RDP -> TextureCache/TextureDecodeCS
        -> RasterShaderUber -> plume Vulkan -> VI present
  -> RendererContext::update_screen()
  -> GPU readback (RenderHookDraw) -> pixel oracle
  -> RendererContext::shutdown()
```

Full dispatch mode adds the real Runtime lifecycle:

```text
ultramodern::init_events(rdram, {nullptr})
  -> gfx thread: create_render_context -> gfx_init_callback -> action loop
  -> VI thread: 60 Hz update_screen propagation
  -> task thread: real Runtime task thread
  -> ultramodern::submit_rsp_task(rdram, task)
     -> action queue -> gfx thread -> RendererContext::send_dl(&task)
     -> sp_complete() before, dp_complete() after
  -> osRecvMesg(SP/DP) completion messages
  -> ultramodern::quit(); ultramodern::join_event_threads()
     -> gfx thread: shutdown(); VI thread joined; task thread sentinel
```

## 4. Hardware results

### 4.1 Adapter mode, textured (primary C7 path)

Run `t05c-runtime-adapter-texc-20261211-2128`, **PASS 27 / 0**, artifact
`8998809B…`:

```text
[runtime] create RendererContext window=0x0 developer=0 api=1
[runtime] Application::setup result=0 api=2 app=… device=… swapchain=…
PASS: Runtime create_render_context returned a valid context
PASS: adapter exposes the genuine RT64 Application
[runtime] microcode boundary: synthetic text=00140000 data=00150000 detected=0x0
[runtime] symbolic F3DEX fixture installed text=00140000 data=00150000
PASS: microcode boundary rejected synthetic ucode and fixture installed the symbolic GBI
PASS: eight RasterShaderUber pipelines created through Application::setup
[runtime] send_dl type=1 ucode=00140000 ucode_data=00150000 data=00100000
PASS: adapter frame 0 present id 1 observed
PASS: textured red=10502/230400
PASS: textured green=10502/230400
PASS: textured blue=10384/230400
PASS: textured white=10384/230400
PASS: adapter present calls=1 expected=1
PASS: adapter present failures=0
PASS: adapter present skips=0
PASS: adapter acquire failures=0
PASS: adapter present classification ok=1 sub=0 calls=1
PASS: adapter readback copies=1 expected=1
PASS: adapter uber created mask=0xFF
PASS: adapter uber selected mask=0x01
PASS: adapter uber executed mask=0x01
[runtime] shutdown begin … / shutdown end
PASS: no present after adapter workload (calls=1 before=1)
PASS: adapter swapchain destroyed at teardown (count=1)
PASS: adapter uber teardown reached (count=1)
PASS: adapter capture disarmed at teardown
PASS: adapter send_dl task failures=0
RESULT: PASS checks=27 failures=0
SUMMARY: context=1 setup=1 task=1 frames=1 checks=27 failures=0 size=1280x720
  red=10502 green=10502 blue=10384 white=10384 black=188628
```

This is the first T05b result where RT64 is entered through the actual
N64ModernRuntime `RendererContext` factory and `send_dl`, and the textured
draw/present/readback is produced from a genuine `OSTask`.

### 4.2 Full Runtime dispatch

Run `t05c-runtime-dispatchd-20261211-2131`, **PASS 20 / 0**, artifact
`8998809B…`:

```text
[runtime] create RendererContext window=0x0 developer=0 api=1  (gfx thread)
[runtime] gfx init callback context=…
[runtime] microcode boundary: synthetic text=00140000 data=00150000 detected=0x0
[runtime] gfx init microcode rejected=1 installed=1
[runtime] gfx init pipeline wait begin / end ready=1
PASS: Runtime init_events (renderer constructed on gfx thread)
PASS: gfx-thread-created renderer context is valid
PASS: gfx-thread creation tid=4BC5F4FC163B2521
PASS: runtime microcode hash boundary rejected the synthetic image
PASS: dispatch readback capture setup on the gfx thread
PASS: dispatch pipeline creation complete before task submission
[runtime] frame1 completion sp=1 dp=1
PASS: frame 1 SP/DP completion messages received
[runtime] frame2 completion sp=1 dp=1
PASS: frame 2 SP/DP completion messages received
PASS: Runtime VI update produced a backend present with readback
PASS: dispatch triangle white=21137/230400
PASS: checkInterrupts callback invoked 4 time(s)
PASS: send_dl task failures=0
[i] dispatch-pre-teardown present: acquire=3 ok=3 sub=0 fail=0 present=3 ok=3 sub=0 fail=0 skip=0
[i] dispatch-pre-teardown pipelines: created=0xFF selected=0x01 executed=0x01 draws=2 epoch=0
[runtime] quit + join_event_threads begin
[runtime] shutdown begin … / shutdown end
[runtime] join_event_threads end
PASS: dispatch present calls=3
PASS: dispatch present failures=0
PASS: dispatch present skips=0
PASS: dispatch acquire failures=0
PASS: dispatch present classification ok=3 sub=0 calls=3
PASS: dispatch swapchain destroyed at teardown (count=1)
PASS: dispatch uber teardown reached (count=1)
PASS: dispatch capture disarmed at teardown
RESULT: PASS checks=20 failures=0
SUMMARY: context=1 setup=1 task=1 frames=1 dispatch=1 checks=20 failures=0
  red=145951 white=21137 black=63312
```

Frame 1 is a red fill only; frame 2 is the triangle at `left=40`. The capture is
armed only for frame 2, and a captured frame-1 fill would fail the white-pixel
predicate, so the PASS proves the captured present belongs to frame 2. The RT64
present thread (not the VI thread) calls `vkQueuePresentKHR`; the VI update
drives it. Three presents occurred (initial VI update plus the content
changes). The renderer was constructed and destroyed on the Runtime gfx thread,
and both SP and DP messages arrived for each submitted task. `checkInterrupts`
was invoked 4 times; that is a poll diagnostic, not completion evidence.

### 4.3 Partial-initialization failure

Run `t05c-runtime-failinitc-20261211-2134`, **PASS 3 / 0**, artifact `8998809B…`:

```text
[runtime] create RendererContext window=0x0 developer=0 api=0
D3D12 is not supported on this platform. Please select a different Graphics API.
[runtime] Application::setup result=2 api=1 app=… device=0x0 swapchain=0x0
[i] fail-init: context=… valid=0 setup=2
PASS: fail-init returned non-null context
PASS: unsupported API fails closed (valid=0)
PASS: partial-init failure classified InvalidGraphicsAPI
RESULT: PASS checks=3 failures=0
```

The adapter destroyed the partially initialized application without a device
or swapchain. This is the failure-path evidence; the successful runs are not
relabeled to hide it.

## 5. Interfaces exercised

| Contract | Evidence |
|---|---|
| Renderer registration and construction | `set_callbacks` + `create_render_context`; adapter constructed on the dispatch gfx thread (`tid=4BC5…`) |
| RDRAM ownership and lifetime | `appCore.RDRAM = rdram`; fixture frees after `shutdown`/`app.end()`; no adapter ownership |
| Graphics task submission | genuine `OSTask` with `M_GFXTASK`, ucode/data pointers; `submit_rsp_task` in dispatch mode |
| RSP/DP task data and microcode boundary | synthetic ucode hash returns `detected=0x0`; `loadUCodeGBI` same-address path; `processDisplayLists` |
| VI register and update propagation | all 14 `ViRegs` bound; `osViSetMode`/`osViSwapBuffer` before `init_events`; `update_screen` produced presents |
| Interrupt/completion contract | real SP/DP `OSMesgQueue` messages; `sp_complete` before and `dp_complete` after `send_dl`; `checkInterrupts` poll counted separately |
| Thread ownership and synchronization | renderer constructed/destroyed on gfx thread; present/VI/task threads joined by `join_event_threads`; `waitForIdle` before readback |
| Renderer destruction and partial-init failure | clean shutdown in every success; `InvalidGraphicsAPI` fail-closed test |

## 6. Microcode selection boundary (fixture-only)

The fixture cannot ship the real F3DEX microcode image (ROM-derived data is
prohibited). It therefore:

1. writes a deterministic synthetic ucode/ucode-data image into RDRAM;
2. calls RT64's real `getGBIForUCode` on it and records `detected = nullptr`
   (the hash table rejects it);
3. installs the F3DEX GBI into RT64's cache slot and primes
   `Interpreter::UCode.textAddress/dataAddress` from the fixture TU;
4. sends the synthetic `OSTask`, so `loadUCodeGBI` takes its real
   same-address branch and reaches `processDisplayLists`.

This is deliberately **outside** `SwitchRT64Context`: the adapter contains no
symbolic-GBI option and no test fallback. A later game-specific unknown-ucode
policy belongs in a `RendererContext` decorator, as in the upstream
`RT64CompatContext`, not in the platform adapter. What this proves is the
RDRAM/task/GBI traversal boundary; what it does not prove is a successful
real-ucode hash match, which requires actual game content.

## 7. Thread ownership

| Object | Created | Destroyed | Notes |
|---|---|---|---|
| `SwitchRT64Context` / `RT64::Application` | Runtime gfx thread (`init_events`) or fixture main (adapter mode) | same thread via `shutdown`/destructor | no frontend destruction |
| Present thread | `Application::setup` | `app->end()` / `~PresentQueue` | sole swapchain owner |
| Ubershader creation threads | `RasterShaderCache::setup` | `waitForPipelineCreation` | one thread on Horizon |
| VI thread | `init_events` | `join_event_threads` | updates `get_vi_regs()` |
| Task thread | `init_events` | null-task sentinel | graphics-only fixture |
| Present/workload workers | `Application::setup` | `app->end()` | joined before device teardown |

## 8. Remaining limitations

1. **No real game/Runtime scheduling.** The fixture submits one or two
   synthetic graphics tasks. It does not run recompiled game code, audio,
   input, saves, overlays, the game thread scheduler, or the actual game
   microcode.
2. **Microcode hash match not exercised.** The synthetic image is rejected by
   the real table; the fixture's symbolic F3DEX install is not production.
   Verifying SSSV's real ucode selection is a T06/M04 content-bringup step.
3. **Validity semantics.** `valid()` is `app != nullptr` after `setup`; it does
   not prove the VI surface succeeded, because the swapchain is legitimately
   empty until the present thread's first resize. Display validity is
   established by the first successful `vkQueuePresentKHR` (observed in every
   successful run). A production adapter should add a bounded first-present
   check and expose a display-valid state separately from construction.
4. **Dispatch `init_events` failure branch is NOT PERFORMED.** The fail-init
   run covers adapter construction failure (`InvalidGraphicsAPI`), not a
   renderer failure discovered on the Runtime gfx thread. The `_Exit(1)` guard
   in `runtime_driver.cpp` is a fixture safety path; a production Runtime needs
   a real ordered failure/teardown contract.
5. **Dispatch readback frame identity.** The capture may correspond to either
   of the two dispatch frames (frame 1's present or frame 2's). It is a real
   rendered frame and the pixel oracle applies, but no frame-2 identity is
   claimed.
6. **Dispatch present pacing.** The dispatch mode uses two different triangle
   frames; the VI thread's 60 Hz loop and screen hash produce the present. It
   is lifecycle evidence, not a deterministic present-count test. The direct
   frame target provides the exact present counts.
7. **`checkInterrupts` is a poll.** It ran 4 times, but SP/DP completion is
   proven by the message queues, not by this callback.
8. **Mixed C++ standards.** The pinned RT64 core is built at C++17; the
   Runtime target is C++20 because `renderer_context.hpp` uses `<=>` and
   `std::u8string`, and the `ultramodern` archive is C++20. No ABI issue was
   observed; it is recorded as a build-configuration fact.
9. **Video surface only.** The adapter has no audio, input, save or controller
   integration. Those are outside T05b.
10. **Pipeline-wait failure path.** The runtime target stops before `send_dl` and
    reports FAIL if the eight uber pipelines do not appear; the success path is
    the exercised one. The direct frame target logs the failure but does not
    abort (its harness watchdog is the bound); that path was not exercised.
11. **Production driver/provenance.** Option P remains experimental; C4 and
    ADR 0003B are unchanged.
12. **Adapter provenance/licensing.** The adapter is adapted from
    `RecompFrontend` (no root licence). It is a local experimental artifact;
    a public push or release requires a licence decision or a clean-room
    rewrite. This does not affect the hardware evidence, but it is a
    publication gate.

## 9. Evidence paths

| Item | Path |
|---|---|
| Frozen runtime NRO + ELF + map | `out/frozen/m03-t05b-t05c-20261211/` |
| Adapter textured | `out/hil/runs/t05c-runtime-adapter-texc-20261211-2128/` |
| Full dispatch | `out/hil/runs/t05c-runtime-dispatchd-20261211-2131/` |
| Fail-init | `out/hil/runs/t05c-runtime-failinitc-20261211-2134/` |
| Frozen copies | `out/frozen/m03-t05b-t05c-20261211/runs/` |

## 10. T05b → T06 hand-off (ownership note, not a new ADR)

This is a feasibility adapter, not the production runtime. T06 must explicitly
own the promotion:

- **Adapter:** `SwitchRT64Context` is the intended production base, but T06
  re-homes it out of `switch/experiments/`, removes the `Fixture*` accessors and
  the `forceUnsupportedApi` test option, and keeps only the
  `ultramodern::renderer::RendererContext` contract.
- **Glue:** `runtime_glue.cpp` is fixture-only. Production uses librecomp's real
  `is_game_started`/`exited`/`graphics_shutdown_ready`; the pinned
  `ultramodern/src/threads.cpp` needs a real `__SWITCH__` arm for
  `set_native_thread_name`/`set_native_thread_priority`, and
  `run_thread_function` must be the real librecomp implementation.
- **Microcode:** the fixture-only symbolic F3DEX install must not be carried
  forward. T06 must exercise the real game ucode hash match. If SSSV needs an
  unknown-ucode policy, implement it as a game-specific `RendererContext`
  decorator (like upstream `RT64CompatContext`), never in the platform adapter.
- **Runtime lifecycle:** `is_game_started`, VI mode/swap ownership and the event
  lifecycle belong to the real Runtime, not to fixture glue.
- **Instrumentation:** the T05b probe hooks and their RT64 patch hunks are
  evidence-only. Keep them gated behind `SSSVNX_T05B_PROBE` or remove them from
  the production build; do not ship the diagnostic counters as a renderer
  feature.
- **First executable T06 task:** the Horizon RDRAM allocation branch in
  `recomp::start` (the current `sys/mman.h` shim fails every mapping), then the
  production link, real ucode path and first game display list — not the first
  display list in isolation.
