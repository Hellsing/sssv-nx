# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, autonomous observer; `docs/HIL.md` §5.1/§5.3/§5.4; **D-79 console restart
prohibited without fresh explicit owner instruction**).

Session 44 (2026-12-17 UTC): started at clean HEAD `605de3b464f01dce6235f77a65869b42e0330ca9`.
Fixed three confirmed defects at the right ownership boundaries, advanced the SDK fork pin, built
and audited fresh candidate NROs, and ran the bounded diagnostic hardware run. The H1 run
completed **FAIL / PARTIAL**: the T1/T2 SDK fixes are host-verified latent fixes but did NOT
alter the frozen frame or frame-8268 stall; hardware verification of the rendering fix remains
**NOT YET VERIFIED**.

### Session 44 commits (main)

`9c432a6` T4 observer timeout/stall RED; `776e448` source-bounded control timeout + stall
classification GREEN; `223b379` T4 review RED (timeout ordering/evidence); `d5333ae` T4 review
fixes GREEN; `b5548af6` advance SDK fork pin to `5be0f54f` with Session 44 verification;
`6111bac` T4 final-observe RED; `c7e73f90` final observe evidence-only after input cleanup; plus
this docs commit.

### Pins and SDK fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3`.
- SDK fork `Hellsing/libultraship-nx` `switch`: `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` ->
  `5be0f54ff0262243c18caa8a28a9c7942873549c` (8 commits: T1 `c11a2ab2` RED / `9e7aba65` GREEN
  combiner `SHADE_ALPHA` + slot-aware `COMBINED_ALPHA`; T2 `b0f86fb5` refactor, `0ec5f531` RED,
  `e9852f06` GREEN TMEM load-region/mip resolution, then cpp-review follow-up `b3e00a6d`
  refactor, `acaf6011` RED, `5be0f54f` GREEN). Normal fast-forward push to `origin/switch`;
  fresh clone verified clean at `5be0f54f`: render semantics 479/0 (+ legacy 7/0), texture import
  246/0 (+ legacy 3/0), diagnostics 17/0, tools 24 OK (2 optional skips). `docs/deps.lock.md`
  §10.1/§10.3a updated in `b5548af6`; `mkst/sssv` checkout clean; no ROM data committed.

### What changed

- **T1 SDK combiner (confirmed defect):** `G_CCMUX_SHADE_ALPHA` (11) no longer emits
  `Unsupported ccmux: 11`; `G_CCMUX_COMBINED_ALPHA` is slot-aware (C-slot 7, cycle-1) instead of
  aliasing `NOISE`; VBO packing and all backend formula emitters updated; SHADER_INPUT_7 guard.
- **T2 SDK TMEM/mip import (confirmed defects; B2 stride claim corrected as non-bug):** bounded
  16-entry TMEM loaded-region table, interior mip level resolution/offset, fallback payload
  preservation, resolved-source invalidation/import keys, review-hardened tri sizing/div-zero,
  dimension guards, 4b LoadTile span, non-owning resolved views. LOD fraction heuristic unchanged.
- **H1 diagnostic hardware outcome (FAIL / PARTIAL, rendering fix NOT verified):**
  run `nxlink-20261217-s44-render-diag-r1` of diag NRO `7F71941F...AD7997` (13,626,635 B),
  isolated save `m04-s44-render-diag-r1`, local/on-card SHA matched. Control NEVER released
  (`pcan=0` throughout 66 progress records, frame 4545→8268, gtick→4500). World rendering
  still missing/black: frozen frame byte-identical to Session 43 fingerprint
  `2E988765589B24CE6264AFF730BDD7A24AF1BC1B07F4D782C8BF758BEF87CA01` (pre_exit 27,974 B,
  99.67% dark, 2D sprites only); first_gameplay 28,750 B SHA `0838ADB5...4C4E6` (planet
  opening shot). Menus input confirmed: start 90,905.83 ms, bank_menu 93,592.00 ms,
  bank_confirm 95,757.28 ms, gameplay started 96,053.51 ms; no gameplay probes sent. Stall
  classified `main-thread-stall`/`gameplay-stalled` at 233,261.43 ms (12,110.94 ms silent;
  heartbeat `elapsed=210 frames=17567 game_frames=8091`); failure exit attempted 241,805.11 ms
  exit-timeout; NXLink timed out 480,285.56 ms; `inputCleared=true`. Diag log ends
  `#116 OVERLAY2_GFX_PRESENT_SEQ=4551`; no fatal/new crash. Non-restarting recovery:
  `close-app --sssv-frame` `recovery-20261217-162828-6ob4` ok (fingerprint matched, HOME);
  `netloader --restore` `recovery-20261217-162837-2izu` ok netloader-ready canTransfer=true;
  input cleared, lock free; uptime 265,206→265,814 s monotonic; no restart (D-79). Named-human
  N08 not claimed. Evidence `out/native/evidence/session44/hardware/diag-r1-summary.md` SHA
  `6C112FAD...363FF1`, copies under `hardware/diag-r1/`, raw
  `out/hil/runs/nxlink-20261217-s44-render-diag-r1/`. Interpretation: T1/T2 SDK fixes (pin
  `5be0f54f`) are independently verified/tested latent fixes but did NOT alter the frozen frame
  or frame-8268 stall; missing world terrain/rendering and frame-8268 stall remain unresolved.
- **T4 HIL observer (`tools/hil/interactive_gameplay.py`, `docs/HIL.md` §5.4):** control-release
  wait is source-bounded to 180 s (B1 strict source minimum 3441 ticks / 114.7 s); 12 s without
  `GAMEPLAY_PROGRESS` advance classifies `main-thread-stall`/`gameplay-stalled` with stall
  evidence; timeout ordering/evidence cross-checks reconciled; final observe after runner input
  cleanup is evidence-only (`allow_input=False`). No `pcan`/control flag, intro or script forcing.
- **B1/B2 findings:** Session 43 frozen frame (99.6% black, 2D sprites only) is missing
  world-cell terrain; main thread stalls at frame 8268 inside `gfx_pump`/`RenderJob`, stopping
  script and drawing; `pcan=0` was the legitimate pre-unlock intro state (observer 60 s timeout
  fired early). Audio does not participate in the intro path.
- **B3 audio (research only; audio remains disabled):** contract 32000 Hz S16 stereo, 2.0I
  16-opcode `aspMain` Acmd dialect (not SDK Zelda n_audio ABI); all 20 fatal + 35 runtime AL
  stubs live if enabled; AI/scheduler gap; reusable MIT SDK `AudioPlayer` can run 32000 Hz;
  reject GPL/SGI/ROM-derived/`mixer.c` uplift; clean-room CPU AL runtime + Acmd executor proposed.
  Owner/licensing/provenance gates **D-A..D-E open**; no PCM/audible claims.

### Candidates and audits (built, audited; s43 baseline unchanged)

- Production: `out/native/build-m04a-render-prod-s44` NRO
  `54515042B02F5A3109F6BED5AB2C1DC1F828033479BF7B95DFEC14C0F1D783DC` (13,581,579 B), ELF
  `55E3AFC13D2354A6D5D4148A91F0A9DF853D300FC769E465F688036A03A6FEC4` (34,593,112 B), map
  `D8B3083FFD4F398CAB675A60571906C3E66861A2E689C2CA5104B439E8FB1A98` (16,512,288 B), NACP
  `DDAD6FCA...5ED88` (16,384 B).
- Diagnostic: `out/native/build-m04a-render-diag-s44` NRO
  `7F71941F98629AFEAB141594CD81BB8B7906D52CABB2622E8A0D9CCACBAD7997` (13,626,635 B), ELF
  `0DCD3565B59F80D22189F5EFBA800409CEEBCF837BFCF44C554A99C27BE560AA` (34,826,504 B), map
  `E0FD7D81F6D7D762D438733C1BB159D367FAB6A96AE9BAB337450B9F5873C4F8` (16,554,944 B), NACP
  `EC8C18BAE9D0D7B6BC277EC664C9A25946B794A8EAAD447DE5348C504E8A6BE6` (16,384 B).
- All audits PASS: link audit (prod bytes=16,321,857; diag bytes=16,364,052), UAM isolation
  13/0 (prod trace off, diag trace on), full-native artifact audit errors=0, `nm -u` empty,
  production diagnostic marker strings absent. Session 43 baseline
  `out/native/build-m04a-gameplay-prod-s43-r2` NRO
  `B96900A4AF2101419097F6945242DEC135BDCC0EF05A84F12B9220F121515691` rehashed unchanged.
  Evidence: `out/native/evidence/session44/T6-build.md`, `artifact-hashes.txt`, `build-logs/`.

### Verification (session 44, host/offline)

- Native Python **204 OK**; HIL **242 OK**; `switch_hil.py self-check` **37/37**; hygiene PASS
  references=0 broken_links=0; SDK suites 479/0, 246/0 (+ legacy 3/0), 17/0, tools 24 OK;
  consumer tests 16 OK.
- Independent reviews: architect (`architecture-review.md`), planner
  (`implementation-plan.md`), cpp-reviewer (`review-T1-T2-cpp.md` changes requested ->
  `review-T1-T2-cpp-r2.md` APPROVE), python-reviewer (`review-T4-python.md` -> r2 APPROVE);
  worker ledger `out/native/evidence/session44/task-ledger.md`.

### Hardware (D-79, no restart)

- **H0/P1 preflight PASS:** `out/native/evidence/session44/hardware-preflight.json` /
  `hardware/diag-r1/pre-ready.json` (`recovery-20261217-140404-me4f`,
  `recovery-20261217-162010-vd0z`): ok=true, canTransfer=true, netloader-ready/sphaira-visible,
  uptime 257,092 s -> 265,244 s continuous, restartAuthorized=false.
- **H1 diagnostic run (FAIL / PARTIAL, NOT verified):** run `nxlink-20261217-s44-render-diag-r1`,
  diag NRO `7F71941F98629AFEAB141594CD81BB8B7906D52CABB2622E8A0D9CCACBAD7997` (13,626,635 B),
  isolated save `m04-s44-render-diag-r1`, local/on-card SHA matched. `pcan=0` throughout 66
  progress records, frame 4545→8268, gtick→4500 (control never released); frozen frame
  byte-identical to Session 43 fingerprint
  `2E988765589B24CE6264AFF730BDD7A24AF1BC1B07F4D782C8BF758BEF87CA01` (pre_exit 27,974 B,
  99.67% dark, 2D sprites only); first_gameplay 28,750 B `0838ADB5...4C4E6` (planet opening
  shot). Menus confirmed (start 90,905.83 ms, bank_menu 93,592.00 ms, bank_confirm
  95,757.28 ms, gameplay started 96,053.51 ms); no gameplay probes sent. Stall classified
  `main-thread-stall`/`gameplay-stalled` 233,261.43 ms (12,110.94 ms silent; heartbeat
  `elapsed=210 frames=17567 game_frames=8091`); failure exit attempted 241,805.11 ms
  exit-timeout; NXLink timed out 480,285.56 ms; inputCleared=true. Diag log ends `#116
  OVERLAY2_GFX_PRESENT_SEQ=4551`; no fatal/new crash. Recovery: `recovery-20261217-162828-6ob4`
  close-app --sssv-frame ok (HOME), `recovery-20261217-162837-2izu` netloader --restore ok
  netloader-ready canTransfer=true; input cleared, lock free; uptime 265,206→265,814 s
  monotonic; no restart (D-79). Evidence `out/native/evidence/session44/hardware/diag-r1-summary.md`
  SHA `6C112FAD...363FF1`, copies `hardware/diag-r1/`, raw run under `out/hil/runs/`.
- **Interpretation:** T1/T2 SDK fixes (pin `5be0f54f`) are independently verified/tested latent
  fixes but did NOT alter the frozen frame or frame-8268 stall; missing world terrain/rendering
  and frame-8268 stall remain unresolved. Audio remains disabled (no claims).

### Residual risks / not verified

- R72 renderer stall/terrain: H1 diagnostic hardware run FAIL/PARTIAL; T1/T2 latent fixes did not
  alter the frozen frame or frame-8268 stall; target pixel/control result NOT YET VERIFIED. T3
  last-stage RenderJob/deko3d + world-cell queue/visibility/texture-import diagnostics and T5
  bitfield staging fix (`Animal.unk4C`, `struct035.behaviourFlags`) not implemented.
- N08 named-human visual/gameplay acceptance remains **NOT VERIFIED** (R71; autonomous evidence
  is agent-verified only). Observer normal-mode close/restore remains manual/non-restarting.
- Audio disabled/blocked (R70); owner decisions D-A..D-E open. R65 aspect policy, R56, R59
  CmdType89 (CmdType77 fixed), R60, R64, R66-R69, R48 residual `./default.sav` remain open.

### Next action (one)

> Analyse the deterministic frame-8268 stall and black world-cell rendering using the B1/B2
> evidence (`out/native/evidence/session44/B1-progression.md`, `B2-rendering.md`) and the H1 raw
> logs (`out/hil/runs/nxlink-20261217-s44-render-diag-r1/`; diag log ending
> `OVERLAY2_GFX_PRESENT_SEQ=4551`); implement bounded T3 last-stage RenderJob/deko3d + world-cell
> queue/visibility/texture-import diagnostics in a diagnostic-only candidate to localize the exact
> blocking call/state before changing renderer behavior. Do not rerun the same candidate without
> new diagnostics, do not force `pcan`/control flags, use timeout-only changes, or skip the intro,
> and never restart the console (D-79). Audio remains disabled (no claims).

