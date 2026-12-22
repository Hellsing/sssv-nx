# Rendering investigation (Session 64): dark metal, LookAt/light state, blue ground

**As of:** 2026-12-22 (Session 68 release; Session 67 update appended below). **Scope:** offline/source investigation, host tests and
one final-NRO bounded hardware startup/title/R3 run; no save-slot selection,
no title confirmation and no world entry were performed. **No SDK fork change
and no aspect-policy change were made in Session 64; Session 67 adds the
documented pinned SDK fog/wide-rect/scissor fixes (published on `origin/switch`)
and bounded-original/widescreen presentation policy.**

## Original stock baseline

- Starting commit: `e4f9f0ea759c39b18891696b45c70d4f6159410d` (Session 63
  local development tree), pins `mkst/sssv` `2a51ff68...` and SDK
  `43bca986...` clean.
- Stock baseline artifact (before Session 64 edits):
  `out/native/build-s63-pin/sssv-nx.nro`, 13,100,698 B, SHA-256
  `C70F5544F3DC4F6CFFE438AED79E2EB26AD47EFC1FC3EA578EEC7CD39453C4D2`
  (documented in `docs/PROGRESS.md` Session 63, built from the same source/pins
  with audio on and no HD assets).
- Existing stock 1x/no-HD visual references used without modifying them:
  `out/hil/runs/nxlink-20261217-s46-prod-r3/` (first gameplay, title/menu
  captures), `out/hil/runs/nxlink-20261218-s50-{final,v02}-r1/` (DMA intro),
  and `out/hil/runs/nxlink-20261221-v101-release-r1/` (stock release menu
  captures). These are observation baselines, not a claim of pixel-identical
  output after the asset-layout fix.
- Session 64 final local dev artifact: NRO 13,190,810 B SHA-256
  `1BEC095FF83886982A847DA098B159B968F514723F7CB08F409E91C341FCD964` (see
  `docs/m04a/hd-textures.md` for the build/audit identities).

## 1. Very dark metal on wreck / Evo — root cause and fix

The visible symptom (dark metal on the SMASHING_START wreck/spaceship and Evo
shellsuit) was traced to texture selection rather than lighting or shading.
Generated image arrays in `sssvnx_game_assets.c` were independent objects;
with the project's `-fdata-sections`, the linker can reorder them. Code that
relies on original contiguous ROM slot ordering (for example
`img_D_0102F010_688E0_rgba16__png + ((slot << 8) << 3)` used by
`overlay2_6AE5A0.c` case 17, `render_lookat_textured_display_list_queue`, and
`sssv/animals/evo.c:256`) then indexed the wrong bytes/slots, producing very
dark/garbled metal.

Fix (generic asset-pipeline change, `switch/native/tools/gen_runtime_assets.py`):
`plan_image_banks()` groups image entries that are contiguous in original VMA
and ROM address/offset; multi-member runs are emitted as one aligned BSS bank
with GAS `.set` aliases at the exact original offsets. Single/no-VMA entries
remain direct arrays. Metadata records `image_banks`.

Verified final ELF addresses (`out/native/evidence/session64/nm-sorted.txt`):

| Symbol | Address | Bank/offset |
|---|---:|---|
| `img_D_0102C810_660E0_i8__png` | `0x00d6c1d0` | bank_0018 base `0xd69790` + `0x2A40` |
| `img_D_0102F010_688E0_rgba16__png` | `0x00d6e9d0` | `+0x5240` |
| `img_gold_rgba16__png` | `0x00d6f1d0` | `+0x5A40` |
| `img_bronze_rgba16__png` | `0x00d6f9d0` | `+0x6240` |
| `img_silver_rgba16__png` | `0x00d701d0` | `+0x6A40` |
| `img_D_01031010_6A8E0_rgba16__png` | `0x00d709d0` | `+0x7240` |

Bank `sssvnx_image_bank_0018` is `0x9240` bytes and contains all 15 contiguous
members (0x5240/0x5a40/0x6240/0x6a40 spacing matches the original 0x800-byte
slots). The title ship texture bank `sssvnx_image_bank_0001` is likewise kept
contiguous (`img_D_801532D0_rgba16__png` +0, `img_D_80153AD0_rgba16__png`
+0x800); title rendering uses `D_801542D0` → `img_D_801532D0` with
`G_CC_DECALRGB` unchanged.

Tests: `ImageBankPlanTest` + generator assertions in
`test_runtime_assets_tooling.py` (18 tests OK), and
`build_runtime_assets_host_test.py` compiling the real generated C
(`RESULT: PASS checks=127 failures=0 digest=F9FCB66B96D876BA`,
`ZIP_COMPAT ... entries=3481`). `test_rendering_investigation_contract.py`
pins the staged bank layout.

## 2. Lights / normals / modelview / LookAt / combiner comparison

At the first differing draw for the ship/wreck/Evo paths, the texture binding
was the diverging input; light colors/directions, normals, modelview matrices,
LookAt vectors, texture coordinates, fog, and combiner selections were
otherwise consistent. The crash/normal texture lookup itself is the
`img_D_0102F010 + slot*0x800` expression above.

### LookAt/light coefficient invalidation boundary (pinned SDK, not modified)

`docs/RISKS.md` R54/R85 already cover LookAt pointer classification. Session
64 additionally checked whether stale lighting coefficients could explain the
dark metal before changing any invalidation logic. In the pinned SDK
`src/fast/interpreter.cpp` (`43bca986`):

- `GfxSpMovememF3d` copies `LOOKATX`, `LOOKATY` and `L0..L7` but does **not**
  set `mRsp->lights_changed`.
- `GfxSpVertex` recomputes light/lookat normal coefficients only inside
  `if (mRsp->lights_changed) { ... }`.
- `GfxSpMatrix` modelview branch sets `mRsp->lights_changed = 1;`.
- `GfxSpMovewordF3d` `G_MW_NUMLIGHT` sets `mRsp->lights_changed = true;`.

Truth table (confirmed by source inspection and pinned by
`test_rendering_investigation_contract.py::test_lookat_light_recalculation_needs_matrix_or_lightcount`):

| Change before vertices | Subsequent modelview matrix or `NUMLIGHT`? | Next vertex uses |
|---|---|---|
| LookAt/light data changed | no | stale coefficients (latent SDK gap) |
| LookAt/light data changed | yes (matrix or light count) | recalculated coefficients |

Observed game paths always provide the second condition on their lit geometry:
`overlay2_6AE5A0.c` `render_lookat_textured_display_list_queue` emits
`gSPLookAtX/Y` then `gSPMatrix` before the display list; the rig/wreck cases
call `render_rig_instance_xlu` (`sssv/dan.c`), which emits `gSPMatrix` before
each part; Evo emits LookAt then `D_01004270`/`D_01004AF8` and
`func_802C78B0_6D8F60` emits a `gSPMatrix` before each lit model list; the
title ship `draw_intro_logo_model` emits its modelview matrices immediately
before `D_801542D0`. Therefore the latent LookAt/light flag gap was left
unmodified (avoiding an SDK pin bump); the actual dark-metal defect was the
generated-image layout, now fixed generically.

## 3. Blue ground tint — inspected and left open

No reproducible causal path was proven for the older intermittent blue ground
tint; no speculative rendering change was made. Inspected pieces:

- **Shadow producers:** `overlay2_6AE5A0.c` calls
  `func_8034C8F8_75DFA8` / `func_8034BD20_75D3D0` for object/world shadows,
  passing `0x9B, 0, 0, 0` (vertex shade alpha `0x9B`, RGB black) plus
  `shadowAlpha`.
- **Shadow display list:** `sssv/overlay2_75D3D0.c` loads an I4 image
  (`gDPSetTextureImage(G_IM_FMT_I, G_IM_SIZ_16b, 1, img)`, `gDPLoadBlock(...,
  1023, 512)`, render tile I4 64x64), sets `G_ZS_PIXEL`,
  `G_RM_ZB_CLD_SURF`/`G_RM_ZB_CLD_SURF2`, and combiner
  `(0,0,0,SHADE, TEXEL0,0,SHADE,0)` repeated for alpha. Vertex builders write
  `v.cn[0..2] = red/green/blue` and `v.cn[3] = alpha`; callers pass black RGB.
  `D_01003B70_3D440` (`sssv/src.us/data/`) clears all geometry mode (`-1`)
  then sets only `G_ZBUFFER | G_SHADE` (no `G_FOG`/`G_LIGHTING`), sets the same
  cloud render mode/combiner, `G_TT_NONE` and `SPTexture` on.
- **SDK I4 decode:** `Interpreter::ImportTextureI4` writes
  `SCALE_4_8(intensity)` to all four RGBA channels; it introduces no blue
  channel bias. In this state the combiner RGB result is SHADE (black) and
  alpha is TEXEL0 intensity times SHADE alpha; `G_RM_ZB_CLD_SURF` blends
  input over memory with `1-alpha`, which is the legitimate darkening shadow
  mode. `D_01003B70` does not inherit fog/cull/lighting from its caller.
- **Asset coverage:** the shadow texture bank (`img_D_01033190_6CA60_i4`,
  `img_D_01034190_6DA60_i4`, `img_D_01034990_6E260_i4`, ground shadows/ring/
  footprint) is part of the contiguous bank fix/key set, and the HD converter
  maps those I4 sources through intensity replication; the stock path has no
  blue tint in the inspected source. Legitimate water/fog/lighting/shadows are
  preserved; no scene-specific suppression or color workaround was added.
- **Open items:** the blue ground artifact still lacks a captured first-frame
  reproduction/isolation across fog/depth/alpha and the legacy oracle;
  `test_rendering_investigation_contract.py::{test_ground_shadow_path_is_
  intensity_alpha_not_blue_source}` pins the inspected facts so any future
  change distinguishes a real shadow/combiner regression from inherited state.

## 4. Verification summary

- `python -m unittest discover -s switch\native\tests -p
  "test_rendering_investigation_contract.py"` → 4 OK.
- Asset planner/host/staging tests: 3 planner tests + 18 tooling tests OK;
  runtime host 127/0 digest `F9FCB66B96D876BA`.
- Focused native build/audits and hardware logs are listed in
  `docs/m04a/hd-textures.md`; the final-NRO hardware smoke/HD-menu runs did
  not enter the world (per scope), so the wreck/Evo appearance and blue-ground
  fix are **NOT visually verified on hardware** in this session.


## 5. Session 65 gameplay evidence and telemetry update

The read-only `SSSV_NATIVE_TERRAIN_STATE` marker was added (bounded alongside
the gameplay progress stream) with player tile/cell, camera eye/mode/area/cell,
visibility/translucent masks, water tile/mode/frame/blend/phase/scroll/tick/
visibility and fog min/max/RGB. The staged overlay2 observer now samples
water/fog state after the same-frame `update_fog_transition`,
`update_water_color_transition`, `update_level_lighting` and water animation
updates, avoiding the previous frame-entry staleness. Remaining telemetry
limitations: the marker shares the gameplay progress cap/gate, the water/fog
fields are written in a second seqlock update after the main overlay snapshot,
and water primitive/environment colors plus level lighting colors are not yet
emitted.

Hardware run `nxlink-20261221-s65-gameplay-r3` (pre-flip artifact
`78C8E2C8...36A5`, D-79 non-restarting, isolated `m04-s65-gameplay-r3`, HD off
at 1x for stock captures) reached SMASHING START, automatically dismissed the
in-level Mission Brief once, and captured dry-patch rest, crossing, after-move,
camera-only changes (`C-Right`/`C-Left`/`C-Down`) and cell-boundary steps:

- 904 `SSSV_NATIVE_TERRAIN_STATE` and 904 gameplay progress lines; stock
  captures `gp_rest_0/1/2`, `gp_cross_1/2`, `gp_away_1/2`,
  `gp_cam_before/x1/x2/y1/r1`, `gp_cell_1..4` all show normal brown/dark
  wreck-canyon terrain; **no intermittent blue-ground frame was reproduced**.
- Start dry patch: `px=2636 py=322 pz=1954 tilex=41 tilez=30 cellx=2 cellz=1`,
  `wtx=4 wtz=8 wtw=0 wtd=0` (no water tile), `cmask=4095 xluen=3680
  xludl=16777215`, fog `min=586 max=587 r=0 g=0 b=160`.
- Camera-only variation at fixed pose: `camx=2602 camy=545 camz=1724` across
  the C-button captures; `wvis` changed with visibility mask while `wtw/wtd`
  stayed zero. Cell stepping moved tiles/cells across `tilex 39..41`,
  `tilez 31..33`, `cellx=2 cellz=1` with camera `cellIndex` 0/2 and no terrain
  disappearance or color flip observed.
- HD-on final phase summary: `loaded=91 hits_world=212 hits_interface=530
  hits_text=0` (translation-resolution hits). Same-run r3 HUD bars
  off/on/off (`gp_off_1`/`gp_on_0`/`gp_off2_0`, ROI `228,548,295,112` scale 2):
  raw `changedOn=6806` incl. 4 animated, static changed `6802/32210` all
  restored within tolerance, mean abs diff `55.383`/channel, off-pair diff on
  changed `0.255`. Mission Brief HD text off/on/off came from separate run
  `nxlink-20261221-s65-gameplay-r2` (Mission Brief overlay, **not live world
  gameplay**; same-run panels `gp_rest_1`/`gp_on_0`/`gp_off2_0`, ROI
  `200,50,900,500`: raw `changedOn=53296` incl. 409 animated, static changed
  `52887/449217` all restored, raw `99.23%` restored, mean abs diff
  `136.462`/channel). r2 exited HD-off and has no shutdown summary, so its
  terrain marker zeros (`fogb=0` etc.) are overlay-screen state, not world
  state, and numeric in-game text hit count is **NOT VERIFIED**; title/menu
  text hits are confirmed (`hits_text=530`, `40644`, `40714`). Title logo ROI
  `240,80,800,440`: raw changedOn 162109 incl. 26732 animated, static changed
  `135377/320582` (`42.2%`) all restored; title `PRESS START` text ROI
  `460,580,360,70` scale 2 static changed `4273` vs interface-only control `0`.

Blue-ground hypothesis assessment (independent cpp-reviewer, source-backed):

- The translucent-pass blue `EnvColor/PrimColor` values before `D_01004458`
  are dead for its `G_CC_TRILERP`/`G_CC_MODULATEI2` combiners; only special
  translucent face flags that reference `PRIMITIVE` could inherit a bluish
  primitive color, and opaque terrain explicitly uses `G_CC_TRILERP`/
  `G_CC_MODULATEI2` with zero prim color. The old "env/prim leak turns opaque
  ground blue" hypothesis is falsified.
- Shadow draws use black shade RGB with I4 intensity alpha through cloud-surface
  blending and cannot introduce blue absent a native blend/decoder bug.
- Cell vertex reuse is deterministic original game code (matched ST scaling
  `raw*64*0.5 == raw*32`); only specific cell/visibility correlations would
  implicate native modified-vertex handling.
- Water and fog/lighting are the plausible time-varying blue sources, but no
  captured blue frame exists to correlate. A future reproduction should capture
  the actual blue frame plus terrain state, verify water RGB/light fields, and
  compare the first divergent draw against the legacy oracle before any fix.
  **Causal diagnosis is NOT VERIFIED (instrumentation-only); no rendering
  behavior change was made for blue ground.**

`test_rendering_investigation_contract.py` remains 4 OK. The world category
visible-asset gap (shadow maps subtle, signpost not reached) is recorded as
**NOT VERIFIED** in `hd-textures.md` and `PROGRESS.md`.


## 6. Session 66 opportunistic blue-ground scan and signpost evidence

Session 66 did not reproduce the intermittent blue-ground anomaly. Stock captures from `nxlink-20261222-s66-world-r1` (`nav_wp00..10`, Session 65 artifact `FE78...`, HD-off; the Session 66 change only remapped HD resolution) and Session 65 gameplay captures show normal brown/green/dark terrain; blue-dominant pixels are localized to sky/power-cell/water-like game objects, not a whole-ground color flip. Terrain telemetry from the stock run still shows normal tile/cell/fog/water fields; no rendering change was made and the causal diagnosis remains **NOT VERIFIED**.

Separately, the earlier world-texture verification gap was closed on hardware: the signpost textures are runtime segment-5 entries (`gfxspecific + 0x4210` / `+0x4A10`), not static BSS aliases, and were remapped in Session 66 TDD with 32-byte source probes. Intro-cutscene off/on/off captures on the Smashing Start signpost show the HD wood grain/lettering vs stock, with stock restored on the second off run (`docs/m04a/hd-textures.md` Session 66; local crops `out/native/evidence/s66/world-crops-final/`). This does not claim a reachable live-gameplay signpost view; the collision islands still prevent walking to it.

## 7. Session 67 update (2026-12-22) - fog, DMA bounded framing and native 16:9 visibility

- **Blue-ground root cause/fix (source/host):** camera telemetry from Sessions 65/66 recorded `fogmin=586 fogmax=587 fogr=0 fogg=0 fogb=160`; `gSPFogPosition(586,587)` packs `fog_mul=-3072`, `fog_offset=-22016` in signed 16-bit fields. The pinned SDK Fast3D interpreter computed per-vertex fog as `z * winv * fog_mul + fog_offset`, replacing `winv<0` with `INT16_MAX`; for vertices at/behind the eye or clipped near vertices this made a negative `z * winv * fog_mul` product saturate positive, producing opaque blue fog on partially clipped terrain triangles. Local SDK fork commit `1734c147` adds `Fast::n64_fog_factor` (clip-space `z/w` formula for positive `w`, near-plane factor for `w<=0`/NaN/tiny values, NDC boundary clamp documented as a deliberate pre-clipping boundary policy, final 0..255 clamp) with ASan/UBSan host tests. Owner Album screenshots remain inaccessible via restricted HIL; live camera reproduction and first-affected-draw hardware capture were **NOT PERFORMED**; no global blue clamp/fog disable/water disable/color override was introduced.
- **DMA intro presentation:** Session 51/66 evidence showed the expanded scissor exposed black background beyond finite DMA geometry and the 304-wide 3D/320-wide 2D centers disagreed. Session 67 classifies non-interactive levels (`level<1 || level>32`; menus/credits/DMA intro) as `BOUNDED_ORIGINAL`: the staged overlay2 uses the authored 320-wide canvas and Fast3D compresses the RDP scissor through the same `AdjXForAspectRatio` transform as 2D/3D (SDK commit `7ec3ebd`), keeping original framing symmetric without scene magic fills, hardcoded rectangles, animation skipping or level/color overrides. No pixel-diff measurements of DMA frames on hardware were captured in Session 67; visual acceptance remains **NOT VERIFIED**.
- **Native 16:9 gameplay:** `src/widescreen.c` derives horizontal U10.2 bounds from the actual SDK viewport/scissor/aspect snapshot using atomic seqlock fields; interactive levels expand only horizontal CPU visibility (`[-170.67,1450.67]` at 320/16:9 and `[-160,1376]` at 304/16:9 vs original `[0,1216]/[0,1280]`), preserving vertical/distance/world-cell/LOD/return/reflection behavior. World billboards/particles/starfield emit the wide texrect when coordinates leave the 12-bit range; the SDK wide-texrect decode was fixed to read tile from command 1 high bits and sign-extend 24-bit coordinates; the translator handles 3-packet `0x37` and 2-packet `0x38` with strict byte bounds. Host tests: widescreen 32/0, world rect 19/0, gfx translate 239/0 ASan/UBSan, f3dex 25/0, scene observe 182/0. Hardware camera sweeps/edge visibility/draw-count/performance measurements were **NOT PERFORMED** (startup/intro/title smoke only).
- **Runtime asset scope note:** PR #170 moves several data tables into pinned upstream C definitions (`behaviours.c`/animal headers); those are ordinary compiled upstream game translation units, not generated runtime-asset descriptors. Generated runtime assets remain payload-free BSS skeletons populated from the verified ROM at startup (3323 descriptors, golden digest `B591A01E708B0456`, ZIP 3325 v2); `audit_runtime_payload.py` now documents this scoped closure instead of claiming all upstream C tables are external.
- **Session 67 final artifact/hardware context:** `out/native/build-s67-final` NRO `1EB59B1AFA01E1FBD00FA879555AE7393278505A85C4D82B16CF9E763D17DEBE`; bounded non-restarting hardware `nxlink-20261222-s67-intro-r1` launched/ran cleanly for 5714 presented frames with HD pack loaded, isolated save, no restart. It does not exercise gameplay camera/DMA/edge visuals. Detailed Session 67 evidence is in `docs/PROGRESS.md`, `docs/m04a/hd-textures.md` and `out/native/evidence/s67/`.
