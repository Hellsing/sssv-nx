# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting hardware runs, isolated
`--save-id` saves, autonomous observer; `docs/HIL.md` §5.1/§5.3/§5.4; **D-79 console restart
prohibited without fresh explicit owner instruction**).

Session 45 (2026-12-17 UTC): started at clean HEAD `6603ff3dfae5a613abc8b2fadd23b84b0fbc7fd2`.
Built, audited and ran one bounded non-restarting diagnostic hardware run that localizes the
deterministic main-thread stall to `G_SETIMG` processing of a translated Sprite2D-expanded
command and shows world-cell queue/visibility/emission are healthy. The stall and missing world
terrain remain **UNRESOLVED**; no speculative fix was applied.

### Session 45 commits (main)

- `d617a95` `feat(render): add bounded last-stage and world-cell diagnostics` — libultraship-nx
  pin `9e3f42d4`, snapshot stages/metrics/last-return, bounded detail window `job.sequence`
  8200..8400, per-stage metric publishing (skipped on per-command hook), 0xFC removed from
  texture-command counter, `kLineMax=8192`, diagnostic-only `TranslatedList` counter fields,
  world-cell build/queue/emission and gameplay guest checkpoints, snapshot budget 4096 records /
  3 MiB and HIL capture budget 3,300,000 B, tests.
- HIL frozen-frame fingerprint follow-up: `tools/hil/recovery.py` recognizes Session 45 frozen
  frame `(28063, 1C07DF9D6D04CD935D73C7464E188BA1A91700DAB9DC9B925F3EA58A889A32CB)` with
  `test_recovery.py` RED->GREEN coverage.
- Docs commit (this handoff + PROGRESS/milestone/risks/deps/HIL updates).

### Pins and library fork

- Game source `mkst/sssv` unchanged: `1ed404c386dba09450502b96b631643e343b09e3`.
- libultraship-nx library fork `Hellsing/libultraship-nx` `switch`: `5be0f54f` ->
  **`9e3f42d407e8b87376260bbbe08443dd7e9a7807`** (`e055a68b` test RED -> `9e3f42d4` feat GREEN:
  generic bounded renderer counters, dropped-trace accounting, late-stage hooks). Normal
  fast-forward push to `origin/switch`; fresh clone verified clean at `9e3f42d4`: render
  diagnostics 36/0 + OFF variant PASS, render semantics 479/0 + legacy control 7/0, texture
  import 246/0 + legacy 3/0, tools 24 OK (2 optional skips), standalone Switch library build
  rc=0. `switch/native/pins.cmake` and `docs/deps.lock.md` §10.1/§10.3a updated.

### What changed

- **SDK-level generic diagnostics:** `render_diagnostics.h/.cpp` add `RenderDiagCounter`
  (interpreter commands/tris submitted/culled/clip/flushes/imports/shader programs; deko3d
  draws/skipped/tris/texture uploads/flush waits/deferred frees/queue errors/shader waits/
  compiles/failures), `RenderDiagAddCounter/GetCounter`, `RenderDiagGetTraceDropped`,
  `RenderDiagSetDetailEnabled/DetailEnabled`, stage codes `InterpCommand=83`,
  `InterpTextureImport=84`, `DekoTextureUpload=104`, `DekoDeferred=105`, `DekoSwapchain=106`,
  `DekoWaitIdle=107`, trace drop accounting; hooks in `interpreter.cpp` and
  `gfx_deko3d.cpp`; diagnostics-OFF inert.
- **Consumer diagnostics bridge/snapshot:** new stages mapped in `native_snapshot.h/.cpp` and
  `lus_diag_bridge.cpp`; per-slot `lr=<last-return stage>@ns`; compact metrics block
  `m=acc,tr,ex,rj,dr,xp,xw,xdl,xv,xt,xc,xtx,ic,it,icu,icl,ifl,imp,spg,sw,sc,scf,dd,ds,dt,dtx,dfw,ddf,derr,tds,tdi,tdb,wo,oc,wx,wc,wq,we,wxe,wm,wcam,wex,wez,wey`;
  `GFX_FB_SYNC=40`; guest `GUEST_WORLD=138`, `GUEST_GAMEPLAY=139`; snapshot default
  `max_records=4096`, `max_bytes=3145728`; HIL snapshot read budget 3,300,000 B; per-job
  translation counters (`source_packets`, nested lists/max depth, vtx/tri/cull/texture command
  counts).
- **Staged game diagnostics:** `overlay2_7558F0.c` world-build summary (opaque/translucent
  displayed-word offsets vs 6000/2000 caps, scroll count); `overlay2_6AB090.c` queue/visibility
  masks/eye/emitted cell counts; `overlay2_6A6500.c` terminal/end `GUEST_GAMEPLAY` checkpoint.
- **Evidence-backed hardware outcome (FAIL, localization):** run
  `nxlink-20261217-s45-render-diag-r1` of diag NRO
  `12303AF99F6957BB318B259D65E183E3673736077876F16409E955169F473977` (13,630,731 B), isolated
  save `m04-s45-render-diag-r1`, local/on-card SHA matched, observer stall
  `main-thread-stall`/`gameplay-stalled` at 231,385.32 ms (12,017.83 ms silent; last progress
  frame 8274 / gtick 4500), NXLink timeout 480,087.5 ms, frozen frame 28,063 B SHA
  `1C07DF9D6D04CD935D73C7464E188BA1A91700DAB9DC9B925F3EA58A889A32CB` (99.67% dark, 2D sprites
  only). Post-close snapshot (823,650 B, 538 records, caps not hit) shows main last entered
  `lus.interp_command/enter` at `job=8295`, `v0=0xFD88001F` (opcode 0xFD `G_SETTIMG`, translated
  F3DEX fmt=I8/siz=8b/width=32), `v1=0x0B6A4FED80` (image pointer), `ret=0` for 1,886 ms; no
  Return/nested texture-import/deko stage. Metrics: `acc=8296 tr=8296 ex=8295 rj=0 dr=0`,
  `spg=48 sw=0 sc=0`, `dd=548945 dt=3770943 dtx=738 ddf=288 derr=0`, trace drops `tdi=5544`.
  World metrics: `wo=3538/6000, wx=598/2000, wq=12, we=12, wxe=5, wm=4095, wcam=256,
  wex=2320, wez=2096, wey=2247` — all camera masks set, cells emitted within caps, so missing
  terrain is downstream of world-cell queue/emission. Blocking operation is inside
  `gfx_set_timg_handler_rdp`; its only nontrivial dereference before trivial descriptor copy is
  `gfx_check_image_signature` -> `OtrSignatureCheck` (`strncmp`) on the image pointer.
  Origin of the bad Sprite2D-expanded image pointer/descriptor is **not yet proven**.
- **Recovery (D-79, no restart):** initial `close-app --sssv-frame` failed closed on the new
  frozen-frame fingerprint; after two fresh identical captures the fingerprint was added with
  tests; `close-app --sssv-frame` `recovery-20261217-172846-oqev` succeeded (HOME->X->A,
  `state=closed screen=home inputCleared=true`), `netloader --restore`
  `recovery-20261217-173945-uc2g` succeeded (`state=netloader-ready canTransfer=true`),
  uptime 268,182 -> 270,025 s monotonic, input cleared, no restart. Named-human N08 NOT claimed.

### Candidates and audits (built, audited)

- Diagnostic `out/native/build-m04a-s45-diag`: NRO `12303AF9...3977` (13,630,731 B), ELF
  `81670FF1...E625`, map `DEE98941...30FC`, NACP `EC8C18BA...E6`; artifact PASS errors=0
  mapped=0x1183000 rela=638 relr=984/32742, link PASS bytes=16,367,583, UAM 13/0 trace markers
  present, `nm -u` empty. DEPLOYED ONCE (above).
- Production `out/native/build-m04a-s45-prod`: NRO
  `22EDD036C74FDF1F427C83DC85AC30C0C9872B1547C8A61DC61BCF927609C34C` (13,581,579 B), ELF
  `81BA11D3...AB38`, map `EB305173...E765`, NACP `DDAD6FCA...5ED88`; artifact PASS errors=0
  mapped=0x1176000 rela=638 relr=984/32736, link PASS bytes=16,321,575, UAM 13/0 trace absent,
  `nm -u` empty, production diagnostic markers absent. NOT DEPLOYED.
- Host verification: fresh clone SDK suites above; consumer `native_snapshot_test` 135/0,
  WSL adapter 86/0, `gfx_translate_test` 173/0, native Python 204 OK, HIL 243 OK, self-check
  37/37, staging 4 OK, snapshot contract 7 OK, overlay2 contract 7 OK, `test_sdk_consumer` 5 OK.
  ECC reviews: `out/native/evidence/session45/review-cpp.md` (no CRITICAL/HIGH; MEDIUM fixes
  applied) and `review-python.md` (CLEAN). Evidence:
  `out/native/evidence/session45/T3-tdd.md`, `build-logs/`, `hardware/T3-hardware-summary.md`.

### Open issues / not verified

- R72 renderer stall + missing world-cell terrain: **UNRESOLVED**. Hardware localization only;
  fix NOT implemented, NOT verified. World-cell queue/visibility/emission metrics are healthy.
- R71 autonomous evidence only; N08 named-human visual/gameplay acceptance NOT VERIFIED.
- R56, R59 CmdType89, R60, R64, R65, R66-R70 audio disabled/gates, R48 residual `./default.sav`
  remain open/carried per RISKS. Review residuals: cumulative metrics multi-owner temporary
  regression (telemetry only); SDK OFF-build unused diag locals; `GUEST_FRAME` slot
  multi-publisher pre-existing design.

### Next action (one)

> Investigate the origin of the bad `G_SETIMG` image pointer (`w1=0x0B6A4FED80`, translated
> Sprite2D-expanded I8 32x32 command from job 8295) in a bounded diagnostic-only follow-up:
> add a low-volume snapshot record carrying the `G_SPRITE2D_BASE` descriptor identity/source
> offset, dynamic-token registration/resolution result and `gfx_check_image_signature` guard
> outcome, plus world-cell draw/state counters at the same sequence window; implement the
> smallest source-grounded fix only once pointer/descriptor corruption or invalid-dereference
> provenance is proven, then validate with a fresh diagnostic run and, if fixed, a production
> hardware run. Do not restart the console (D-79), do not force `pcan`/control flags or skip
> the intro, keep audio disabled, and do not make speculative renderer changes.
