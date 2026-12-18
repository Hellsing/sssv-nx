# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as N06 regression oracle), **M04A `ACTIVE`** (native source route, production path
since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting runs, canonical
`/switch/sssv-game/sssv-nx.nro`, isolated `--save-id` saves, production observer, intro-only profile
`docs/HIL.md` §11.21, Session 48 sheep §11.22, Session 49 zero-mask TMEM §11.23, Session 50
V02/id20/id35 §11.24, Session 51 offline analysis §11.25; **D-79 console restart prohibited without
fresh explicit owner instruction**).

Session 51 (2026-12-18) started at clean `main` HEAD
`9ba1630a8363857d6cde81e0a9c2dc84fad7e3c1` with pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` and SDK fork `Hellsing/libultraship-nx`
`4a206097f7d34e0fa3835b95f32d5d7f3df4102e` clean/unchanged. It investigated the Session 50 DMA
intro upper-right black notch in the white background via offline evidence only. **No production
code/SDK/shader/aspect/build change, no new artifact, no hardware run and no console restart
occurred.** Session 50 achievements remain preserved (V02 white field/barrier, id20 dust, id35
colour/combiner, observer/hardware run PASS 20/20). Named-human N08 visual acceptance remains
**NOT VERIFIED**. External reference webp attachments remain absent (comparison **NOT PERFORMED /
BLOCKED**). No milestone closure and no binary release.

## Session 51 root cause and decision (Outcome B)

- **Outcome B selected:** the upper-right black notch is an **exposed widescreen/expanded-scissor
  margin outside the original N64 visible scissor**, not missing geometry, culling, depth, clipping
  or a Session 50 matrix/state regression.
- **Geometry/DL proof:** pinned `.geo` cells 12..23 are 12 translucent-enabled cells = **16 white
  quads / 32 triangles** (floor Y=320, X=256..4352, Z=3584..6656; back wall Z=6656, X=256..4352,
  Y=320..3104, flags 0x20/0x22, alpha 254). Camera1 masks yield cmask/xlu `0xfff000`, xludl
  `0xffffff`; queue ascending `[18,14,19,15,17,22,13,23,21,16,12,20]`; all 12 cells submitted;
  `gSPCullDisplayList` is a no-op and backface/clip/depth do not remove room coverage.
- **Projection/background proof:** overlay2 `gScreenWidth=304`; GPU viewport `[0,1216)x[0,720)`
  center 608, `AdjX=0.75`, 3D mapping `x=152+3*native` (full NDC `[152,1064)`), 2D mapping
  `x=160+3*native`; active scissor `[32,1184)x[24,696)`; wall corner `(X=4352,Y=320,Z=6656)` projects to
  `(1060.53,377.66)`, floor right edge forms y=378..381. Raster-vs-raw IoU 0.99142 (dma_logo) /
  0.99951 (dma_end effective eyeZ≈4886 blend), 0 mismatch >1 px. Black background is the game's
  rendered fog-color rectangle (`starfield.c` arg1=2 from `gCameraVisibilityMask[0]=0x80` ->
  `draw_rectangle(8,8,gScreenWidth-8,gScreenHeight-8,0,0,0,255)`), exposed beyond the finite room.
- **Canonical defect mask** (luma<=5, 8-connected, scissor interior; final=v02 pixel-identical):
  `dma_sheep`/`dma_sheep_closeup`/`dma_logo` **44,139 px** bbox `(1060,24)-(1183,381)`;
  `dma_end` **40,598 px** bbox `(1070,24)-(1183,381)`. 100% inside active scissor; **0%** inside
  original N64 scissor mapped 3D `x=176..1039` (2D `184..1047`); 1,416 px (3.21%) overlap effective
  3D full-NDC `152..1064` (0 for dma_end); 21,286 px (48.22%) inside R65 4:3 rect `x=160..1119`
  (`dma_end` 17,745 / 43.71%). **A center 4:3 crop is not a fix** (it retains ~48% of the notch and
  discards legitimate white-field columns).
- **R65 correction:** overlay2 scissor is `x=32..1183` (`8..296 * RATIO_X=4`), not `1247/1248`
  (which was a 320-wide overlay1 stage `8..312`); 3D center 608 differs from 2D center 640;
  original N64 visible scissor `8..296` maps to `176..1039` (3D) / `184..1047` (2D). Upstream LUS
  #1155 outward rounding is not in the fork (no effect at integer 1280x720 scissor); #1173 partial
  depth-clear aspect scaling is present. Upstream intentionally scales viewport/scissor to full
  target width while AdjX preserves content proportions; changing scissor/viewport mapping is an
  output-aspect policy change.
- **Decision Gate:** A (renderer/geometry regression) rejected; **B (exposed expanded-scissor
  margin) selected**; C (generic correction now) deferred to owner R65 output-aspect policy decision
  (C1 coherent original-framing mapping vs C2 explicit generic widescreen policy; any generic
  implementation needs owner sign-off + host TDD + bounded hardware; #1155 rounding not done);
  D (pcport `level==36 && gCameraVisibilityMask[0]==0x80` white fullscreen rect) rejected as
  prohibited scene-specific fill.
- **No production change:** no TDD production RED/GREEN/REFACTOR applicable; no SDK commit/pin
  update; no new candidate/audit/build; no hardware deployment/run/restart (D-79 respected).

## Session 50 achievements preserved (secondary verification)

- Raw Session 50 final run `nxlink-20261218-s50-final-r1` re-verified from raw files: PASS 20/20,
  observerComplete, empty input, isolated save `m04-s50-final-r1`, SHA match, 335 intro rows,
  warnings diag/v02 tile-1=158 -> final=0 (one unrelated tile-0), id20 dust vertical
  second-difference 18.41 -> 2.56 (patches 31.91/66.89 -> 2.62/1.31), id35 frame 727 p35=10
  rgb=(3,2,4,1) masks id20=0x100000/id35=0x8, frame 870 p35=9/p35o=9, max envbad=0, closeup cluster
  32 px bbox `(848,389)-(862,404)` mean RGB `(174,140,157)`, logo sparkle 593+132 px mean
  `(246,246,217)`/`(246,247,221)`, dma_logo/dma_end v02==final byte-identical, dma_sheep outer 255
  / flat 251 panel (557,553 px) effectively absent in v02 (79 stray art px). Static stages byte-identical across all five runs
  (trademark, dma_intro_start, full space-station/professor/president); `dma_dog_particles`
  identical s48/s49/v02/final, diag differs 28 B (minor Session 50 claim correction).
- **Occlusion attribution is PARTIAL:** visible foreground dog/logo and sheep/logo overlap is
  observed in raw final captures, but dma_logo is byte-identical v02 vs final and animated closeup
  phases are unpaired, so barrier-only causality is not isolated from captures (source/staging
  audit supports canonical state restoration).
- ECC reviews (`out/native/evidence/session51/reviews.md`): explore geometry + explore spatial +
  general research + cpp-reviewer. cpp-reviewer confirmed Session 50 Dan balance/barriers correct;
  residual non-causal findings (unmatched ship-window `gSPPopMatrix` stack underflow risk, barrier
  stack-depth not reset, `overlay2_6AE5A0` conditional push leak, `G_CULLDL` no-op) are recorded in
  R78 and not fixed in Session 51.

## Host checks (Session 51, unchanged repo)

- Native Python tests **218 OK**, HIL tests **262 OK**, HIL self-check **37/37**, hygiene
  **PASS references=0 broken_links=0**, SDK consumer **5/5**, evidence self-test **54/54** (logs
  under `out/native/evidence/session51/host-checks/`).
- NOT PERFORMED: production TDD/coverage, MSVC refresh, SDK suites/rebuild/fresh clone, candidate
  build/audits, hardware run, named-human N08, external webp comparison. No console restart.

## Evidence inventory (local, gitignored)

Root: `out/native/evidence/session51/`
- `README.md`, `metrics.json`, `reviews.md`, `TDD.md`, `owner-comparison-sheet.png`.
- `section_A_baseline/` - baseline/pins, byte-identical copies of all 20 final raw Session 50
  captures + runtime logs, raw manifest/gallery byte-identity check.
- `section_B_defect_spatial/` - canonical spatial JSON, per-row/per-col CSVs, masks/overlays,
  upper-right crop sheets, diagnostic crops, owner sheet copy.
- `section_C_geometry_pipeline/` - cells 12-23 JSON, geometry metrics/report, raster prediction and
  raster-vs-observed overlays.
- `section_D_aspect_diagnostic/` - corrected R65 rectangles JSON, aspect schematic, decision gate,
  4:3/original-scissor diagnostic crops/sheet, research summary.
- `section_E_secondary_session50/` - secondary verification JSON/MD, fresh raw occlusion crops/sheet.
- `scripts/` - reproducible `analyze_A..E` scripts, `assemble_report.py`, `verify_evidence.py`.
- `host-checks/` - native/HIL/self-check/hygiene/consumer/evidence-selftest logs.
- Raw originals untouched under `out/hil/runs/nxlink-20261218-s50-{diag,v02,final}-r1/`, `s49`, `s48`.

## Open items / next action

Session 51 added `docs/RISKS.md` R78 and refined R65; updated `docs/PROGRESS.md`, `docs/HANDOFF.md`,
`docs/HIL.md` §11.25, `docs/milestones/M04A-native-source-route.md`, `switch/native/tests/README.md`.
Pins unchanged (`mkst/sssv` `1ed404c...`, SDK `4a206097...`). No milestone closure/binary release;
audio disabled (R70); R48/R75/R76/R77 remain; R65/R78 open; N08 remains NOT VERIFIED.

Next single action in `docs/PROGRESS.md`: **Owner review of
`out/native/evidence/session51/owner-comparison-sheet.png` and explicit R65 output-aspect policy
decision (C1 coherent original-framing mapping vs C2 explicit generic widescreen policy vs
status-quo acceptance)** — keep intro-only scope, no scene-specific white fill, no silent aspect
change, no START/gameplay/save selection/audio, and no console restart without fresh explicit owner
instruction (D-79). N08 stays open until named-human acceptance is recorded.
