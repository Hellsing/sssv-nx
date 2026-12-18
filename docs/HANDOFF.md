# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, production observer, intro-only profile `docs/HIL.md` §11.21, Session 48 sheep
validation §11.22, Session 49 zero-mask TMEM validation §11.23, Session 50 V02/id20/id35 validation
§11.24; **D-79 console restart prohibited without fresh explicit owner instruction**).

Session 50 (2026-12-18): started at clean `main` HEAD
`e158f118ce85672eb2ba752426a444f749ca00e0` (`origin/main` matched), with pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` clean/untouched and SDK fork
`f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` clean. Resolved **S47-V02 missing white translucent
cells 12..23** with generic display-list MODELVIEW stack balance + world-state barriers, resolved
**id20 dust dashed streaks** with generic Fast3D zero-mask interior TEXEL1 line-stride and
import-dimension planner/cache fixes in the SDK fork, and verified **id35 RGB colour/combiner**
working (no decoder bug). All were host-confirmed and hardware-observed via agent screenshots in
one final bounded non-restarting intro run. **Named-human N08 visual acceptance remains NOT
VERIFIED.** External reference webp attachments were not present locally; reference comparison is
**NOT PERFORMED / BLOCKED**. No console restart occurred. Audio remains disabled. No milestone
closure and no binary release.

## Session 50 changes and SDK fork commits

- SSSV `main`: starting HEAD `e158f118ce85672eb2ba752426a444f749ca00e0` clean. Code commit
  `b46b824a0ca3fdb478db126634d58bc7edebb36b` `fix(native): balance intro rig modelview, re-emit
  world state, extend intro observer` (11 files; observer 37-field snapshot/format/parser, Dan
  MODELVIEW balance, world-cell state barriers, Dan/scene/staging/HIL tests). Pin + docs commit
  updates `switch/native/pins.cmake` to `4a206097` and updates `docs/deps.lock.md`,
  `docs/PROGRESS.md`, `docs/HANDOFF.md`, `docs/RISKS.md` (R74/R77), `docs/HIL.md` §11.24,
  `docs/milestones/M04A-native-source-route.md`, `switch/native/tests/README.md`. SSSV tests landed
  with code (process exception documented in `out/native/evidence/session50/TDD.md`; baseline RED
  logs retained; staging baseline skipped and not claimed as RED).
- SDK fork `Hellsing/libultraship-nx` branch `switch`, normal fast-forward `f7e98b77..4a206097`
  to existing `origin/switch` (verified by `git ls-remote`; no new remote, no force-push, no history
  rewrite). 9 Session 50 commits (50 total above upstream base `90af8e5`, MIT unchanged), oldest to
  newest:
  - `1329e33c89756c4a84022056147afc547666d30a` `test(fast3d): reproduce stale tile coords dropping I4 TEXEL1`
  - `2558a1f98cec91ece81e6924f2725c964a50aed0` `fix(fast3d): use TMEM line stride for stale zero-mask interior tile coords`
  - `cb802acc7f29be5a1b5291c4ee9ced8bd3d4b5fb` `test(fast3d): require import/tri clamp-trim dimension parity`
  - `a08d76ab0bef3e36a863a4d0410ecf90ea0a167c` `fix(fast3d): share clamp-trim dimensions across importers and tri sizing`
  - `1aad2220481811de34e6095c752f634e5856d0eb` `test(fast3d): cover trim-dependent import planning and cache identity`
  - `b3da6bb409997a262cc2057f092781c6a1f444e3` `fix(fast3d): plan import dimensions for cache identity and trim parity`
  - `d14fb6c2739503586408e5aa93132aac4daada45` `fix(fast3d): include planned dimensions for raw palette cache keys`
  - `c2bf14eab88427cd30dc0488399936d4a40b47b1` `test(fast3d): require guarded CI horizontal scale helper`
  - `4a206097f7d34e0fa3835b95f32d5d7f3df4102e` `fix(fast3d): guard CI line scaling and scope raw palette key override`

## Pins and library fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3` (clean, untouched).
- libultraship-nx fork final: `Hellsing/libultraship-nx` (`switch`)
  **`4a206097f7d34e0fa3835b95f32d5d7f3df4102e`** (clean; 50 total commits through Session 50; MIT
  `LICENSE` unchanged, fresh-clone SHA-256
  `3CA080653574082E8C543E5F2D1943DECB6A7ADA7C5D2ACF7D6C8FD86C05C64B`; descends from
  `MintCarasique/libultraship-nx` `switch` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`).
- SSSV pin updated in `switch/native/pins.cmake` (`SSSVNX_SSSV_PIN` unchanged, `SSSVNX_LUS_PIN`
  `4a206097...`); `docs/deps.lock.md` updated (§10.1, §10.3a series/note + Session 50 note).
  Historical notes preserved.

## Root causes and fixes

- **S47-V02 (FIXED, Session 50):** black fog fill `(0,0,0)` is source-correct. Missing white
  translucent cells 12..23 were caused by a generic display-list MODELVIEW stack imbalance in
  pinned `src.us/sssv/dan.c` `render_rig_instance_xlu` plus missing world-state barriers before
  `gXluDL`/opaque/translucent world-cell passes in `overlay2_6A6500.c`. Fail-closed staging
  transforms: `transform_dan_rig_modelview_balance` (balanced push/pop for all variants; variant 4
  keeps its second middle-joint transform) and `transform_world_cell_state_barrier` (re-emit
  canonical projection/MODELVIEW via `setup_frame_render_state`, actual provenance markers,
  duplicate/drift fail-closed). No forced white clear, no renderer/shader/audio/framebuffer changes.
- **id20 dust (FIXED, Session 50):** gray dashed/speckled clusters were active id20 (`0x14`) dust,
  not id35. `case 0x14` sets tile0/tile1 I4 line=1 masks=0 but never resets tile1 TileSize; stale
  32x32 world-pass coords made the SDK zero-mask interior guard drop TEXEL1, leaving stale bound
  texture; TEXEL1 combiner produced dashed atlas streaks. SDK generic fixes: zero-mask interior
  line-stride fallback when explicit coords exceed tile line; shared portable import-dimension
  planner for importers/cache key; `import_width/import_height` in cache key; pretrim stride
  ordering; CI8 width-trim compaction; guarded CI horizontal line scaling; raw-palette key gating.
- **id35 RGB particles:** colour/combiner path confirmed working, no decoder bug. Final observer:
  frame 727 `p35=10 p35rgb=(3,2,4,1) envbad=0`, frame 870 `p35=9 p35o=9 envbad=0`, max envbad 0;
  final captures show a tinted rose/lavender particle cluster `(848,389)-(862,404)` (32 chromatic
  px, weighted mean RGB `(174,140,157)`) and pale-yellow `dma_logo` sparkle cloud. `dma_logo` is
  byte-identical v02↔final.

## Host verification (Session 50)

- SDK fork at `4a206097`: RED/GREEN cycles `1329e33c`→`2558a1f9` (import host RED 571/53 →
  GREEN 647/0), `cb802acc`→`a08d76ab` (compile/contract RED → 664/0),
  `1aad2220`→`b3da6bb4` (compile/contract RED → 697/0), `c2bf14ea`→`4a206097` (compile RED
  `n64_scale_ci_line_bytes` → 705/0 + negative 3/0); `d14fb6c2` raw-palette plan.
- SDK host final: texture import **705/0** + negative **3/0**; texture cache **76/0**; render
  diagnostics **36/0 + 1/0 + OFF PASS**; render semantics **479/0 + legacy 7/0**; tools **26 OK
  (2 optional skips)**; `-Wall -Wextra -Wpedantic` host compile clean; standalone Switch library
  build `FINAL_BUILD_EXIT=0`; minimal Switch consumer build/link `FINAL_BUILD_EXIT=0`, ELF
  SHA-256 `A8753B40F9335A6FCB570B222AA98F0F3903FA803AD3B79477311C1750F9A318`.
- Fresh clone `https://github.com/Hellsing/libultraship-nx.git` branch `switch` at
  `out/native/evidence/session50/fresh-clone/sdk-fork`: HEAD `4a206097` clean, ancestor `90af8e5`
  true, LICENSE SHA-256 `3CA08065...05C64B`; suites PASS (import 705/0+3/0, cache 76/0,
  diagnostics 36/0+1/0+OFF, semantics 479/0+7/0, tools 26 OK/2 skipped).
- SSSV-NX: Dan host `PASS checks=4734 failures=0` with staged balanced transform verified
  (variant 0, variant 4/arg7!=2, capacity guard); controlled legacy pinned Dan
  `FAIL checks=4734 failures=12`; `scene_observe_host_test` **141/0** (WSL GCC ASan+UBSan);
  rig-modelview staging **4/4**; scene-observe staging **8/8**; HIL intro observer **13/13**;
  `test_sdk_consumer.py` **5/5**; native Python **218 tests OK**; HIL **262 tests OK**;
  self-check **37/37**; hygiene `PASS references=0 broken_links=0`.
- Baseline RED logs: rig-modelview 4 run/3 failures/1 skip; scene-observe-host compile RED
  (missing `cam_x`/`fade_timer`); HIL intro 13 run/7 failures; scene-observe-staging baseline
  skipped (pinned sibling absent) — not a valid RED. SSSV tests landed with code in `b46b824`
  (process exception); coverage instrumentation NOT PERFORMED; MSVC all-suite refresh NOT
  PERFORMED.
- Independent reviews (`out/native/evidence/session50/reviews.md`): earlier cpp-reviewer initial
  BLOCK → delta APPROVE WITH WARNINGS; security-reviewer initial PASS WITH NOTES → delta PASS WITH
  NOTES; python-reviewer approved with warnings; final fresh delta cpp-reviewer on SDK
  `b3da6bb4..4a206097` **APPROVE WITH WARNINGS** and fresh security-reviewer on SSSV `b46b824` +
  pin diff **PASS WITH NOTES**. Residual warnings recorded in R77 (raw-palette palette identity
  with non-CI tile fmt; CI8 width-trim compaction stride when `h_byte_scale != 1`; masked-texture
  trim/key parity; CI4 saturated scaled-line wrap; non-compiling RED commit `c2bf14ea`; parser
  numeric/frame caps; test fixture buffer nit; none reachable in the intro path).

## Candidate build and audits

`out/native/build-m04a-s50-final` (`sssv-nx-20261218-s50-final`, fresh stage
`out/native/staged/sssv-s50-final`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, `mkst/sssv`
`1ed404c`, SDK `4a206097`; build log confirms clean pin):

- NRO `830729CFA5B380340C08EF87C37728CE7EC97D46E7CCDCEC0A54A9F4919489D5` (13,589,771 B)
- ELF `6F06BEBE1E478421BBEC6DB2EA029BECC48241492A3ABCB77A8C7FA727A621B7` (34,641,176 B)
- map `46165302F28DDC0818148829DA5CC24D269A81FAF1C6BA28062089B5F46BD181` (16,516,469 B)
- NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88` (16,384 B)
- `audit_artifact --profile full-native`: PASS errors=0 `nro_bytes=13589771 mapped=0x1179000
  rela=638 relr_entries=984 relr_targets=32737`
- `audit_link --phase native`: PASS `bytes=16325998`
- `audit_uam_isolation --expect-trace off`: PASS 13/0, diagnostic markers absent; `nm -u` empty.

## Hardware results (D-79, no restart; intro-only)

Three bounded runs, all canonical `/switch/sssv-game/sssv-nx.nro`, empty input plan, fresh isolated
save, `deployment_method=nxlink`, **PASS** 20/20, `observerComplete=true`, all introChecks true,
final title frame 4149 state=3 `tcnt=0 pwin=1 pdrawn=1 level=0 overlay_state=1`, anomalies `[]`,
clean exit. Uptime continuous/no restart across all: 331,848 → 332,008 → 333,413 → 333,549 →
337,943 → 338,071 s.

- Diagnostic r1 `nxlink-20261218-s50-diag-r1` (save `m04-s50-diag-r1`, NRO `AFA886B3...ACC2`,
  115,930.89 ms): 158 tile-1 missing-TMEM warnings; black fog + partial white rectangle; dashed
  id20 streaks. Preflight `recovery-20261218-105016-9raq` sphaira-visible canTransfer=true;
  restore `recovery-20261218-105255-46fm` netloader-ready/home (+160 s).
- V02 r1 `nxlink-20261218-s50-v02-r1` (Dan balance only, SDK `f7e98b77`, no world barriers; save
  `m04-s50-v02-r1`, NRO `EF434B30...5DE2`, 120,033.82 ms): white field present; 158 tile-1
  warnings; dashed dust; stretched dog world-cells. Preflight `recovery-20261218-111621-amn8`;
  restore `recovery-20261218-111837-ucp2` (+136 s).
- **Final r1 `nxlink-20261218-s50-final-r1`** (save `m04-s50-final-r1`, NRO `830729CF...89D5`,
  `--seconds=110 --stall-seconds=30 --save-id=m04-s50-final-r1
  --run-id=nxlink-20261218-s50-final-r1`, elapsed 115,810.61 ms):
  **PASS** `observerComplete=true 20/20 missingStages=[] finalLogIdentityValid=true`; on-card SHA
  matched; `RESULT: PASS`; `APP_EXIT=clean`; `inputPlan=[] inputsApplied=[] inputCleared=true`;
  isolated save report `mode=isolated id=m04-s50-final-r1
  path=/switch/sssv-game/saves/m04-s50-final-r1/default.sav reads=4 read_fail=4 writes=6
  write_fail=0 io_failed=0`; final GFX `accepted/translated/executed/presented=5778 dropped=0
  rejected=0 failed=0`; final anomalies `[]`, malformed false, guard 0.12 s.
  Preflight `recovery-20261218-123151-7wxh` sphaira-visible canTransfer=true FW22.5.0/AMS1.12.2/
  1.6.0 battery 100% charging uptime 337,943 s; restore `recovery-20261218-123359-6w7c`
  `ok=true state=netloader-ready canTransfer=true screen=home inputCleared=true
  restartAuthorized=false` uptime 338,071 s (+128 s continuous; console restarted **NO**).
- Host-retrieved `native-snapshot.log` in every run is stale `sssv-nx-20261217-s46-diag` data
  (production builds do not write it); runtime evidence is `nxlink.stdout.log` (335 intro observer
  rows, 37 fields) and fresh `native-diag.log` (`BUILD=sssv-nx-20261218-s50-final`,
  `RUN=nxlink-20261218-s50-final-r1`, #0..#65 PASS).

## Final observed results (agent-observed screenshots; N08 NOT VERIFIED)

- **V02 fixed:** white field fractions `dma_sheep`/`dma_sheep_closeup`/`dma_logo`/`dma_end` =
  0.7293/0.6558/0.7434/0.6546 (black 0.2079/0.2086/0.2079/0.2041) vs diag 0.0709/0.0344/0/0.0385
  (black 0.8803/0.847/0.9711/0.8465); final `dma_sheep` shows outer 255 / inner 251 translucent
  white panel vs diag `(0,0,0)` + partial white rectangle. World-state barrier corrected
  `dma_dog` hill/terrain projection and dog/logo + sheep/logo occlusion (dog parts at logo
  foreground/edge + sparkles; center/right sheep foreground over blue/green logo letters).
- **id20 fixed:** 0 tile-1 missing-TMEM warnings vs 158 (only one unrelated tile-0 fmt0 siz2 boot
  warning remains). Dust field vertical second-difference mean 18.41 (v02 dashed) → 2.56 (final
  smooth puffs); representative patches 31.91/66.89 → 2.62/1.31. S48 none / S49 dashed white on
  black / v02 dashed / final smooth in `particle-textures/dust-comparison-sheet-*.png`.
- **id35 verified:** counters above; tinted closeup cluster 32 px mean RGB `(174,140,157)`; logo
  sparkle 593 px mean `(246,246,217)` + 132 px mean `(246,247,221)`; `dma_logo` v02↔final
  byte-identical.
- **Regression gallery:** `out/native/evidence/session50/hardware/final-r1/gallery/` (trademark,
  sheep, DMA logo, newsflash, space station, professor, president, heroes, title, PRESS START;
  contact sheets final and v02-vs-final). Static scenes byte-identical (trademark, full
  space-station/professor/president, `dma_intro_start`, `dma_dog_particles`); `dma_logo`/`dma_end`
  v02↔final identical; animated stages differ by capture phase; `newsflash_card` differs by
  transient CRT noise phase; V01 distinct artwork preserved.
- **Reference comparison NOT PERFORMED / BLOCKED:** `image(20261218-064842).webp`,
  `image(20261218-064857).webp`, `closeup_particles_zoom_s48_s49.webp` absent locally.
- Evidence tree: `out/native/evidence/session50/` (`TDD.md`, `reviews.md`, `hardware/README.md`,
  `hardware/final-r1/{timeline,metrics,stage-comparison}.md`, `final-metrics.json`, gallery,
  crops, `particle-textures/` with source decodes and unavailable-reference note; raw run copies
  under `hardware/{r1,v02-r1,final-r1}/`, raw originals `out/hil/runs/nxlink-20261218-s50-*`).

## Open items / next action

S47-V01, V02, V03, V04 are fixed (V02/V03/id20 hardware-observed via agent screenshots; V01/V04
hardware-validated). Named-human **N08 remains NOT VERIFIED**; R73/R71/N08, R65 output aspect
policy, R70 audio disabled, R48 residual `./default.sav`, R75/R76 carried, and **R77** Session 50
residuals remain open (see `docs/RISKS.md`). No milestone closure/binary release.

Next single action in `docs/PROGRESS.md`: **Named-human N08 visual acceptance of the Session 50
final intro-only captures/gallery** (explicit accept/reject, exact scene/frame for any mismatch).
Keep intro-only scope, empty input, fresh isolated `m04-*` saves, no START/gameplay/save
selection, no audio, and no console restart without fresh explicit owner instruction (D-79).
