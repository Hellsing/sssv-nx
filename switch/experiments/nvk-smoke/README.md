# NVK V01/V02 feasibility probe (isolated)

This is the smallest meaningful hardware test for the NVK-first investigation. It is **not**
part of the production build and does not link the game, RT64 or N64ModernRuntime.

- `SmokeTest.cpp` is derived from
  [`danfromtico/vulkan-smoke-test-switch`](https://github.com/danfromtico/vulkan-smoke-test-switch)
  at `a4c8de29cebc972687b0e71d054d631ecb2a82a9` (MIT, Copyright (c) 2026 dantiicu). Functional
  changes: the V01 capability report call, and the loaderless-dispatch load points described below.
- `v01_caps.cpp` is original SSSVRecomp-NX code. It prints the device limits, feature booleans,
  descriptor-indexing features, memory heaps/types and queue families in a publication-safe form.
- `vk_dispatch.h` / `vk_dispatch.cpp` are original SSSVRecomp-NX code. The approved prebuilt
  archive is a **Vulkan ICD, not a loader**: it exports `vkGetInstanceProcAddr`,
  `vk_icdGetInstanceProcAddr`, `vk_icdGetPhysicalDeviceProcAddr`,
  `vk_icdNegotiateLoaderICDInterfaceVersion` and `vk_common_GetDeviceProcAddr`, but no direct
  entry points. The dispatch layer resolves the entry points the reference source calls, exactly as
  a loader would, and macro-aliases the standard names so the reference source stays portable.
- No ROM, game asset or user path is read or written. The probe writes `sdmc:/SmokeTest-trace.log`
  and, from `sssv_dump_caps()`, `sdmc:/nvk-v01-caps.log` (the full V01 report).

## Status

**BUILT — AWAITING_HARDWARE.** The artifact below was built against the verified Option P driver
and has **not** been run on a console. It is not `PASS` or `FAIL` until the owner runs it.

| Field | Value |
|---|---|
| Source revision | `7d16294` plus the probe changes in this working tree |
| Driver | `jhuz0/nvk-switch` release `nvk-switch-mesa-25.0.7-r1` |
| Driver tarball SHA-256 | `4AB244F982DC078AAFF8C58640D7CF8A0F3AB43BBF2DAADFD00C02FBF352AF86` (verified) |
| `libvulkan.a` SHA-256 | `FF65A74B46FE749F6BE73EAC3C8968D70E312C7646F815F26B69F4AA35737D26` (verified) |
| Build | devkitA64 GCC 16.1.0, C++17, RelWithDebInfo, `-march=armv8-a+crc+crypto -mtune=cortex-a57` |
| NRO | `out/nvk-smoke/nvk-smoke.nro` — 11,993,144 B |
| NRO SHA-256 | `936C3CFBC745B1C1305B0F27DCCFACAE07B1C02AA2F867EAE6E996178CAA4BAD` |
| Reproducibility | A clean rebuild in the **same** build directory reproduces the hash. A different directory changes the linker build-id at NRO offset `0x40`; use the recorded `out/nvk-smoke` path |
| Launch mode | **Title override (application)** — the probe sets `AppletType_Application` and `__nx_heap_size = 0` |

## Prerequisites

- devkitPro devkitA64 with `nacptool` and `elf2nro` (`C:\devkitPro`).
- The verified NVK SDK prefix containing `include/vulkan` and `lib/libvulkan.a`.
- A version-matched `vk_video/` header overlay. **The 25.0.7-r1 tarball omits
  `include/vk_video`, but its own `vulkan_core.h` (VK_HEADER_VERSION 305) includes it
  unconditionally.** The overlay used here is
  `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1-compat\include\vk_video\`, copied from the pinned
  `nxvk` 25.0.7 source tree `96e6e7b`; its `vulkan_core.h` is line-for-line identical to the
  tarball's (only line endings differ).
- `zlib`, `expat` and/or `zstd` portlibs if the selected driver archive leaves them unresolved;
  the CMakeLists links them only when present. The 25.0.7 archive bundles expat and needs no
  portlib.

## Build

From the repository root, in PowerShell:

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
$cmake = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninja = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'

& $cmake -S switch/experiments/nvk-smoke -B out/nvk-smoke -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$PWD/switch/toolchain.cmake" `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DSSSVNX_NVK_SDK=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1 `
  -DSSSVNX_NVK_COMPAT_INCLUDE=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1-compat/include `
  -DCMAKE_MAKE_PROGRAM="$ninja"
& $cmake --build out/nvk-smoke
```

If PowerShell truncates compiler diagnostics at the first colon, redirect through `cmd.exe`:
`cmd.exe /c "&quot;<cmake>&quot; --build out\nvk-smoke > build.log 2>&1"` and read `build.log`.

Record, next to the artifact:

```powershell
Get-FileHash out/nvk-smoke/nvk-smoke.nro -Algorithm SHA256
(Get-Item out/nvk-smoke/nvk-smoke.nro).Length
git rev-parse HEAD
Select-String -Path out/nvk-smoke/nvk-smoke.map -Pattern 'libvulkan\.a' | Select-Object -First 3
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

**Known driver gate:** NVK only enumerates conformant discrete Turing–Ada parts unless
`NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1` is set. The jhuz0 archive sets it from a constructor with
`overwrite=0`, so a value already in the environment wins. A zero-device result is therefore a
driver/packaging failure, not a probe failure.

Capture the complete console output and `sdmc:/SmokeTest-trace.log`, and copy
`sdmc:/nvk-v01-caps.log` (the report is written to both the console and that file). A photograph is
acceptable for the console output; both files must be copied off the SD card. Include the console
model, firmware version and launch mode.

## V02 — native presentation (pass criteria)

The probe must create a `VK_NN_vi_surface`, create a swapchain from the advertised capabilities
(FIFO, three images; the Mesa Switch WSI pins `min=max=3`), acquire an image, submit a clear,
present it, and exit cleanly after `+`. The console log must show the swapchain extent/format/present
mode and the first acquire/present results. A visible clear colour on the display is the
human-observable result; a log alone is not sufficient.

**V02 proves platform presentation only.** The RT64-specific swapchain combination (RGBA8,
`COLOR_ATTACHMENT` + `TRANSFER_DST`, FIFO, 3 images) and the 23/21-range descriptor layouts are
**V03** requirements, not V02. They need a separate probe that uses RT64's actual pipeline layout;
the static fixtures are in `docs/m03/t05/v03/`.

## Failure handling

- Stop at the first Vulkan error. Do not change clocks automatically.
- Record the exact `VkResult`, the step, the device report and the full log.
- If the driver cannot create a device, do not proceed to RT64 integration. This is a driver
  capability failure, not a compile-flag problem.
- If the loaderless dispatch reports a missing entry point, record the name. That distinguishes a
  packaging gap from a driver gap.
