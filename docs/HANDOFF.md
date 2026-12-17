# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, autonomous gameplay observer with in-level Mission Brief handling;
`docs/HIL.md` §5.1/§5.3/§5.4/§11.20; **D-79 console restart prohibited without fresh explicit
owner instruction**).

Session 46 (2026-12-17 UTC): started at clean HEAD `156af533a6b348880305d5f146e9618ab92e9737`.
Proved the Session 45 billboard image-pointer fault, fixed the consumer staging transform, added
bounded diagnostic provenance, validated on diagnostic and production hardware without restarting,
and corrected the gameplay observer's handling of the legitimate in-level Mission Brief screen.
**R72 renderer stall + missing world terrain is RESOLVED / HARDWARE-VALIDATED.** The
owner-reported sheep visual regression remains **UNRESOLVED / independent**; N08 named-human
visual/gameplay acceptance remains **NOT VERIFIED**. Audio remains disabled.

## Session 46 commits (main)

- `e36d4f6` `test: reproduce KSEG0 offset on dynamic billboard texture pointer` (RED)
- `d01465f` `fix: drop KSEG0 bias from dynamic billboard texture host pointer` (staging transform)
- `b84b08f` `feat(diag): record bounded G_SETIMG provenance for late jobs`
- `72fa1e6` `test: harden Session 46 billboard pointer regressions` (review hardening)
- `88e094f` `test: reproduce in-level mission brief observer misclassification` (RED)
- `99eab3e` `fix(hil): dismiss in-level mission brief screen during gameplay` (GREEN)
- `172a25a` `test: cover in-level mission brief dismissal during capture` (RED)
- `09e6700` `fix(hil): accept benign in-level mission brief dismissal during capture` (GREEN)
- Docs commit (this handoff + PROGRESS/RISKS/M04A/HIL/tests README).

## Pins and library fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3`.
- libultraship-nx library fork `Hellsing/libultraship-nx` unchanged:
  **`9e3f42d407e8b87376260bbbe08443dd7e9a7807`** (`switch`). No SDK pin change; token registry
  behavior was correct. `switch/native/pins.cmake` and `docs/deps.lock.md` unchanged.

## Root cause and fix

- Session 45 job 8295 `G_SETIMG` `w0=0xFD88001F` (I8/8b/width 32), `w1=0x0B6A4FED80`:
  `0x0B6A4FED80 = runtime module base 0x0AE9B65000 + ELF offset 0x998D80
  (img_D_0103ECB0_78580_i8__png, size 0x2000) + 0x80000000 + 0x1000`, where `0x1000 =
  (((48 + (8 >> 1)) << 10) - 0xC000)` (category 48, `D_803D2E00=8`).
- Pinned `src.us/overlay2_6AE5A0.c:258` (`render_dynamic_texture_billboards`) hard-coded
  `+ 0x80000000` on the LP64 host image pointer instead of the staged `OS_PHYSICAL_TO_K0`
  identity used by neighbors lines 237/248. It is a normal F3DEX `G_SETIMG` in a runtime-built
  3D nested list, **not Sprite2D-expanded** (corrects Session 45 wording). The 36-bit pointer
  passed Fast3D's numerical filters and faulted in `ResourceManager::OtrSignatureCheck`
  `strncmp("__OTR__",7)`; no `[crash]` log because SSSV skips `Switch::Init` (`sNetLog`
  NotStarted).
- Fix: `switch/native/tools/stage_game_sources.py` `transform_overlay2_6ae5a0_kseg_pointers`
  rewrites line 258 to `OS_PHYSICAL_TO_K0(img_D_0103ECB0_78580_i8__png + (...) - 0xC000)`,
  fails closed on drift, stages the file in the manifest, and `switch/native/CMakeLists.txt`
  requires the staged `overlay2_6AE5A0.c`. Diagnostic-only `SSSV_NATIVE_TEX_ORIGIN` logs the
  first 4 `G_SETIMG` origins per translated list for job sequences 8200..8400
  (`gfx_translate.h/.cpp`, `gfx_submit.cpp`); production has none of those strings.
- Independent reviews (`out/native/evidence/session46/reviews.md`): Python REQUEST CHANGES
  findings addressed in `72fa1e6`; C++ APPROVE with one MEDIUM fixture dangling pointer fixed in
  `72fa1e6`; no open blockers.

## Observer fix (host tooling only)

- Hardware runs exposed the legitimate in-level Mission Brief screen: `gLevelProgress`
  `LEVEL_PROGRESS_FLAG_64` -> `overlay2_6A6500.c` `trigger_mission_brief_screen()` ->
  `overlay2_7A0DA0.c` sets `mscreen=40`, `menu0=1`, `mflow=0` and returns to gameplay on START/A
  (`unk0=0; unk27=1` reload). `GAMEPLAY_PROGRESS` stops while `menu0=1`.
- `observe_gameplay.is_inlevel_mission_brief` + `interactive_gameplay.py`: records
  `inlevelMissionBrief`, excludes the screen from `unexpectedMenu`, captures `pre_inlevel_brief`,
  sends one guarded `inlevel_brief` A tap (`MENU_TAP_MS`), confirms on the returning
  gameplay-ready detail, and verifies trigger/postcondition in finalize; a benign
  brief-to-gameplay transition during the pre-capture is recorded as `already-dismissed` (no
  input, no `inputFailure`). All other capture failures still fail closed.
- Commits `88e094f`, `99eab3e`, `172a25a`, `09e6700`; HIL suite **246 tests OK**.

## Candidates and audits

- Diagnostic `out/native/build-m04a-s46-diag` (`sssv-nx-20261217-s46-diag`, DIAGNOSTIC=ON):
  NRO `83F0A102A3825764CED90CE10D3197A56F1DE6779F03E91289BEEDA643EF8B45` (13,630,731 B),
  ELF `0C17AAAB58137B7035F15197F97CE4A65A2575E401F23B08CA8D2FB183D5969B`,
  map `B9A1065E3015102DE18D5CD2F4ED9705E956C0488B66A1AAD5F94C41A117CB11`,
  NACP `EC8C18BA...6BE6`; artifact PASS errors=0 mapped=0x1183000 rela=638 relr=984/32742,
  link PASS bytes=16,367,489, UAM 13/0 trace present, `nm -u` empty,
  `SSSV_NATIVE_TEX_ORIGIN` present.
- Production `out/native/build-m04a-s46-prod` (`sssv-nx-20261217-s46-prod`, DIAGNOSTIC=OFF):
  NRO `5D8A3F98C298B90C5FB2CDC36C9FBAAF31E5060B00A6EFCD4C6C066659BC9D66` (13,581,579 B),
  ELF `7CFF5A08C246FC3BD2E6D308C5E7C96B7C52B8A909BEEA021A0E02A203E27189`,
  map `EB6B65ED45FDF3B695E7D85C49D1F939372A7C2C89BA1EF43D47385CB47BE8D4`,
  NACP `DDAD6FCA...5ED88`; artifact PASS errors=0 mapped=0x1176000 rela=638 relr=984/32736,
  link PASS bytes=16,321,575, UAM 13/0 trace absent, `nm -u` empty, production diagnostic
  marker strings absent. Corrected staged `overlay2_6AE5A0.c` SHA
  `CB3F8C3C1D96F049C6DDCAE6698BAD11438ED890CEE7DC2270AF5E7BBB9F2105` identical in both
  stages; zero `0x80000000` in the fixed line.
- Host verification: staging 5 OK; billboard positive `PASS checks=21 failures=0`, legacy
  control `FAIL checks=22 failures=5` (delta `0x80000000`); LookAt positive 45/0 (legacy
  45/15); native Python **205 tests OK**; HIL **246 tests OK**; self-check **37/37**; hygiene
  PASS; MSVC suites PASS (`gfx_translate` 173/0, `sprite2d_path` 246/0, `native_snapshot`
  135/0, etc.; `rom_identity_test` 11/0 with verified ROM). Evidence:
  `out/native/evidence/session46/TDD.md`, `research-consolidated.md`, `reviews.md`.

## Hardware results (D-79, no restart)

- `diag-r1` (`nxlink-20261217-s46-render-diag-r1`, diag NRO `83F0A102...8B45`, isolated save
  `m04-s46-render-diag-r1`): app PASS, NXLink exit 0, 466,107.47 ms, on-card SHA matched,
  15,860 presented frames, 0 dropped/rejected/failed, `fb_cpu=coherent`; level 1 reached,
  `pcan=1` at frame 8749; all actions confirmed (start/bank_menu/bank_confirm/stick_probe/
  action_a/soak_move_1/soak_action_1/soak_move_2/exit), clean user exit; job-8295 stall did
  not recur; bounded provenance 804 `SSSV_NATIVE_TEX_ORIGIN` records for jobs 8200..8400.
  Old observer exited 1 with false stall/missing evidence after the 1024-line progress cap
  (stall after 368 s gameplay) and treating the Mission Brief as `unexpectedMenu`.
- `prod-r1` (`nxlink-20261217-s46-prod-r1`, prod NRO `5D8A3F98...9D66`, isolated save
  `m04-s46-prod-r1`): app PASS, 24,351 presented frames, 497,928.13 ms, clean user exit,
  level 1 control + world rendered; old observer false-stalled on Mission Brief.
- `prod-r2` (`nxlink-20261217-s46-prod-r2`, same NRO, isolated save `m04-s46-prod-r2`): app
  PASS, 9,084 frames, 245,216.46 ms, clean exit; Mission Brief returned to gameplay during
  guarded pre-capture (`state-changed-during-capture`), initially treated as failure; fixed in
  `172a25a`/`09e6700`.
- **`prod-r3`** (`nxlink-20261217-s46-prod-r3`, same NRO, isolated save `m04-s46-prod-r3`):
  **PASS with `observerComplete=true`, `missingEvidence=[]`**, 397,287.06 ms, on-card SHA
  matched, 13,672 accepted / 13,671 presented, 0 dropped/rejected/failed, `fb_cpu=coherent`,
  `SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=35331 game_frames=13671 dma=0 rom=0`,
  183 progress records, baseline inputFree 71 samples. All actions confirmed:
  `inlevel_brief` guarded A tap 238,495 ms (frame 8809 -> post frame 8961), `action_a`
  240,600 ms, soak_move_1 283,734 ms, soak_action_1 325,607 ms, soak_move_2 368,537 ms,
  exit 397,197 ms. 11/11 captures localVerified/stateVerified true; `pre_inlevel_brief`
  112,064 B `C53C7B90...15BEF3` shows the actual Mission Brief screen ("Space Station Silicon
  Valley / Mission Brief / Smashing Start ... Get some energy / Get me a sheep");
  `pre_action_a` 115,794 B, `pre_soak_move_1` 116,297 B, `pre_soak_action_1` 102,573 B,
  `pre_soak_move_2` 76,571 B, `pre_exit` 120,654 B show rendered terrain/player/HUD. Clean
  user exit; save isolated writes=7 write_fail=0 io_failed=0. `native-diag.log` 3,869 B SHA
  `2FC9BB9C...3069F`; stdout 391,897 B SHA `7E307C14...6D277`. Retrieved
  `native-snapshot.log` is the stale diagnostic snapshot and not prod evidence.
- Recovery non-restarting: after each run `status`/`clear`/`netloader --restore`; final restore
  `recovery-20261217-194021-vl50` (`ok=true`, `state=netloader-ready`, `canTransfer=true`,
  `inputCleared=true`, `screen=home`, `restartAuthorized=false`); uptime 274,718 -> 277,254 s
  monotonic; no restart. Summaries:
  `out/native/evidence/session46/hardware/{diag-r1,prod-r1,prod-r2,prod-r3}-summary.md`.

## World terrain, sheep regression, controllability, N08

- **World terrain:** rendered in diag and production captures (cliff/ledge, green hills,
  waterfall, speaker terminal, flower, HUD); no Session 45 frozen 2D-only frame.
- **First-level controllability:** confirmed (`pcan=1`; stick/A inputs confirmed by
  source-backed predicates; soak movement/jump actions confirmed).
- **Sheep visual regression:** host analysis found no defect in sheep ROM/extracted data,
  BE vertex copy, triangle decode, combiner, normals/winding or nested lists; captures show Evo
  and terrain but no sheep. Status **UNRESOLVED / independent**, pending owner/named-human
  exact scene capture and legacy-oracle comparison; do not patch speculatively.
- **N08 named-human acceptance:** **NOT VERIFIED** (autonomous evidence only).
- **Audio:** disabled; no claims (R70).

## Open risks / not verified

- R72: **RESOLVED / HARDWARE-VALIDATED 2026-12-17** (Session 46).
- R73 open: sheep visual regression unresolved/independent; `scene_observe.c` 1024-line
  `GAMEPLAY_PROGRESS` cap can false-stall very long soaks (diag-r1 after 368 s gameplay;
  normal 300 s prod-r3 used 183 lines); latent un-fixed pointer-width sites
  (`sssv/animals/scorpion.c:203,205,208` `(u32)&`, `core/thread9.c:86,91` `(s32)&`), SDK
  `SegAddr` missing segment bounds, `gfx_check_image_signature` raw `"__OTR__"` prefix
  false-positive risk, stale upstream FIXME comment preserved above fixed line.
- R71 autonomous evidence only; N08 named-human acceptance NOT VERIFIED.
- R56, R59 CmdType89, R60, R64, R65, R66-R70 audio disabled/gates, R48 residual `./default.sav`
  carried per RISKS. Owner gates D-A..D-E open.

## Next action (one)

> Perform named-human N08 visual acceptance of the Session 46 captures and resolve the
> owner-reported sheep visual regression: review `out/native/evidence/session46/hardware/prod-r3/`
> (Mission Brief, `pre_action_a`, `pre_soak_*`, `pre_exit`) and the diag captures against the
> legacy oracle, identify and capture the exact sheep scene/state if the defect persists, and
> record the N08 decision. Do not modify renderer, geometry, or sheep data speculatively until
> the exact scene/state is captured; keep audio disabled, keep isolated saves, and never restart
> the console without a fresh explicit owner instruction (D-79).

## Persistence

- Authoritative state: `docs/PROGRESS.md`.
- Evidence: `out/native/evidence/session46/` (`research-consolidated.md`, `TDD.md`, `reviews.md`,
  `observer-brief/`, `hardware/`), raw HIL runs under `out/hil/runs/nxlink-20261217-s46-*`.
- Builds: `out/native/build-m04a-s46-diag/`, `out/native/build-m04a-s46-prod/`; staged sources
  `out/native/staged/sssv-s46-{diag,prod}/src.us/overlay2_6AE5A0.c`.
- Milestone detail: `docs/milestones/M04A-native-source-route.md` Session 46 paragraph;
  HIL §11.20; risks R72/R73; tests README Session 46.
