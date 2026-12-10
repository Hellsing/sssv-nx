# NVK V01/V02 feasibility probe (isolated)

This is the smallest meaningful hardware test for the NVK-first investigation. It is **not**
part of the production build and does not link the game, RT64 or N64ModernRuntime.

- `SmokeTest.cpp` is derived from
  [`danfromtico/vulkan-smoke-test-switch`](https://github.com/danfromtico/vulkan-smoke-test-switch)
  at `a4c8de29cebc972687b0e71d054d631ecb2a82a9` (MIT, Copyright (c) 2026 dantiicu). The only
  functional change is a call to the V01 capability report.
- `v01_caps.cpp` is original SSSVRecomp-NX code. It prints the device limits, feature booleans,
  descriptor-indexing features, memory heaps/types and queue families in a publication-safe form.
- No ROM, game asset or user path is read or written. The probe writes `sdmc:/SmokeTest-trace.log`.

## Status

**NOT BUILT / NOT RUN.** The driver SDK is not approved or installed. See the consolidated
approval request in `docs/m03/t05/renderer-reassessment.md`. Until that request is approved this
test is `AWAITING_DEPENDENCY`, not `PASS` or `FAIL`.

## Prerequisites

- devkitPro devkitA64 with `nacptool` and `elf2nro`.
- A Mesa NVK portlibs prefix containing `include/vulkan/vulkan.h`, `include/vulkan/vulkan_vi.h`
  and `lib/libvulkan.a`.
- `zlib`, `expat` and/or `zstd` portlibs if the selected driver archive leaves them unresolved; the
  CMakeLists links them only when present in `${DEVKITPRO}/portlibs/switch/lib`.

## Build

From the repository root, in PowerShell:

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
cmake -S switch/experiments/nvk-smoke -B out/nvk-smoke `
  -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE=switch/toolchain.cmake `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DSSSVNX_NVK_SDK=C:/tools/sssv-m03/nvk-sdk/<driver-revision> `
  -DCMAKE_MAKE_PROGRAM=<vs18>/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe
cmake --build out/nvk-smoke
```

`SSSVNX_NVK_SDK` must point at the prefix containing `lib/libvulkan.a` and `include/vulkan`.
For the `mesa-switch` unified SDK that is `<extract>/opt/devkitpro/portlibs/switch`; for the
`jhuz0/nvk-switch` tarball it is the extracted root.

Record, next to the artifact:

```powershell
Get-FileHash out/nvk-smoke/nvk-smoke.nro -Algorithm SHA256
(Get-Item out/nvk-smoke/nvk-smoke.nro).Length
git rev-parse HEAD
cmake --build out/nvk-smoke --verbose 2>&1 | Select-String 'libvulkan'
```

## SD card layout and launch

```text
sdmc:/switch/sssvnx-nvk-smoke/nvk-smoke.nro
```

Launch through hbmenu or Sphaira in **title override** mode (hold `R` while opening a title).
The probe requests `AppletType_Application`; applet/album mode does not have the memory profile
NVK needs during bring-up.

## V01 — driver initialization (pass criteria)

The console log must show all of:

1. `VK_KHR_surface` and `VK_NN_vi_surface` present.
2. One or more physical devices; `api=` at least `1.2`, device name reported.
3. The `SSSV V01 capability report` block with limits, features, memory heaps and queue families.
   The limits must include storage-buffer, sampled-image/storage-image (these also bound uniform and
   storage texel buffers), sampler and push-constant limits.
4. `vkCreateDevice` success on a queue family that supports present.
5. No `VK_ERROR_INCOMPATIBLE_DRIVER`, `VK_ERROR_INITIALIZATION_FAILED` or zero-device result.

Capture the complete console output and `sdmc:/SmokeTest-trace.log`. A photograph is acceptable for
the console output; the trace file must be copied off the SD card. Include the console model,
firmware version and launch mode.

## V02 — native presentation (pass criteria)

The probe must create a `VK_NN_vi_surface`, create a swapchain from the advertised capabilities
(FIFO, three images; the Mesa Switch WSI pins `min=max=3`), acquire an image, submit a clear,
present it, and exit cleanly after `+`. The console log must show the swapchain extent/format/present
mode and the first acquire/present results. A visible clear colour on the display is the
human-observable result; a log alone is not sufficient.

**V02 proves platform presentation only.** The RT64-specific swapchain combination (RGBA8,
`COLOR_ATTACHMENT` + `TRANSFER_DST`, FIFO, 3 images) and the 23/21-range descriptor layouts are
**V03** requirements, not V02. They need a separate probe that uses RT64's actual pipeline layout.

## Failure handling

- Stop at the first Vulkan error. Do not change clocks automatically.
- Record the exact `VkResult`, the step, the device report and the full log.
- If the driver cannot create a device, do not proceed to RT64 integration. This is a driver
  capability failure, not a compile-flag problem.
