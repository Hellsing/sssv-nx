# T05b — direct presentation and uber-pipeline evidence (2026-12-11)

- **Scope:** complete T05b's C7 present and pipeline predicates with direct
  evidence from the final instrumented artifact. This note does not accept ADR
  0003B, does not close C4, and does not assert physical panel output.
- **Artifact:** `rt64-frame.nro`
  `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193`.
- **Patch:** `0001-rt64-switch-platform.patch`
  `4DA2F3161CA1EFFD56742091D0ECA4A9B72DAF7ECD3EF2B0576D288034D5226E`.
- **Frozen evidence:** `out/frozen/m03-t05b-t05c-20261211/`.
- **Related:** [final T05b report](final-report.md) ·
  [Runtime RendererContext](runtime-renderer-context.md) ·
  [ADR 0003B](../../adr/0003b-nvk-driver-production.md)

---

## 1. What changed and why

The previous T05b artifact proved present-ID progress and GPU readback but did
not log the actual `vkQueuePresentKHR` result. It also did not enumerate the
eight `RasterShaderUber` pipelines created by the application. Both predicates
were therefore inferred rather than observed.

This pass adds a project-owned probe (`src/t05b_probe.{h,cpp}`) and calls it at
the real event sites:

| Event | Actual call site | Thread | Probe call |
|---|---|---|---|
| Swapchain image acquired | `VulkanSwapChain::acquireTexture` after `vkAcquireNextImageKHR` | RT64 present thread | `sssvnx_t05b_present_note_acquire` |
| Present submitted | `VulkanSwapChain::present` after `vkQueuePresentKHR` | RT64 present thread | `sssvnx_t05b_present_note_present` |
| Present skipped | `PresentQueue::threadLoop`, `skipPresent` branch | RT64 present thread | `sssvnx_t05b_present_note_skip` |
| Present-ID progress | `PresentQueue::notifyPresentId` | RT64 present thread | `sssvnx_t05b_present_note_present_id` |
| Screen update | `Application::updateScreen` | render/gfx thread | `sssvnx_t05b_present_note_update_screen` |
| Swapchain create/recreate | `VulkanSwapChain::resize` after `vkCreateSwapchainKHR` succeeds | present thread (fixture never resizes from the app thread) | `sssvnx_t05b_present_note_swapchain` |
| Swapchain destroy | `~VulkanSwapChain` | app thread after present join | `sssvnx_t05b_present_note_swapchain_destroy` |
| GPU readback copy | `CaptureFramebufferColor` after `vkCmdCopyImageToBuffer` | present thread | `sssvnx_t05b_present_note_readback_copy` |
| Host readback map | frame driver after `memcpy` from the mapped buffer | app thread | `sssvnx_t05b_present_note_readback_map` |
| Uber pipeline created | `RasterShaderUber::threadCreatePipelines` around `RasterShader::createPipeline` | uber creation thread | `sssvnx_t05b_pipeline_created` |
| Uber pipeline selected | `RasterShaderUber::getPipeline` | render thread | `sssvnx_t05b_pipeline_selected` |
| Uber pipeline executed | after `drawCallTriangles(drawCall)` in `FramebufferRenderer` | render thread | `sssvnx_t05b_pipeline_executed` |
| Uber teardown | `~RasterShaderUber` after `waitForPipelineCreation` | app thread | `sssvnx_t05b_pipeline_destroyed` |

The probe is POD + atomics only; no RT64 or Vulkan type crosses its ABI. The
project build always defines `SSSVNX_T05B_PROBE`; the raster/framebuffer hooks
are additionally gated by it, while the plume/application/present-queue hooks
are gated by `__SWITCH__`. The platform patch therefore carries diagnostic
hooks, not only platform enablement, and a bare patched RT64 build without the
probe TU would fail to link. That is part of the T05b build contract. The
`presentWait = false` NVK workaround is unchanged.

## 2. Does `presentWait = false` bypass required synchronization?

No. With present-wait disabled, the present path is still bounded by:

- the 3-image swapchain (`vkAcquireNextImageKHR` blocks until an image is
  released; the surface advertises exactly 3 images);
- the acquire semaphore, and one draw semaphore per swapchain image;
- the present worker fence (`presentGraphicsWorker->wait()` before present);
- the present ring and `advanceToNextPresent` backpressure;
- `workloadQueue->waitForWorkloadId`;
- the FIFO present mode and the host-side bounded present wait.

`vkWaitForPresentKHR` was only a host-side latency throttle. Disabling it does
not remove a resource-lifetime dependency. The residual is that
`vkAcquireNextImageKHR` uses `UINT64_MAX`: if the driver stopped recycling
images, the stall moves to acquire. The fixture bounds that with a 15 s present
wait and an explicit abort; the runtime target bounds it with its harness
timeout. This is recorded, not hidden.

## 3. Direct presentation results

All runs used native `nxlink`, distinct run IDs, the final artifact, and the
`--ensure` netloader recovery. Each run exited cleanly and re-hashed on card.

| Workload | Run | Result | Checks | Presents | Acquires | Readbacks | Index counts |
|---|---|---|---:|---:|---:|---:|---|
| 3 frames | `t05c-present3b-20261211-2020` | **PASS** | 36 / 0 | 3 success, 0 sub, 0 fail, 0 skip | 3 | 3 copy / 3 map | 1,1,1 |
| 10 frames | `t05c-present10-20261211-2026` | **PASS** | 58 / 0 | 10 success, 0 sub, 0 fail, 0 skip | 10 | 10 / 10 | 4,3,3 |
| 100 frames | `t05c-present100-20261211-2029` | **PASS** | 328 / 0 | 100 success, 0 sub, 0 fail, 0 skip | 100 | 100 / 100 | 34,33,33 |
| textured, 1 frame | `t05c-textured-20261211-2023` | **PASS** | 33 / 0 | 1 success, 0 sub, 0 fail, 0 skip | 1 | 1 / 1 | 1,0,0 |
| panel attempt, 10 frames | `t05c-panel-20261211-2112` | **PASS** | 58 / 0 | 10 success | 10 | 10 / 10 | 4,3,3 |

Exact 100-frame lines:

```text
[i] pre-teardown present: acquire=100 ok=100 sub=0 fail=0 present=100 ok=100 sub=0 fail=0 skip=0
[i] pre-teardown present: swap-create=1 recreate=0 destroy=0 readback-copy=100 readback-map=100 last-index=0
[i] pre-teardown acquired-index-counts=34,33,33,0,0,0,0,0 present-index-counts=34,33,33,0,0,0,0,0
PASS: present results classified success=100 suboptimal=0 calls=100
PASS: last present result=0x0
PASS: swapchain creations=1
PASS: swapchain recreations during workload=0
PASS: swapchain alive before teardown (destructions=0)
```

After `app->end()`:

```text
[i] post-teardown present: acquire=101 ok=101 sub=0 fail=0 present=100 ok=100 sub=0 fail=0 skip=0
[i] post-teardown present: swap-create=1 recreate=0 destroy=1 readback-copy=100 readback-map=100 last-index=1
PASS: swapchain destroyed at teardown (count=1)
PASS: no present after workload (calls=100 expected=100)
```

The post-teardown `acquire=101` is RT64's deliberate tail acquire
(`PresentQueue::threadLoop` transitions the last image out of PRESENT). It has
no matching present and is counted separately by the snapshot point, not
inferred away. The final swapchain is created exactly once: the previous
app-thread `resize()` race was removed, so the present thread is the sole
swapchain owner and the prior duplicate creation no longer occurs.

### 3.1 Present submission vs physical panel

`vkQueuePresentKHR` returning `VK_SUCCESS` proves submission to the VI surface,
not photons on the panel. The HIL platform cannot capture a foreground
console/VI application in-run: the capture service returns `0xe0ce` (documented
in [`../../HIL.md`](../../HIL.md) and the earlier acceptance runs). The
panel-attempt run `t05c-panel-20261211-2112` archived the post-exit HOME frame;
its `result.json` correctly records the in-run foreground capture as
`NOT_PERFORMED`, and the separate live screenshot attempt is not part of that
run directory. **Physical panel observation remains NOT PERFORMED** and is
requested from the owner for the textured pattern below.

The bounded visual test is the textured frame: a black background with a
160×120 quad split into four 8×8 RGBA16 regions (red top-left, green top-right,
blue bottom-left, white bottom-right) at 1280×720. The textured run is **one
frame** (`--textured --frames=1`); the app holds that last presented frame
during the ~10 s `+` exit window. The 10-frame panel-attempt run was
non-textured and is not the pattern requested. The GPU readback of the textured
frame shows red `10,502`, green `10,502`, blue `10,384`, white `10,384` of
230,400 samples.

Owner procedure (one observation, no code change):

```text
python tools/hil/switch_hil.py nxlink-run \
  out/frozen/m03-t05b-t05c-20261211/rt64-frame.nro \
  --remote /switch/sssvnx-t05b/rt64-frame.nro \
  --args "--textured --frames=1 --run-id=panel-<id>" \
  --marker "RUN_ID=panel-<id>" --timeout 240 --run-id panel-<id> --ensure
```

Watch the console panel during the run; press `+` to exit. If the quad is
visible, record the observation against the artifact hash. If the predicate is
waived instead, record the waiver in writing. `0xe0ce` in the HIL capture is a
capture-service limitation, not evidence about the panel.

## 4. The eight application-created uber pipelines

`RasterShaderUber` creates `pipelines[0..7]` eagerly during
`Application::setup` through `RasterShaderCache::setup`. The index is exactly
`zCmp | (zUpd << 1) | (cvgAdd << 2)`; all eight use
`RasterVSDynamic` + `RasterPSDynamic` (non-MSAA) and the same pipeline layout
(common/texture/texture/framebuffer sets + `RasterParams` push constant). The
state mapping in `RasterShader::createPipeline` is:

- `zCmp`: depth test `LESS` instead of `ALWAYS`;
- `zUpd`: depth write enabled;
- `cvgAdd`: coverage-wrap additive alpha (`dstBlendAlpha = ONE`);
- culling is `NONE`; dual-source alpha blending is always on.

The final textured run (`t05c-textured-20261211-2023`) recorded:

| Index | zCmp | zUpd | cvgAdd | Purpose | Created | Duration (µs) | Selected | Executed |
|---:|:---:|:---:|:---:|---|:---:|---:|---:|---:|
| 0 | 0 | 0 | 0 | no depth test, no depth write, coverage clamp | yes | 7,414,038 | 2 | 2 |
| 1 | 1 | 0 | 0 | depth test only | yes | 2,117,360 | 0 | 0 |
| 2 | 0 | 1 | 0 | depth write only | yes | 2,118,665 | 0 | 0 |
| 3 | 1 | 1 | 0 | depth test + write | yes | 2,114,389 | 0 | 0 |
| 4 | 0 | 0 | 1 | coverage add | yes | 2,111,436 | 0 | 0 |
| 5 | 1 | 0 | 1 | depth test + coverage add | yes | 2,121,787 | 0 | 0 |
| 6 | 0 | 1 | 1 | depth write + coverage add | yes | 2,119,106 | 0 | 0 |
| 7 | 1 | 1 | 1 | depth test + write + coverage add | yes | 2,115,583 | 0 | 0 |

All eight were created on the same creation thread (`thread=0`,
`tid=E2F4E0493C5D6A22`), which is expected on Horizon: `ubershaderThreads =
max(hardware_concurrency - 2, 1) = 1`. State 0 was selected and executed by the
four textured quad vertices (2 triangle draws). A single draw does not exercise
all eight variants; the C7 criterion requires the eight to be **created** by
the application, not all executed by one draw. The direct fill/triangle and
textured runs both selected state 0.

Creation totals match the independent C3 measurement: the first pipeline costs
~7.4 s and each subsequent one ~2.1 s without a cache. C3's persisted cache
reduces this to 2.5–3.35 ms for the first and ~0.045 ms for the rest; the
production cache is still not implemented.

The raster shader cache can compile a draw-specific `RasterShader` and select
it after the early frames. The uber selected/executed masks are therefore a
lower bound on what the application used, not a per-frame count. The textured
run's 2 uber draws are the quad's two triangles; later/other draws may use a
specialized pipeline. The C7 predicate is that the eight uber pipelines are
created by the application, not that every draw selects one.

## 5. Instrumentation limits and residual risks

- **Snapshot quiescence.** Cross-counter invariants are asserted after the
  present thread is idle (pre-teardown) or after `app->end()` (post-teardown).
  A live per-event snapshot is not a consistent multi-counter view.
- **Destruction counter scope.** `swapchainDestructions` counts
  `VulkanSwapChain` objects, not `VkSwapchainKHR` handles. These runs had zero
  recreations, so the old-handle destruction inside `resize()` was not
  exercised; a recreation run would need a handle-level counter.
- **Direct teardown.** The direct frame driver clears the hooks and frees the
  readback buffer after the last frame's `waitForPresentId` + `waitForIdle`;
  no present can advance after that point. The runtime driver has an explicit
  `waitForIdle` before deleting its buffer. The invariant is enforced by the
  present-id wait, not by a separate swapchain lock.
- **Pipeline-wait failure (direct frame).** If the 45 s pipeline wait fails,
  the direct frame target logs FAIL and would still enter the first
  `processDisplayLists`, which can block in `State::fullSync`. This was not
  exercised (creation passed); the watchdog and harness timeout are the bound.
  The runtime target stops before `send_dl` on the same failure.
- **Failed present.** A failed `vkQueuePresentKHR` would leave the draw
  semaphore signalled; RT64 only grows `drawSemaphores`. This was not
  exercised (zero failures) and remains a production-hardening item.
- **Unbounded acquire.** `vkAcquireNextImageKHR(UINT64_MAX)` is now the only
  unbounded wait in the present path. The 15 s present-ID wait bounds the
  frame's present progress, but `waitForIdle()` and RT64's tail acquire during
  teardown are bounded only by the external harness timeout. A production fix
  should use a finite acquire timeout.
- **`checkInterrupts` / present IDs.** `notifyPresentId` is counted separately
  and is never used as presentation evidence. `checkInterrupts` is an RT64
  polling hook, not the Runtime completion contract.
- **Physical panel.** Not asserted; requires one owner observation.

## 6. Evidence paths

| Item | Path |
|---|---|
| Frozen artifact + ELF + map + patch | `out/frozen/m03-t05b-t05c-20261211/` |
| 3-frame run | `out/hil/runs/t05c-present3b-20261211-2020/` |
| 10-frame run | `out/hil/runs/t05c-present10-20261211-2026/` |
| 100-frame run | `out/hil/runs/t05c-present100-20261211-2029/` |
| textured run | `out/hil/runs/t05c-textured-20261211-2023/` |
| panel attempt | `out/hil/runs/t05c-panel-20261211-2112/` |
| frozen copies of all runs | `out/frozen/m03-t05b-t05c-20261211/runs/` |
