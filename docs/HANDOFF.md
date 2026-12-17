# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, production observer, intro-only profile `docs/HIL.md` §11.21, Session 48 sheep
validation §11.22; **D-79 console restart prohibited without fresh explicit owner instruction**).

Session 48 (2026-12-17 UTC): started at clean HEAD `bf4db5e1840df05e1336ec016f47447001c9f965`.
Resolved **S47-V04 sheep wool corruption** on the intro-only native path with a producer-side
big-endian storage fix, host RED/GREEN regression, independent ECC review, clean candidate build,
audits and one bounded non-restarting intro hardware run. **S47-V01 (news cache) remains fixed and
hardware-validated; S47-V04 (sheep wool) is FIXED and HARDWARE-VALIDATED (agent-observed; named-human
N08 visual acceptance remains NOT VERIFIED).** **S47-V02 (DMA background/white translucent cells) and
S47-V03 (missing RGB particles) remain DIAGNOSED/LOCALIZED, NOT FIXED** (R74). No console restart
occurred. Audio remains disabled. No milestone closure and no binary release.

## Session 48 commits (main)

- `5fae81b` `test: reproduce sheep wool double-endian morph on host and staging contract` (RED)
- `f07e671` `fix: stage big-endian sheep morph vertex updates` (GREEN)
- `c0e31af` `test: harden sheep morph regression and record staged header` (review follow-up)
- Docs commit (this handoff + PROGRESS/RISKS/M04A/HIL/tests README).

## Pins and library fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3` (clean).
- libultraship-nx fork unchanged: `Hellsing/libultraship-nx` (`switch`)
  **`fabbab44c59175cb0a6aa9c754c2fdacd960dee7`** (clean). No SDK change; the defect is
  producer-side. `docs/deps.lock.md` unchanged.
- Pinned template/target data (`0x2F28`/`0x29D0`, 52 vertices) and translator
  `CopyBigEndianVertices` contract (first 12 bytes six BE16 fields; bytes 12..15 independent)
  unchanged.

## S47-V04 root cause and fix

- Pinned `src.us/sssv/animals/sheep.c:487-534` `func_803622DC_77398C` (static tick guard
  `D_803F2EF0` skips literal tick 0; called from `update_sheep_or_ram` and
  `update_springy_thingy_or_springy_ram`, including RAM/springy types) reads template
  coordinates from raw big-endian `gfxanim` (`D_801D9EC4 = gfxanim`, `0x2F28`) through host
  `Vtx` fields, writes target coordinates (`0x29D0`) in host LE into the still-BE buffer,
  and `G_VTX` then swaps them again. Target range `0x29D0..0x2D0F` (52); adjacent 8 at
  `0x2D10` untouched; template `0x2F28..0x3267` must remain unchanged; flags/tc (`6..11`)
  and alpha (`15`) untouched; normals bytes (`12..14`) byte-wise.
- Fix (`stage_game_sources.py` `transform_sheep_morph_big_endian`, fail-closed exact unique
  function replacement, wired unconditionally in all staging profiles): byte-level
  `sssvnx_sheep_be16_load/store` + UB-free `sssvnx_sheep_phase` helper preserving original
  tick guard, 52 loop, SIN/COS index semantics (exhaustively equivalent over 256x65536
  inputs), coordinate arithmetic, normal bytes and fields; target stays big-endian for the
  existing translator. Sibling `sheep.h` copied unchanged next to staged `sheep.c`; manifest
  `sheep_header`; CMake mandatory `sheep.c` + `sheep.h` gates. No translator/`game_glue`/SDK
  edits; BE pool registrations remain exactly gfxdlist/gfxanim/gfxspecific.
- Research/refinements (`out/native/evidence/session48/research-sheep-morph.md`): tick-0
  skip correction, RAM/springy callers, city-biome duplicate `D_04002D90_102AE0.c` same
  offsets, symbol-host vs static-token nuance, no reusable public BE16 helper, external
  ports decode to host-native or use BE storage; no code copied.

## Host verification (Session 48)

- New staging

  ```powershell
  python -m unittest switch\native\tests\test_sheep_morph_staging.py -v
  ```

  -> 5 tests OK (exact output/helper pins, drift/missing/duplicate/partial fail-closed,
  default/prod/diag fresh stages, byte-identical `sheep.h`, manifest `sheep_header`,
  CMake gates, unchanged game_glue BE ranges).

- New producer-to-translator regression (actual staged or pinned sheep.c + real mtx.c
  `gSineTable256` + real token registry/run_state + production translator + C producer
  fixture; WSL GCC/G++ ASan+UBSan):

  ```powershell
  python switch\native\tests\build_sheep_morph_host_test.py
  python switch\native\tests\build_sheep_morph_host_test.py --legacy-producer
  ```

  -> positive `RESULT: PASS checks=74 failures=0`; legacy control
  `RESULT: FAIL checks=74 failures=20` with exact decoded vertex-0
  `(269,-325,19)` vs `(3330,-18744,29459)` and all 20 labels,
  `NEGATIVE_CONTROL: PASS`. Covers ticks 0/1/2/8/16, phases 0/1/8/16, all 52 vertices,
  raw BE and translator host output, independent reference/bounds, normals/tail bytes,
  preserved flags/tc/alpha/template/adjacent/full-buffer mask, same-tick guard, repeated
  updates, and LE pool control.

- Full host suites: native Python **214 OK**; HIL **261 OK**; self-check **37/37**;
  hygiene PASS; `scene_observe_host_test` 131/0; intro news-cache positive 16/0 + legacy
  16/6; MSVC all 22 suites refresh PASS (`gfx_translate_test` 182/0, `f3dex_accept_test`
  23/0, etc.); devkitA64 staged sheep.c `-fsyntax-only` rc=0. SDK unchanged/not re-run.

- Independent ECC reviews (`out/native/evidence/session48/reviews.md`): cpp-reviewer
  APPROVE, code-reviewer Approve-with-warnings, python-reviewer Warning, security-reviewer
  PASS, tdd-guide PASS; no CRITICAL/HIGH; all MEDIUM fixed in `c0e31af`; code/python
  re-review APPROVE. Residual LOWs in R75/reviews.md.

## Hardware results (D-79, no restart)

- Candidate `out/native/build-m04a-s48-sheep` (`sssv-nx-20261217-s48-sheep`, DIAGNOSTIC=OFF,
  LINK_GAME/OVERLAY2_LINKED ON, fresh stage `out/native/staged/sssv-s48-sheep`):
  NRO `CF687F44B23FA12A52203BD77240560829CB8377BED32A7026A4A3A7B21A0614` (13,585,675 B),
  ELF `6458EF4F7DF5B8B00AB63E88BD26D1CB50778954A7CB8618180746134CE99855` (34,625,672 B),
  map `FB6A30AC5C3E08903B5F0BC1AD61FEDAF23C4CEED5E1479BEF91217648F9DD30` (16,516,329 B),
  NACP `DDAD6FCA...5ED88`; staged sheep.c SHA `BD576DF7...43E02`; artifact PASS errors=0
  mapped=0x1178000 rela=638 relr=984/32737; link PASS bytes=16,325,859; UAM 13/0 trace
  absent; `nm -u` 0; diagnostic markers absent.
- Preflight `recovery-20261217-220827-2gjw`: sphaira-visible canTransfer=true uptime
  286,141 s battery 58%.
- `nxlink-20261217-s48-intro-sheep-r1` (`--profile intro`, fresh save `m04-s48-sheep-r1`,
  `--seconds=110 --stall-seconds=30`, empty input, canonical path): **PASS
  observerComplete=true 20/20**, all introChecks true, final title frame 4149
  `tcnt=0 pwin=1 pdrawn=1`, anomalies `[]`, on-card SHA matched, nxlink exit 0,
  elapsed 115,674.07 ms, `RESULT: PASS`, `APP_EXIT=clean`, final GFX report 5,786/0
  failed, isolated save report matched (reads 4/read_fail 4, writes 6/write_fail 0).
- Non-restarting restore `recovery-20261217-221035-qjvk`: ok=true state=netloader-ready
  canTransfer=true screen=home inputCleared=true restartAuthorized=false uptime 286,268 s
  (+127 s continuous; no restart).
- Visual comparison vs S47 fixed-r2: sheep-stage triggers identical (`dma_sheep` frame 580
  offset 330 tick 334; `dma_sheep_closeup` frame 727 offset 480 tick 481); `dma_sheep`
  byte-identical (no sheep in frame); `dma_sheep_closeup` changed `8F21525F...` 55,551 B ->
  `F4F5F1C7...` 58,164 B with compact intact wool silhouettes replacing stretched dark
  triangular sheets (yellow components 4 -> 8; main 12,236 -> 16,912 px); static news/
  trademark/title/PRESS START intact. V02/V03 remain observed/open; named-human N08 NOT
  VERIFIED. Evidence `out/native/evidence/session48/hardware/README.md`.

## Open items / next action

V01 and V04 resolved/hardware-validated; V02/V03 open (R74); R73/R71/N08 named-human
acceptance open; R65 output aspect policy open; audio disabled (R70); R48 residual
`./default.sav` unchanged; Session 48 residual lows R75. Next single action in
`docs/PROGRESS.md`: S47-V03 synthetic TMEM id35 load/tile host regression in the pinned
libultraship-nx fork preserving the 32x32 starfield path, then smallest fix/rebuild/bounded
intro validation. Keep intro-only scope, fresh isolated `m04-*` saves, no START/gameplay/
save selection, no audio, no forced white clear, no console restart without fresh explicit
owner instruction (D-79).
