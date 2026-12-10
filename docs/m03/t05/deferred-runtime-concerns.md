# M03-T05 — Deferred runtime concerns

- **Status:** recorded 2026-12-10 at the T05 compile-matrix gate.
- **Purpose:** everything a green build does **not** prove. No item here may be cited as verified
  until it is measured on hardware with logs attached (project evidence rule).
- **Verdict vocabulary:** `VERIFIED-BY-CONSTRUCTION` (the guarantee is visible in the pinned source),
  `NEEDS-HARDWARE` (plausible; only a running system settles it), `BROKEN` (the source demonstrably
  does the wrong thing).

This file exists so the compile-matrix gate does not silently imply runtime correctness. The
renderer-level blockers themselves are in [`integration-gate.md`](integration-gate.md); this file
covers what remains *after* those are resolved.

---

## 1. Concerns the compile matrix cannot see, ranked by impact

| # | Concern | Verdict | Impact if wrong |
|---|---|---|---|
| 1 | Every shader is `nullptr` because RT64 has no `DEKO3D` format | **BROKEN** | black screen, no diagnostic | 
| 2 | No HLSL→GLSL stage; backend needs GLSL + `// banjo-dk` binding metadata | **BROKEN** | no shader compiles |
| 3 | 23 storage buffers needed, 16 slots available; one image table per command buffer | **BROKEN** | 7 bindings dropped; sets 1–3 hide set 0 |
| 4 | CPU readback of GPU-written buffers does not flush the L2 cache | **NEEDS-HARDWARE** | wrong RDRAM / stale framebuffer tracking |
| 5 | Push-constant shadowing across two submitting threads (one shared UBO) | **NEEDS-HARDWARE** | corrupted draw parameters under timing |
| 6 | Two RT64 threads submit to one `DkQueue`; the backend takes no lock | **NEEDS-HARDWARE** | torn command stream |
| 7 | `getSampleCountsSupported` claims 1/2/4/8 for every format | **NEEDS-HARDWARE** | MSAA claim only hardware can confirm |
| 8 | `detectRefreshRate()` has no Switch arm and returns `0` | **NEEDS-HARDWARE** | present pacing / VI timing |
| 9 | `MappedFile` cannot map: the `switch/compat` shim fails every mapping | **BROKEN (fail-closed)** | zip texture packs silently unavailable |

Items 1–3 are in [`integration-gate.md`](integration-gate.md) §2–§4 and are repeated here only so
this list is complete.

---

## 2. Verified sound by construction

Recorded so later work does not "fix" them:

| Concern | Evidence |
|---|---|
| One queue, so semaphores RT64 ignores are unnecessary | `plume_deko3d.cpp:1210-1226`, `:3338-3340`; every submission lands on `device->queue`; `presentWait` defaults `false` (`plume_render_interface_types.h:1846`) and the backend never sets it (`:1243-1253`), so `rt64_present_queue.cpp:397-399` never calls the empty `wait()` |
| `RenderSwapChain::wait()` empty is dead code | `plume_deko3d_commands.cpp:2572`; gate at `rt64_present_queue.cpp:445` |
| No command list or index buffer reused while in flight | every `execute()` is paired with `wait()` (`rt64_render_worker.cpp:40-44`) |
| Images, blocks, buffers, query pools retired and freed only after the submission that could read them completed | `plume_deko3d.cpp:1825-1890`; destructors `:641-651, 781-787, 911-917, 1064-1068` |
| `createPool` returns `nullptr` and RT64 handles it | `plume_deko3d.cpp:3355`; `rt64_texture_cache.cpp:478-482,549-556` |
| Swapchain resize is safe | `dkQueueWaitIdle` before destroying blocks (`plume_deko3d_commands.cpp:2452-2465`) |
| Capability defaults are conservative, not optimistic | `plume_deko3d.cpp:1243-1253` vs `plume_render_interface_types.h:1820-1867` |

---

## 3. Backend operations that are empty or constant, and whether RT64 can reach them

| Operation | Behaviour | Reachable | Consequence |
|---|---|---|---|
| `discardTexture` | empty | yes | correct — a discard is a hint |
| `resetQueryPool` | empty | yes | cosmetic — both timestamp words are rewritten anyway |
| `setName` (buffer/texture) | empty | yes | debug labels only |
| `traceRays`, `buildBottom/TopLevelAS`, `*Raytracing*` | empty | **no** | `raytracing` capability is false |
| `createRaytracingPipeline`, `createAccelerationStructure` | `nullptr` | **no** | same |
| `Deko3DSwapChain::wait` | empty | **no** | see §2 |
| `createShader` with a non-DEKO3D format | `nullptr` | **always** | G1 |
| `createGraphicsPipeline` with a null stage | pipeline marked invalid | yes | draws silently dropped (`plume_deko3d_commands.cpp:942`) |

---

## 4. Compile-time corrections that must not regress

| Finding | Rule it establishes |
|---|---|
| 886 → 2 diagnostics after adding `-DHLSL_CPU` | A probe without RT64's own directory-wide definitions measures a configuration that never ships |
| 4 `char8_t` sites → 0 after setting C++17 | RT64's standard is part of its build contract (`CMakeLists.txt:3`); the root project's C++20 is not |
| `-fno-exceptions` produced a false failure | Never add a flag RT64 does not set; check `CMakeLists.txt` first |
| 674 warning lines → 17 distinct | Always deduplicate on message before quoting a count |
| GCC 16.1.0 ICE at `-std=gnu++20` in `rt64_dynamic_libraries.cpp` | A compiler bug, not source incompatibility. Do not "fix" the source for it |
| `pthread_setname_np` compiles with `_GNU_SOURCE` and does not link | Declared is not implemented; verify by linking, not by reading `pthread.h` |

---

## 5. Interactions with the deferred RDRAM blocker (M04)

Recorded only — nothing here is implemented in M03.

- RT64 addresses the N64's memory through the runtime's RDRAM pointer. The 4 GiB virtual reservation
  (`librecomp/src/recomp.cpp:855`, `addresses.hpp:12`) is an M04 concern and is **virtual address
  space, not physical memory**.
- `rt64_mapped_file.h` is unrelated to that reservation: it maps *replacement* archives from the
  filesystem, and the current shim fails closed.
- The deko3d backend carves its GPU image heap out of newlib's heap and moves the heap end through
  callbacks (`plume_deko3d.cpp:49-69,1440-1470`). That interacts with whatever memory budget M04
  establishes; it is recorded here so M04 sizes against it rather than discovering it.
- No production mapping is implemented in this task, and no failing `mman` path is allowed to report
  successful initialisation.

---

## 6. What would settle each NEEDS-HARDWARE item

| # | Test |
|---|---|
| 4 | Write a known pattern by compute, copy through `copyBufferRegion`, compare on CPU; then compare dumped RDRAM against the rendered image |
| 5 | Two consecutive draws with different push constants; inspect the parameters actually consumed |
| 6 | Stress both submitting threads and check for a torn command stream; or read `DkQueue::submit`/`present` in the deko3d 0.5.0 sources for a lock |
| 7 | Create an 8× MSAA target and query the resolved sample count |
| 8 | Log the refresh rate the frontend supplies and confirm present pacing against a known 60 Hz display |
| 9 | Attempt a zip-pack replacement directory on hardware and observe whether `FileSystemZip::create` returns non-null |

All of these require a human-run hardware session with attached logs. None is satisfied by any
build, link or static reading, and none may be marked PASS in this milestone.
