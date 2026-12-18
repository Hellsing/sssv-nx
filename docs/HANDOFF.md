# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as N06 regression oracle), **M04A `ACTIVE`** (native source route, production path
since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting runs, canonical
`/switch/sssv-game/sssv-nx.nro`, isolated `--save-id` saves, production observer, intro-only profile
`docs/HIL.md` 11.21, Session 48 sheep 11.22, Session 49 zero-mask TMEM 11.23, Session 50
V02/id20/id35 11.24, Session 51 offline analysis 11.25, Session 52 RDP task-default/viewport-Z
title-depth validation 11.26; **D-79 console restart prohibited without fresh explicit owner
instruction**).

Session 52 (2026-12-18) started at clean `main` HEAD
`e4c30fbf24ab22b77d44b11c639a7de7a4071414` with pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` clean/untouched and SDK fork
`Hellsing/libultraship-nx` `switch` advanced `4a206097...` ->
`8a9928f666ac3870a3ac85aac17803d6c5d91188` (5 commits, normal fast-forward pushed, fresh remote
clone verified). Candidate built/audited and one bounded non-restarting intro-only hardware run
performed (`nxlink-20261218-s52-intro-r1`, PASS 20/20); no console restart (D-79). Issue A
(title spaceship always behind logo) fixed generically in SDK and observed on hardware; Issue B
(Take-Two logo/dog/sheep/tree occlusion) audit found no causal divergence proven and no additional
or scene-specific fix; Issue C (lower-right starfield after save selection) offline analysis only,
no production fix. Named-human N08 remains **NOT VERIFIED**. R65/R78 remain open; R79 records
Session 52 residuals. No milestone closure, no binary release.

## Session 52 root cause and fix (Issue A)

- Title state 3 (`overlay1_6384F0.c:1280-1290`) draws 3D ship via `draw_intro_logo_model()`
  (`:558-571`) -> `gOpaqueLit3DRenderSetupDl` (`D_801582C0.c:27-48`), which sets
  `G_RM_ZB_OPA_SURF`/`G_ZBUFFER` but **no `gDPSetDepthSource`**. On N64 each graphics task starts
  with depth source `G_ZS_PIXEL`. Title logo Sprite2D `256x128 -> 256x126` at `(32,32)` uses prim
  depth `0xFDE8` = `32232/32768` = `0.983643` (`init_sprite2d_render_zdepth`
  `main_10DC0.c:135-152` sets `G_ZS_PRIM`, `draw_sprite_with_prim_depth` `:122-133` sets prim
  depth); background sprite uses `0xFFFF` -> `0.999969`.
- Pre-fix `Interpreter::Run` called `SpReset()` but did not reset `other_mode_l/h`, so the previous
  task's last Sprite2D left `G_ZS_PRIM` + prim depth `0xFFFF` active; the next title frame's ship
  rendered at far prim depth and logo `0xFDE8` always passed depth and covered it. Fast3D also
  mapped clip `z/w` directly to window `[0,1]` instead of N64 ch.12.7.6
  `screenZ = 32*((z/w)*vscale[2]+vtrans[2])` (`vscale=vtrans=511`).
- SDK fix (`Hellsing/libultraship-nx`, `switch`):
  1. `1e0c83f7` contract RED; `b1462b43` adds `N64_RDP_TASK_DEFAULT_OTHER_MODE_L=0`,
     `_H=0x00080CFF`, `n64_apply_task_start_defaults` called in `Interpreter::Run` after `SpReset`;
     viewport Z fields/defaults `0x1FF`, capture in `CalcAndSetViewport`; `n64_viewport_clip_z`
     for non-rect triangles.
  2. `9eb8535c` contract hardening (constructor defaults, `SpReset` ordering, exact assignments,
     helper rect branch/call; generic SDK wording).
  3. `b5cc38e8` RED tiny-w clip-Z (`FAIL checks=557 failures=1`); `8a9928f6` GREEN: affine
     division-free `n64_viewport_clip_z` with explicit `w==0` guard; shared
     `n64_vertex_clip_z(is_rect,...)` preserves legacy near depth for screen-space/TEXRECT/
     Sprite2D rectangles (`(z+w)/2` on `[0,1]`, `z` on `[-1,1]`) and delegates 3D triangles to
     viewport mapping; `GfxSpTri1` uses helper. Semantics 560/0 + legacy negative 7/0; contract
     14 OK; tools 27 OK (2 optional skips); texture import 705/0 + 3/0; cache 76/0; diagnostics
     36/0+1/0+OFF; standalone Switch library + minimal consumer builds exit 0; fresh remote clone
     all suites PASS. Evidence logs under `out/native/evidence/session52/host-checks/`.
- Candidate `out/native/build-m04a-s52-final` (`ssv-nx-20261218-s52-final`, fresh stage
  `out/native/staged/sssv-s52-final`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, `mkst/sssv`
  `1ed404c`, SDK `8a9928f6`): NRO
  `D7310C7D55F8089F29C000C6A976741BA12BDCAC5FE69E1D96285F51CFA04F97` (13,589,771 B), ELF
  `872A501D83986670EA1B9321658DFBFFF6A81C85E23BAE4D5EDBA52A6D41DCF3` (34,641,224 B), map
  `FAA4AB1BFA62F7089972C7BD01496223387285E515591CB11288567A08B7654E` (16,516,517 B), NACP
  `DDAD6FCA...5ED88`. Audits PASS: artifact errors=0 nro_bytes=13589771 mapped=0x1179000 rela=638
  relr=984/32737; link bytes=16,326,045; UAM 13/0 trace absent; `nm -u` empty.

## Issue B and Issue C (no additional/SSSV production fix)

- **Issue B (unproven, no fix):** level-36 explicitly sets `G_ZS_PIXEL` in-frame before all 3D
  drawings (`D_01004270_3DB40.c:13`, `D_01003460_3CD30.c:9`); logo override pointer matched static
  ELF and keeps PIXEL+Z_CMP+Z_UPD; draw order is depth-resolved; stack/cull items
  (ship-window `gSPPopMatrix`, case-23 conditional push, `G_CULLDL`, `GfxSpSetOtherMode`) are
  inactive/non-causal for DMA intro; viewport-Z change is uniform positive scale `511/512`
  preserving all 3D-vs-3D ordering. Pre-existing float-GPU-vs-N64-15-bit-depth approximation is
  unproven as contributor; no frame-synced capture exists. Matrix/ruled-out candidates and
  residuals: `out/native/evidence/session52/section_B_occlusion/report.md`, R79. No scene-specific
  depth bias/order/clear.
- **Issue C (offline only, no fix):** menu `render_stars` source `y = D_800DF220[i].y*4` gives
  uniform 23.3% vertical acceptance (expected 39.6 visible stars); pre-Session-52 captures show
  33-37 stars, all rows `y0%12==0`, lower-right quadrant 28.6-38.2% (no lower-right deficit);
  dense bank-menu frames are `func_8039D034` grey dither flash (1,226-1,291 grey blobs);
  existing `pre_zone_select`/`first_gameplay` captures are first level-1 SMASHING START frames on
  pure black + planet; ZONE SELECT lower-right is the 50%-XLU level thumbnail at output
  `760..1061 x 444..667` (no capture; unverified), `D_800DD3F0` unpack dead; level starfield 2D
  scissor output `x[184,1048) y[24,696)` and R65 +8 px mismatch; SDK TEXRECT/RDPHALF/Sprite2D/
  scissor/depth paths correct. No production change; post-save/save-selection hardware out of
  scope. Report/metrics: `section_C_starfield/report.md`, `starfield_metrics.json`.

## Hardware validation (Session 52, D-79 non-restarting)

- Preflight `recovery-20261218-153404-bb0q`: `ok=true netloader-ready canTransfer=true` FW 22.5.0 /
  Atmosphère 1.12.2 / auth 1.6.0, battery 81%, uptime 348,876 s, `restartAuthorized=false`.
- Run `nxlink-20261218-s52-intro-r1` (canonical `/switch/sssv-game/sssv-nx.nro`, save
  `m04-s52-intro-r1`, args `--seconds=110 --stall-seconds=30 --save-id=m04-s52-intro-r1`, empty
  input plan, `--profile intro`, timeout 150 s): **PASS**, elapsed 115,405.53 ms, nxlink exit 0,
  local/on-card SHA match, `deployment_method=nxlink`, `RESULT: PASS`, `APP_EXIT=clean`,
  `inputPlan=[] inputsApplied=[] inputCleared=true`, isolated save report reads=4 read_fail=4
  writes=6 write_fail=0, final GFX accepted/translated/executed/presented=5777 dropped=0
  rejected=0 failed=0, `observerComplete=true missingStages=[] finalLogIdentityValid=true`, all
  introChecks true, 20/20 captures, final title frame 4149 seq 4148 state=3 overlay_state=1
  level=0 tcnt=0 pwin=1 pdrawn=1, anomalies `[]`, malformed false; fresh `native-diag.log`
  `BUILD=ssv-nx-20261218-s52-final` #0..#65 PASS.
- Non-restarting restore `recovery-20261218-153610-movk`: `ok=true netloader-ready
  canTransfer=true screen=home inputCleared=true restartAuthorized=false`, uptime 349,002 s
  (**+126 s continuous; console restarted NO**).
- Observed title evidence (agent-observed screenshots + pixel metric; named-human N08 **NOT
  VERIFIED**): new `title_screen` capture shows 3D ship in front of logo lettering; **1,582 px**
  (diff>20, bbox `(599,270)-(744,344)`) inside decoded title-logo alpha mask changed from
  baseline S50 dark-blue logo extrusion mean RGB `(31.1,4.6,53.4)` to fixed purple ship mean RGB
  `(127.4,37.5,156.4)` (1,663 px at diff>12). Regression: `trademark`, `dma_intro_start`,
  `dma_end` byte-identical; `dma_sheep` 0 px diff>12; `dma_dog_particles` 17 px diff>12; animated
  stages differ by capture phase/CRT noise (request timing shifted 0.4-0.8 s). Crops/metrics:
  `out/native/evidence/session52/section_D_hardware_validation/`.

## Host checks (Session 52)

- SDK fork and fresh clone: contract 14 OK, tools 27 OK (2 optional skips), diagnostics 36/0 +
  1/0 + OFF PASS, render semantics 560/0 + legacy negative 7/0, texture import 705/0 + negative
  3/0, texture cache 76/0; standalone Switch library and minimal consumer builds exit 0; fresh
  clone clean at `8a9928f6`, ancestor `90af8e5` true, LICENSE SHA `3CA08065...05C64B`.
- SSSV: core 22 C++ suites PASS (gfx_translate 182/0, Sprite2D expansion/depth 246/0, f3dex 23/0,
  native_policy 537/0, etc.); 19 builder suites PASS with negatives (Dan 4734/0 legacy 4734/12,
  scene 141/0, sheep 74/0 legacy 74/20, GU 62/0+178/0+29/0, lookat 45/0, level compat/loader/RNC,
  framebuffer 131/0, overlay2 473/0, POS/MTX/Cmd61/Cmd77/deleted/first-load/DMA reject all PASS);
  native Python **218 OK**, HIL **262 OK**, self-check **37/37**, hygiene PASS, consumer **5/5**.
- NOT PERFORMED: line/branch coverage, post-save/save-selection hardware for Issue C, frame-synced
  Issue B capture, named-human N08 acceptance, external reference webp comparison (BLOCKED).
- Reviews: cpp-reviewer initial APPROVE WITH WARNINGS -> delta APPROVE; security-reviewer PASS
  WITH NOTES -> delta APPROVE; python-reviewer APPROVE -> delta APPROVE; code-reviewer final
  SSSV docs/pin review recorded in `out/native/evidence/session52/reviews.md`.

## Evidence inventory (local, gitignored)

Root: `out/native/evidence/session52/`
- `README.md`, `TDD.md`, `reviews.md`, `first-divergence-matrix.md`, `metrics.json`, `manifest.json`,
  `session-52-supervisor-handoff.md`.
- `section_A_title_orbit/`: `root_cause.md`, 360-frame `title_orbit_timeline.json/.csv`.
- `section_B_occlusion/`: `report.md` (candidate verdicts, matrix, residuals, not-proven list).
- `section_C_starfield/`: `report.md`, `starfield_metrics.json`.
- `section_D_hardware_validation/`: `hardware_metrics.json`, title/DMA compare crops, logo mask.
- `scripts/`: `analyze_title_orbit.py`, `check_contract_prefix_red.py`,
  `analyze_starfield_captures.py`, `analyze_hardware_r1.py`, `run_sssv_core_host_tests.cmd`,
  `verify_evidence.py` / `make_manifest.py` / `assemble_metrics.py`, exploratory crops.
- `host-checks/`: SDK RED/GREEN/contract/tools/import/cache/diag/standalone/minimal/fresh-clone
  logs, SSSV core/builder/Python/HIL/self-check/hygiene/consumer logs, build/stage/audit logs,
  pre/post readiness JSON, production-run summary/stderr, artifact hashes, nm-u.
- `fresh-clone/sdk-fork/`: fresh remote clone at `8a9928f6` (local gitignored).
- Raw Session 52 run: `out/hil/runs/nxlink-20261218-s52-intro-r1/`; raw recovery runs
  `out/hil/runs/recovery-20261218-153404-bb0q/`, `...-153610-movk/`.

## Open items / exact next action

- **Open:** R65/R78 output-aspect policy decision (Session 51 Outcome B: exposed expanded-scissor
  margin; owner C1/C2/status-quo decision pending); **R79** Session 52 residuals (Issue B unproven/
  no frame-synced capture, residual SDK stack/other-mode/cull items, pre-existing `G_TL_LOD`/RSP
  state/far-clip, depth quantization approximation, interpreter wiring pinned by source contract
  only, minimal consumer link smoke, Issue C offline limits/no post-save hardware); carried
  R70 audio disabled, R48, R74-R77, R71/R73; external reference webps absent (comparison BLOCKED);
  named-human N08 NOT VERIFIED; no milestone closure/binary release; no console restart (D-79).
- **Exact next action (single, in `docs/PROGRESS.md`):** Owner review of Session 52 intro-only
  hardware validation captures (`out/native/evidence/session52/section_D_hardware_validation/`,
  raw `out/hil/runs/nxlink-20261218-s52-intro-r1/`) for named-human N08 acceptance, together with
  an explicit R65 output-aspect policy decision (C1 coherent original-framing mapping vs C2
  explicit generic widescreen policy vs status-quo; Session 51 Outcome B). Record the decision;
  keep intro-only scope, no scene-specific workaround/white fill, no silent aspect change, no
  START/gameplay/save selection/audio, no console restart without fresh explicit owner instruction
  (D-79). If Issue B persists, provide frame-synced DMA intro captures (frames ~300-440); no
  scene-specific depth bias/order/clear.
