# C7 — narrow RT64 frame feasibility: exact boundary (2026-12-11)

> **Superseded status (2026-12-11, later same day):** this note records the
> pre-T05b boundary and is kept for traceability. T05b subsequently implemented
> the seam and produced direct present/pipeline and Runtime `RendererContext`
> evidence: see
> [`../t05b/present-and-pipeline-evidence.md`](../t05b/present-and-pipeline-evidence.md)
> and [`../t05b/runtime-renderer-context.md`](../t05b/runtime-renderer-context.md).
> C7 is now **PARTIAL ? all code-path links measured; physical panel NOT PERFORMED**: only the physical panel observation, the
> production cache/driver and real game microcode/full dispatch remain open.
> The C7 acceptance criterion itself is unchanged.

- **Status:** **NOT PERFORMED at the time of this note.** No RT64 frame existed.
  This note records the owner-authorized feasibility scope, the source-verified
  seam, and the smallest additional authorization required. It does **not**
  weaken or replace the C7 acceptance criterion in
  [ADR 0003B](../../adr/0003b-nvk-driver-production.md).
- **Related:** [ADR 0003A](../../adr/0003a-rt64-vulkan-route.md) ·
  [ADR 0003B](../../adr/0003b-nvk-driver-production.md) ·
  [pipeline-cache results](pipeline-cache-results.md) ·
  [integration gate](integration-gate.md)

## 1. Authorized scope (recorded amendment)

The owner authorized a **feasibility-only** exemption from the T06/M04 gating
cycle: an isolated, ROM-independent target may use the pinned SSSV RT64 fork and
the compatible Plume Vulkan integration to exercise actual RT64 initialization,
resource creation, a minimal deterministic synthetic frame, GPU readback, and
clean teardown. It explicitly does **not** authorize game initialization, a
production renderer switch, ADR supersession, or general T06/M04 work.

The C7 criterion is unchanged: a genuine `RendererContext → RT64 application →
plume Vulkan → shader library → 8 uber pipelines → textured draw → present →
readback` path.

## 2. Source-verified seam

| Requirement | Pinned source | Observation |
|---|---|---|
| RT64 application creates a window | `../SSSV-upstream/lib/rt64/src/hle/rt64_application.cpp:122-126` | `Application::setup` always calls `appWindow->setup(...)`; there is no headless branch |
| Window layer is SDL2 | `src/hle/rt64_application_window.cpp:9,16,47,82` | `#include <SDL.h>`; platform bodies terminate in `static_assert(false, "Unimplemented")` off Windows/Apple/Linux |
| Swapchain has no Switch arm | `src/contrib/plume/plume_vulkan.cpp:2081-2140` | `VulkanSwapChain` has `_WIN64` / SDL / Android / Linux / Apple arms only |
| Vulkan loading is volk | `plume_vulkan.cpp:4456-4464` | `volkInitialize()`; the Option P archive is a loaderless ICD, so volk's loader path does not resolve it |
| Device creation itself is separable | `plume_vulkan.cpp:4605-4615` | `VulkanInterface::createDevice` can create a device without a swapchain |

The compile matrix already records the RT64 platform residuals
([`compile-matrix.md`](compile-matrix.md)); the renderer subset is not the
blocker. The blocker is the **platform seam**: a Switch `ApplicationWindow`
(replacing the SDL2 body), a `VK_NN_vi_surface` swapchain arm, and a volk
replacement/loaderless dispatch that covers the full Vulkan entry-point set
plume calls. That is the T05b integration the ADR already names, not a
fixture-sized patch.

## 3. Why the existing fixtures do not satisfy C7

C3 and C6 execute the genuine pinned RT64 shader blobs and the real descriptor
layouts, but they construct the Vulkan calls themselves. They do not enter
`RT64::Application`, do not create `RasterShaderUber` through
`ShaderLibrary`/`RasterShaderCache`, and do not present a frame. Renaming either
fixture as an RT64 frame would be false evidence and is explicitly rejected.

## 4. Smallest additional authorization

Authorize **T05b only**: the Switch RT64/plume platform seam, in this order:

1. a project-local volk-compatible dispatch shim over the Option P ICD
   (device entry points resolved through `vkGetDeviceProcAddr`);
2. a headless `ApplicationWindow` body for `__SWITCH__` (no SDL2), sufficient to
   create the device and render offscreen;
3. a `VK_NN_vi_surface` `VulkanSwapChain` arm for the presentation half, only
   after the offscreen frame reads back correctly.

The smallest deliverable is an **offscreen** RT64 frame with GPU readback plus
clean teardown; visible presentation is a second step. If the owner prefers not
to open T05b yet, C7 remains open and T05 cannot close on C7.

## 5. Verdict (historical — pre-T05b)

| Item | Result at the time of this note |
|---|---|
| C7 RT64 frame | **NOT PERFORMED** (superseded by the T05b evidence linked at the top) |
| Exact dependency | T05b: Switch application-window + swapchain + volk/loaderless seam |
| Evidence that the seam is real | source lines in §2; no execution claimed |
| Production renderer selection | unchanged; Option P remains an experimental test dependency |
