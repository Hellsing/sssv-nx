# M03-T04 — RT64 / plume / deko3d interface compatibility spike

- **Date:** 2026-12-10
- **Task:** M03-T04 (bounded architectural feasibility spike)
- **State:** evidence collected; decision **accepted** in ADR 0002 (M03-D1 / D-16), which corrects
  §5, §8 and §10. This document is retained as the dated record.
- **Starting checkpoint:** `42e8913`
- **Nothing was executed on hardware. No renderer functionality is claimed.**

This document answers one question with measurements: *how must the RT64 fork and the
`plume_deko3d` backend be joined on Switch?* It does not implement the join.

> **Correction, 2026-12-10 (post-audit).** The compile probe behind the residual analysis passed
> only `-D__SWITCH__ -DRT_ENABLED=0`, while RT64's own `CMakeLists.txt:296-297` applies `HLSL_CPU`
> and `FFX_GCC` directory-wide. Re-running the same nine units under the real defines takes the
> residual from **886 to 2** diagnostics, and the `select()` collision in §5/§8/§10 is an artifact
> of the omission — **no patch is required**. The interface measurements in §3–§4 are unaffected:
> both probe flavours used identical flags, so the delta cancels the configuration. RT64's actual
> Switch blockers (SDL2 window, thread `static_assert`, `char8_t`, `zstd`) are enumerated in
> ADR 0002 §Correction. Read §5 as a record of what the probe returned, not as a work item.

---

## 0. Baseline preserved (verified before experimentation)

| Item | Value | Command |
|---|---|---|
| Governance repo HEAD | `42e8913a6182…` | `git rev-parse HEAD` |
| Governance working tree | clean | `git status --short` |
| Upstream SSSV_Recomp | `a4dbfe40e205…` | `git -C <upstream> rev-parse HEAD` |
| RT64 submodule | `9166076c81de…` | `git -C lib/rt64 rev-parse HEAD` |
| RT64 submodule remote | `Cellenseres/rt64` | `git -C lib/rt64 remote -v` |
| N64ModernRuntime | `ca568b6ad79b…` | `git -C lib/N64ModernRuntime rev-parse HEAD` |
| RT64 vendored plume | `51b1ad443b9f…` (submodule) | `git -C lib/rt64 submodule status src/contrib/plume` |
| sa2-nx research clone | `56ecc20d2637…` | `git -C sa2-nx rev-parse HEAD` |
| devkitA64 | GCC `16.1.0` | `aarch64-none-elf-g++ --version` |

**Upstream was not modified.**

```
git -C <upstream> status --short --ignore-submodules=all   ->  ?? N64Recomp.exe  ?? RSPRecomp.exe
git -C lib/rt64  status --short --ignore-submodules=all    ->  (empty)
```

The two untracked executables are M02 host build products, present before this task. The
`m` state Git reports on nested submodules is a zero-diff pointer artifact
(`git -C lib/rt64 diff --stat` → 0 insertions, 0 deletions).

The M01 frozen NRO, the M03 static libraries and the M02 desktop binary were not rebuilt,
moved or touched. No dependency was installed or upgraded. No shader was compiled.

---

## 1. Workstream A — structural interface divergence (measured)

Two plume copies are in play:

| Copy | Provenance | Role |
|---|---|---|
| RT64 `src/contrib/plume` | submodule `renderbag/plume` @ `51b1ad4` | the interface RT64 is written against |
| sa2-nx `app/thirdparty/plume` | **vendored tree copy**, not a submodule | the interface `plume_deko3d` is written against |

They are **not two forks of a common ancestor**. Measurement shows one is a **strict
superset of the other**.

### 1.1 Reproduce

```powershell
python tools\m03\t04\interface_inventory.py `
  --rt64 <rt64>\src\contrib\plume `
  --sa2  <sa2-nx>\app\thirdparty\plume `
  --json out\m03\t04\interface-inventory.json
```

The `--json` output is written under `out/` (gitignored); the tables below are the
durable record.

### 1.2 Result

| Header | RT64 bytes | SA2 bytes | RT64 `virtual` decls | SA2 `virtual` decls |
|---|---:|---:|---:|---:|
| `plume_render_interface.h` | 16,747 | 21,593 | 123 | 128 |
| `plume_render_interface_types.h` | 60,571 | 64,209 | 0 | 0 |
| `plume_render_interface_builders.h` | 12,536 | 12,851 | 0 | 0 |

| Measure | Value |
|---|---:|
| Interface virtual declarations | 123 → **128** (**+5**, **−0**) |
| Shared virtuals (name + arity) | 115 |
| Shared virtuals whose signature changed | **0** |
| Enum members | 263 → **273** (0 removed, +10) |
| Structs / classes | 80 → **81** (0 removed, +1) |

`git diff --no-index --stat` on the three headers agrees: `+70/−0`, `+63/−7`, `+5/−0`.
The seven `types.h` deletions are the `_WIN64`→`__SWITCH__` guard rewrites and three
enum trailing-comma lines — **no declaration is lost**.

### 1.3 The classification the milestone asked for

| Class | Count | Items |
|---|---:|---|
| 1. Identical | 115 virtuals, 263 enum members, 80 structs | the whole RT64 surface |
| 2. Naming-only | 0 | — |
| 3. Signature adaptation | 0 | **no shared signature differs** |
| 4. Type conversion | 5 | the platform/type items in §1.6 |
| 5. Missing implementation | 2 | `static_assert` fallback; absent `__SWITCH__` branch |
| 6. Semantic incompatibility | 0 at interface level | see §8 for runtime semantics |
| 7. Unsupported backend capability | 1 | `savePipelineCache` (Vulkan-only), correctly defaulted |
| 8. Unused by RT64 execution paths | 21 virtuals | see §2 |
| 9. Requires hardware verification | all of it | nothing here is hardware-proven |

### 1.4 The five added virtuals — all with default bodies

| Method | Default body in SA2 | deko3d overrides it? |
|---|---|---|
| `setGraphicsDescriptorSetDynamic(...)` | `assert(false && "Dynamic descriptor offsets are not supported by this backend.")` | **yes** |
| `setStencilReference(uint32_t)` | `{ }` | **yes** |
| `queryResults(uint32_t)` | calls `queryResults()` then `return false` | **yes** |
| `partialResults()` | `return false` | **yes** |
| `savePipelineCache()` | `return false` | **no** — correctly inherits the default (Vulkan-only) |

The original `virtual void queryResults() = 0;` is **preserved verbatim** (SA2
`plume_render_interface.h:284`). The new `queryResults(uint32_t)` is an **overload**, not a
replacement. An earlier draft of the extraction tool collapsed overloads by name and
mis-reported this as a changed signature; the tool now keys on name + arity, and the
correction is recorded here rather than silently patched.

### 1.5 The ten added enum members

```
RenderFormat::D24_UNORM_S8_UINT      RenderShaderFormat::DEKO3D
RenderFormat::S8_UINT                RenderDescriptorRangeType::CONSTANT_BUFFER_DYNAMIC
RenderFormat::R10G10B10A2_UNORM      RenderBufferFlag::HOST_CACHED
RenderFormat::R11G11B10_FLOAT        RenderCullMode::FRONT_AND_BACK
RenderFormat::R5G6B5_UNORM
RenderFormat::R5G5B5A1_UNORM
RenderFormat::R4G4B4A4_UNORM
```

All are appended after the existing members, so every RT64 enum value keeps its numeric
value. The `RenderFormat` additions are what `plume_deko3d` needs to map the Switch's own
16-bit and 10:10:10:2 layouts; `DEKO3D` is the shader container format.

### 1.6 The decisive structural fact

RT64's `plume_render_interface_types.h` ends its platform detection with:

```cpp
#else
    static_assert(false, "RenderWindow was not defined for this platform.");
#endif
```

There is **no `__SWITCH__` branch**. RT64's own plume interface therefore *cannot be
compiled for Switch at all*, before any backend question is asked. This is measured in
§4 (probe P01), not inferred.

**Consequence:** "keep ADR 0001's RT64 pin untouched and adapt the backend to it"
(Strategy A as originally worded) is not a reachable state. The interface header must
change under every strategy. The only real question is *how much*.

---

## 2. Workstream B — what RT64 actually reaches

### 2.1 Reproduce

```powershell
python tools\m03\t04\callsite_audit.py `
  --interface <rt64>\src\contrib\plume `
  --src       <rt64>\src `
  --exclude contrib --exclude imgui `
  --label "RT64 core, pin 9166076"
```

`contrib/` and `imgui/` are excluded deliberately: they hold RT64's *own* vendored
backends (Vulkan/D3D12/Metal) and the Vulkan-Headers submodule. Counting them would report
an implementation as if it were a caller, and the scan does not terminate usefully over
that subtree (measured: it was killed after 120 s).

### 2.2 Result

| Measure | Value |
|---|---:|
| RT64 source files scanned | 221 |
| Interface virtuals declared | 115 |
| Virtuals reachable | **94** (93 direct + `createPipelineLayout` via the builders) |
| Virtuals unreachable | **21** |
| Enum members reachable | 164 / 263 |

**Not reachable — and therefore not a Switch requirement:**

```
RenderAccelerationStructure      buildBottomLevelAS        buildTopLevelAS
createAccelerationStructure      createRaytracingPipeline  setBottomLevelASBuildInfo
setTopLevelASBuildInfo           setShaderBindingTableInfo setRaytracingPushConstants
beginCapture                     endCapture                setGraphicsRootDescriptor
setSampler                       setDepthBias              clearDepthStencil
getDeviceAddress                 getDeviceNames            getProgram
getCount                         setVsyncEnabled           isVsyncEnabled
```

Ray tracing accounts for 10 of the 21. The rest are capture (debug), root descriptors (a
binding model RT64 does not use), and presentation/vsync helpers RT64 leaves to the
frontend. **Do not treat any of these as a Switch implementation requirement.**

### 2.3 Measured reachable path, by MVP-relevant stage

| Stage | RT64 entry point | Reachable interface surface |
|---|---|---|
| Device creation | `RenderInterface::createDevice` | `getCapabilities`, `getDescription`, `getSampleCountsSupported`, `createCommandQueue` |
| Queues / fences | `RenderCommandQueue` | `executeCommandLists`, `waitForCommandFence`, `createCommandFence`, `createCommandSemaphore` |
| Buffers | `BufferUploader` | `createBuffer`, `createBufferFormattedView`, `map`, `unmap`, `barrier` |
| Textures | `TextureCache` | `createTexture`, `createTextureView`, `createSampler`, `barrier` |
| Descriptors | `DescriptorSets` | `createDescriptorSet`, `setGraphicsDescriptorSet`, `setComputeDescriptorSet` |
| Shaders | `RasterShader` / `ShaderLibrary` | `createShader` |
| Pipelines | `RasterShader`, `FramebufferRenderer` | `createPipelineLayout` (via builder), `createGraphicsPipeline`, `createComputePipeline` |
| Render targets | `RenderTargetManager`, `FramebufferRenderer` | `createFramebuffer`, `setFramebuffer`, `clearColor` |
| Compute | `FramebufferManager` | `dispatch`, `barrier` |
| Presentation | `Application` | `createSwapChain`, `acquireTexture`, `present` |

RT64 binds textures **exclusively** through descriptor sets. `setSampler` and
`setGraphicsRootDescriptor` are genuinely unused; raw greps confirm it
(`git grep setSampler -- src` → exit 1).

### 2.4 Measurement limitation, stated

Builder-mediated calls live inline in `contrib/plume/plume_render_interface_builders.h`,
which the audit excludes. The builders invoke exactly two device methods —
`createPipelineLayout` and `createDescriptorSet` — and RT64 uses the builders in
`rt64_raster_shader.cpp` and `rt64_shader_library.cpp`. `createPipelineLayout` is counted
reachable above; the other is reachable directly. No conclusion here depends on this
heuristic beyond that single entry.

---

## 3. Workstream C — what `plume_deko3d` actually implements

### 3.1 Shape

| Measure | Value | Command |
|---|---:|---|
| Backend source (`*.cpp` + `*.h`) | **7,750 lines** | `Get-Content <4 files> \| Measure-Object -Line` |
| Interface classes derived | **20** | `Select-String 'struct Deko3D\w+ : Render' plume_deko3d.h` |
| `RenderFormat` → `DkImageFormat` mappings | **129** | `Select-String 'case RenderFormat::' plume_deko3d.cpp` |
| Descriptor range types handled | **11 / 11** | `Select-String 'RenderDescriptorRangeType::'` |

Every plume interface class is implemented: `Deko3DBuffer`, `Deko3DBufferFormattedView`,
`Deko3DTexture`, `Deko3DTextureView`, `Deko3DSampler`, `Deko3DShader`,
`Deko3DPipelineLayout`, `Deko3DDescriptorSet`, `Deko3DGraphicsPipeline`,
`Deko3DComputePipeline`, `Deko3DFramebuffer`, `Deko3DQueryPool`, `Deko3DCommandList`,
`Deko3DCommandQueue`, `Deko3DSwapChain`, `Deko3DCommandFence`, `Deko3DCommandSemaphore`,
`Deko3DDevice`, `Deko3DInterface`. The compiler confirms it: `-fsyntax-only` of both
`.cpp` files under the SA2 interface is **exit 0**, which also proves every pure virtual is
overridden (the classes are constructed in those files).

### 3.2 Capability matrix

| Area | Status | Evidence |
|---|---|---|
| Device / queue init | IMPLEMENTED | `Deko3DDevice`, `Deko3DInterface`, real `dk::Device` + `dkQueue` |
| Swap chain | IMPLEMENTED | `dkQueueAcquireImage` / `dkQueuePresentImage` (`plume_deko3d_commands.cpp:2554,2565`) |
| `RenderSwapChain::wait()` | **STUBBED by design** | `void Deko3DSwapChain::wait() {}` (`:2572`) |
| Buffers / textures | IMPLEMENTED | `Deko3DImageAlloc`, linear vs tiled, explicit memblock |
| Format table | IMPLEMENTED, 129 entries | `toDkFormat`, default → `DkImageFormat_None` |
| Depth formats | IMPLEMENTED | `depthTargetFormat`: `Z24S8`, `ZF32`, `ZF32_X24S8`, `Z16` |
| Descriptors | IMPLEMENTED, all 11 types | `CONSTANT_BUFFER_DYNAMIC` included |
| Dynamic descriptor offsets | IMPLEMENTED | `setGraphicsDescriptorSetDynamic` overridden |
| Stencil reference | IMPLEMENTED | `setStencilReference` overridden; `dynamicStencilReferenceEnabled` honoured |
| Graphics / compute pipelines | IMPLEMENTED | `Deko3DGraphicsPipeline`, `Deko3DComputePipeline` |
| Shaders | IMPLEMENTED, `DEKO3D` only | `createShader` rejects any other format (`:2025`); `capabilities.shaderFormat = DEKO3D` (`:3408`) |
| Runtime shader compilation | IMPLEMENTED via uam | `Deko3DShaderVariant`, compile thread, DKSH cache hooks |
| Barriers / transitions | IMPLEMENTED | real `DkBarrier` + cache invalidation, depth resolve, `depthResolveLazy` |
| Fences | IMPLEMENTED | `executeCommandLists(..., signalFence)`, `waitForCommandFence` (`:2384,2410`) |
| Semaphores | **EMULATED as no-ops** | parameters unnamed and unused in `present` / `acquireTexture`; deko3d queues are inherently ordered |
| Readback | IMPLEMENTED with cache maintenance | `map(readRange)` drops lines (`dc civac`), `unmap(writtenRange)` publishes (`:653,669`) |
| Upload | IMPLEMENTED | `HOST_CACHED` CPU-cached upload path (`:615-620`) |
| Query pools | IMPLEMENTED | `Deko3DQueryPool`; `queryResults(count)` and `partialResults()` real |
| `savePipelineCache` | not overridden | Vulkan-only; inherits the no-op default — **correct** |
| Capabilities | IMPLEMENTED | reports `shaderFormat = DEKO3D` |

No `assert(false)`, no `TODO`, no "not implemented" marker was found in the two
implementation `.cpp` files (`Select-String 'assert\(false|TODO|not implemented'` → empty).
This is the profile of a backend written *for* this interface, not one retrofitted to it.

---

## 4. Compilation probes

All probes use `C:\devkitPro\devkitA64\bin\aarch64-none-elf-g++.exe` (GCC 16.1.0),
`-std=gnu++20 -fsyntax-only -D__SWITCH__ -DRT_ENABLED=0`, with the include set assembled in
`tools/m03/t04/probe_compile.ps1`. `-fsyntax-only` writes no object file and links nothing,
so no existing artifact can be affected.

### P01 — representative RT64 TU against RT64's own interface

```powershell
& $gpp -std=gnu++20 -fsyntax-only -D__SWITCH__ -DRT_ENABLED=0 `
  -I <rt64>\src -I <rt64>\src\common -I <rt64>\src\render `
  -I <rt64>\src\contrib\plume -I C:\devkitPro\libnx\include `
  <rt64>\src\render\rt64_buffer_uploader.cpp
```

**Exit 1.** 5 diagnostics, one root cause:

```
plume_render_interface_types.h:64:19: error: static assertion failed: RenderWindow was not defined for this platform.
plume_render_interface_types.h:1143:9: error: 'RenderWindow' does not name a type
plume_render_interface_types.h:1153:41: error: expected ')' before 'renderWindow'
plume_render_interface.h:101:17: error: 'RenderWindow' does not name a type
plume_render_interface.h:262:66: error: 'RenderWindow' has not been declared
```

These are **interface** errors, not desktop-dependency errors: no SDL, no Windows header,
no NFD is involved. The interface refuses the platform.

### P02 — the same TU against the SA2-NX interface

Identical command with `-I <sa2-nx>\app\thirdparty\plume` in place of RT64's plume
directory. **Exit 0. Zero diagnostics.**

### P02b — the matrix, both interfaces

Nine RT64 renderer translation units, identical flags, both interfaces:

| Translation unit | RT64 interface | SA2-NX interface | Δ |
|---|---:|---:|---:|
| `rt64_buffer_uploader.cpp` | 5 errors | **0** | −5 |
| `rt64_upscaler.cpp` | 5 | **0** | −5 |
| `rt64_geometry_mode.cpp` | 0 | 0 | 0 |
| `rt64_shader_compiler.cpp` | 0 | 0 | 0 |
| `rt64_render_target.cpp` | 95 | 90 | −5 |
| `rt64_texture_cache.cpp` | 280 | 271 | −9 |
| `rt64_vi_renderer.cpp` | 15 | 10 | −5 |
| `rt64_vertex_processor.cpp` | 219 | 214 | −5 |
| `rt64_projection_processor.cpp` | 310 | 301 | −9 |

Two facts make this table trustworthy:

1. **Monotone.** The SA2 interface never adds an error, in any unit.
2. **The delta is exactly the interface.** Set-differencing diagnostics per unit, the
   errors present *only* under RT64's interface are the `RenderWindow` cascade and nothing
   else — 5 lines, or 9 where a template body repeats it.

The residual is **not** interface-related:

```
TU                          sa2 errors   mentioning plume
rt64_render_target              90              0
rt64_vi_renderer                10              0
rt64_texture_cache             271              0
rt64_vertex_processor          214              0
rt64_projection_processor      301              0
```

Zero. Under the SA2 interface not one diagnostic names the plume interface.

### P03 — the actual `plume_deko3d` backend against RT64's interface

`plume_deko3d.h` writes `#include "plume_render_interface.h"`. A quoted include resolves
against the **including file's own directory** first, so pointing `-I` at RT64's plume does
*nothing*. An early run of this probe silently measured SA2 against SA2 and returned exit 0.
The authoritative probe places both header sets in one directory:

```powershell
# out/m03/t04/p03-rt64-interface/
#   plume_deko3d.{cpp,h}, plume_deko3d_commands.cpp, plume_deko3d_region.h
#   + RT64's three plume_render_interface*.h   <- resolves the quoted include
& $gpp -std=gnu++20 -fsyntax-only -D__SWITCH__ `
  -I out\m03\t04\p03-rt64-interface -I <sa2-nx>\app\thirdparty\uam `
  -I C:\devkitPro\libnx\include `
  out\m03\t04\p03-rt64-interface\plume_deko3d.cpp
```

**Exit 1. 26 diagnostics, 18 distinct missing entities.**

| Class | Count | Items |
|---|---:|---|
| Platform | 1 | `RenderWindow` has no `__SWITCH__` definition (cascades to 6 lines) |
| Added virtuals | 4 | `setGraphicsDescriptorSetDynamic`, `setStencilReference`, `queryResults(uint32_t)`, `partialResults()` — each `marked 'override', but does not override` |
| `RenderFormat` | 7 | `D24_UNORM_S8_UINT`, `S8_UINT`, `R10G10B10A2_UNORM`, `R11G11B10_FLOAT`, `R5G6B5_UNORM`, `R5G5B5A1_UNORM`, `R4G4B4A4_UNORM` |
| Other enums | 4 | `RenderShaderFormat::DEKO3D`, `RenderDescriptorRangeType::CONSTANT_BUFFER_DYNAMIC`, `RenderCullMode::FRONT_AND_BACK`, `RenderBufferFlag::HOST_CACHED` |
| Struct field | 1 | `RenderGraphicsPipelineDesc::dynamicStencilReferenceEnabled` |

### P03 control — the same backend against the SA2-NX interface

```
plume_deko3d.cpp            exit=0  errors=0
plume_deko3d_commands.cpp   exit=0  errors=0
```

### P05 — was an experimental adaptation needed?

No, and the reason is a measurement. The 18 entities Strategy A would have to invent are
**already written, correct, and compiling** in the SA2 interface. Each is a declaration
Strategy A would transcribe; none needs new engineering. Writing them is not an experiment,
it is a re-derivation of an existing artefact — and it would then have to be maintained
against a divergent backend indefinitely.

No experimental renderer adaptation was produced. P05 is recorded as
**NOT PERFORMED — not justified by the evidence**, consistent with the brief's instruction
not to spend the spike fixing an approach that should be rejected.

### Deduplicated diagnostic categories

| Category | Root causes | Belongs to |
|---|---:|---|
| Interface / platform (`RenderWindow`) | 1 | fixed by the interface strategy |
| Interface / missing declarations | 18 | fixed by the interface strategy |
| Platform / `select()` collision | 1 | **independent of the strategy** — §5 |
| Dependency (unresolved include) | 4 | build configuration, not interface |
| Generated asset absent (`*.spirv.h`) | 1 | offline shader build, T05 |

Raw totals (26, 90, 271, 301) are **not** effort estimates: each root cause cascades
differently per unit. Only the root-cause rows above are meaningful.

---

## 5. A real portability defect found on the way

The residual errors in every RT64 unit reduce to one cause:

```
src/shared/rt64_hlsl.h:271:25: error: invalid conversion from 'uint' to 'fd_set*'
src/shared/rt64_hlsl.h:271:18: error: too few arguments to function
                                  'int select(int, fd_set*, fd_set*, fd_set*, timeval*)'
```

`rt64_hlsl.h` defines HLSL-compatible `select_uint` / `select_int` wrappers that call an
unqualified `select(cond, a, b)`. On Windows/MSVC nothing else is named `select`. On newlib
(which Switch uses) POSIX `select()` from `<sys/select.h>` is visible, and unqualified
lookup finds it instead of hlslpp's.

This is **provably independent of the interface choice**: `rt64_hlsl.h` includes only
`<stdint.h>` and `common/rt64_hlslpp.h`. It names no plume type. It is new T05/T06 work
under every strategy — most likely a one-line qualification — and it is **not** a reason to
prefer one interface.

Recording it here matters because the raw counts (301, 271, 214) would otherwise be
misread as interface cost.

---

## 6. Shader implications

Preserved from earlier measurement; nothing here reopens the disproven "shader explosion"
assumption.

| Question | Finding |
|---|---|
| Supported shader formats | **Constrained by the backend, not the interface.** `createShader` accepts only `RenderShaderFormat::DEKO3D` (`plume_deko3d.cpp:2025`); `getCapabilities().shaderFormat` reports `DEKO3D` (`:3408`). RT64 currently asks for `SPIRV`. |
| Shader creation interface | Signature unchanged; the *payload* changes: `Deko3DShaderBlob` = magic + `DkStage` + GLSL + optional DKSH. |
| Offline vs runtime | **Both — and this is new information.** The backend compiles GLSL through uam **at runtime** on a dedicated compile thread, with a DKSH cache (`SetDeko3DShaderCache`) and async variant fallback. It does not require the full variant space offline. |
| Descriptor bindings | Explicit `layout(binding = N)` is mandatory under uam; the backend's `// banjo-dk` binding convention is part of the blob format. |
| Push constants | Available via `setGraphicsPushConstants`; unchanged by the strategy. |
| Specialization constants | Materialised as **shader variants selected by pipeline spec constants**, compiled once per variant and cached — not enumerated at build time. |
| Constant-buffer layout | Unchanged. `CONSTANT_BUFFER_DYNAMIC` exists but the MVP does not need it (§2.3). |
| Shader cache structure | `Deko3DShaderBlob` + `SetDeko3DShaderCache(lookup, store)` + `SetDeko3DShaderCacheContains`. |

**New T05 constraint, measured.** `plume_deko3d` does **not** use `uam.exe`. It links uam as
a library through `uam_api.h`:

```powershell
& $gpp ... -I <sa2-nx>\app\thirdparty\uam plume_deko3d.cpp
# without that -I:  fatal error: uam_api.h: No such file or directory
Get-ChildItem C:\devkitPro -Recurse -Filter uam_api.h   ->  (empty)
Get-ChildItem C:\devkitPro\tools -Filter uam*           ->  uam.exe only
```

This confirms and sharpens milestone gap G3. T05's "try `uam.exe` first" option is **closed
for this backend**; the uam source must be vendored and built as a static library. The tree
ships pre-generated parser output (`generated/`), so bison/flex/mako are not needed at build
time. uam is explicitly **not reentrant** ("compile on one thread", `PATCHES.md` §1) —
consistent with the backend's single compile thread, and a constraint T05 must not break.

---

## 7. Licensing and provenance

| Component | License as evidenced | Evidence |
|---|---|---|
| plume (upstream) | MIT — "Copyright (c) 2024 renderbag and contributors" | `<rt64>\src\contrib\plume\LICENSE` |
| `plume_deko3d*` (4 files) | MIT, as plume | file headers; `sa2-nx/THIRD_PARTY_NOTICES.md` |
| uam (own files) | zlib — "Copyright (C) 2018-2020 fincs" | `<uam>\LICENSE` |
| uam `mesa-imported/` | MIT (Mesa) | `<uam>\PATCHES.md` |
| deko3d | zlib | deps.lock §4 |
| RT64 | MIT | deps.lock §5 |

GPL-3.0 compatibility: MIT, zlib and MPL-2.0 are all compatible with the GPL-3.0 runtime.
**No GPL-2.0-only code is involved**; GLideN64 remains excluded as ADR 0001 requires.

### Two provenance items that are *not* resolved

1. **A claim/dossier mismatch.** The header comment of `plume_deko3d.h` states
   "SwitchWakerHD's patches MPL-2.0". The vendored uam tree documents **zlib + MIT** and
   contains no MPL marker — `Select-String -Pattern 'MPL'` matches only the substrings in
   "exa**mpl**e", "co**mpl**iance" and "i**mpl**ied". Either the comment is stale or a patch
   file carries a notice not mirrored in `LICENSE`. **Resolve before vendoring.** It does not
   change the recommendation (all three candidates are GPL-3.0-compatible), but the notice
   T05 ships must be correct.
2. **Per-file coverage.** `plume_deko3d*` MIT coverage is asserted for the four files only.
   The MIT grant does **not** extend to the rest of sa2-nx (GPL-3.0). T05's existing rule —
   copy only `plume_deko3d.cpp/.h`, `plume_deko3d_commands.cpp`, `plume_deko3d_region.h` —
   remains correct and sufficient for the backend. **Vendoring uam is a new surface** and
   needs its own file-level audit before T05 closes.

No code was copied into this repository during T04.

---

## 8. Semantic compatibility — what would compile and still be wrong

Compilation agreement is not behaviour agreement. The risks that survive a successful build:

| # | Risk | Evidence | Severity |
|---|---|---|---|
| S1 | `RenderCommandSemaphore` is accepted and **ignored** by `acquireTexture`/`present`. RT64 must not rely on cross-queue semaphore signalling. | `plume_deko3d_commands.cpp:2554,2565` — parameters unnamed | MEDIUM |
| S2 | `RenderSwapChain::wait()` is empty. Any RT64 call expecting it to block before reuse would race. | `:2572` | MEDIUM |
| S3 | `createShader` rejects anything but `DEKO3D`. A rejected shader surfacing as a null deref far from the cause is the likely failure mode. | `:2025` | MEDIUM |
| S4 | `CONSTANT_BUFFER_DYNAMIC` is annotated Vulkan-only in the interface, yet deko3d overrides it. Behaviour must be verified, not assumed. | §1.4 | LOW |
| S5 | `queryResults(uint32_t)` returns `false` when the backend reads the whole pool; callers must handle both paths. | `Deko3DQueryPool` | LOW |
| S6 | uam is not reentrant. The backend compiles on one thread; any other concurrent caller is a data race. | `uam/PATCHES.md` §1 | **HIGH if broken** |
| S7 | Frame-in-flight / resource-recycling guarantees were **not** established. RT64 recycles GPU resources per frame; the deko3d fence path looks real but was not exercised. | — | **UNVERIFIED** |

S7 is the honest gap. It cannot be closed by compilation; it needs execution (M05). No
adaptation was produced that would conceal a missing capability, because no missing
capability was found at the interface level.

---

## 9. Strategy comparison

Scores 1–5, weighted as specified. Licensing is a hard gate, not a score.

| Criterion | Weight | A: port backend to RT64 iface | B: adopt SA2-NX iface | C: compatibility shim |
|---|---:|---:|---:|---:|
| Rendering correctness / semantic compatibility | 30% | **2** | **5** | 4 |
| Preservation of the SSSV-specific RT64 fork | 20% | 5 | 4 | 4 |
| Implementation effort | 15% | **1** | **5** | 2 |
| Backend capability coverage | 15% | 3 | **5** | 4 |
| Maintainability / upstream compatibility | 10% | **1** | **4** | 2 |
| Shader pipeline compatibility | 5% | 3 | 4 | 4 |
| Performance / memory | 5% | 3 | 3 | 2 |
| **Weighted total** | | **2.60** | **4.55** | **3.40** |
| License gate | | pass | pass | pass |

### Why each score, in evidence

**A = 2.60.** Correctness 2: it must invent 18 entities (P03) that already exist and already
compile elsewhere, and it must change the very interface header it claims to leave untouched
(P01: that header cannot compile for Switch at all). Effort 1: 18 declarations *plus*
permanent dual maintenance. Maintainability 1: a permanently forked backend that can never
take an upstream fix. Coverage 3: fitting deko3d into the smaller interface means discarding
or stubbing dynamic descriptors, stencil reference and partial queries — capabilities the
backend already has.

**B = 4.55.** Correctness 5: measured strict superset, **0** changed signatures, every added
virtual default-bodied, RT64 units at **0** interface diagnostics (P02b). Effort 5: overlay
three headers, vendor four backend files. Preservation 4, not 5: RT64's *source* is untouched
and the upstream tree stays clean, but the plume header set differs from the `51b1ad4` pin — a
real, contained, documented divergence. Coverage 5: 11/11 descriptor types, 129 formats, real
barriers, real readback with cache maintenance, real fences.

**C = 3.40.** The shim's premise is that two divergent signatures need translating.
Measurement says there is **nothing to translate** — 0 of 115 shared virtuals differ, and the
5 additions carry default bodies. A shim therefore adds a pointer indirection, a second
lifetime model and a second place to be wrong, to isolate a difference that does not exist.
Not incorrect; strictly dominated.

### Confidence

| Claim | Confidence | Basis |
|---|---|---|
| RT64's interface cannot compile for Switch | **High** | P01, deterministic |
| SA2-NX is a strict superset of RT64's interface | **High** | tool + `git diff --stat`, reproducible |
| RT64 core compiles against SA2-NX with zero interface diagnostics | **High** | P02b, 9 units, monotone |
| deko3d compiles only against the SA2-NX interface | **High** | P03 exit 1 / control exit 0 |
| deko3d's *runtime semantics* satisfy RT64 | **Low** | static reading only; no execution |
| Performance is adequate | **None** | not measured, and unmeasurable before M05 |

### Remaining unknowns

1. Whether `plume_deko3d`'s per-frame resource lifetime matches RT64's recycling (S7).
2. The `select()` fix's interaction with hlslpp on aarch64 — one file, unmeasured.
3. Whether RT64's shader blobs can be re-expressed as `Deko3DShaderBlob` (GLSL + uam) without
   changing shader semantics. That belongs to the M03 shader task, not T04.
4. The uam MPL-2.0 claim in §7.

---

## 10. Recommendation (proposed — not accepted)

**Adopt Strategy B: compile RT64 (pin `9166076`) against the SA2-NX plume interface, and
vendor the SA2-NX `plume_deko3d` backend, which already targets it.**

Integration boundary:

```
switch/CMakeLists.txt
  |- RT64 core: upstream sources compiled as-is from ..\SSSV-upstream\lib\rt64\src
  |- include order: switch/thirdparty/plume/  BEFORE  <rt64>/src/contrib/plume
  |- switch/thirdparty/plume/plume_render_interface{,_types,_builders}.h  (MIT, sa2-nx)
  |- switch/thirdparty/plume_deko3d/   (4 MIT files)
  \- switch/thirdparty/uam/            (static lib; T05, pending the §7 audit)
```

**Files that must change:** `switch/CMakeLists.txt`; new `switch/thirdparty/plume/` and
`switch/thirdparty/plume_deko3d/`; and at T05 `switch/thirdparty/uam/`. One minimal RT64 patch
for the `select()` collision in `src/shared/rt64_hlsl.h`, carried as a patch file under
`docs/m03/patches/` exactly as runtime patch 0001 already is.

**Files that must not change:** the entire upstream tree (`..\SSSV-upstream`), including
`lib/rt64`. Header substitution is achieved by include-path precedence inside our own build
root, so ADR 0001's "upstream tree untouched" stays literally true and the M02 desktop build
keeps compiling against RT64's own plume.

**Dependency policy:** no pin changes. `9166076` remains the RT64 pin; `51b1ad4` remains the
plume pin for desktop; the sa2-nx interface is vendored at `56ecc20d` and recorded as a new
lock entry in T05.

**Rollback:** delete `switch/thirdparty/plume*` and the include-order line. Because no
upstream file is edited, rollback is deletion rather than a revert.

**Desktop regression risk:** none expected, and structurally avoided — the desktop build never
sees the SA2 headers. This is the strongest practical argument for B over any variant that
edits the submodule.

**Shader implications:** T05 must emit `Deko3DShaderBlob` for `RenderShaderFormat::DEKO3D` and
vendor uam. Runtime variant compilation reduces, but does not remove, offline shader work.

**Required before M05 can pass:** S1, S2, S6, S7 and the `select()` fix all need on-device
evidence. Nothing in this document is a hardware result.

**Fallback:** Strategy C, if M05 shows the default-bodied additions are exercised in a way
static reading missed. At 3.40 it is survivable, not attractive.

**This recommendation does not accept itself.** M03-D1's owner is the user; §12 of the brief
forbids accepting an architectural decision on the project owner's behalf. ADR 0002 is
therefore written **Proposed**, not **Accepted**.

### Proposed file-level scope for T05

| Path | Action |
|---|---|
| `switch/thirdparty/plume/plume_render_interface.h` | vendor (MIT, sa2-nx `56ecc20d`) |
| `switch/thirdparty/plume/plume_render_interface_types.h` | vendor |
| `switch/thirdparty/plume/plume_render_interface_builders.h` | vendor |
| `switch/thirdparty/plume_deko3d/plume_deko3d.{cpp,h}` | vendor |
| `switch/thirdparty/plume_deko3d/plume_deko3d_commands.cpp` | vendor |
| `switch/thirdparty/plume_deko3d/plume_deko3d_region.h` | vendor |
| `switch/thirdparty/uam/**` + `uamlib` target | vendor — **after** the §7 license audit |
| `switch/CMakeLists.txt` | add include precedence + targets + `deko3d` link |
| `docs/m03/patches/0002-rt64-switch-select-collision.patch` | new minimal patch |
| `docs/deps.lock.md` §5.2 | new entry: sa2-nx interface + uam, with license line |

---

## 11. What T04 did not do

- No renderer was implemented, migrated or adapted.
- No hardware was run; no frame was rendered; no shader was compiled.
- M03-T05 and T06 were not started.
- `recomp.cpp`'s 4 GiB reservation (M04), mods, LiveRecomp, JIT and runtime patch 0001 were
  not touched. No new interaction with those deferred tasks was found.
- Dependencies were not installed or upgraded.
- Nothing was pushed, published or sent anywhere.
- No ADR was accepted.

## 12. ECC capability record

Attempted, and **blocked by the harness**:

```
subagent(agent: "explore",      ...)  -> error: Subagent depth limit reached (1).
subagent(agent: "cpp-reviewer", ...)  -> error: Subagent depth limit reached (1).
```

`experimental.subagent_depth` is `1` and this session is itself a subagent, so no nested
specialist agent could be spawned. The brief's instruction to delegate to `architect`,
`cpp-reviewer`, `cpp-build-resolver`, `security-reviewer` and `docs-lookup`, and to obtain an
independent adversarial reviewer for the decision, is recorded as
**NOT PERFORMED — blocked by harness configuration**, not skipped by choice. Therefore:

- no external corroboration is claimed anywhere in this document;
- §8 is a direct source reading, not a second agent's independent review;
- the §9 scores were produced in this session and are **not** independently reviewed.

The analyses were performed directly, applying the resident ECC skills — `coding-standards`
(ownership/contract reading), `security-review` (resource lifetime, GPU handle exposure),
`verification-loop` (evidence table discipline). Reproducing them under real delegation is
worth doing before the decision is accepted.

## 13. Commands index

```powershell
python tools\m03\t04\interface_inventory.py --rt64 <...> --sa2 <...> --json <...>
python tools\m03\t04\callsite_audit.py --interface <...> --src <...> --exclude contrib --exclude imgui
.\tools\m03\t04\probe_compile.ps1 -Interface rt64 -TranslationUnit <tu...>
.\tools\m03\t04\probe_compile.ps1 -Interface sa2  -TranslationUnit <tu...>
git -C <upstream> status --short --ignore-submodules=all
git -C lib/rt64 rev-parse HEAD
Get-ChildItem C:\devkitPro -Recurse -Filter uam_api.h
```

Probe logs `out/m03/t04/probe-*.log` and CSVs `out/m03/t04/probe-results-*.csv` are
gitignored by `/out/`; the tables above are the durable record.
