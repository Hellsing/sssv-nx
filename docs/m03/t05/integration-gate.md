# M03-T05 — Renderer integration gate

- **Status:** **OPEN — decision required.** Raised 2026-12-10 at the T05 compile-matrix gate.
- **Trigger:** the full RT64 compile matrix ([`compile-matrix.md`](compile-matrix.md)) plus three
  independent semantic audits found that the accepted renderer strategy
  ([ADR 0001](../../adr/0001-target-architecture.md)) reaches a *statically demonstrable* blocker that
  no compile flag, vendoring step or patch set removes.
- **Not a request to reopen:** [ADR 0002](../../adr/0002-plume-interface-strategy.md). The interface
  decision is unaffected and is measured working (54/81 units clean, 31 units' worth of margin over
  RT64's own interface).
- **What changed:** the *size* of the work between "RT64 compiles" and "RT64 can draw" was never
  measured. It is measured now, and it is larger than T05's approved scope.

Nothing in this document is a claim that the port will not work. It is a claim that four specific
pieces of work are **not in T05's scope**, and that one of them needs a decision because it
permanently re-shapes RT64.

---

## 1. Method and provenance

| Input | What it is |
|---|---|
| Primary session | Wrote and ran the compile matrix; re-verified every load-bearing claim below in the source itself |
| `cpp-build-resolver` (Workstream A) | 360 `-fsyntax-only` probes, 3 AArch64 link probes across 90 units; platform residuals |
| `cpp-reviewer` (Workstream B) | Renderer semantics: queue, fences, descriptor reuse, capability reporting, empty backend operations |
| `cpp-reviewer` (Workstream C) | Shader/UAM: permutation count, blob format, binding contract, licence ledger |

**Independence is limited and must be stated plainly.** All four are DeepSeek-driven sessions in one
toolchain. Three of them (B, C, and parts of A) were run as subagents of the primary. This is a
*reviewed* result, not externally corroborated. Every claim below was therefore re-checked by the
primary session against the pinned source; where the primary could not confirm a subagent claim, the
claim is marked and not relied on. Two such claims were **rejected** during verification (see §6).

---

## 2. Blocker G1 — RT64 has no `DEKO3D` shader format, so every shader is `nullptr`

**Statically decidable. No hardware needed. Not a compile error.**

RT64 embeds shaders as prebuilt blobs and hands the backend `(pointer, size, format)`:

```cpp
// rt64_shader_library.cpp:156-174   (non-_WIN32, non-__APPLE__ arm is :168-174)
#   define CREATE_SHADER_INPUTS(DXIL_BLOB, SPIRV_BLOB, MSL_BLOB, ENTRY_NAME, SHADER_FORMAT)\
        (SHADER_FORMAT == RenderShaderFormat::SPIRV) ? SPIRV_BLOB : nullptr,\
        (SHADER_FORMAT == RenderShaderFormat::SPIRV) ? sizeof(SPIRV_BLOB) : 0,\
        ENTRY_NAME, SHADER_FORMAT
```

The backend reports its format as `DEKO3D`, and rejects anything else:

```cpp
// plume_deko3d.cpp:3408
capabilities.shaderFormat = RenderShaderFormat::DEKO3D;

// plume_deko3d.cpp:2024-2028
std::unique_ptr<RenderShader> Deko3DDevice::createShader(const void *data, uint64_t size, const char *, RenderShaderFormat format) {
    if (format != RenderShaderFormat::DEKO3D || data == nullptr || size < sizeof(Deko3DShaderBlob)) {
        logf("createShader: not a deko3d shader (format %d, %" PRIu64 " bytes)", int(format), size);
        return nullptr;
```

`DEKO3D` matches no arm, so RT64 passes `nullptr, 0`; the backend's first condition already fails.
**Every `createShader` call returns `nullptr`.**

The raster path fails even earlier, in its own constructor:

```cpp
// rt64_raster_shader.cpp:416-442
switch (shaderFormat) {
#ifdef _WIN32
case RenderShaderFormat::DXIL:  … break;
#endif
case RenderShaderFormat::SPIRV: … break;
#ifdef __APPLE__
case RenderShaderFormat::METAL: … break;
#endif
default:
    assert(false && "Unknown shader format.");
    return;                      // <- returns before any shader or pipeline exists
}
```

There is **no `RenderShaderFormat::DEKO3D` case anywhere in RT64.** Release builds compile the
`assert` out and return silently; Debug builds abort. Either way `RasterShaderUber` never produces a
pipeline, `setPipeline(nullptr)` returns, and `drawInstanced` returns at
`plume_deko3d_commands.cpp:942`. **Nothing draws, and the draw path logs nothing.**

*Verified by the primary session: `rt64_shader_library.cpp:156-174`, `rt64_raster_shader.cpp:416-442`,
`plume_deko3d.cpp:2024-2028`, `:3408` all read as quoted.*

---

## 3. Blocker G2 — no HLSL→GLSL stage exists, and half the binding contract is a missing tool

uam compiles **GLSL**, and the backend's blob format is header + GLSL + optional prebaked DKSH:

```cpp
// plume_deko3d.cpp:2029-2044
Deko3DShaderBlob header;  memcpy(&header, data, sizeof(header));
const char *glsl = static_cast<const char *>(data) + sizeof(header);
shader->glsl->kept = countedText(std::string(glsl, header.glslSize));
```

RT64 produces **HLSL source and SPIR-V**. `src/contrib/dxc` is a *host* tool (Windows x64 binaries);
nothing in RT64, plume or uam converts SPIR-V or HLSL into the GLSL shape the backend expects. The
backend additionally parses that GLSL text for metadata:

```cpp
// plume_deko3d.cpp:2953-2954  (layout builder comment)
// Constant buffers: the k-th one of the layout (set order, binding order) is UBO binding k; storage buffers
// likewise (an array takes one binding per element). tools/deko3d_glsl.py numbers the shaders' the same way.
```

`tools/deko3d_glsl.py` **is not present in either the plume tree or the uam tree.** It is the other
half of a two-sided contract (backend layout ↔ shader `layout(binding=N)`), and it is not available.

RT64 also has no runtime shader compilation path off Windows — the code says so itself:

```cpp
// rt64_raster_shader.cpp:216-218
#else
    assert(false && "This platform does not support runtime shader compilation.");
#endif
```

So the shaders must be produced **offline**, in GLSL, with matching binding numbers. That is a host
shader-toolchain component that does not exist yet.

*Verified by the primary session: `plume_deko3d.cpp:2029-2044`, `:2953-2954`, `rt64_raster_shader.cpp:216-218`;
`Get-ChildItem -Recurse -Filter deko3d_glsl.py` over both trees returns nothing.*

---

## 4. Blocker G3 — RT64's descriptor layout does not fit deko3d's slot limit

**This is the one that matters most, because no shader work fixes it.**

RT64's raster pipeline binds four descriptor sets:

```cpp
// rt64_raster_shader.cpp:447-456
FramebufferRendererDescriptorCommonSet descriptorCommonSet(…);
layoutBuilder.addDescriptorSet(descriptorCommonSet);     // set 0
layoutBuilder.addDescriptorSet(descriptorTextureSet);    // set 1
layoutBuilder.addDescriptorSet(descriptorTextureSet);    // set 2
layoutBuilder.addDescriptorSet(descriptorFramebufferSet);// set 3
```

Set 0 alone declares, at `rt64_descriptor_sets.h:216-285`:

| Range type | Bindings | Count |
|---|---|---:|
| Constant buffer | 1, 25 | 2 |
| Byte-address buffer | 27–35 | **9** |
| Structured buffer | 2–6, 36–40 | **10** |
| Read-write formatted buffer | 41–44 | **4** |
| Immutable sampler | 7–24 | 18 |
| Read-write texture + texture | 45–67 | 23 |

**23 storage-buffer ranges in one set.** The backend flattens plume sets into deko3d's flat per-stage
slot arrays and silently drops everything past slot 16:

```cpp
// plume_deko3d_commands.cpp:1248-1252
for (uint32_t i = 0; i < r.count; i++) {
    const uint32_t d = r.descriptorIndex + i;
    const uint32_t slot = r.slot + i;
    if (d >= set->buffers.size() || slot >= 16)
        break;                    // silently drops the binding
```

Separately, the backend keeps **one** image descriptor table and **one** sampler table per command
buffer, overwritten on every set bind:

```cpp
// plume_deko3d_commands.cpp:1196-1216  bindSetTables()
if (addr != cl.boundImageSet || …) { dkCmdBufBindImageDescriptorSet(cl.cmd, addr, set->imageCount); … }
```

So binding sets 1, 2 and 3 replaces set 0's tables. RT64's four-set model does not map onto
deko3d's one-table-per-type model: **7 storage bindings are truncated and three of four sets cannot
be simultaneously visible.**

Fixing this means restructuring RT64's descriptor sets — coalescing the nine byte-address buffers
into one arena and re-cutting the ranges — which changes RT64's renderer data model and its shaders,
and diverges it permanently from upstream.

**Relationship to the recorded reopening triggers.** [`MASTER_PLAN.md`](../../MASTER_PLAN.md) trigger 3
reads *"`plume_deko3d` cannot cover RT64's RHI surface"*. That is **not** what was measured: the
backend implements the interface, compiles clean against the superset, and covers the calls RT64
makes. G3 is a **capacity** mismatch — RT64's descriptor layout needs more per-stage storage slots
than the hardware has — which the trigger list did not anticipate. It sits inside the trigger's
spirit ("without invasive changes") but not its letter. Whether that is enough to reopen ADR 0001 is
the owner's call, not this document's.

*Verified by the primary session: the range list was read in full and counted from
`rt64_descriptor_sets.h:216-285`; the two backend limits from `plume_deko3d_commands.cpp:1196-1216`
and `:1248-1252`; the binding site from `rt64_raster_shader.cpp:447-456`.*

---

## 5. Consequence — 59 shaders must all exist, and "optional" is not "omittable"

RT64 creates its whole shader set eagerly at startup and never checks the result:

- `rt64_application.cpp:347-348` calls `setupCommonShaders` and `setupMultisamplingShaders`
  unconditionally.
- `device->createShader(` appears **37** times across `render/`; `createComputePipeline(` **22**.
- The `CMakeLists.txt:494-554` build list produces **59** shader binaries (56 on a non-Windows
  target; the three `*Library` DXIL variants are Windows-only).

Raster shaders, RSP compute shaders, framebuffer interpreter, texture decode, VI output — and also
ray-tracing, upscaler, histogram, debug and Im3D shaders. The last group is not needed for *correct
pixels*, but it is needed for initialisation to complete. There is **no lazy or subset path** in
RT64 as written; choosing one of those routes is another source change.

**The shader-permutation explosion previously assumed does not exist** and must not be reintroduced:
variation is handled by pipeline state (8 combinations) and by `re-spirv` rewriting spec constants in
an existing SPIR-V binary (`rt64_raster_shader.cpp:133-134`), not by compiling more shader text.
That earlier correction stands.

---

## 6. Claims from the audits that the primary session rejected or narrowed

Recorded so the next session does not inherit them:

| Claim | Verdict |
|---|---|
| "`plume_deko3d*` has no licence grant" (Workstream C §8) | **Rejected.** `sa2-nx/THIRD_PARTY_NOTICES.md:29` grants MIT explicitly: *"plume (`app/thirdparty/plume`): MIT; its deko3d back end (`plume_deko3d*`) is banjo-nx's, under the same licence."* The per-file headers are missing, but the repository-level grant is unambiguous. This matches what `docs/deps.lock.md` §5.1 already recorded. |
| "RT64 binds four descriptor sets at `rt64_native_target.cpp:197-198,344-345`" (Workstream B) | **Narrowed.** Those lines bind sets **0 and 1** on the *compute* path. The four-set claim is true, but the evidence is `rt64_raster_shader.cpp:447-456` and the set contents are in `rt64_descriptor_sets.h`. The conclusion survives; the citation was wrong. |
| "30 units fail on SDL2" (ADR 0002 §Correction) | **Corrected.** 24 in-scope units, all via `hle/rt64_application_window.h:15`. Workstream A measured 25 across a wider 90-unit population that includes units outside the accepted scope. |
| "`char8_t` patch required" (ADR 0002, milestone) | **Withdrawn.** Only fails at C++20; RT64 declares C++17. See [`compile-matrix.md`](compile-matrix.md) §4.1. |

---

## 7. What is *not* broken

Worth stating so the decision is not read as "the renderer choice was wrong":

- **The interface substitution works and is load-bearing.** 54/81 units clean against the vendored
  sa2-nx superset; 23/81 against RT64's own copy. 31 units is exactly the measured value of
  ADR 0002's decision.
- **The backend is real, not a stub.** One queue, deferred image release with a fence ring, real
  barriers, real readback with explicit cache maintenance, 20 interface classes. Its single-queue
  model is a *correctness substitute* for the semaphores RT64 ignores (`presentWait` defaults false,
  `rt64_present_queue.cpp:397-399,445`), not a defect.
- **RT64's own code produces 2 warnings, not 674.** 672 of the 674 warning lines are one
  `-Wcast-user-defined` family from the vendored `hlslpp` header.
- **Platform residuals are small and bounded.** 24 units share one SDL include, 2 share one `mman`
  include, 1 is a two-line thread gap. Workstream A's patched sandbox reached 85/90 units.

---

## 8. The decision

### 8.1 What the acceptance criteria can and cannot currently reach

| T05 criterion | Reachable now? |
|---|---|
| Full compile matrix recorded | **yes** — done |
| Every residual classified | **yes** — done |
| Renderer targets build for AArch64 | **yes**, with the 5-site patch set from the matrix |
| deko3d backend and deko3d in the link map | **yes** — needs uam + deko3d, both vendorable |
| **Shader blobs deterministic and recorded** | **no** — G1 + G2 |
| Renderer can present a frame | **no** — G1 + G2 + G3 |

T05's own acceptance text says "shader blobs are deterministic". That cannot be satisfied without
G1 and G2 being solved first, and solving them is not a vendoring exercise.

### 8.2 Options

**Option A — approve the shader and descriptor work as new, separately-scoped work.**
Four components: (1) an offline HLSL→GLSL→`// banjo-dk` shader pipeline replacing the missing
`deko3d_glsl.py`; (2) `RenderShaderFormat::DEKO3D` arms in RT64 — `CREATE_SHADER_INPUTS`,
`RasterShaderUber`, `ShaderLibrary`'s 37 shader sites, and the shader-compiler interface;
(3) a restructured descriptor layout that fits 16 storage slots per stage, which changes RT64's
renderer data model and all its shaders; (4) a decision on whether the ~59 shaders are all baked or
some are made lazy.
*Cost:* the largest single block of work in M03, dwarfing T05. *Risk:* permanently forks RT64.

**Option B — descope T05 to "compiles and links", and carry the renderer to a new milestone task
with its own ADR.** T05 closes on what it can actually prove: matrix, patch set, vendoring, uam,
link, symbol audit. M04/M05 then target something that does not need shaders. This preserves the
accepted architecture without pretending the renderer works.
*Cost:* the port is not a renderer until a later milestone. *Risk:* low; nothing is thrown away.

**A note that makes Option B cheaper than it looks.** The two units that need generated shader
headers do not need *placeholders* for a link. RT64's own supported path is
HLSL → DXC → SPIR-V → `file_to_c` → a C array, and `src/contrib/dxc/bin/x64/dxc.exe` is present and
runs on this Windows host. So a compile+link milestone can be built on **real** SPIR-V blobs, the
same bytes the desktop build ships, with the compiler-targeted `preprocess_shader` step being plain
preprocessing and therefore cross-safe. The resulting NRO would carry genuine shader data and would
still create zero shaders at runtime — because the *handoff* is G1, not the blobs. That is an honest
link-only result: it proves the toolchain, the link graph and the symbol audit, and claims nothing
about rendering.

**Option C — record that ADR 0001's revisit trigger has fired and re-evaluate the renderer.**
Permitted by ADR 0001; the evidence is G3 (descriptor model), which is a hardware property, not a
backend bug.

**Primary session's recommendation:** **Option B now, with Option A opened immediately after as its
own task.** Rationale: G1–G3 are real, but none of them is *new information about RT64's fitness* —
RT64 was always a Vulkan/D3D12/Metal renderer, and deko3d is not any of those. What the matrix adds
is a cost estimate, and a cost estimate is not a reason to abandon an architecture that has already
been measured to compile. Option C should stay available if G3 turns out to require changing shader
semantics rather than only binding indices — that distinction is not yet measured.

**This session does not choose.** Per the T05 instruction, it stops at the gate and does not
implement G1–G3, vendor uam, or freeze the patch set.

---

## 9. Licensing facts confirmed during this gate

| Item | Fact | Evidence |
|---|---|---|
| plume interface + `plume_deko3d*` | **MIT**, granted at repository level | `sa2-nx/THIRD_PARTY_NOTICES.md:29`; `plume_render_interface.h:2-5` carries the MIT text; `plume_deko3d.h:3-4` states "MIT, as plume" |
| Per-file headers on `plume_deko3d*.cpp` / `_region.h` | **absent** — only a descriptive comment | must be covered by the shipped upstream notice, as `THIRD_PARTY_NOTICES.md` §1 already plans |
| uam | **zlib** (own files) + **MIT** (`mesa-imported/`) + **MPL-2.0** asserted for SwitchWakerHD patches | `uam/LICENSE` (zlib + Mesa MIT texts **are** present — correcting the earlier "no licence text" wording, which was true only of MPL); `uam/PATCHES.md:1-9` |
| MPL-2.0 text | **absent** from the uam tree; carried locally in `LICENSES/MPL-2.0.txt` | pre-positioned at D-17 |
| **Open question before vendoring** | `uam_api.h`, `uam_api.cpp`, `generated/`, `tools/generate.sh`, `test/` are **sa2-nx's own files** inside `app/`. `THIRD_PARTY_NOTICES.md:22` says "the rest of this repository (`app/`, `tools/`, `docs/`) is GPL-3.0"; `uam/LICENSE` covers "all files not included in `mesa-imported/`" — the two statements overlap ambiguously for files sa2-nx *added* | resolve before vendoring; **not a blocker** — GPL-3.0 is compatible with the runtime and `LICENSES/GPL-3.0.txt` is already carried, but the notice must state the right licence |
| MCU/ROM data | none involved | — |

MPL-2.0 remains GPL-3.0-compatible through its secondary-licence provision (§3.3). No
GPL-incompatible licence appears in any component considered here. GLideN64 remains excluded and is
not reconsidered by this gate.

---

## 10. Evidence index

| Claim | Where |
|---|---|
| 81 in-scope units, 54 clean, 27 failing, 3 root causes | [`compile-matrix.md`](compile-matrix.md) §2–§3 |
| Include-path precedence worth exactly 31 units | [`compile-matrix.md`](compile-matrix.md) §6 |
| `char8_t` is a C++20 artifact; GCC ICE at C++20 | [`compile-matrix.md`](compile-matrix.md) §4.1 |
| Warning deduplication 674 → 17 | [`compile-matrix.md`](compile-matrix.md) §7 |
| Per-unit residual list | [`residuals-cxx17.md`](residuals-cxx17.md) |
| Shader format / GLSL / descriptor blockers | this document §2–§4 |
| Runtime risk register (queues, fences, readback, lifetime) | [`deferred-runtime-concerns.md`](deferred-runtime-concerns.md) |
| Deferred runtime concerns that compilation cannot catch | [`deferred-runtime-concerns.md`](deferred-runtime-concerns.md) |

---

## 11. Correction — NVK reassessment (2026-12-10)

Added during the T05 recovery investigation. The original sections are historical and are **not**
rewritten; this addendum corrects three factual points and scopes one conclusion.

1. **`tools/deko3d_glsl.py` is not absent.** It exists at
   `sa2-nx/tools/deko3d_glsl.py` (22,586 B) and `deko3d_glsl_opt.py` (164,988 B). §3 searched only
   the plume and uam trees. The tool is **GPL-3.0**, and its input contract is Renut's
   (`-DBANJO_DEKO3D`, no `-fvk-invert-y`, no surviving push constants, ≤15 SSBOs + raw window,
   explicit UBO map, `// banjo-dk` metadata), not RT64's. **G2 is narrowed, not solved.**
2. **The descriptor capacity problem is larger than recorded.** `RSPProcessDescriptorSet`
   declares **21** storage ranges (`rt64_descriptor_sets.h:508-560`), and the deko3d layout builder
   counts `FORMATTED_BUFFER`/`READ_WRITE_FORMATTED_BUFFER` as SSBO slots
   (`plume_deko3d.cpp:2970-2980`). The raster common set remains 23. G3 covers the RSP vertex
   path as well as the raster path.
3. **§4's table row is mislabelled.** Bindings 45–67 are **22 storage images + 1 sampled image**,
   not storage buffers. The 23 storage-buffer count is still correct; it derives from the 9
   byte-address + 10 structured + 4 read-write-formatted rows above it, i.e. 19
   `STORAGE_BUFFER` + 4 `STORAGE_TEXEL_BUFFER` in Vulkan terms.
4. **G3 is a deko3d property, not an RT64/platform property.** Under Vulkan/NVK, the same layout
   is within NVK's advertised limits (`maxPerStageDescriptorStorageBuffers = 1<<20`); the active
   MVP shaders declare only 5–9 storage buffers. The NVK residual risks are the pre-Turing
   descriptor lowering path, the fixed 8,192-entry arrays, and HDR render-target support — see
   [`renderer-reassessment.md`](renderer-reassessment.md) §6.

No decision is changed by this addendum. The deko3d gate remains open; the NVK candidate is an
investigation priority, not an accepted architecture.
