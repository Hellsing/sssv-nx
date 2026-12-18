# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, production observer, intro-only profile `docs/HIL.md` §11.21, Session 48 sheep
validation §11.22, Session 49 zero-mask TMEM validation §11.23; **D-79 console restart prohibited
without fresh explicit owner instruction**).

Session 49 (2026-12-18): started at clean `main` HEAD
`ba5c842ad0badebb2de72d072891764fc968054c` (`origin/main` matched), with clean SDK fork
`fabbab44c59175cb0a6aa9c754c2fdacd960dee7` and clean/untouched `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`. Resolved **S47-V03 missing RGB particles** with the
zero-mask interior I8 TMEM resolver and texture-cache geometry fix in the SDK fork, host TDD,
independent ECC reviews, fresh-clone verification, SSSV pin advance, candidate build/audits and one
bounded non-restarting intro hardware run. **S47-V03 is FIXED, host-confirmed and hardware-observed
via agent screenshots; named-human N08 visual acceptance remains NOT VERIFIED.** **S47-V01 and
S47-V04 remain fixed/hardware-validated; S47-V02 (black fog / missing white translucent cells 12..23)
remains OPEN** (R74). No console restart occurred. Audio remains disabled. No milestone closure and
no binary release.

## Session 49 changes and SDK fork commits

- SSSV `main`: starting HEAD `ba5c842ad0badebb2de72d072891764fc968054c` clean. No SSSV C++ source
  changed; `switch/native/pins.cmake` advanced to `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` and
  docs updated this session.
- SDK fork `Hellsing/libultraship-nx` branch `switch`, normal fast-forward `fabbab44..f7e98b77`
  to existing `origin/switch` (verified by `git ls-remote`; no new remote, no force-push, no history
  rewrite). 8 commits, oldest to newest:
  - `4699185afb2ba2f81565606165bbc000a62c6193` `test(fast3d): reproduce zero-mask interior I8 TMEM collapse`
  - `8cd24d926b57e4042b86206af9377b9914c3bb34` `fix(fast3d): resolve zero-mask interior TMEM tiles from tile coordinates`
  - `e2d045633ba281650605968b60f5823d0074f2fc` `test(fast3d): require interior tile geometry in texture cache identity`
  - `df7347561d22959209700d9bbf90cc054cbc1531` `fix(fast3d): include interior tile geometry in texture cache key`
  - `87f2bcf10842c3d21b20fcd447c78612c438c6cf` `fix(fast3d): scope zero-mask interior line check to interior views`
  - `e1f7c91f6a5cc637559eb9bfb908a27fa8d5e981` `test(fast3d): harden zero-mask TMEM and cache geometry regressions`
  - `6d5d6a79fe2181cf72b3648576e7facfcafc67a0` `fix(fast3d): harden TMEM coordinate helper and cache layout wiring`
  - `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3` `test(fast3d): address Session 49 review findings`

## Pins and library fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3` (clean, untouched).
- libultraship-nx fork final: `Hellsing/libultraship-nx` (`switch`)
  **`f7e98b7757a0c56ef95c652de2ae3648e7c59ac3`** (clean; 41 total commits through Session 49;
  MIT `LICENSE` unchanged; descends from `MintCarasique/libultraship-nx` `switch`
  `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`).
- SSSV pin advanced in `switch/native/pins.cmake` to match `f7e98b77`; `docs/deps.lock.md`
  updated (§10.1, §10.3a pin/series/prose + Session 49 note). Historical notes preserved.

## S47-V03 root cause and fix

- Pinned id35 sequence (research only) loads 2048 16-bit texels = 4096 bytes at TMEM word 0 from
  `img+0x400`. The I8 render tile sits at TMEM word `0x100` (byte offset `0x800`), line=4 words
  (32 B), explicit coordinates 32x128, `masks=0`/`maskt=0`. `n64_tmem_level_layout` derived
  dimensions only from `1<<mask`, so it collapsed to 1x1 and sampled only `img+0xC00`
  (row96 col0=0).
- N64 manual 13.4.7/13.4.11: `mask=0` forces clamp to the explicit tile coordinates
  `(SL,TL)-(SH,TH)`; nonzero masks keep `2^mask` wrap. The addressable interior view is the
  remaining 2048 bytes = 32x64 at stride 32, distinct from the 32x192 complete source and the
  32x128 declared tile.
- Fix in `include/fast/n64_tmem.h`: `n64_tmem_level_axis_extent` (`mask!=0` -> `1<<mask`;
  `mask==0` -> finite explicit coordinate extent, equal->1, invalid/nonfinite/out-of-range fail
  closed; existing `lround +4` convention for positive spans), defaulted coords on
  `n64_tmem_level_layout`, resolver passes tile coords, interior layout height/`level_bytes`
  clamped to remaining whole rows, zero-mask interior `line<row_bytes` fails closed, exact-base
  metadata preserved; coordinate helper finite/range guarded.
- `include/fast/texture_cache.h` + `src/fast/interpreter.cpp`: `TextureCacheKey`/`MakeTextureCacheKey`
  add trailing defaulted `layout_width`/`layout_height`/`layout_row_bytes`;
  `MakeTextureCacheKeyForLayout` passes geometry only when `interior_level` (non-interior
  exact-base/fallback/HD keys use zeros), preventing stale cross-geometry cache aliasing
  (32x64/row32 vs 16x128/row16, both 2048 B).
- No renderer/shaders/audio/framebuffer changes; no game-specific IDs/deps/ROM data.

## Host verification (Session 49)

- TDD RED against unchanged SDK `fabbab44`: `python tests/run_texture_import_host_test.py` ->
  `RESULT: FAIL checks=411 failures=52`, `NEGATIVE_CONTROL: PASS checks=3 failures=0` (e.g. layout
  width expected 32 got 1, height expected 64 got 1, row stride 32 got 1, usable bytes 2048 got 1,
  view size 2048 got 1; `out/native/evidence/session49/red-zeromask-host.txt`). Cache-key second
  cycle intended compile/contract RED (`red-cache-key-compile.txt`, `red-cache-key-contract.txt`).
- GREEN final: `RESULT: PASS checks=492 failures=0`, `NEGATIVE_CONTROL: PASS checks=3 failures=0`,
  `TEXTURE_IMPORT_HOST_TEST: PASS` (strict ASan+UBSan; all four SDK host runners now
  `-fno-sanitize-recover=undefined` + `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`;
  `-Wall -Wextra -Wpedantic` clean for host test).
- Independent synthetic fixture: 32x192 I8 source=6144 B; loaded region source
  `[0x400,0x1400)=4096 B`; interior source `0xC00..0x1400=2048 B=32x64`; I8 R=G=B=A=intensity;
  reference samples `(0,0)=0`, `(16,31)=172`, `(31,63)=57`, 2040 nonzero pixels; tri width2=32
  height2=128, tri/import 32x64. Covers explicit masks/starfield 32x32, 1x1, RGBA16 mip chain,
  partial/multi-row/insufficient/unsupported/invalid coords/inf/NaN, HD/null, overlap/newest-gen,
  geometry source-key/cache key+map separation and legacy 7-arg back-compat.
- SDK host final at `f7e98b77`: tools 25 OK (2 optional skips); render diagnostics 36/0 + 1/0 +
  OFF PASS; render semantics 479/0 + legacy 7/0; texture cache 76/0; texture import 492/0 + legacy
  3/0; standalone Switch library build rc=0; minimal consumer link rc=0, ELF SHA-256
  `A8753B40F9335A6FCB570B222AA98F0F3903FA803AD3B79477311C1750F9A318`.
- Fresh clone `https://github.com/Hellsing/libultraship-nx.git` branch `switch` at
  `out/native/evidence/session49/fresh-clone/sdk-fork` verified HEAD `f7e98b77` clean, ancestor
  `90af8e5` true, `LICENSE` SHA-256
  `3CA080653574082E8C543E5F2D1943DECB6A7ADA7C5D2ACF7D6C8FD86C05C64B`; fresh-clone host suites all
  PASS (import 492/0, cache 76/0, diagnostics 36/0+1/0+OFF, semantics 479/0+7/0, tools 25 OK/skips 2).
- SSSV-NX: `switch/native/pins.cmake` advanced; `test_sdk_consumer.py` 5 OK; native Python **214
  OK**; HIL **261 OK**; self-check **37/37**; hygiene PASS; intro news-cache producer positive
  `RESULT: PASS checks=16 failures=0`, legacy control `RESULT: FAIL checks=16 failures=6`
  (`LEGACY_PRODUCER_CONTROL detected`). No SSSV C++ source changed; MSVC all-suite refresh **NOT
  PERFORMED** (pin/SDK header-only change verified by devkitA64 full candidate build +
  Python/consumer tests).
- Independent ECC reviews (`out/native/evidence/session49/reviews.md`): research agents
  explore/docs-lookup/general/architect/planner; tdd-guide; cpp-reviewer initial APPROVE WITH
  WARNINGS, delta APPROVE; code-reviewer APPROVE WITH WARNINGS, delta APPROVE; security-reviewer
  PASS WITH NOTES, delta PASS; python-reviewer WARNING, delta APPROVE; tdd-guide PASS WITH NOTES,
  delta PASS WITH NOTES; findings fixed in `6d5d6a79`/`f7e98b77`; residuals in R76.

## Hardware results (D-79, no restart)

- Candidate `out/native/build-m04a-s49-tmem` (build ID `sssv-nx-20261218-s49-tmem`, fresh stage
  `out/native/staged/sssv-s49-tmem`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, pinned
  `mkst/sssv` `1ed404c`, SDK `f7e98b77`):
  NRO `DC581709333FE9FFEF1CA5BAA237A4A0798D1EA03617F9BBD5DD40D75E5860FA` (13,585,675 B),
  ELF `E97B85B2792ED45585741451D20E7A7A9A614367106B9E86422EF5AAA83C7C87` (34,625,216 B),
  map `E7CE90A39C699C229F9226518358ED3913EE4B3E1E197F203AFD4615C0B9A155` (16,516,417 B),
  NACP `DDAD6FCA...5ED88`; artifact PASS errors=0 `nro_bytes=13585675` mapped=0x1178000 rela=638
  relr=984/32737; link PASS bytes=16,325,945; UAM 13/0 trace absent; `nm -u` empty.
- Preflight `recovery-20261218-055355-bogd`: `ok=true state=netloader-ready canTransfer=true
  authEnforced=true`, battery 100% charging, uptime 314,068 s, firmware 22.5.0 Atmosphere 1.12.2,
  `restartAuthorized=false`.
- `nxlink-20261218-s49-intro-tmem-r1` (save `m04-s49-tmem-r1`,
  `--seconds=110 --stall-seconds=30 --save-id=m04-s49-tmem-r1
  --run-id=nxlink-20261218-s49-intro-tmem-r1`, canonical path, empty input plan): **PASS
  observerComplete=true 20/20**, missingStages=[], finalLogIdentityValid=true, all introChecks
  true, final title frame 4149 seq 4148 `tcnt=0 pwin=1 pdrawn=1 level=0 state=3 overlay_state=1`,
  anomalies `[]`, local/on-card SHA matched, nxlink exit 0, elapsed 116,901.19 ms, `deployment_method
  = nxlink`, `RESULT: PASS`, `APP_EXIT=clean`, inputPlan[]/inputsApplied[]/inputCleared=true,
  isolated save report `mode=isolated id=m04-s49-tmem-r1
  path=/switch/sssv-game/saves/m04-s49-tmem-r1/default.sav` reads 4/read_fail 4, writes
  6/write_fail 0, final GFX accepted/translated/executed/presented=5777, dropped 0 rejected 0
  failed 0.
- Non-restarting restore `recovery-20261218-055602-ywp8`: `ok=true state=netloader-ready
  canTransfer=true screen=home inputCleared=true restartAuthorized=false`, uptime 314,195 s (+127 s
  continuous; console restarted **NO**).
- Visual comparison vs Session 48: trigger phases identical (`dma_dog_particles` frame 436
  particles 0; `dma_sheep` frame 580 particles 4; `dma_sheep_closeup` frame 727 seq 726 tick 481
  particles 52 animals 11 objects 8); trademark, `dma_intro_start`, `dma_dog_particles`,
  `dma_sheep`, news thumbnail/full space_station and news_full professor/president static
  byte-identical; `dma_sheep_closeup` changed `F4F5F1C789BD...` 58,164 B -> `F98DEA55B76A...`
  66,295 B. Previously pure-black particle regions now show bright dotted circular I8 billboard
  sprites: `(587,672)-(638,687)` 537 px old avg `(0,0,0)` -> `(82.3,81.4,76.7)`;
  `(910,605)-(958,633)` 1182 px 0 -> `(64.1,64.3,60.2)`; `(614,608)-(667,639)` 1201 px 0 ->
  `(84.9,83.4,78.9)`; `(412,581)-(458,603)` 735 px 0 -> `(69.9,69.4,65.5)`.
- Agent-observed screenshots only; named-human N08 visual acceptance remains **NOT VERIFIED**.
  S47-V02 black fog/missing white translucent cells 12..23 unchanged/open, no white clear forced.
  Evidence `out/native/evidence/session49/hardware/README.md`,
  `hardware-stage-comparison.txt`, `hardware/r1/`, comparison images and raw run
  `out/hil/runs/nxlink-20261218-s49-intro-tmem-r1/`.

## Open items / next action

V01 and V04 remain resolved/hardware-validated; V03 is fixed host-confirmed and hardware-observed
via agent screenshots (N08 named-human NOT VERIFIED); V02 remains open (R74). R73/R71/N08
named-human acceptance remain open; R65 output aspect policy open; audio disabled (R70); R48
residual `./default.sav` unchanged; Session 48 residuals R75; Session 49 residuals R76 (pre-existing
runner `--root` mkdir order accepted, `ResolveTextureSource` pointer wiring covered by header
plan+contract not ASan, exact-base mask-0 coordinate metadata redundant-reimport possibility on
animated coords, non-interior cache keys intentionally zero geometry / stale exact-base
line/coord cache limitation out-of-scope, test file ~1550 lines, legacy negative control is local
simulation, TDD order process exception `87f2bcf1`/`6d5d6a79` production before tests with tests
independently verified failing against prior commit for `87f2bcf1` and history not rewritten,
named-human N08 NOT VERIFIED).

Next single action in `docs/PROGRESS.md`: Localize S47-V02 missing white translucent cells 12..23
with read-only intro camera/visibility/translucent-pass fields before any renderer/combiner state
change; do not force a white clear. (N08 named-human acceptance stays open separately; do not mark
complete.) Keep intro-only scope, fresh isolated `m04-*` saves, no START/gameplay/save selection,
no audio, no forced white clear, no console restart without fresh explicit owner instruction
(D-79).
