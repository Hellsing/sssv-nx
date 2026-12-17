# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, production observer, and the Session 47 intro-only observer profile;
`docs/HIL.md` §5.1/§5.3/§5.4/§11.20/§11.21; **D-79 console restart prohibited without fresh
explicit owner instruction**).

Session 47 (2026-12-17 UTC): started at clean HEAD `f5b3bf28414a4daa4ca665508636cd579f6519e3`.
Improved intro-sequence visual correctness within the intro-only scope. **S47-V01
(repeated/stale news images) is FIXED and HARDWARE-VALIDATED** on the final fixed-r2 candidate.
The intro-only observer profile and fail-closed validation were added and review-hardened.
**S47-V02 (DMA background/white translucent cells), S47-V03 (missing RGB particles) and S47-V04
(sheep wool triangular corruption) are DIAGNOSED/LOCALIZED, NOT FIXED** and are recorded in
`docs/RISKS.md` R74. Named-human N08 visual acceptance remains **NOT VERIFIED**. Audio remains
disabled. No console restart occurred.

## Session 47 commits (main)

- `2664e3f` `test: reproduce missing news-scene markers on newscaster index change` (RED)
- `3b33854` `fix(scene): emit presented marker on newscaster index changes` (GREEN)
- `94ffafd` `test: require bounded guard timeout for low-latency in-run captures` (RED)
- `f8ff07b` `fix(hil): allow bounded screenshot guard probe timeout` (GREEN)
- `14b1bca` `test: pin intro news-image cache invalidation staging contract` (RED)
- `4fad01c` `test: add producer-to-cache regressions for news-image range invalidation` (RED)
- `a6917f5` `fix: invalidate intro news-image texture cache range` (GREEN)
- `eae1a6c` `chore(deps): advance libultraship-nx pin for mutable texture ranges`
- `8c2b83d` `feat(observe): add intro-only production observer and DMA counters`
- `80ba1c9` `test: cover logo cache range and observer fail-closed gates` (RED)
- `e3f9358` `fix: invalidate intro logo cache range and harden intro observer` (GREEN)
- `e478e69` `fix(hil): accept validated dotted save ids in save report check`
- Docs commit (this handoff + PROGRESS/RISKS/M04A/HIL/deps.lock/tests README).

## Pins and library fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3` (clean).
- libultraship-nx fork `Hellsing/libultraship-nx` (`switch`) advanced
  `9e3f42d407e8b87376260bbbe08443dd7e9a7807` -> **`fabbab44c59175cb0a6aa9c754c2fdacd960dee7`**
  (4 commits: `ba546bc8` cache-core extraction, `18f49237` RED stale mutable-texture reuse,
  `58657074` GREEN byte-range invalidation via existing `OTR_G_INVALTEXCACHE` `0x34` low-24-bit
  length + `w1` base + `gsSPInvalidateTexCacheRange`, `fabbab44` docs), pushed fast-forward to
  existing `origin/switch`; `switch/native/pins.cmake`, `docs/deps.lock.md`,
  `switch/native/tests/test_sdk_consumer.py` updated (5 OK). Fork clean at pin; no new remote.

## S47-V01 root cause and fix (fixed and hardware-validated)

- Pinned `src.us/overlay1_6384F0.c` decompresses newsflash and four broadcast images
  (space_station, professor_cheese, president_frank_bloke, heroes_for_hire) into the same mutable
  buffer `D_80302E88 + 0x3A000` and draws them through chunked `TEXRECT` tiles / `Sprite2D`
  subimages. Fast3D's texture cache keyed source memory by address + metadata only, so later
  images reused stale earlier entries. The title logo later overwrites
  `D_80302E88 + 0x50000`, inside the same `[0x3A000, 0x62000)` range.
- SDK fork: generic range invalidation clamps `[base, base+len)` (overflow rejected), evicts
  cache entries whose key start address is in range, keeps legacy exact-delete (`w1!=0,len=0`)
  and full clear (`w1=0,len=0`) behavior, preserves adjacent entries and repeated A->B->A.
  Host tests cover all cases (`texture_cache_host_test` 76/0).
- SSSV staging: `transform_intro_news_image_cache_invalidation` fails closed on drift and inserts
  `sssvnx_gfx_invalidate_tex_cache_range(gMainDL++, (const void *)(D_80302E88 + 0x3A000), 0x28000u);`
  after six exact `UnpackRNC` anchors: newsflash, heroes_for_hire, space_station,
  professor_cheese, president_frank_bloke and `img_sssv_logo` at `+0x50000`. Translator accepts
  `OTR_G_INVALTEXCACHE` before Sprite2D gates, resolves `w1` token and rejects invalid ranges.
- Host evidence: staging `test_intro_news_cache_staging.py` 4 OK; producer-to-cache positive
  `RESULT: PASS checks=16 failures=0`; legacy exact-delete negative control
  `RESULT: FAIL checks=16 failures=6`; translator 182/0; f3dex acceptance 23/0.
- Hardware proof (`out/native/evidence/session47/hardware/README.md`): baseline r2 professor/
  president full+thumbnail images are stale space-station ring (center MAD vs space station
  0.00) and heroes_for_hire is stale NEWSFLASH card; fixed r2 shows distinct corrected
  professor/soldiers, President Mrs Frank Bloke, correct thumbnails and HEROES FOR HIRE art
  (center MAD 68.06 / 73.71 / 72.76), space-station/trademark byte-identical, logo/title/
  PRESS START intact after adding the logo invalidation.

## Intro observer profile (host tooling + read-only marker)

- New `SSSV_NATIVE_INTRO_PRESENTED` level-36 marker (30-frame heartbeat + field changes;
  read-only `objects_used`/`particles_active`; `particles_active` is nonzero lifetime slots).
- `tools/hil/observe_production.py` `IntroObserver` (20 stages: trademark, 7 DMA stages,
  newsflash, 6 news thumbnails/full, heroes, logo_spin, logo_pop_in, title_screen, press_start)
  with validated low-latency guard probe `0.12 s` (`guard_timeout_s` finite in `[0.1,1.5]`).
  DMA validation requires trigger to be first post-start level-36 record for its offset phase and
  rejects past the next offset / 776-frame DMA end; anomalies/malformed/input/gameplay/expired
  title fail closed in finalize.
- `production_run.py --profile intro` requires `--seconds=106..112`, fresh isolated
  `--save-id=m04-*` unused in local run summaries, empty input plan, no post-capture/restore,
  and a fresh app `SSSV_NATIVE_SAVE_REPORT mode=isolated` matching id/path. No START press, no
  gameplay, no save selection/loading, no audio.
- Review hardening: `80ba1c9` RED / `e3f9358` GREEN fixed stale late DMA capture, finalize
  anomaly handling, guard validation, save-report/uniqueness checks, logo anchor and vacuous
  spin/nidx test; `e478e69` fixed dotted save ids in report regex.

## S47-V02/V03/V04 (diagnosed/localized; not fixed)

- **V02**: black fog fill is source-correct for INTRO `.dat` fog `(0,0,0)`; the expected white
  areas are translucent cells 12..23 (white vertices, texture 0, `G_RM_PASS`/`0x1049D8`).
  Captures show black + partial white rectangle; root cause unproven (candidates: camera A1/B1
  timing/mask or translucent-pass combiner/depth/blend GPU state). Needs read-only camera/
  visibility/translucent-pass fields or diagnostic snapshot before changing renderer state.
  Do not force a white clear.
- **V03**: source predicts no dog-bite particles for the intro script; only three object-64
  id35 RGB emitters exist (script 264). Captures show `particles_active=52` nonzero lifetime
  slots at frame 727 with no visible RGB sprites. High-confidence candidate: pinned SDK TMEM
  interior-level resolver samples a 1x1 zero byte at `img+0xC00` for the id35 load/tile
  sequence (`G_IM_FMT_I` 16b load block 2048, render tile tmem 0x0100 I/8b). Preserve the
  starfield 32x32 path; needs synthetic host TMEM test/fix.
- **V04**: source-proven double-endian in `sheep.c:487-534` (`func_803622DC_77398C`): reads
  template/target vertices from raw BE `gfxanim` as host LE, writes host LE into the target
  raw BE buffer, then the translator BE-swaps again at `G_VTX`. Simulation gives coordinates up
  to ~32740 vs template tens of units. Captures show sheep with dark triangular wool patches.
  Needs host RED/GREEN test and smallest BE-aware staged fix preserving LE world-cell/particle
  pools.

## Candidates and audits

- Baseline `out/native/build-m04a-s47-base` (`sssv-nx-20261217-s47-base`): NRO
  `DE9DEEFE0E1AE58D1DF7114F63C1F261A1889DBD9FED0E6CD76C360782466606` (13,585,675 B),
  ELF `AB00B721...C4BF6D4`, map `C4B57C56...09522E71`; audits PASS.
- Fixed r1 `out/native/build-m04a-s47-fixed` (`sssv-nx-20261217-s47-fixed`): NRO
  `B33AEB971E5F92B439B5F18C3A0CC33B29220C0E82D292C09CB06FB4855582A7` (13,585,675 B),
  ELF `881CF44A...22C373`, map `FB2F0242...650BD6`; audits PASS.
- Final fixed r2 `out/native/build-m04a-s47-fixed-r2` (`sssv-nx-20261217-s47-fixed-r2`):
  NRO `76FD0616E89A4A6B03BF321531F355ECC017687ADDF7F7082C2728D8E3CAF638` (13,585,675 B),
  ELF `8F0A67EF896A2124BDAF6111D798C91A966E8A020D5BE76D344364A2DF457340` (34,626,232 B),
  map `D0304D606B0E3D048645D6CD906F81B7014269CB5537F5F5B7C644FEA82BB6EA` (16,516,470 B),
  NACP `DDAD6FCA...5ED88` (16,384 B); artifact PASS errors=0 mapped=0x1178000 rela=638
  relr=984/32737; link PASS bytes=16,326,000; UAM 13/0 trace absent; `nm -u` 0.

## Verification (host, Session 47)

- native Python **209 OK**; HIL **261 OK**; self-check **37/37**; hygiene PASS; staging 4 OK;
  producer-to-cache positive 16/0, legacy control 16/6.
- MSVC all 21 suites freshly rebuilt and PASS (`msvc-all-suites-fresh.txt`): gfx_translate
  182/0, sprite2d 246/0, sched 38/0, run_verdict 82/0, dma 32/0, overlay_dispatch 4/0,
  f3dex_accept 23/0, startup_diag 93/0, platform_logging 61/0, diag_store 66/0, boot_diag
  104/0, early_boot 76/0, native_args 458/0, native_exit 75/0, native_policy 537/0,
  controller_bridge 29/0, boot_store 36/0, control_core 42/0, text_compat 80/0,
  draw_stages 5/0, native_snapshot 135/0, eeprom 72/0.
- `scene_observe_host_test` 131/0 (WSL GCC ASan/UBSan).
- SDK at `fabbab44`: texture cache 76/0, texture import 246/0 + legacy 3/0, render diagnostics
  36/0 + OFF variant, render semantics 479/0 + legacy 7/0, tools 24 OK (2 optional skips),
  standalone Switch library build rc=0, minimal consumer link rc=0, consumer tests 5 OK.
- Independent reviews: `out/native/evidence/session47/reviews.md`; cpp-reviewer no
  CRITICAL/HIGH; code-reviewer and security-reviewer re-reviewed fixes with no blockers;
  python-reviewer verified fixes with non-blocking residuals documented in R74.

## Hardware results (D-79, no restart)

- `base-r1` (`nxlink-20261217-s47-intro-base-r1`, baseline NRO, save `m04-s47-base-r1`,
  `--seconds=113`): app PASS, 20/20 captured, but `finalTitleState=false` at frame 5949
  `tcnt=1800` (title auto-advance); established 110 s bounded window.
- `base-r2` (`nxlink-20261217-s47-intro-base-r2`, baseline NRO, save `m04-s47-base-r2`,
  `--seconds=110`): **PASS observerComplete=true**, 20/20 stages, final title frame 4149
  `tcnt=0 pwin=1 pdrawn=1`; restore `recovery-20261217-210037-02h4` netloader-ready/home/
  inputCleared/restartAuthorized=false, uptime 282,071 s.
- `fixed-r1` (`nxlink-20261217-s47-intro-fixed-r1`, fixed r1 NRO, save `m04-s47-fixed-r1`):
  **PASS** 20/20; restore `recovery-20261217-210252-i9ml` ok, uptime 282,206 s.
- **`fixed-r2`** (`nxlink-20261217-s47-intro-fixed-r2`, final fixed r2 NRO, save
  `m04-s47-fixed-r2`, `--seconds=110`): **PASS observerComplete=true 20/20**, all introChecks
  true (`sequence`, `finalTitleState`, `noInput`, `noStartOrGameplay`, `noInputPlan`,
  `isolatedSave`), final title frame 4149 `tcnt=0 pwin=1 pdrawn=1`, final scene/intro anomalies
  `[]`, on-card SHA matched `76FD...F638`, nxlink exit 0, elapsed 115,772.64 ms; preflight
  `recovery-20261217-212415-wczu` sphaira-visible canTransfer=true uptime 283,489 s; restore
  `recovery-20261217-212622-bpbv` ok netloader-ready canTransfer=true screen=home
  inputCleared=true restartAuthorized=false uptime 283,616 s (+127 s; no restart).
- Evidence: `out/native/evidence/session47/hardware/README.md`, copies under
  `hardware/{base-r2,fixed-r1,fixed-r2}/`, raw runs under `out/hil/runs/nxlink-20261217-s47-*`.

## Open items / next action

V01 resolved/hardware-validated; V02/V03/V04 open (R74); N08 named-human acceptance NOT VERIFIED;
R65 output aspect policy open; audio disabled (R70); R48 residual `./default.sav` unchanged.
Next single action in `docs/PROGRESS.md`: fix S47-V04 (host RED/GREEN BE-aware sheep morph fix,
then bounded intro-only hardware validation), then V03 TMEM id35 host test/fix, then V02
read-only camera/visibility/translucent-pass localization. Keep intro-only scope, isolated
`m04-*` saves, no START/gameplay/save selection, no audio, no console restart without fresh
explicit owner instruction (D-79).
