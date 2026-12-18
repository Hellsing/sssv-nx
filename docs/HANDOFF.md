# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as N06 regression oracle), **M04A `ACTIVE`** (native source route, production path
since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting runs, canonical
`/switch/sssv-game/sssv-nx.nro`, isolated `--save-id` saves, production observer, intro-only profile
`docs/HIL.md` 11.21, Sessions 48-52 validations 11.22-11.26, Session 53 offline SMASHING START
root-cause/diagnostics 11.27; **D-79 console restart prohibited without fresh explicit owner
instruction**).

**Session 53 (2026-12-18)** started at clean `main` HEAD
`a83d19eacd81fd97a213575a392e2151e5226c86` with pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` clean/untouched and SDK fork
`Hellsing/libultraship-nx` `8a9928f666ac3870a3ac85aac17803d6c5d91188` clean/unchanged.
Initial Session 53 work was host/offline; after the owner clarified that post-save progression
is always allowed (only prior intro runs were scoped to stop while intro fixes were pending),
one bounded **non-restarting post-save hardware validation run** was performed on the unchanged
candidate: `nxlink-20261218-s53-postsave-r1` **PASS** (397,865.96 ms, clean exit, isolated save
`m04-s53-post-r1`, 13,677/0 frames, 512 `SSSV_NATIVE_STARFIELD_PRESENTED` lines, first_gameplay
stars 2,578 px / 190 components outside planet vs historical S46 0; agent-observed only).
**No console restart** (D-79; uptime 354,033 -> 354,460 s continuous). Named-human N08 remains
**NOT VERIFIED**; prior owner-confirmed Take-Two intro/title visual improvements stay recorded
and are not reopened; no milestone closure or binary release; audio/legacy/aspect unchanged.

## Root cause and generic fix (SMASHING START missing stars)

- **Proven divergence:** pre-fix native `switch/native/src/gu_compat.c:guRandom()` used a 15-bit LCG
  (`seed=0x12345678`; return `(seed>>16)&0x7FFF`) instead of original libultra `random.o`
  extracted from pinned `lib/libultra_rom.a`: `xseed=0x0A6B99CD`;
  `x=((xseed<<2)+2); x*=x+1; x>>=2; xseed=x; return x` (30-bit nonnegative).
- `starfield.c` uses `RAND(x)=guRandom()%x`; `s16(RAND(65530)-32760)` restricted native star X to
  `[-32760,7]`. Opening camera (mode 177 `FIXED_64`, target `(4000,6368,1056)`, pitch 14, yaw 64,
  distance 618.75, **fovY 100** from cmd 91 overriding `.dat` 65, near 5, far 2832, scroll 10000)
  then gives `z_cam >= +762.4094` for all base stars, failing `z_cam <= -3.0`; 0 of 1440
  (`gLevelProgress=28`, flag-4 four copies x 360) candidates emit. Exact independent f32/s15.16
  model: original libultra initial-seed sample emits **219** (`b0=80,b1=109,b2=0,b3=30`), expected
  mean 209.39 over 300 batches; pre-fix native 0.
- **Fix:** `ce4efde` replaces only generic `guRandom()` with exact libultra recurrence; no
  scene-specific workaround/trigger/ID/frame condition. Host RED `42f5f0d` `RESULT: FAIL checks=31
  failures=15` -> GREEN `35/0`, now exercising real pinned producer `func_802B4148_6C57F8`
  (66 base / 119 four-copy rects).
- **Evidence corrections:** all 10 SMASHING START `.cam` configs including sentinel `0xFF3F` have
  `bg_mode=((mask0&0xC0)>>6)==0` (`0xFF3F & 0xC0 == 0`, correcting Session 52's mode-3 error).
  Actual level GPU scissor is `x[32,1184) y[24,696)`; `184..1048` is 2D content remap (R65
  horizontal 2D mismatch deferred). TEXRECT packet order `E4+B4(RDPHALF_1)+B3(RDPHALF_2)`.
  Historical first frames planet-only pure black; S43 run1 pre_exit planet+ship; S44/S45 frozen
  sprites/ambiguous dots; S46 completed cutscene. Only S45/S46-diag snapshots genuine.

## Read-only diagnostics and parser

- `switch/native/compat/sssvnx_scene_observe.h` / `switch/native/src/scene_observe.c`: trailing
  snapshot fields `cam_mask_full0`, `cam_bg_mode`, `cam_area_index/mode_id`, `cam_mode_id`,
  `cam_table_mask0`, `star_init_calls`, `star_bg_mode/dispatch/producer/candidates/pass_*/emitted/
  reject_*`; new bounded `SSSV_NATIVE_STARFIELD_PRESENTED` marker (overlay2 levels 1..32,
  `star_dispatch != 0`, change/30-frame heartbeat, cap `SSSV_STARFIELD_PRESENTED_MAX_LINES=512`).
  Legacy markers/fields unchanged. `observe_starfield` uses lookup-only slot match (unknown
  framebuffers never overwrite a victim slot); unused `frame_begin` mask parameter removed.
- `switch/native/tools/stage_game_sources.py`: insertion-only fail-closed `transform_starfield_observe`
  and overlay2 dispatcher brackets; `sssv/starfield.c` staged into prod/diag overlay2 with CMake
  presence guard.
- `tools/hil/observe_starfield.py`: pure read-only parser (bounded digits/types, level 1..32,
  bgarg/background consistency, dispatch>=1, gate/emit invariants, CRLF, 512-line clamp, 512-anomaly
  cap). Standalone; not wired into auto-start/post-save execution or intro-only HIL profiles.
- Tests: `scene_observe_host_test.c` **174/0** WSL GCC ASan+UBSan (includes occupied-slot eviction
  and dedicated partial-write stress); parser **8 OK**; `test_starfield_observe_staging.py` **6 OK**;
  `starfield_host_test.c` **35/0**; `test_overlay2_staging.py` overlay2 manifest count 7.

## Candidate, audits and post-save hardware validation

`out/native/build-m04a-s53-final` (build `ssv-nx-20261218-s53-final`, fresh stage
`out/native/staged/sssv-s53-final`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, pinned `mkst/sssv`
`1ed404c`, SDK `8a9928f6`):

- NRO `D14B18591D8BA34E425DF57CC090FE87546E00B2C06ECF8CA9B504244ADCB10C` (13,593,867 B)
- ELF `592D40419FEC4C6A7BC30D2452A99101285A7E41C34CB8F38A8449B49A6AC0D4` (34,657,160 B)
- map `0BE1956E9BF74CB0980C0692763B632B6F242426A2B4F89A74642B94D358B5E9` (16,522,016 B)
- NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88` (16,384 B)
- Artifact audit PASS errors=0 `nro_bytes=13593867 mapped=0x117a000 rela=638 relr=984/32737`;
  link audit PASS bytes=16,331,464; UAM isolation 13/0 trace absent; `nm -u` empty.
- **Post-save hardware run (owner clarified always allowed; D-79 non-restarting):**
  `interactive_gameplay.py` / `nxlink-20261218-s53-postsave-r1` with isolated save
  `m04-s53-post-r1`, canonical `/switch/sssv-game/sssv-nx.nro`, 600 s bound: **PASS**,
  elapsed 397,865.96 ms, `RESULT: PASS`, `APP_EXIT=clean`, on-card SHA matched
  `D14B1859...ADCB10C`, inputCleared=true, observerComplete=true, actions start/bank_menu/
  bank_confirm/stick_probe/inlevel_brief/action_a/soak_move_1/soak_action_1/soak_move_2/exit
  all confirmed; gameplay 303,676.59 ms / frame advance 9104 / tick advance 8947; save
  report reads=9 read_fail=4 writes=7 write_fail=0; GFX presented 13,677/0 failed.
  Marker: **512** `SSSV_NATIVE_STARFIELD_PRESENTED` lines (cap frame5877), anomalies 0,
  malformed false; all level=1/src=2/dispatch=1/producer=1/cand=1440; emitted 61..399,
  0 zero-emitted lines; first frame4547 emitted61, frames4550/4551/4552 emit213/216/218
  (`cammodeid=177`), frame4666 emits217. `first_gameplay` capture (SHA
  `A926DFE99092E42EA4E051D354FE83EAA7B68700DFBA7C9917A33950C28B8DF9`, 1280x720,
  38,990 B, trigger frame4547) has **2,578 px / 190 small components outside planet**
  (max channel 158) vs **0** in historical S46 first_gameplay; comparison/zoom under
  `out/native/evidence/session53/hardware/`. Agent-observed only; N08 NOT VERIFIED.
  Restore `recovery-20261218-170708-p1ao`: netloader-ready/home/inputCleared/
  restartAuthorized=false, uptime 354,033 -> 354,460 s (+427 s continuous, **restarted NO**).
  `native-snapshot.log` is stale S46-diag copy (SHA `B2E13A1A...1CAFD`), not used.

## Host verification (final tree)

- guRandom/starfield 35/0, observer 174/0, parser 8 OK, staging 6 OK, GU 62/0+178/0+29/0+payload
  29/0; core 22 MSVC C++ suites PASS; all builder suites PASS with negatives (Dan 4734/0 legacy
  4734/12, sheep 74/0 legacy 74/20, lookat 45/0, intro-news-cache 16/0, billboard 21/0, level
  compat 1254/0, loader 163/0+161/0, RNC 2045/0, framebuffer 131/0, overlay2 473/0, POS/MTX/
  Cmd61/Cmd77/deleted/first-load/DMA-reject all PASS).
- native Python **224 OK**, HIL **270 OK**, self-check **37/37**, hygiene PASS, SDK consumer **5/5**,
  evidence self-test in `out/native/evidence/session53/host-checks/evidence-selftest.txt`.

## Independent reviews

Recorded in `out/native/evidence/session53/reviews.md`: research agents Task A/B/C/D/E/F/G; reviewer
findings fixed in `5e6aebe`/`3a413d0`/`70c88b0`: cpp-reviewer WARNING (slot contamination, dead mask
param, missing partial stress), code-reviewer APPROVE WITH NOTES (slot/parser/test helper/docs),
security-reviewer PASS WITH NOTES (untrusted parser ValueError/bounds/level/anomaly cap, test helper
root), python-reviewer PASS WITH NOTES (parser invariants/level/bgarg/camfull, full-dict/CRLF tests,
staging timeout/encoding/duplicate anchors), tdd-guide audit (real producer extraction, slot false-
green, dead contract, boundary tests, RED provenance). All fixed; no critical/high remains.

## Not performed / residuals / exact next action

- **PERFORMED:** bounded non-restarting post-save hardware validation (`nxlink-20261218-s53-postsave-r1`)
  **PASS** with live marker and first_gameplay visual star evidence (agent-observed); isolated
  save; no console restart (D-79). **NOT PERFORMED:** console restart (prohibited), coverage
  instrumentation, external reference/N64 footage comparison (BLOCKED/attachments absent),
  named-human N08 (NOT VERIFIED); no milestone closure/binary release.
- **Owner clarification:** post-save progression is always allowed; previous intro-only runs were
  scoped that way only while intro fixes were pending. This is not a standing restriction.
- **R65 deferred:** horizontal 2D scissor mismatch (GPU scissor `x[32,1184) y[24,696)`, content
  remap `184..1048`); no aspect-policy change. **R80 updated:** post-save hardware marker/visual
  stars observed (agent-observed) but marker cap reached frame5877 (later frames unlogged); GPU
  TEXRECT high-res sampling/inherited `G_TF_BILERP` `FILTER_THREE_POINT` phase unverified (no
  host rasterization fixture/frame-synced N64 reference); low-phi `dsdx/dtdy` s16 wrap outside
  opening sample; `guRandom` changes deterministic RAND consumers across game (pre-fix visual
  baselines not assumed byte-identical); no scene-specific workarounds.
- **Exact next action (single, in `docs/PROGRESS.md`):** Owner/named-human review of Session 53
  post-save hardware validation evidence (`out/native/evidence/session53/hardware/first_gameplay_compare_s53_vs_s46.png`,
  `first_gameplay_stars_zoom_s53_vs_s46.png`, raw `out/hil/runs/nxlink-20261218-s53-postsave-r1/`)
  for named-human N08 acceptance, keeping the R65 output-aspect policy decision deferred; do not
  claim N08 closure/binary release before that review. Evidence: `out/native/evidence/session53/`.
