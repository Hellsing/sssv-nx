# RT64-on-NVK V03/V04/V06 feasibility probe (isolated)

Answers one question: do RT64's **declared descriptor layouts, pipeline
layouts, and genuine shaders** work on the Option P NVK driver on the physical
console?

Not part of the production build. Does not link the game, RT64 or
N64ModernRuntime: it links the **pinned SPIR-V blobs** emitted by the M02
desktop build and reproduces RT64's layouts by hand from
`lib/rt64/src/render/rt64_descriptor_sets.h`.

- `probe.cpp` — logging, device bring-up, buffers/images/samplers, one-shot
  submission, shader modules.
- `v03.cpp` — V03-A limits/features, V03-B layouts, V03-C worst-case texture set.
- `v04.cpp` — the execution fixtures.
- `vk_loader.{h,cpp}` — loaderless dispatch for the prebuilt NVK ICD (the
  archive exports `vkGetInstanceProcAddr`, not direct entry points). Wider table
  than the frozen V01/V02 probe; that probe is not modified.

Offscreen only: no VI surface, no swapchain. V01/V02 already proved the
presentation path.

## Fixtures and oracles

| Fixture | Shader | Descriptor pressure | Oracle |
|---|---|---|---|
| V04-1 | `HistogramClearCS` | 1 SSBO | CPU model of `(x*y) >> 2` word stores; byte-exact 64-byte buffer |
| V04-2 | `FbWriteColorCS` | storage texel buffer + sampled image + push constants | output bytes equal the RGBA8 input texels |
| V04-3 | `RSPProcessCS` | 12 uniform texel + 9 SSBO + push constants | `dstPos/dstTc/dstCol` against an analytic CPU reference (identity transforms, no fog/light) |
| V04-4 | `FullScreenVS` + `VideoInterfacePSRegular` | sampled image + sampler + push constants | output = input RGB, alpha forced to 1.0, gamma 1.0 |
| V04-5 | `RasterVSSpecConstant` + `RasterPSSpecConstant` | 4 sets: 66-range common (19 SSBO, 4 storage texel, 22 storage image, 18 immutable samplers), 2x8192 sampled images, 3-range framebuffer | attachment 0 every pixel `(0,0,0,7)`; attachment 1 is an observation, **not** an oracle (Index 1 is dual-source, not attachment 1) |
| V06 | `RasterVSDynamic` + `RasterPSDynamic` | 4 sets, runtime `GPUTile.textureIndex` into `gTextures[8192]`, sparse writes at 0–3 and 8191 | each index returns the selected 1×1 texture RGB with coverage alpha 7; one-attachment dual-source control |

The raster state is fixed by the blob's compiled defaults: `RenderParams` spec
constants (`SpecId` 0–4 in the PS, 0/1/4 in the VS) all default to zero, so
otherMode/colorCombiner/flags are zero. The probe does not override them. The
derivation of `(0,0,0,7)` from the zero state is in the comment above
`v04_raster()`.

## Build

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
& $cmake -S switch/experiments/rt64-vk -B out/rt64-vk -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$PWD/switch/toolchain.cmake" `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DSSSVNX_NVK_SDK=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1 `
  -DSSSVNX_NVK_COMPAT_INCLUDE=C:/tools/sssv-m03/nvk-sdk/25.0.7-r1-compat/include `
  -DSSSVNX_RT64_SPIRV_DIR=C:/Users/laris/OneDrive/Dokumente/SSSV-upstream/build-m02/src/shaders `
  -DCMAKE_MAKE_PROGRAM="$ninja"
cmake --build out/rt64-vk
```

The pinned blobs are read from the M02 build tree, not committed here. Their
SHA-256 values are recorded next to the NRO in the milestone evidence.

## Deploy and run

```sh
python tools/hil/switch_hil.py deploy out/rt64-vk/rt64-vk.nro /switch/sssvnx-rt64-vk/rt64-vk.nro
python tools/hil/switch_hil.py nxlink out/rt64-vk/rt64-vk.nro
```

Sphaira's NXlink receiver starts the NRO in application mode. `nxlink -s`
streams the app's stdout, so the command runs until the app exits; press `+` on
the console to end a run. The probe truncates `sdmc:/rt64-vk.log` at start, so
each run's evidence is isolated.

## Result accounting

Every acceptance check is one `[PASS]`/`[FAIL]` line with the observed value.
The run ends with:

```
RESULT: PASS checks=N failures=0
```

A successful `vkCreateDescriptorSetLayout` is **not** V03 PASS by itself; the
fixtures that execute each layout are what make it PASS. Conversely a fixture
that creates a pipeline but produces the wrong bytes is a FAIL.
