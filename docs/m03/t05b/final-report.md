# M03-T05b — final evidence report (2026-12-11)

**Status: T05b implementation checkpoint complete; C7 remains PARTIAL.** This is
not milestone acceptance, not T06/M04 authorization and not ADR 0003B acceptance.
ADR 0003A is **accepted route-only**; 0003B remains **PROPOSED**.

---

## 1. Recovered working-tree and process state

- Resumed at HEAD `d06ec52e7524f619d7cccd2347300100848d8de8` with 3 modified HIL
  files and 4 untracked implementation trees; no background build, no held
  device lock, no console operation in flight.
- Preserved the exact tested artifact before any rebuild. The on-disk NRO
  hashed to `3AEFA93B…`, matching the historical PASS artifact; staging + rebuild
  reproduced that hash byte-for-byte.
- The earlier fill-only NRO `CC0E8248…` is **lost**: it was overwritten by the
  two-frame build and no matching ELF/source snapshot exists. Recorded, not
  reconstructed or relabelled.
- No ROM data, ROM-derived material, binaries, tokens, console addresses or
  build trees were committed. `out/` remains gitignored.

## 2. Checkpoint commits and artifact preservation

| Item | Value |
|---|---|
| Recovery checkpoint | `8eafb7bbb0a8daf1bf48f5aa72c37f0f948c4423` |
| Historical two-frame NRO | `3AEFA93B869EB5C8DE7016B27AA161D6D88FD90CD8DBD5C7943376385B5FA4E9` |
| Historical ELF | `4FF282D09BFC49423AA6E5AF386F7510D9961DC2EA981BF4042B8408DE46E406` |
| Frozen recovery path | `out/frozen/m03-t05b-20261211-rt64frame/` |
| Final frame NRO | `1F17C8018D1166A5C1E456890E265F8F814C9CF3B9D045946BADDB00055D176E` |
| Final C6 perf NRO | `3B66764705FCE0790B45178B0F8AFA454A2ECA5E76D21B240019D2E4521A9CE5` |
| Final platform patch | `D42ED0A442D6C36F7FBEBE0E76EE7185F0FE791E45A823FA473591B6498463CB` |
| Corrected decode SPIR-V | `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED` |
| Frozen acceptance path | `out/frozen/m03-t05b-acceptance-20261211/` |

The final frame NRO, ELF, map, patch, stage manifest, all run records/logs and
the C6 NRO/ELF/map are in the acceptance directory with `SHA256SUMS.txt` and
`BASE_HEAD.txt`.

## 3. ECC specialist invocations and findings

All four requested specialists were invoked in parallel. Their reports are in
the session transcript; the actionable dispositions are:

| Specialist | Key finding | Disposition |
|---|---|---|
| `cpp-reviewer` | The earlier `framesToPresent == count == 0` hypothesis is **refuted**: `count` is set unconditionally to `displayFrames` (>=1). The real block is elsewhere; `RenderHookDraw` capture is pre-PRESENT; readback extent/format assumptions need hardening; trace sites are hot-path debt | Root cause re-derived empirically (see §5). Trace sites gated behind `SSSVNX_T05B_TRACE` (default off). Readback extent/format hardening recorded as open |
| `code-reviewer` | `--ensure` used blind X/A injection, had no exception containment/input cleanup, ignored its timeout, and passed `netloader_ensured` as a literal; staging hashes are recorded but not enforced; docs claimed C7 NOT PERFORMED | `ensure_netloader` rewritten: bounded timeout, at most one HOME, capture-statistics gate before A, `finally` input clear, exception-safe `run_nxlink` path, real readiness check, `input_cleared` required. Staging hash enforcement remains open |
| `cpp-build-resolver` | `-mtp=soft`/local-exec TLS are correct; link order/ICD rooting are correct; generated-shader dependencies are incomplete; no `-ffile-prefix-map`; external inputs are existence-checked; the old 100-frame left range clipped | Clipping fixed; frame count is a runtime argument; traces gated. Hash-pin and prefix-map items remain open (not blockers for this evidence) |
| `architect` | C7 is PARTIAL; a two-frame run cannot close it; the C1 route predicate is met; 0003A may be accepted route-only; 0003B remains blocked | 0003A accepted route-only; C7/C6/C8 matrices updated truthfully; 0003B remains PROPOSED |

## 4. Repeatability of the original two-frame test

Run `t05b-repeat-20261211-1820`, exact artifact `3AEFA93B…`:

- host/local/on-card SHA-256 all `3AEFA93B…`;
- Application mode, `RT64::Application::setup (result=0)`;
- fill red `167,088/230,400`, triangle white `21,109/230,400`, centred `(639,412)`;
- `RESULT: PASS checks=14 failures=0`; `APP_EXIT=clean`;
- post-exit HOME capture and input cleanup.

This is exact-artifact repeatability. The 14-check count includes one duplicate
frame-0 black check in the historical artifact; the duplicate was removed for
new artifacts, so new two-frame runs report 13 checks.

## 5. Third-present root cause and correction

**Observed block:** runs `t05b-20261211-1701/-1708/-1715` stopped at
`frame2-shifted: waitForPresentId begin`. Bounded diagnostic build
(`t05b-diag2-20261211-1829`) logged the present thread through acquire, render,
barriers, VI render, draw hook, command submission and fence completion, then:

```
[t05b-present] id=3 present wait enter enabled=1
```

and never reached `vkQueuePresentKHR`.

**Exact predicate:** `PresentQueue::threadPresent` calls
`ext.swapChain->wait()` because `presentWaitEnabled` is true.
`VulkanSwapChain::wait()` calls
`vkWaitForPresentKHR(device, swapchain, currentPresentId - (maxFrameLatency - 1), 100000000)`
with a 100 ms timeout. NVK advertises `VK_KHR_present_wait` but this call did
not return within the 120 s run window. The missing progress event is the
present-complete signal for the previous present ID, not a missing RT64
`notifyPresentId` (that is emitted before the actual present).

**Correction:** the Switch platform arm now reports `capabilities.presentWait =
false` in the patched plume Vulkan backend, with a dated comment explaining the
NVK behaviour. No RT64 queue logic was changed, no counter was forced, no sleep
was added and no VI event was skipped. The diagnostic build then passed three
frames; the final artifact passes 3, 10 and 100 frames.

**Present evidence distinction:** `notifyPresentId()` occurs before
`vkQueuePresentKHR`; a completed Present ID alone is not proof of presentation.
The diagnostic build logged `vkQueuePresentKHR index=0/1/0 res=0x0` for the
three presents. The final artifact does not log present results; it relies on
present-ID progress plus readback. Physical panel output remains **NOT
ASSERTED**.

## 6. Three-, ten- and hundred-frame evaluation

All runs use the final artifact `1F17…`, native nxlink, live logging and a fresh
run ID. Frame 0 is a red fill; frame 1 is a centred white triangle; frames 2..N-1
move the triangle deterministically inside the viewport
(`left = 20 + ((frame * 37) % 120)`, expected screen centre `3*left + 399 ± 40`).
Each frame is a complete display-list/present/readback cycle.

| Stage | Run | Result | Checks |
|---|---|---|---|
| 3 frames | `t05b-final3b-20261211-1857` | PASS | 16 / 0 |
| 10 frames | `t05b-final10b-20261211-1858` | PASS | 37 / 0 |
| 100 frames | `t05b-final100b-20261211-1856` | PASS | 307 / 0 |

The 100-frame run exercises the 4-entry present/workload ring repeatedly,
changing content, successful VI presents (`presentId` advances each frame),
expected sampled readbacks and clean teardown (`APP_EXIT=clean`, 43.2 s total).
These are T05b evaluation stages, not full-game stability or performance claims.

## 7. Corrected RGBA8 texture-decode validation

- The corrected shader is `switch/experiments/rt64-frame/shaders/TextureDecodeCS.hlsl`
  with `[[vk::image_format("rgba8")]]`; DXC
  `1.7.0.4147 (0dc8d9060)` generated the SPIR-V
  `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED`.
- SPIR-V declares `Rgba8`; the bound view is `VK_FORMAT_R8G8B8A8_UNORM` with
  `STORAGE | TRANSFER_SRC` and `GENERAL` layout; bindings 1 (sampled TMEM) and 2
  (storage image) and the push-constant layout match the pinned
  `TextureDecodeCB`.
- Hardware run `c6-t05b2-20261211-1855` (`--test=c6`): **39 checks / 0 failures**
  for 11 formats. The seven direct-colour oracles pass with 8-bit output:
  RGBA16, IA16, IA8, I8, I4, IA4, RGBA32.
- Expected values are derived independently from the pinned
  `TextureDecoder.hlsli` bit layout and addressing; the 8-bit comparison uses a
  declared **±1 LSB** UNORM rounding tolerance (the shader stores float4 into an
  UNORM image).

## 8. CI4, CI8 and TLUT

- `ci4_pal0` and `ci4_pal1`: 4-bit CI with 16-entry TLUTs in TMEM at
  `0x800 + palette*0x80 + index*8`; palette 0 and palette 1 select distinct
  entries. Both match the oracle.
- `ci8_rgba16` and `ci8_ia16`: 8-bit CI with RGBA16 and IA16 TLUT decoding;
  both match the oracle.
- The TLUT values are nontrivial and distinct; failure output would expose
  ordering or palette-base errors.
- **Not tested:** YUV; 32-bit non-RGBA; CI8 palette selection (the pinned
  shader's 8-bit path addresses the base palette only, so palette selection was
  not claimed for CI8).

## 9. Textured RT64 draw and GPU readback

Run `t05b-tex7-20261211-1853`, `--textured --frames=1`: **13 checks / 0
failures**, clean exit.

The draw is driven through real F3DEX display-list commands, not a direct
RGBA8 upload:

1. synthetic 16×16 RGBA16 texture in RDRAM (red/green top, blue/white bottom);
2. `G_SETTIMG` (RGBA, 16-bit, width 16);
3. `G_SETTILE` tile 0, line 4, TMEM 0;
4. `G_LOADBLOCK` 256 texels;
5. `G_SETTILESIZE` after the load (the load overwrites `lrs/lrt`), 60/60
   quarter-texel units;
6. `G_TEXTURE` (F3DEX opcode `0xBB`, not F3DEX2 `0xD7`) with `sc = tc = 0xFFFF`;
7. texture combine `(TEXEL0 - 0) * 0 + TEXEL0`, primitive alpha 0;
8. four vertices with s/t 0/512, two triangles, geometry mode 0;
9. TextureCache/TextureDecodeCS decode, textured raster, VI present;
10. `RenderHookDraw` GPU readback before the PRESENT barrier.

Observed regions: red `10,502`, green `10,502`, blue `10,384`, white `10,384`
of 230,400 samples. Red bbox x `404..638`, y `236..412`; orientation checks
red-left-of-green (`521 < 757`) and blue-below-red (`501 > 324`) pass. The
quad covers the expected screen area, all four texture regions are visible and
UV/addressing errors are detectable.

The readback is **image-content evidence**, not physical display evidence. The
capture resource is the swapchain image, transitioned to `COPY_SOURCE`, copied
before the PRESENT barrier, then returned to `COLOR_WRITE`; the readback buffer
is host-visible. Coherent/noncoherent invalidation hardening remains open.

**Option P loaderless enablement:** the packaged shim's constructor sets
`NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1`, but the archive member is not linked in
because volk references only `vk_icdGetInstanceProcAddr`. The Switch arm sets
the same variable explicitly with `overwrite = 0` and calls
`volkInitializeCustom(vk_icdGetInstanceProcAddr)`; device entry points are
resolved with `volkLoadDevice` after `vkCreateDevice`. The driver is not
modified and the "testing use only" status is not hidden.

## 10. Separate successful-present evidence

In the diagnostic build, every present logged:

```
vkQueuePresentKHR index=0 res=0x0
vkQueuePresentKHR index=1 res=0x0
vkQueuePresentKHR index=0 res=0x0
```

The third present reuses image index 0, exercising ring reuse. Final-artifact
runs do not log the Vulkan result; they prove present-ID progress and readback,
not display. The `RenderHookDraw` capture is taken before the PRESENT barrier.
A physical panel assertion remains **NOT PERFORMED**.

## 11. Final artifact identities and frozen evidence

| Artifact | SHA-256 |
|---|---|
| frame NRO | `1F17C8018D1166A5C1E456890E265F8F814C9CF3B9D045946BADDB00055D176E` |
| C6 perf NRO | `3B66764705FCE0790B45178B0F8AFA454A2ECA5E76D21B240019D2E4521A9CE5` |
| platform patch | `D42ED0A442D6C36F7FBEBE0E76EE7185F0FE791E45A823FA473591B6498463CB` |
| corrected SPIR-V | `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED` |
| historical two-frame NRO | `3AEFA93B869EB5C8DE7016B27AA161D6D88FD90CD8DBD5C7943376385B5FA4E9` |

Frozen paths: `out/frozen/m03-t05b-20261211-rt64frame/` (recovery/2-frame) and
`out/frozen/m03-t05b-acceptance-20261211/` (final frame 3/10/100/textured + C6).

## 12. C1–C8 matrix and ADR status

| Gate | Status | Evidence / remaining gap |
|---|---|---|
| C1 | **PASS** | 0003A single route predicate; 10/56 executed-shader qualification; compile-enablement patch count; 0003A accepted route-only |
| C2 | **PASS** | V06 113/0; indices 0–3/8191, counts 4/64, one-attachment dual-source within ±1 LSB |
| C3 | **MEASURED / PARTIAL** | 5 samples A/B/D, 5 C rounds, 614,552 B / 4 objects, 8/8 hits; no production cache, blob not byte-stable, thread-count comparison not performed |
| C4 | **OPEN (owner)** | Option P experimental only; production provenance/source-build/deterministic rebuild open |
| C5 | **PARTIAL** | 110/110 and 1000/1000 order-B; order-A control NOT PERFORMED; no driver leak claim |
| C6 | **PASS (RGBA8 scope)** | corrected shader 39/0 across 11 formats incl. CI4/CI8/TLUT; YUV and CI8 palette selection not tested |
| C7 | **PARTIAL** | genuine RT64 Application + F3DEX + VI + textured draw + 3/10/100 frames; no runtime `RendererContext`, no 8-uber-pipeline proof through the app, no physical panel assertion |
| C8 | **PASS (corpus) / PARTIAL (hygiene)** | 62/62 pinned SPIR-V + corrected blob validates; ELF/map/NRO archived per run; clocks not read; F3DEX/S2D/S2DEX full content NOT VERIFIED |

ADR 0003A: **ACCEPTED route-only (2026-12-11)**. ADR 0003B: **PROPOSED**.

## 13. Native Tooling Ledger

| Purpose | Tool / command | Result |
|---|---|---|
| Configure | CMake 4.3.1 (VS BuildTools) + `switch/toolchain.cmake`, Ninja | final build configured |
| Compile | devkitA64 GCC 16.1.0, `-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -ftls-model=local-exec` | 164/164 steps, link OK |
| Shader | pinned DXC `1.7.0.4147 (0dc8d9060)`, `-spirv -fspv-target-env=vulkan1.0 -fvk-use-dx-layout` | SPIR-V `8D153E66…` |
| Package | `nacptool`, `elf2nro` | frame NRO 15,204,408 B; perf NRO |
| Deploy | `nxlink -a … -s -p /switch/sssvnx-…` | upload + live log, exit 0 |
| Observe | restricted HIL CLI (`status`, `screenshot --stats`, `close-app`, `nxlink-run --ensure`) | screenshots, hashes, input cleanup |
| Hash | SHA-256 host/on-card | all identities matched |
| Symbolize | devkitA64 binutils available; not needed (no crash) | — |
| GPU readback | plume Vulkan `vkCmdCopyImageToBuffer` + mapped buffer | region oracle |

No system-wide installers, no new sysmodules, no clock changes, no firmware or
bootloader changes, no public pushes. The Option P driver remains unmodified.

## 14. Remaining blockers and untested paths

1. **C7 completion:** runtime `RendererContext` glue, 8-uber-pipeline proof
   through the application, physical panel assertion.
2. **C4:** production driver provenance, reproducible source build, licence
   consequence.
3. **C3:** production pipeline-cache decision and byte-stability; thread-count
   comparison.
4. **C5:** order-A control and a reviewed regression fixture.
5. **C6:** YUV, 32-bit non-RGBA, CI8 palette selection (pinned limitation).
6. **C8:** clocks, full F3DEX/S2D/S2DEX content, failing-artifact retention.
7. **Build hardening:** staging should fail closed on dirty RT64 trees and
   unexpected files; external inputs (DXC, NVK archive, 55 pinned blobs) should
   be hash-pinned; `-ffile-prefix-map` for cross-directory reproducibility.
8. **HIL `--ensure`:** still assumes the selected HOME tile is Sphaira; the
   capture-statistics gate is stronger than the old byte heuristic but is not
   tile identification.
9. **Readback hardening:** derive the copy extent from the source texture, fail
   closed on a non-RGBA8 negotiated format, and handle noncoherent readback
   memory explicitly. The current run was RGBA8 and host-visible.
10. **Plume interface surface:** three copies exist (pinned RT64 16 KB, the
    vendored 21 KB superset in `switch/thirdparty/plume`, and the backend copy).
    The superset-only symbols are unused by this build, so consolidating to the
    pinned interface is required before production to remove an avoidable
    ABI/ODR surface. The current build is internally consistent.
11. **NVK present-wait quirk:** `presentWait = false` is a driver-workaround, not
    a permanent capability statement. Re-test if NVK fixes
    `vkWaitForPresentKHR`; the workaround must stay dated and visible.

## 15. Final HEAD, working-tree status and cleanup

- Recovery checkpoint: `8eafb7bbb0a8daf1bf48f5aa72c37f0f948c4423`.
- T05b code/docs commit: `7147e9479964ff10947b0b1488eee66c0442e019`.
- Documentation tip when this report was finalised:
  `3e3ee17d11678a9c38a08ce3057e4a6516b3c6fc`; the ADR status/heading correction
  and this line are committed immediately after it. The final HEAD is the last
  commit shown by `git log -1`.
- No `nxlink` or `rt64-frame` process leaked; the device lock is free; input was
  cleared after every run; the console was left at HOME after the final run.
- `git status --short` is clean after the commit.

## 16. Exact next eligible executable task

**One action:** add a present-result counter to the Switch present path (log
`vkQueuePresentKHR` outcomes for the final artifact) and enumerate the eight
uber pipelines created through `ShaderLibrary`/`RasterShaderCache` during the
textured frame, so C7's present and pipeline predicates have direct evidence.
No T06/M04, no driver change, no new sysmodule, no ADR 0003B acceptance.
