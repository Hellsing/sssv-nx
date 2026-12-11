# M03-T05 recovery — comparative renderer feasibility, NVK-first

> **Gate result, 2026-12-11:** V01–V04 **PASS** and V05 **measured** on the
> physical console with Option P. Results:
> [`v03-v04-hardware-results.md`](v03-v04-hardware-results.md). ADR 0003 is
> still **proposed, not accepted**; the text below is the pre-hardware analysis
> and is left as written (including its `BLOCKED` status).

- **Status:** investigation complete on the host; **hardware gate not started**.
- **Date:** 2026-12-10.
- **Starting checkpoint:** `37e6c97`.
- **Scope:** read-only research, source comparison, host-side compile checks, and an isolated
  V01/V02 probe source tree. **No dependency was installed or downloaded. No production renderer
  was changed. No hardware was run.**
- **Decision requested:** the owner approves (a) the isolated prebuilt driver probe, (b) the
  source-built Mesa/NVK production candidate, or (c) neither, and chooses the renderer direction
  at the architecture gate. M03-T05 stays `BLOCKED` until then.

This document is the T05 recovery record. It does not rewrite [ADR 0001](../../adr/0001-target-architecture.md)
or [ADR 0002](../../adr/0002-plume-interface-strategy.md). A conditional successor proposal is in
[ADR 0003 (proposed, not accepted)](../../adr/0003-nvk-renderer-path.md).

---

## 1. Agents and skills actually invoked

All sessions are DeepSeek-driven OpenCode/ECC sessions on one host and one toolchain. They are
**not** external independent corroboration. The primary session re-checked every load-bearing
claim against the pinned source; claims the primary could not confirm are marked.

| Session | ECC agent | Workstream | Scope | Result |
|---|---|---|---|---|
| `ses_d9e3fa4d9ffe7p7VeNzy3cLP0R` | `architect` | A — WaveRace RT64/NVK integration | Read `1weell/RaceWave46-Switch` @ `d55ef4b`, RT64 `6bd6c18`, SSSV RT64 `9166076`, plume `51b1ad4` | Mechanism, change classification, minimal SSSV hunk set |
| `ses_d9e3fa4d8ffeCmdGzw5vTEG2Tw` | `cpp-reviewer` | B — RT64 Vulkan requirements | RT64 `9166076`, 56 M02 SPIR-V blobs, Plume `51b1ad4`, Mesa NVK 26.3.1 | Requirements-versus-capabilities matrix |
| `ses_d9e3fa4d8ffddKMxuOvHeqV1Cs` | `cpp-build-resolver` | D — driver build feasibility | mesa-switch, nxvk, jhuz0, smoke test | Candidate comparison + approval request |
| `ses_d9e3fa4d8ffcD24HyikM8tICX8` | `cpp-reviewer` | E — deko3d fallback | T05 evidence, sa2-nx plume, uam, renut | G1/G2/G3 reassessment + fallback estimate |
| `ses_d9e3fa4d8ffbdvfuoRhFzeHDjk` | `architect` | F — N64ModernRuntime memory | SSSV runtime, DK64, MegaMan, BM64, WaveRace, Goemon | 64 MiB recommendation + patch plan |
| `ses_d9e3a962cffe7nIvDyF2gZNQsq` | `docs-lookup` | Reference / licensing | Khronos Vulkan spec, Mesa/NVK licences, Mesa AI policy | Feature/extension semantics and licence status |
| `ses_d9e34722dffe4tvj1vEIOU9Hb6` | `code-reviewer` | Adversarial review | Report, ADR 0003, governance, licensing | 15 findings: 14 accepted, 1 rejected (the texel-buffer-limit premise), 2 narrowed |

**Primary-session checks performed directly:** `git rev-parse`/`status`; pin verification; the
`deko3d_glsl.py` correction; the 56-blob count and the `RSPProcessDescriptorSet` 21-range count;
the V01/V02 source `-fsyntax-only` and `-c` AArch64 compile; the jhuz0 release-asset `HEAD`
checks; the `jhuz0` SHA-256 values from the release page.

**Rejected or narrowed during verification:**

| Claim | Verdict |
|---|---|
| "`tools/deko3d_glsl.py` is absent" (T05 gate §3) | **Corrected.** It exists at `sa2-nx/tools/deko3d_glsl.py` (22,586 B) and `_opt.py` (164,988 B). The gate searched only the plume and uam trees. The tool is GPL-3.0 and its input contract is Renut's, not RT64's, so G2 is narrowed, not solved |
| "The RSP descriptor set is small" | **Rejected.** `RSPProcessDescriptorSet` declares **21** storage ranges (`rt64_descriptor_sets.h:508-560`), on the vertex-processing path. G3 is larger than the gate recorded |
| "Mesa NVK supports Tegra" | **Narrowed.** Mesa docs do not list Tegra; the source says `/* Tegra is not currently supported */` and the conformance gate excludes non-DIS devices (`nvk_physical_device.c:97-102`). The Switch port bypasses it under `#ifndef __SWITCH__`; this is experimental |
| "jhuz0 publishes no hash" | **Corrected.** The release page publishes SHA-256 for both assets. It publishes no signature; a hash proves integrity, not authorship |
| "`capabilities.bufferDeviceAddress` is false because the extension name is absent" (Workstream B) | **Rejected.** Plume's `bufferDeviceAddressFound` also accepts `apiVersion >= 1.2` (`plume_vulkan.cpp:4301-4303`), so it is true on NVK 1.4. The RT path is off; the capability is not a blocker |
| "NVK omits the separate per-stage texel-buffer limits, so RT64's 4+12 texel buffers exceed the advertised limits" (adversarial review) | **Rejected.** `VkPhysicalDeviceLimits` has no per-stage texel-buffer fields; storage texel buffers count against `maxPerStageDescriptorStorageImages` and uniform texel buffers against `maxPerStageDescriptorSampledImages`, both `1<<20` (`nvk_physical_device.c:946-947`). V03 still must create and execute the 4+12 layout |

**Adversarial review outcome.** The `code-reviewer` found two real source errors (BDA advertisement;
`NVK_MAX_DESCRIPTOR_SET_SIZE` used as a count), the ephemeral AppData path, the HANDOFF ROM-derived
address leak, the missing smoke-test notice, and several line-reference/estimate problems. Those are
corrected here. Its texel-buffer-limit premise was rejected with the Vulkan limit semantics above.
The review was a DeepSeek subagent, not external corroboration.

### 1.1 Limitations and independence

- All six agents are DeepSeek-driven sessions in the same OpenCode/ECC installation. Agreement
  between them is **not** external corroboration.
- The primary session re-checked the load-bearing source claims; claims it could not confirm are
  marked `UNKNOWN` or `SUPPORTED HYPOTHESIS`.
- No hardware was available or run. No driver binary, SDK, Docker image or host tool was installed.
- The WaveRace SDK revision is not recorded by the reference, so no claim of exact reproduction of
  that build is made.
- Two references (`1weell` and `sa2-nx`) are public but not independent of each other in every
  respect; both were treated as behavioural references, not proof.
- The SPIR-V reflection parser was a subagent scratch tool; its numbers were re-checked against
  the shader source and the descriptor-set declarations. It is not committed.
- ECC's JavaScript-oriented `verification-loop`/`eval-harness` skills were **not** forced onto this
  C++/GPU task. The equivalent checks are the AArch64 compile/object build, the SPIR-V reflection,
  the existing T05 compile matrix, and the V01–V05 hardware gate. No JS test runner is used.

**Status vocabulary used below:** `VERIFIED` = read in the pinned source or measured host-side;
`SUPPORTED HYPOTHESIS` = consistent evidence, not executed; `UNKNOWN` = no evidence; `HARDWARE TEST
REQUIRED` = only a physical device settles it; `BLOCKED` = a dependency or decision is missing.

---

## 2. Verified starting state

```powershell
git rev-parse HEAD                     # 37e6c97ae72670a8cb3e70c7be83785751456d5b
git status --short                     # empty at session start
git -C ..\SSSV-upstream rev-parse HEAD # a4dbfe40e205bd804c76db62227e94f6d5858a9b
git -C ..\SSSV-upstream\lib\rt64 rev-parse HEAD            # 9166076c81de25c45b6f87eda32c83a4e627d0b2
git -C ..\SSSV-upstream\lib\N64ModernRuntime rev-parse HEAD # ca568b6ad79b9029d14077f0c3ffa757727c5559
```

| Item | State | Evidence |
|---|---|---|
| devkitA64 | GCC 16.1.0, libnx 4.12.0 | `aarch64-none-elf-g++ --version` |
| `C:\devkitPro\portlibs\switch` | **`bin` only** — no `lib/`, no `include/`; zlib/expat/zstd/libdrm_nouveau absent | `Get-ChildItem C:\devkitPro\portlibs\switch` |
| Rust | `rustc 1.90.0`; only `x86_64-pc-windows-msvc` target | `rustup target list --installed` |
| Meson / Ninja / Clang / CMake / Docker / Podman | absent from PATH | `Get-Command` |
| Python | `C:\Python315\python.exe` | `Get-Command python` |
| Mesa/NVK SDK / `libvulkan.a` | **absent** | `Get-ChildItem C:\devkitPro -Recurse -Filter libvulkan*.a` (empty) |
| RT64 M02 desktop build | present; 62 `.spirv.c` files, of which **56** are RT64 shaders | `Get-ChildItem build-m02 -Recurse -Filter *.spirv.c` |
| M02 renderer | **D3D12**, not Vulkan | `docs/baseline-desktop.md:203` |

**Consequence:** the NVK path cannot be built or run on this host without an approved driver
package or an approved host-toolchain installation. The T05 gate remains open.

---

## 3. Wave Race RT64/NVK architecture

The reference is [`1weell/RaceWave46-Switch`](https://github.com/1weell/RaceWave46-Switch) branch
`switch-port` at `d55ef4b9691529d694fe7357a4e8508e1b4e204e`. Its RT64 is a vendored fork of
`cdlewis/rt64` at `6bd6c1882e7a013189429d0318c37f2cd7c2c8b6`; its N64ModernRuntime is
`a39b4b60f02e18e65569c90450db464616b7dbf2`. It is **not** the SSSV RT64 pin.

### 3.1 The mechanism

| Step | What the port does | Evidence |
|---|---|---|
| Loaderless init | No `dlopen`. `volkInitialize()` uses `vk_icdGetInstanceProcAddr` directly on `__SWITCH__` | `lib/rt64/src/contrib/plume/contrib/volk/volk.c:16-18,40-49,117-123,149-158` |
| Force the ICD symbol | `-Wl,-u,vk_icdGetInstanceProcAddr` pulls the archive member without `--whole-archive` | `CMakeLists.txt:485-487` |
| Volk collision | `volk_switch_aliases.h` renames every volk global `vkX` to `volk_vkX` before `VOLK_IMPLEMENTATION`; call sites are unchanged | `plume_vulkan.cpp:9-15`; alias file |
| Instance | Adds `VK_NN_VI_SURFACE_EXTENSION_NAME` to required instance extensions | `plume_vulkan.cpp:78-80` |
| Surface | `VkViSurfaceCreateInfoNN` + `vkCreateViSurfaceNN` on the default NWindow | `plume_vulkan.cpp:2231-2243` |
| Window | RT64 gets a non-null **sentinel** `SDL_Window*`; no real SDL video window is created, because claiming the NWindow first makes `vkCreateSwapchainKHR` fail (`VK_ERROR_INITIALIZATION_FAILED`) | `src/switch_window.cpp:44-64` |
| Swapchain | RGBA8; usage `COLOR_ATTACHMENT` plus `TRANSFER_DST` when the surface advertises it; identity transform preferred; FIFO present; image count from config clamped to caps | `src/hle/rt64_application.cpp:321-329`; `plume_vulkan.cpp:2535-2550`; `:2346-2350` |
| Extent | `nwindowGetDimensions(nwindowGetDefault())`, 1280x720 fallback | `plume_vulkan.cpp:2686-2698` |
| Shaders | Host DXC: `-spirv -fspv-target-env=vulkan1.0 -fvk-use-dx-layout`; VS adds `-fvk-invert-y` | `lib/rt64/CMakeLists.txt:158-185` |
| Host `file_to_c` | Cross compiler cannot run the AArch64 tool; a host `file_to_c.exe` is required | `lib/rt64/CMakeLists.txt:98-116`; `BUILD-PERFORMANCE-SWITCH.sh:23` |
| Link | `${SDK}/lib/libvulkan.a`, then `expat zstd z nx m stdc++`; `libEGL.a`/`libglapi.a` from the same SDK | `CMakeLists.txt:464-498` |
| TLS | `-fPIC -mtp=soft -ftls-model=local-exec`; without them `thread_local` reads fault on libnx | `CMakeLists.txt:25-33` |

### 3.2 What it proves and what it does not

**Proves (static + the reference's own hardware claim):** a loaderless Mesa NVK archive can be
linked into an NRO, a VI surface and swapchain can be created, RT64's Vulkan backend can present,
and all RT64 shaders can be compiled offline by a host DXC. The reference README states stock
clocks of 1.7 GHz CPU / 300 MHz GPU / 1600 MHz memory; that is the reference's claim, not an
independent measurement by this project.

**Does not prove:** that the SSSV RT64 pin's older Vulkan/Plume backend behaves the same; that the
SSSV game renders; that the NVK driver is stable on this console/firmware; or that the reference's
exact driver revision can be reproduced. The reference does **not** record the revision or hash of
its `mesa-26.2.1-switch-unified-horizon-sdk`; only the directory name is present in
`BUILD-PERFORMANCE-SWITCH.sh:9`.

The WaveRace **sentinel `SDL_Window*`** is also not adopted. `ApplicationWindow::detectWindowMoved`
can call `SDL_GetWindowPosition` on that invalid pointer; the reference's own SDL build may tolerate
it, but it is not a portable mechanism. SSSV passes a real `NWindow*` and keeps `RT64_SDL_WINDOW_VULKAN`
off, so no SDL window function is reached.

### 3.3 Change classification

| Class | Examples | SSSV action |
|---|---|---|
| **Generic Horizon compatibility** | volk ICD bootstrap; VI surface extension/creation; `nwindowGetDimensions`; host DXC; host `file_to_c`; zstd programs off; no NFD | Reuse the mechanism; write original hunks against the MIT plume/RT64 files |
| **Generic RT64 portability** | `__SWITCH__` thread no-ops; `ApplicationWindow` Switch arms; no-arg `CreateVulkanInterface`; `MappedFile` read-only copy | Minimal: thread + window + `core.window` cast; `MappedFile` may stay fail-closed for MVP |
| **Driver-specific adaptation** | volk alias header; swapchain usage mask; RGBA8 format; identity transform | Keep as defensive; verify against the actual SDK |
| **Wave Race-specific** | sentinel SDL window; `switch_io.cpp` audio/input; composer stub; config migration; Switch defaults | **Do not transplant** |
| **Optional rendering enhancement** | WR64 RT water/sky/reflection shaders; IPO; 60 Hz interpolation defaults | **Not MVP** |
| **Diagnostic-only** | `wr64_switch_trace`; present meter; `MESA_SHADER_CACHE_DISABLE` | Optional; do not bind core logic to it |
| **Licence-restricted** | WaveRace original contributions are GPL-3.0-only | **Reference only; do not copy** |
| **Inapplicable** | WR64 game hooks, achievements, split-screen, controller smoke | **Do not transplant** |

The MIT-licensed `sa2-nx/app/thirdparty/plume` tree contains a second, independent Switch plume
Vulkan integration (VI surface, volk aliasing, device-lost handling) and is the safer source to
study for reusable expression. The WaveRace integration is useful as a behavioural reference, not
as copyable code.

---

## 4. Minimal SSSV adaptation set

The following is the **smallest** set compatible with the accepted ADR 0002 interface and the
SSSV RT64 pin. It is a proposal, not an implementation.

### 4.1 RT64 core — 4 files, 7 hunks (+ `switch/` glue)

| File at `9166076` | Hunk |
|---|---|
| `src/hle/rt64_application_window.h:15-19` | guard the SDL includes; forward-declare `SDL_Window`, `SDL_Event`, `SDL_EventFilter` (used at `:38,:55,:56,:76`) |
| `src/common/rt64_thread.cpp:50-51` | `__SWITCH__` thread-name no-op |
| `src/common/rt64_thread.cpp:58` | add `|| defined(__SWITCH__)` to the priority no-op arm |
| `src/hle/rt64_application_window.cpp:170` | `__SWITCH__` `setup(windowHandle, listener, 0)` |
| `src/hle/rt64_application_window.cpp:251-366` | `__SWITCH__` `detectRefreshRate()`/`detectWindowMoved()` no-ops; do not call SDL on the `NWindow*` handle |
| `src/hle/rt64_application.cpp:319` | change `B8G8R8A8_UNORM` to `R8G8B8A8_UNORM` on Switch |
| `src/hle/rt64_application.cpp:353` | set `rasterShaderThreads = 1` (recommended) |
| `switch/` renderer-context glue (new) | cast the runtime's opaque `WindowHandle.window` to `RenderWindow` and set `core.window`; call `app->setup(0)` |

`rt64_application_window.cpp` still includes `<SDL.h>`/`<SDL_syswm.h>` at `:6-7`; the T05 patch
must guard those includes and forward-declare the SDL types used by the class. Do **not** define
`RT64_SDL_WINDOW_VULKAN` on Switch: with the sa2-nx interface, `RenderWindow` is `NWindow*`, not
`SDL_Window*`, and `sdlWindow = window` at `:54-56` would be ill-typed.

### 4.2 Plume Vulkan backend — 6 hunks against the MIT pin `51b1ad4`

| File | Hunk |
|---|---|
| `plume_render_interface_types.h` | `__SWITCH__` `NWindow*` `RenderWindow` (already present in the accepted sa2-nx superset, so no change if that interface is used) |
| `plume_vulkan.h` | `VK_USE_PLATFORM_VI_NN` + `<switch.h>` |
| `plume_vulkan.cpp` | `VK_NN_VI_SURFACE_EXTENSION_NAME` in required instance extensions |
| `plume_vulkan.cpp` | `__SWITCH__` swapchain surface branch using `VkViSurfaceCreateInfoNN` on `desc.renderWindow` |
| `plume_vulkan.cpp` | `__SWITCH__` `getWindowSize()` using `nwindowGetDimensions(desc.renderWindow)` |
| `contrib/volk/volk.c` | four Switch hunks: no `dlfcn.h`, ICD bootstrap, no `dlclose` |

The volk alias header must be generated from the **local** `volk.h` and force-included for every
RT64/plume translation unit that can call `vk*` directly, not only `plume_vulkan.cpp`. The
WaveRace tree has direct `vk*` calls outside plume (e.g. `src/gui/rt64_inspector.cpp:110-111`);
SSSV can omit the inspector for MVP, but the safer build is a target-wide `-include`.

### 4.3 Build-system changes

The SSSV toolchain sets `CMAKE_SYSTEM_NAME Generic` (`switch/toolchain.cmake:12`), so WaveRace's
`CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch"` gates do not fire. Use an explicit `SSSVNX_SWITCH`
option. The RT64 target needs:

- a host `dxc.exe` (the pinned `src/contrib/dxc/bin/x64/dxc.exe` is present and runs on this host);
- a host `file_to_c.exe` (`build-m02/file_to_c.exe` already exists, 74,752 B);
- no `nativefiledialog-extended`, no `texture_hasher`/`texture_packer`, no SDL2 `find_package`;
- `ZSTD_BUILD_PROGRAMS=OFF`, `ZSTD_BUILD_TESTS=OFF`;
- the project `switch/compat` include path is **not** needed if `MappedFile` gets a Switch arm;
  keeping the fail-closed `mman` shim is acceptable for MVP (texture packs unavailable).

### 4.4 What must not be transplanted

The WaveRace `wr64_*` renderer/menu/IO/composer sources, the sentinel `SDL_Window*` trick, the
WR64 RT/raster-sky/reflection shader set and `RT64_WR64_VULKAN_RT`, the NVIDIA `-Od` workaround,
the present-meter/forensic instrumentation, the config migration, the WaveRace Switch defaults,
and the IPO options. The TLS flags are **not** optional.

---

## 5. Driver candidates and recommendation

The exact revision behind WaveRace's `mesa-26.2.1-switch-unified-horizon-sdk` is **not recorded**.
The candidate set below is therefore about auditable pins, not about matching a directory name.

| | A. `danfromtico/mesa-switch` | B. `PalindromicBreadLoaf/nxvk` | C. `jhuz0/nvk-switch` |
|---|---|---|---|
| Revision | `4a04094393d9e0521cf30c377086e339767c3a0f` (main, 2026-12-02) | `faad969` (26.2.2), `a5841f8` (switch), `96e6e7b` (25.0.7) | `080a647`; release tag `nvk-switch-mesa-25.0.7-r1` |
| Mesa base | 26.3.1 | 26.2.2 / 26.2.2 / 25.0.7 | 25.0.7 |
| Output | single `libvulkan.a` (+ GL/EGL archives) | `libnvk.a` + `libnvk_support.a` | single `libvulkan.a` |
| WSI | `VK_NN_vi_surface` over libnx `NWindow`, zero-copy scanout | `VK_NN_vi_surface` | `VK_NN_vi_surface` |
| Loaderless model | plain `vk*` entrypoints; volk alias required | ICD-only; `-Wl,--whole-archive` / `-u` | localizes strong globals; keeps 4–5 entrypoints |
| Host build | MSYS2 (`build-unified.sh`, hardcodes `C:/msys64`) or Docker | Linux container; custom tier-3 Rust target | **none to consume** |
| Licence | **MIT** | **GPL-2.0-or-later** in 26.2.2/`switch`; **MIT** in 25.0.7 | MIT packaging, MIT-era nxvk 25.0.7 |
| Authenticity | no tags/releases; shallow clone; commit hash only | no tags/releases; commit hash only | tag + published SHA-256; **no signature** |
| GM20B gate | bypassed in source under `#ifndef __SWITCH__` | requires `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1` in 26.x | archive sets it from a constructor |
| Status | **first architecture candidate** (production path) | fallback source candidate | optional **bring-up probe** (not production) |

**Why `mesa-switch` @ `4a04094` and not "the newest":** this commit is the one-line fix that makes
`libvulkan.a` merge with the cross-file archiver (`git show --stat 4a04094`). Earlier revisions in
the same lineage are reported to produce a link-failing archive; this was **not** independently
built here. It is the first auditable pin in the WaveRace lineage with a working single-archive
output, not an arbitrary latest. If the owner can supply the exact 26.2.1 SDK build manifest/hash,
that pin wins.

**Why the prebuilt probe is separate:** `jhuz0` is the only path that needs no new host toolchain.
It is MIT (nxvk 25.0.7), 27,235,516 B, SHA-256
`ff65a74b46fe749f6be73eac3c8968d70e312c7646f815f26b69f4aa35737d26`; the tarball is 3,091,612 B,
SHA-256 `4ab244f982dc078aaff8c58640d7cf8a0f3ab43bbf2daadfd00c02fbf352af86`. It is **probe-only**:
older Mesa, different lineage, and the release has no signature. It must not become a production
dependency without a source build or an owner-accepted provenance decision.

---

## 6. Vulkan requirements versus NVK capabilities

Source: 56 actual SPIR-V blobs from the M02 build, RT64 `9166076`, Plume `51b1ad4`, and Mesa NVK
26.3.1 `nvk_physical_device.c`. **No physical-device query has been performed.**

### 6.1 Descriptor layout versus actual shader use

Set 0 (`FramebufferRendererDescriptorCommonSet`, non-RT) has **66 ranges**: 2 UBOs, 10 structured
SSBOs, 9 byte-address SSBOs, 4 storage texel buffers, 18 immutable samplers, 22 storage images and
1 sampled image. In Vulkan terms that is **19 `STORAGE_BUFFER` + 4 `STORAGE_TEXEL_BUFFER` = 23
storage-buffer-class views**, plus 22 storage images and 18 samplers. Sets 1 and 2 are the *same*
8192-entry sampled-image set added twice; set 3 is one UBO and two sampled images.

The actual shaders declare far less than the layout:

| Shader | Storage buffers | Storage images | Samplers | Sampled images |
|---|---:|---:|---:|---:|
| `RasterPSDynamic` | **5** | 0 | 18 | 2×8192 + 1 |
| `RasterPSSpecConstant*` | 4 | 0 | 18 | 2×8192 + 1 |
| `RasterVSDynamic` | 3 | 0 | 0 | 0 |
| `RasterVSSpecConstant*` | 2 | 0 | 0 | 0 |
| `RSPProcessCS` | **9** | 0 | 0 | 0 (+12 uniform texel buffers) |
| `DebugPS` | 0 | **16** | 0 | 0 |

Worst case in one stage: **9 storage buffers**, **16 storage images**, **18 samplers**,
**16,385 sampled images** (2×8192 + 1) and **8,192-entry fixed arrays**. Push constants are at most
56 B (`FbReinterpretCB`); the raster pipeline uses 32 B (`RasterParams`).

### 6.2 Requirements-versus-capabilities matrix

| Requirement | RT64 value | NVK (GM20B source) | Status |
|---|---|---|---|
| Vulkan API | appInfo 1.2 | 1.4 on SoC (host-image-copy path) | VERIFIED source; device query |
| `VK_KHR_surface` + `VK_NN_vi_surface` | required | advertised | VERIFIED source; V01 |
| `VK_KHR_swapchain` | required | advertised | VERIFIED source; V02 |
| `VK_EXT_descriptor_indexing` | required for the texture array | advertised | VERIFIED source; V01/V03 |
| `runtimeDescriptorArray` / `partiallyBound` / `variableDescriptorCount` | used (one range) | true | VERIFIED source; V03 |
| `VK_EXT_robustness2` `nullDescriptor` | used for dummy descriptors | advertised; true | VERIFIED source; V03 |
| `VK_EXT_scalar_block_layout` | used by Plume/RT64 layouts | advertised; true | VERIFIED source |
| `VK_EXT_sample_locations` | optional MSAA | advertised | VERIFIED source; optional (MVP MSAA off) |
| `STORAGE_BUFFER`, active per stage | 5 raster / 9 RSP | `1<<20` | VERIFIED source |
| `STORAGE_BUFFER`, declared in set 0 | 19 | `1<<20` | VERIFIED source |
| `STORAGE_TEXEL_BUFFER`, set 0 | 4 | counted under `maxPerStageDescriptorStorageImages` = `1<<20` | VERIFIED source (Vulkan API semantics) |
| `UNIFORM_TEXEL_BUFFER`, RSP set | 12 | counted under `maxPerStageDescriptorSampledImages` = `1<<20` | VERIFIED source (Vulkan API semantics) |
| Per-stage storage images | 22 declared / 16 used | `1<<20` | VERIFIED source |
| Per-stage samplers | 18 | `1<<20` | VERIFIED source |
| Per-stage sampled images | 16,385 | `1<<20` | VERIFIED source |
| Descriptor array size | 8,192 ×2 | `NVK_MAX_DESCRIPTORS = 1<<20` (`nvk_private.h:27`) | VERIFIED source |
| `maxBoundDescriptorSets` | 4 (sets 0–3) | 32 | VERIFIED source |
| `maxImageDimension2D` | 1080p-class | 0x4000 | VERIFIED source |
| MSAA sample counts | 1 for MVP; RT64 supports 1/2/4/8 | 1/2/4/8 | VERIFIED source; optional |
| `shaderStorageImageReadWithoutFormat` | 37 blobs | true for `cls ≥ MAXWELL_A` | VERIFIED source |
| `shaderStorageImageWriteWithoutFormat` | not used | true | VERIFIED source |
| `shaderStorageImageExtendedFormats` | 5 blobs | true | VERIFIED source |
| `maxPushConstantsSize` | 32–56 B | 256 | VERIFIED source |
| `maxStorageBufferRange` | arenas | `UINT32_MAX` | VERIFIED source |
| `maxUniformBufferRange` | ≤12 B | 65,536 | VERIFIED source |
| `samplerMirrorClampToEdge` | used by the sampler library | extension + feature | VERIFIED source |
| Geometry shader | unused | true | VERIFIED source |
| Fragment shader interlock | unused | true for Maxwell B | VERIFIED source |
| Timeline semaphore | not on MVP path | true | VERIFIED source |
| Buffer device address | RT path only (`RT_ENABLED=0`) | advertised (`VK_KHR_buffer_device_address` and `VK_EXT_buffer_device_address` true; `nvk_physical_device.c:138,247,493`); core 1.2 feature | VERIFIED source — not on MVP path |
| `VK_KHR_present_id`/`present_wait` | optional | **not advertised for `__SWITCH__`** | VERIFIED source — Plume `presentWait=false`, timer pacing |
| Queue families | one DIRECT/COMPUTE/COPY | one family, `queueCount=1` | SUPPORTED HYPOTHESIS; V01 |
| `R8G8B8A8_UNORM` swapchain, FIFO, 3 images | required | WSI advertises both RGBA8/BGRA8, FIFO/IMMEDIATE, `min=max=3` | VERIFIED source; V02 |
| Depth `D32_FLOAT` | required | depth path present; exact features need query | VERIFIED source; V01/V03 |
| `R16G16B16A16_UNORM` HDR RT | possible (`preferHDR` true on 4 GB) | format table not in checkout | **UNKNOWN — device query; force SDR for MVP** |
| Pre-Turing descriptor lowering of 18 samplers + 2×8192 images + 19 SSBOs | — | Maxwell uses a CB0-window path, not Turing bindless | **HARDWARE TEST REQUIRED (V03/V04)** |

**Descriptor-limit note.** `NVK_MAX_DESCRIPTOR_SET_SIZE = 1<<30` is a **byte size** used for
descriptor-buffer support, not a descriptor count; the count limit is `NVK_MAX_DESCRIPTORS = 1<<20`.
Vulkan has **no separate per-stage texel-buffer limit fields**: storage texel buffers count against
`maxPerStageDescriptorStorageImages`, and uniform texel buffers count against
`maxPerStageDescriptorSampledImages` (both `1<<20` here). The earlier "separate texel limits are
missing" claim is therefore **rejected**. V03 must still create the actual 4-storage-texel +
12-uniform-texel layout and execute it; a limit query alone is not sufficient.

**Present-wait note.** The upstream Mesa `docs/features.txt` lists `VK_KHR_present_wait` as DONE
for NVK, but the `mesa-switch` 26.3.1 source explicitly excludes `VK_KHR_present_id`/`present_wait`
for `__SWITCH__` (`nvk_physical_device.c:192-197`). The `nxvk` 26.2.2 `switch/README.md` does not
list it; the feature table does. Plume treats absence conservatively (`presentWait=false`), so RT64
uses timer pacing. The V01 report must record what the actual driver enumerates.

### 6.3 What G3 means under Vulkan

The 23-vs-16 problem is **a deko3d block-layout limit, not a Vulkan limit**. NVK reports
`maxPerStageDescriptorStorageBuffers = maxDescriptorSetStorageBuffers = 1<<20`, and the MVP
ubershaders declare 5–9 storage buffers. Sets 0–3 coexist; there is no one-image-table-per-command-
buffer rule. G3 does **not** transfer to the NVK candidate.

What remains is a different, smaller risk: GM20B is a pre-Turing descriptor path
(`nvk_use_bindless_cbuf`/`nvk_use_hw_root_table` require Turing), the raster PS declares two fixed
8,192-entry arrays while Plume allocates a variable count, and HDR render-target support is not in
the source checkout. These are V03/V04/V01 items, not a layout-capacity blocker. For the first MVP,
force SDR (`usesHDR=false` / `internalColorFormat=SDR`) until V01 confirms
`R16G16B16A16_UNORM` is blendable and storage-capable; advanced color is not a first-build
requirement.

---

## 7. G1/G2/G3 per renderer

| Renderer | G1 (shader format) | G2 (HLSL→GLSL→uam) | G3 (23 vs 16) | Verdict |
|---|---|---|---|---|
| **A. RT64 + Vulkan + NVK** | **N/A** — Vulkan backend accepts SPIR-V | **N/A** — no GLSL/uam; the 56 SPIR-V blobs are the path | **N/A** — Vulkan limits 1<<20; 5–9 active SSBOs | Not blocked by G1–G3; hardware gate only |
| **B. RT64 + Plume + deko3d** | **Open** | **Open** (tool exists, wrong contract) | **Open and larger** (raster 23, RSP 21) | XL fork; fallback |
| **C. libultraship/OpenGL** | N/A | N/A | N/A | S2DEX/extended-GBI coverage unproven |
| **D. GLideN64/OpenGL** | N/A | N/A | N/A | Licence hard fail |

### 7.1 deko3d — corrected status

| Blocker | Status | Evidence |
|---|---|---|
| **G1** — RT64 has no `DEKO3D` shader format | **Open.** The enumerant exists in the vendored interface; RT64's `CREATE_SHADER_INPUTS` and both raster switches still have no `DEKO3D` arm | `rt64_shader_library.cpp:168-174`; `rt64_raster_shader.cpp:416-442,497-517`; `plume_deko3d.cpp:2024-2028,3408` |
| **G2** — HLSL→GLSL→uam pipeline | **Narrowed, not solved.** `sa2-nx/tools/deko3d_glsl.py` exists (22,586 B, GPL-3.0) but its input contract is Renut's: `-DBANJO_DEKO3D`, no `-fvk-invert-y`, no surviving push constants, ≤15 SSBOs + raw window, explicit UBO map, and it emits `// banjo-dk` metadata. RT64's HLSL does not meet that contract | `deko3d_glsl.py:1-20,344-345,366-381,385-406`; `rt64_raster_shader.cpp:216-218` |
| **G3** — 23 storage ranges vs 16 slots | **Open and larger than recorded.** The raster common set has 23; `RSPProcessDescriptorSet` alone has **21** on the vertex path. The backend's layout builder counts `FORMATTED_BUFFER` and `READ_WRITE_FORMATTED_BUFFER` as SSBO slots (`plume_deko3d.cpp:2970-2980`), so the RSP set's 12 formatted + 9 structured ranges are 21 SSBO slots, not 9. The backend also has one image table and one sampler table per command buffer, and silently stops storage bindings at slot 16 | `rt64_descriptor_sets.h:216-285,508-560`; `plume_deko3d.cpp:2970-2980`; `plume_deko3d_commands.cpp:1198-1216,1248-1252` |

The deko3d route is a **permanent fork** of RT64's descriptor data model and shader corpus. The
fallback estimate is **8–14 engineering weeks** to a first honest pixel, plus 2–4 weeks of console
debugging, dominated by the descriptor arena and the `RWTexture2D` load/store path. This is a
**SUPPORTED HYPOTHESIS**, not a measured schedule: it excludes the full 56-shader corpus validation
and the one-image/one-sampler-table limitation. It is not a small patch set.

---

## 8. Shader generation and runtime compilation

| Stage | State | Evidence |
|---|---|---|
| HLSL → SPIR-V | **Proven offline.** The pinned DXC generated 56 RT64 SPIR-V blobs in the M02 desktop build (`build-m02/src/shaders/*.spirv.c`; 62 `.spirv.c` total including 6 launcher shaders) | `Get-ChildItem build-m02 -Recurse -Filter *.spirv.c` → 62; RT64 subset → 56 |
| Vulkan pipeline compilation | At runtime via `vkCreateGraphicsPipelines`/`vkCreateComputePipelines`; NVK/NAK translates the SPIR-V | Plume `VulkanDevice`; NVK source |
| NVK/NAK translation | Driver-side; **hardware test required** | `nvk_physical_device.c`; no execution |
| Runtime HLSL/DXC | **Not needed.** The SPIR-V path uses `respv::Optimizer::run` to rewrite spec constants in an existing blob; `generateShaderText` is Windows-only | `rt64_raster_shader.cpp:101-139,179-218` |
| Pipeline caching | RT64/Plume cache; NVK disk cache exists; `MESA_SHADER_CACHE_DISABLE` is a diagnostic, not a requirement | `rt64_raster_shader_cache.cpp`; WaveRace `rt64_renderer.cpp:424-430` |
| GPU execution | **Hardware test required** | V03/V04 |

The 59-shader figure is the CMake build list (56 non-Windows SPIR-V + 3 Windows-only DXIL library
shaders). The initial MVP uses the 56 SPIR-V blobs. RT64 creates the shader objects for the whole
set at startup; the spec-constant raster variants are created on demand by `RasterShaderCache`, and
the ubershader is the fallback. The Vulkan backend accepts the SPIR-V path, so no lazy/subset source
change is required for the first build.

---

## 9. N64ModernRuntime memory architecture

### 9.1 SSSV runtime, as pinned

| Site | Call | Length | Protection |
|---|---|---|---|
| `librecomp/src/recomp.cpp:855` | `mmap(NULL, allocation_size, PROT_NONE, MAP_ANON and MAP_PRIVATE)` | **4 GiB** (`addresses.hpp:12`) | none |
| `librecomp/src/recomp.cpp:859` | `mprotect(rdram, mem_size, RW)` | **512 MiB** (`addresses.hpp:10`) | RW |
| `librecomp/src/recomp.cpp:909` | `munmap(rdram, allocation_size)` | 4 GiB | — |
| `switch/compat/sys/mman.h:25-46` | project shim | any | `mmap` fails, `mprotect` fails |

**Correction to the link-graph document:** `recomp.cpp` commits **512 MiB**, not the 8 MiB RDRAM
window (`docs/m03/link-graph.md:186-188`). The 8 MiB is `osMemSize`, not the allocation.

### 9.2 Address translation

`MEM_W(offset, reg)` = `*(int32_t*)(rdram + (reg + offset - 0xFFFFFFFF80000000))`
(`N64Recomp/include/recomp.h:95-108`). There is no masking and no bounds check. The 4 GiB
`allocation_size` is the sign-extended 32-bit space; KSEG1 `0xA0000000` maps to offset `0x20000000`
(512 MiB), i.e. the first byte past upstream's RW window. **Two independent local measurements**
(a literal scan of the generated code and the overlay section table; neither committed, exact
addresses withheld as ROM-derived) found no KSEG1/KSEG2 access and a code ceiling below the 8 MiB
RDRAM window; the patch-data size agrees with that ceiling. The runtime constants are:

| Item | Address | Offset |
|---|---|---|
| `patch_rdram_start` (runtime constant) | `0x80801000` | 8.00 MiB |
| `cart_handle` (runtime constant) | `0x80800000` | 8.00 MiB |
| `mod_rdram_start` / heap base | `0x81000000` | 16 MiB |
| Patch data end | build-time computed from the local `patches.bin`; must stay below `mem_size` | — |

### 9.3 The five ports

| Port | `mem_size` | `allocation_size` | Allocation | `mprotect` | Mods/JIT |
|---|---|---|---|---|---|
| DK64 | **64 MiB** | 64 MiB | `mmap`→`aligned_alloc` + memset | returns 0 | libnx Jit + dual mapping |
| MegaMan | **64 MiB** | 64 MiB | `aligned_alloc` + memset | inert | none |
| BM64 | **32 MiB** | 4 GiB (unused) | `calloc(mem_size)` | inert | none |
| WaveRace | **128 MiB** | 4 GiB (unused) | `calloc(1, mem_size)` | inert | none |
| Goemon | **512 MiB** | 512 MiB | `aligned_alloc` + memset | returns 0 | unknown |

No port changes `heap.cpp`, `overlays.cpp` or `MEM_*`. All lose the guard region; a stray access
above `mem_size` corrupts the newlib heap. Goemon's README records that 512 MiB does not run in
applet mode.

### 9.4 Recommendation for M04

**Status: SUPPORTED HYPOTHESIS.** 64 MiB is derived from the static ceiling and the 16 MiB heap
base, corroborated by two independent scans of the generated code; it leaves a 48 MiB o1heap arena
and a 4× margin over the runtime floor. The gameplay pointer trace below is **HARDWARE TEST
REQUIRED** before it is treated as the final size. 128 MiB is the RT64-reference value and the
one-line fallback.

1. Add a `__SWITCH__` branch to `addresses.hpp`: `mem_size = SSSVNX_RDRAM_MIB * 1 MiB`
   (default **64**), `allocation_size = mem_size`.
2. Add a `__SWITCH__` allocation branch to `recomp.cpp` before the POSIX `mmap`:
   `aligned_alloc(0x1000, mem_size)`, `memset`, `alloc_failed = rdram == nullptr`.
3. Free with `std::free` in the Switch branch of the teardown.
4. Assert the runtime patch-data end (computed from the locally built `patches.bin`; exact value
   stays out of the public tree as ROM-derived) is inside `mem_size` in `overlays.cpp`.
5. Keep the `switch/compat/sys/mman.h` shim **fail-closed**. Do not add a global no-op `mprotect`.
   The no-op is safe for RDRAM only because LiveRecomp/mods are excluded; executable pages need a
   separate W^X mechanism (DK64's dual mapping) if mods are ever enabled.
6. Expose `SSSVNX_RDRAM_MIB` as a cache variable; 128 MiB is the one-line fallback.
7. Account for `__nx_nv_transfermem_size`: DK64 sets **32 MiB** because nvdrv keeps a bookkeeping
   entry per GPU allocation. NVK will consume this too.
8. Host validation: a small CTest that includes the patched `addresses.hpp` and asserts
   `mem_size == 64 MiB`, patch end < `mem_size`, heap base + 1 MiB < `mem_size`. Hardware: one
   level with pointer logging at `osViSwapBuffer`, `osAiSetNextBuffer`, `osPiStartDma` and
   `osSpTaskStartGo`; confirm max offset < 16 MiB; log `svcGetInfo` totals and applet type.

**Uncertainty:** the title-screen baseline does not prove gameplay-only pointers stay below
64 MiB. The pointer trace is the smallest measurement that closes it. 512 MiB is not carried
forward.

---

## 10. Available experimental results

| Check | Command | Result |
|---|---|---|
| V01/V02 harness syntax | `aarch64-none-elf-g++ -std=c++17 -fsyntax-only -D__SWITCH__ -DVK_USE_PLATFORM_VI_NN -I<Mesa include> -I<libnx> ... SmokeTest.cpp v01_caps.cpp` | **exit 0** |
| V01/V02 harness AArch64 objects | same with `-c -O2` and the project arch flags | **exit 0**; `SmokeTest.o` 40,824 B, `v01_caps.o` 9,456 B |
| 56 RT64 SPIR-V blobs | `Get-ChildItem build-m02 -Recurse -Filter *.spirv.c` | **62 total / 56 RT64** |
| T05 compile matrix | `tools/m03/t05/compile_matrix.ps1` (existing evidence) | **54/81 clean at C++17**; not re-run |
| V01 driver init | — | **NOT PERFORMED** — no driver SDK |
| V02 presentation | — | **NOT PERFORMED** — no driver SDK |
| V03 resource test | — | **NOT PERFORMED** |
| V04 representative shaders | — | **NOT PERFORMED** |
| V05 performance | — | **NOT PERFORMED** |

No hardware execution is claimed. The compile checks prove source/toolchain/header compatibility,
not driver behaviour or rendering.

**Exact host compile check (reproducible):**

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
$gxx = 'C:\devkitPro\devkitA64\bin\aarch64-none-elf-g++.exe'
$dir = 'C:/Users/laris/OneDrive/Dokumente/SSSV/switch/experiments/nvk-smoke'
$mesa = 'C:/tools/sssv-m03/nvk-research/mesa-switch/include'

# syntax-only, both files
& $gxx -std=c++17 -fsyntax-only -D__SWITCH__ -DVK_USE_PLATFORM_VI_NN `
  "-I$mesa" '-IC:/devkitPro/libnx/include' '-IC:/devkitPro/portlibs/switch/include' `
  "$dir/SmokeTest.cpp" "$dir/v01_caps.cpp"
# expect exit 0, no output

# AArch64 objects (host-side; no driver link)
$out = 'C:\tools\sssv-m03\nvk-research\out\nvk-smoke-obj'
New-Item -ItemType Directory -Force -Path $out | Out-Null
& $gxx -std=c++17 -c -O2 -D__SWITCH__ -DVK_USE_PLATFORM_VI_NN `
  "-I$mesa" '-IC:/devkitPro/libnx/include' '-IC:/devkitPro/portlibs/switch/include' `
  '-march=armv8-a+crc+crypto' '-mtune=cortex-a57' '-mtp=soft' '-ftls-model=local-exec' `
  "$dir/SmokeTest.cpp" -o "$out/SmokeTest.o"
& $gxx -std=c++17 -c -O2 -D__SWITCH__ -DVK_USE_PLATFORM_VI_NN `
  "-I$mesa" '-IC:/devkitPro/libnx/include' '-IC:/devkitPro/portlibs/switch/include' `
  '-march=armv8-a+crc+crypto' '-mtune=cortex-a57' '-mtp=soft' '-ftls-model=local-exec' `
  "$dir/v01_caps.cpp" -o "$out/v01_caps.o"
Get-ChildItem $out | Select-Object Name,Length
# expect SmokeTest.o 40824 B, v01_caps.o 9456 B
```

---

## 11. Hardware tests still required

| Test | Artifact | Pass criteria | Evidence |
|---|---|---|---|
| **V01** driver init | `nvk-smoke.nro` | instance with `VK_KHR_surface` + `VK_NN_vi_surface`; ≥1 physical device; API ≥1.2; device creation; V01 block with limits (`maxPerStageDescriptorSamplers`, storage/sampled images, storage buffers, push constants, memory heaps/queues); no `VK_ERROR_INCOMPATIBLE_DRIVER` | console log + `sdmc:/SmokeTest-trace.log` |
| **V02** presentation | same | VI surface; generic swapchain from caps (FIFO, 3 images), acquire, clear, present, first-frame log, clean exit. **V02 proves platform presentation only** | console log + visible clear + trace |
| **V03** RT64 resources | new probe | RT64 swapchain combination (RGBA8, `COLOR_ATTACHMENT` + `TRANSFER_DST`, FIFO, 3 images); full 23-range raster layout (19 `STORAGE_BUFFER` + 4 `STORAGE_TEXEL_BUFFER`) and 21-range RSP layout (9 `STORAGE_BUFFER` + 12 `UNIFORM_TEXEL_BUFFER`); 5–9 active SSBOs; descriptor indexing/variable count; compute + graphics→compute sync; readback | deterministic buffer/image readback + visible frame |
| **V04** RT64 shaders | SPIR-V fixtures | representative `RasterVS/PS`, `RSPProcessCS`, `FbWriteColorCS`, `TextureDecodeCS`, `VideoInterfacePS` execute correctly | expected pixels/words |
| **V05** performance | nxvk-bench-derived | init, memory, pipeline creation, GPU work, submit, present at stock clocks | median/p95 report |

Every artifact must record path, full SHA-256, size, source revision, build ID, driver revision,
build configuration, SD layout, launch mode, instructions, expected output and pass/fail criteria.
No test NRO may be published. V01/V02 are the first executable task after dependency approval.

---

## 12. Remaining effort per candidate

| Candidate | Effort to first honest pixel | Why |
|---|---|---|
| **A. RT64 + Vulkan + NVK** | **S–M** (estimated 2–6 engineering weeks, excluding hardware debugging): 7 RT64 hunks, 6 plume hunks, build-system changes, driver integration | The Vulkan backend, 56 shaders and `re-spirv` specialization already exist; no renderer data-model change |
| **B. RT64 + Plume + deko3d** | **XL** (8–14 weeks + 2–4 weeks console debugging) | G1/G2/G3; permanent descriptor-model/shaper fork |
| **C. Recompile + libultraship/OpenGL** | **M–L**, plus unknown S2DEX/extended-GBI work | BM64 proves libultraship Fast3D on Switch, but SSSV needs S2DEX and RT64 extended opcode `0x64`; no source evidence of coverage in the shallow clone |
| **D. Recompile + GLideN64/OpenGL** | **M** technically | **Hard gate:** GPL-2.0-only cannot combine with GPL-3.0; D-14 excludes it |

These are engineering estimates, not measured schedules. A is the only candidate that preserves
the SSSV RT64 behaviour with a real, already-present Vulkan backend.

---

## 13. Licensing and provenance

| Component | Licence | Status |
|---|---|---|
| RT64 `9166076` | MIT | Unchanged |
| plume `51b1ad4` / sa2-nx plume | MIT | Unchanged; interface superset already accepted |
| Mesa core | MIT (per-file exceptions) | Compatible; retain notices |
| `danfromtico/mesa-switch` | MIT | Compatible; retain notices |
| `nxvk` `switch-mesa-25.0.7` | MIT | Compatible |
| `nxvk` `switch-mesa-26.2.2` / `switch` | **GPL-2.0-or-later** | Compatible with GPL-3.0, but the linked NRO is a GPL combined work; source-availability obligation |
| `jhuz0/nvk-switch` packaging | MIT | Compatible; release hash published, no signature |
| `1weell/RaceWave46-Switch` original code | **GPL-3.0-only** | Reference only; do not copy into this currently-unlicensed tree without an owner licensing decision |
| `danfromtico/vulkan-smoke-test-switch` @ `a4c8de2` | MIT | Isolated V01/V02 probe source; notice in `THIRD_PARTY_NOTICES.md` §1.3; not production |
| `SSSV_Recomp` | **none** | Still blocks binary distribution (§5); unchanged by this investigation |
| GLideN64 | GPL-2.0-only | Excluded by D-14 and by licence incompatibility |

**Mesa AI policy:** `mesa-switch/AGENTS.md:20-27` forbids changes to `src/nouveau` and
`src/gallium/drivers/nouveau`, and the Nouveau Humanity policy forbids LLM-generated code. Any
future driver patch must be human-authored and human-reviewed; agents must not submit it. This does
not block using an unmodified driver.

**No new licence blocker** is introduced by the NVK candidate. The existing `SSSV_Recomp` no-licence
gate and the binary-distribution prohibition remain exactly where they were.

---

## 14. Architecture recommendation

### 14.1 Weighted comparison

Scores are 1–5; `UNKNOWN` is not scored as a number. Hard gates are not weighted.

| Criterion | Weight | A: RT64+Vulkan+NVK | B: RT64+deko3d | C: libultraship/GL | D: GLideN64/GL |
|---|---:|---|---|---|---|
| Rendering correctness | 25% | **5** (same RT64, real shaders) | **5** (same RT64) | **2–3** (S2DEX/extended GBI unproven) | **3** (S2DEX yes, extended GBI unknown) |
| SSSV RT64 behaviour preserved | 20% | **5** | **5** | **1** | **1** |
| Remaining implementation effort | 20% | **4** (S–M) | **1–2** (XL) | **3** | **3** |
| Stock-clock performance / memory | 15% | **UNKNOWN** (reference claim only) | **UNKNOWN** (uber-shader risk) | **2–3** | **2** |
| Maintainability | 10% | **4** (small patches, upstream backend) | **1** (permanent fork) | **3** | **2** |
| Reference maturity | 5% | **4** (WaveRace RT64/NVK; sa2-nx optional NVK) | **2** (no RT64/deko3d precedent) | **4** (BM64) | **4** (DK64/MegaMan/Goemon) |
| Reproducible build | 5% | **2–3** (driver toolchain/provenance) | **4** (devkitPro-native) | **4** | **4** |
| **Hard gate** | — | licence pass; essential features likely, **hardware unproven** | **G3 capacity + G1/G2** | S2DEX/extended GBI unproven | **GPL-2.0-only vs GPL-3.0** |

**Interpretation.** A wins on correctness, preservation and effort. The correctness scores describe
the renderer's *design capability*, not a hardware-verified result; the hard gate is the V01–V05
run. Effort scores are qualitative; the 8–14 week deko3d figure is a **SUPPORTED HYPOTHESIS** and is
not converted into a precise score. B is the fallback if A fails, but its hard gate is a renderer
data-model fork, not a missing flag. C cannot be recommended without source evidence that libultraship Fast3D covers SSSV's S2DEX
and RT64 extended GBI; that evidence is not in the shallow BM64 clone. D is excluded by licence and
by D-14.

### 14.2 Recommendation

**Recommend NVK as the production route *only conditionally*: proceed to the V01–V05 hardware
gate now; do not accept NVK as production until V01–V05 pass.** This is an investigation priority,
not an accepted architecture. Retain deko3d as the fallback; do not freeze the deko3d patch set.
Do not migrate to a source port.

The strongest argument **for NVK**: the SSSV RT64 pin already contains a Vulkan backend; the 56
SPIR-V shaders already exist and are generated by the pinned host DXC; `re-spirv` specialization is
CPU-side and available; NVK advertises the descriptor/feature set; and one public Switch project
(WaveRace) **reports** RT64 + plume Vulkan on NVK, while a second public project (sa2-nx) contains a
Switch plume Vulkan backend used by Renut, not RT64. The remaining integration is small and does not
fork RT64.

The strongest argument **for retaining deko3d**: it is devkitPro-native, needs no experimental
driver, and the T05 compile matrix is 54/81 clean. But G1–G3 require missing shader-format arms, a
different tool contract, a 23/21-range descriptor arena against 16 slots and one image table per
list — an effectively permanent RT64 fork with an 8–14 week estimate. That is a larger and riskier
body of work than the NVK platform patch set.

The decisive missing evidence is physical-device V01–V05, especially V03/V04. A successful V01/V02
does **not** establish NVK viability.

---

## 15. Existing work retained

- RT64 pin `9166076`, N64ModernRuntime `ca568b6`, SSSV_Recomp `a4dbfe4` — unchanged.
- 56 RT64 SPIR-V blobs and the pinned host DXC/file_to_c — reused.
- T05 compile matrix (54/81 clean), residuals, warning deduplication — retained as evidence.
- ADR 0002 sa2-nx plume interface superset — retained; no signature changes measured.
- Runtime libraries `libsssvnx_ultramodern.a`, `libsssvnx_librecomp.a` — retained.
- Frozen M01 smoke NRO and its hash — retained.
- `switch/` stub, toolchain, compat shims — retained.
- deko3d/uam research — retained as the fallback; not vendored, not frozen.

Nothing was deleted or rewritten. No historical ADR decision was modified. No M00–M02 milestone
was reopened, and no new comprehensive master plan was created. M03-T05 remains `BLOCKED`.

---

## 16. Proposed ADR

[ADR 0003 — NVK renderer path (proposed, not accepted)](../../adr/0003-nvk-renderer-path.md)
records the conditional decision, the new evidence, the deko3d-specific blockers, the NVK risks, the
migration scope, the preserved work and the fallback. **It is not accepted.** The owner accepts or
rejects it after V01–V05.

---

## 17. Consolidated dependency approval request

**One request, two options.** Option A is the first **architecture** candidate (the WaveRace
`mesa-switch` lineage, source-built). Option P is an optional, lower-friction **bring-up probe**;
it is not the architecture candidate and must not become a production dependency. Approving only
Option P is sufficient to start the hardware bring-up; approving Option A is required for the
production path.

### Option P — prebuilt bring-up probe (optional, fastest)

| Field | Value |
|---|---|
| Source | `https://github.com/jhuz0/nvk-switch` release `nvk-switch-mesa-25.0.7-r1` |
| Asset | `nvk-switch-25.0.7.tar.xz` (3,091,612 B) — preferred, because it carries `include/vulkan` and `NOTICE.md`; bare `libvulkan.a` (27,235,516 B) is only useful if Mesa headers are already present |
| Published SHA-256 | tarball `4ab244f982dc078aaff8c58640d7cf8a0f3ab43bbf2daadfd00c02fbf352af86`; archive `ff65a74b46fe749f6be73eac3c8968d70e312c7646f815f26b69f4aa35737d26` |
| Licence | MIT (jhuz0 packaging; nxvk 25.0.7 MIT; Mesa MIT; expat MIT) |
| Authenticity | Published SHA-256 confirms integrity; **no signature**. Accepted only as a probe, not production |
| Location | `C:\tools\sssv-m03\nvk-sdk\25.0.7-r1\` (project-local, untracked) |
| Disk | ~30 MB extracted |
| Purpose | V01/V02 only: prove driver init, VI surface, swapchain and present on the owner's console |
| Alternatives | Option A source build; stop and retain deko3d |
| Rollback | Delete the directory; no global state |
| Validation | `Get-FileHash` against the published value; inspect `exported-symbols.txt`; build `switch/experiments/nvk-smoke`; owner runs on hardware and returns the console log + `sdmc:/SmokeTest-trace.log` |

**Option P limitation.** V01/V02 on the 25.0.7 probe prove the **platform mechanism only**. A second
V01 run on the production 26.x candidate is required; the descriptor/feature matrix in §6 is derived
from 26.3.1, not 25.0.7.

### Option A — production-candidate source build

| Field | Value |
|---|---|
| Source | `https://github.com/danfromtico/mesa-switch` @ `4a04094393d9e0521cf30c377086e339767c3a0f` (Mesa 26.3.1) |
| Expected files | `lib/libvulkan.a`, `lib/libEGL.a`, `lib/libGL.a`, `lib/libGLESv1_CM.a`, `lib/libGLESv2.a`, `lib/libglapi.a`, `lib/pkgconfig/*.pc`, `lib/cmake/*`, `include/vulkan/vulkan.h`, `include/vulkan/vulkan_vi.h` |
| Licence | MIT |
| Authenticity | Full-history commit hash; no tags/releases. Record the hash in `docs/deps.lock.md`; a local archive hash proves integrity only |
| Location | `C:\tools\sssv-m03\nvk-sdk\4a040943\` (project-local); point `SSSVNX_NVK_SDK` at `<location>\opt\devkitpro\portlibs\switch` |
| Disk | Estimated 6–10 GB build tree (unmeasured); SDK stage low hundreds of MB |
| Host prerequisites | MSYS2 packages `meson ninja flex bison python`; LLVM/Clang 15-class host toolchain; Rust target `aarch64-unknown-linux-gnu`; SPIRV-Tools/Headers `vulkan-sdk-1.3.290.0`; Switch portlibs `switch-zlib`, `switch-libexpat`, `switch-libzstd`; `switch-libdrm_nouveau` headers only. These are **new installs**, not overwrites; stage them into a project-local prefix where possible |
| Known host mismatch | `build-unified.sh` hardcodes `C:/msys64`; this host has `C:\devkitPro\msys2`. Use a project-local MSYS2 at `C:\tools\sssv-m03\msys64` or adapt the script; do not modify the global devkitPro prefix |
| Purpose | Production candidate and reproducibility record |
| Alternatives | Option P probe; `nxvk` 26.2.2 (GPL-2.0-or-later, container); deko3d fallback |
| Rollback | Delete the build tree and SDK directory; no global install |
| Validation | Build, then `aarch64-none-elf-nm --defined-only libvulkan.a` and confirm `vkGetInstanceProcAddr` and `vkCreateInstance` are defined; link `nvk-smoke`; run V01/V02; record archive SHA-256 |

### Not requested

No global PATH change, **no overwrite of an existing devkitPro portlib**, no Docker installation, no
global OpenCode/ECC configuration change, no dependency pin upgrade, no production renderer patch,
no Git push, no publication. Any new devkitPro portlib required by Option A is a separate package
install and needs explicit per-package approval; prefer a project-local prefix over the global one.

---

## 18. Exact next executable task

**After the owner approves Option P (or Option A), the next task is:**

1. Verify and extract the approved driver into `C:\tools\sssv-m03\nvk-sdk\<revision>\`.
   For Option A, use its `opt\devkitpro\portlibs\switch` subtree as the SDK prefix; for Option P,
   use the extracted tarball root (it contains `lib/libvulkan.a` and `include/vulkan`).
2. Build `switch/experiments/nvk-smoke` with `-DSSSVNX_NVK_SDK=<that prefix>`; the exact command is
   in `switch/experiments/nvk-smoke/README.md`.
3. Record the NRO path, SHA-256, size, source revision, driver revision and build configuration.
4. The owner runs V01/V02 on the physical Switch and returns the console log and
   `sdmc:/SmokeTest-trace.log`.
5. The primary session compares the V01 report with [§6](#6-vulkan-requirements-versus-nvk-capabilities)
   and marks V01/V02 `PASS`, `FAIL` or `INCONCLUSIVE`. V03/V04 are only opened after V01/V02 pass.

**Do not** build V03/V04, integrate RT64, freeze the deko3d patch set, or accept ADR 0003 before
that result.

---

## 19. Reproducibility notes

- Every quantitative claim above has a command in the referenced section or in the tables.
- The WaveRace driver revision is **not** reproducible from the reference repo; only its directory
  name is recorded. This is a finding, not a gap this project can close by guessing.
- The `jhuz0` release hash was read from the GitHub release page and its asset URL was checked with
  `Invoke-WebRequest -Method Head` (200; sizes above). **No asset was downloaded on 2026-12-10.**
  *2026-12-11 addendum:* the owner approved Option P and both assets were subsequently acquired and
  hash-verified; see §21.
- The 56-blob count is from the M02 desktop build, which used D3D12; the Vulkan backend itself was
  not exercised by the desktop baseline. V03/V04 are the first Vulkan execution tests.
- The compile checks used the Mesa 26.3.1 headers, not the 25.0.7 probe headers. The probe tarball
  is expected to expose `VK_NN_vi_surface` (same WSI lineage), but that is not verified until it is
  extracted; re-run the check against the selected SDK before building the NRO.

### 19.1 Key reproduce commands

```powershell
# pins
git -C ..\SSSV-upstream rev-parse HEAD
git -C ..\SSSV-upstream\lib\rt64 rev-parse HEAD
git -C ..\SSSV-upstream\lib\N64ModernRuntime rev-parse HEAD
git -C C:\tools\sssv-m03\nvk-research\racewave-1weell rev-parse HEAD

# 56 RT64 SPIR-V blobs (62 total, 6 launcher)
(Get-ChildItem C:\Users\laris\OneDrive\Dokumente\SSSV-upstream\build-m02 -Recurse -Filter *.spirv.c).Count
(Get-ChildItem C:\Users\laris\OneDrive\Dokumente\SSSV-upstream\build-m02 -Recurse -Filter *.spirv.c |
  Where-Object { $_.FullName -match '\\src\\shaders\\' }).Count

# RSPProcessDescriptorSet = 21 builder.add* calls
$rt64 = 'C:\Users\laris\OneDrive\Dokumente\SSSV-upstream\lib\rt64'
(Select-String -Path "$rt64\src\render\rt64_descriptor_sets.h" -Pattern 'builder\.add' |
  Where-Object { $_.LineNumber -ge 533 -and $_.LineNumber -le 553 }).Count

# NVK limits/features
$nvk = 'C:\tools\sssv-m03\nvk-research\mesa-switch\src\nouveau\vulkan'
Select-String -Path "$nvk\nvk_private.h" -Pattern 'NVK_MAX_DESCRIPTORS|NVK_MAX_PUSH_SIZE'
Select-String -Path "$nvk\nvk_physical_device.c" -Pattern 'maxPerStageDescriptorStorageBuffers|shaderStorageImageWriteWithoutFormat|descriptorBindingPartiallyBound|runtimeDescriptorArray'

# the archive fix that makes 4a04094 the first working single libvulkan.a
git -C C:\tools\sssv-m03\nvk-research\mesa-switch-history show --stat --oneline 4a04094393d9e0521cf30c377086e339767c3a0f

# jhuz0 release asset HEAD (integrity/availability only; no download)
foreach ($n in 'nvk-switch-25.0.7.tar.xz','libvulkan.a') {
  $r = Invoke-WebRequest -Method Head -MaximumRedirection 5 -UseBasicParsing `
    -Uri "https://github.com/jhuz0/nvk-switch/releases/download/nvk-switch-mesa-25.0.7-r1/$n"
  "$n`t$($r.StatusCode)`t$($r.Headers['Content-Length'])"
}
```

---

## 20. Git status

The investigation did not modify the production source tree; the only new code is the isolated
probe source under `switch/experiments/nvk-smoke/`. The documentation and that probe are part of a
focused local evidence commit; nothing is pushed. The commit hash and final `git status --short`
are reported in the session response.

---

## 21. Execution update — 2026-12-11

This section is additive; §1–§20 remain the 2026-12-10 record. The owner approved Option A as the
primary candidate and Option P as a bounded probe. No hardware was run in this session.

| Item | Result | Classification |
|---|---|---|
| Option P tarball hash | `4AB244F982DC078AAFF8C58640D7CF8A0F3AB43BBF2DAADFD00C02FBF352AF86`, 3,091,612 B | **VERIFIED** against the published value |
| Option P `libvulkan.a` hash | `FF65A74B46FE749F6BE73EAC3C8968D70E312C7646F815F26B69F4AA35737D26`, 27,235,516 B | **VERIFIED** against the published value and shipped `.sha256` |
| Package completeness | `include/vk_video` omitted, but `vulkan_core.h` includes it unconditionally | **FAILED as packaged**; fixed by a version-matched overlay from `nxvk` 25.0.7 `96e6e7b` (no new dependency) |
| Loader contract | archive is an ICD: exports only `vkGetInstanceProcAddr`, four ICD entries, `vk_common_GetDeviceProcAddr`; no direct entry points | **VERIFIED**; original loaderless dispatch added, probe-only |
| V01/V02 NRO | `out/nvk-smoke/nvk-smoke.nro`, 11,993,144 B, SHA-256 `936C3CFBC745B1C1305B0F27DCCFACAE07B1C02AA2F867EAE6E996178CAA4BAD` | **BUILT / AWAITING_HARDWARE** |
| Memory probe NRO | `out/mem-probe/mem-probe.nro`, 241,720 B, SHA-256 `1BD755304C3FECF3EBFA09BC802A71BF323CA5B1D33FFF4D430E5B0CB21C4BD2` | **BUILT / AWAITING_HARDWARE** |
| Memory host reference | 78/78 checks PASS; 48 MiB arena; 383 × 64 KiB payload 23.94 MiB; 23 × 1 MiB payload 23.00 MiB | **VERIFIED on host**; hardware comparison pending |
| V03 static fixtures | 62 SPIR-V blobs + 28 declared sets; 23 raster / 21 RSP storage-class ranges; 8,192-image array | **PREPARED / STATIC ONLY** |
| V03/V04 hardware | not built | **NOT TESTED** — gated on V01/V02 |
| Option A | source at `4a04094`; host prerequisites missing | **BLOCKED ON APPROVAL** — see [`option-a-requirements.md`](option-a-requirements.md) |

The V01/V02 hardware result is still the decisive missing evidence. A successful build is not a V01
pass, and a memory-probe pass would not close M04 without the gameplay pointer trace.
