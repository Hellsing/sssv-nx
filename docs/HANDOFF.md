# HANDOFF — session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 41 (2026-12-17 UTC): restored source-backed CPU framebuffer coherency, corrected the
R65 aspect diagnosis, implemented read-only START guard/pad scene observation and a separate
interactive START HIL mode, and validated a real title->BANK SELECT transition on hardware with
one bounded non-restarting run after independent review hardening. Starting HEAD was
`32a684beefe8534966ea6dd99f5f267fa6399fad`; pins unchanged (`mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`ebc73bafaa2d0db882be5a9da3d30d8d76f079ec`, upstream base `90af8e5...`). No SDK change.
Frozen baseline `out/native/build-m04a-sdkfinal-s42` NRO
`0F798824D2C53E32B6DD0684F9FB3763D479BE50318738F8689E64E9FFD34C0B` (13,544,715 B) remains
untouched and re-verified.

### Session 41 commits

- `66d0e85ac42801526515ef8b3071fa9f46452234` **RED** `test: add framebuffer readback and sync
  contract regression` (headers + host contract; missing production `.c/.cpp` exit 2).
- `5b0a4b5` **GREEN** `fix: restore coherent CPU framebuffer and observe START transition`.
- `1a6b01f` `fix: harden framebuffer sync and interactive evidence` (independent review
  follow-up: consumer ownership/abort generation, matching int prototype, partial-readback
  rejection, mandatory bracketed post-start capture, ordered causal/fresh-log evidence,
  scene-field tests, report failure precedence).
- Following docs commit records the review-hardened r2 candidate/run and evidence.

### Framebuffer coherency (production path, on-demand only)

- `switch/native/src/framebuffer_readback.c/.h`: computes the 4:3 active content rect from the
  SDK target; validates/bounds dimensions; samples native pixel centres from the bottom-up
  host-order RGBA5551 SDK readback, flips to top-down and writes exactly 153,600 bytes of
  big-endian RGBA5551 into the game plane. Sentinel check rejects unchanged reads and
  partial/clamped reads whose first or last pixel was untouched; failures never partially write.
- `switch/native/src/framebuffer_sync.cpp/.h`: guest consumers serialize on an owner/generation
  token; renderer-owner main pump services one request between frames; abort may be called from
  any thread and lets an in-flight service finish before returning `SSSV_FB_SYNC_ABORTED`
  without a sticky run failure. `compat/sssvnx_framebuffer.h` declares the matching `int`
  consumer prototype.
- `switch/native/src/gfx_submit.cpp`: `FramebufferReadbackService` selects fb0 (or
  `mGameFbMsaaResolved`/`mGameFb` when rendering offscreen), holds the interpreter shared_ptr
  through capture, calls `GfxRenderingAPI::ReadFramebufferToCPU` on the owner thread, converts,
  and calls `TextureCacheClear()` after success. Failure marks
  `sssv_native_gfx_mark_failure`. Markers: `SSSV_NATIVE_FB_SYNC ok|fail ...`, first
  `SSSV_NATIVE_GFX fb_cpu=coherent owner=fast3d source=fb0 size=1280x720`, report
  `fb_cpu=failed|coherent|untested` (failure takes precedence) `failed=... reason=...
  fb_sync_ok=N fb_sync_fail=M`.
- `switch/native/tools/stage_game_sources.py`: insertion-only hooks before the original
  rendered-framebuffer CPU consumers: `func_80298F1C_63C5BC` (both START/timeout call sites),
  `thread6.c` `func_8012A588` fade copy (`memcpy_sssv(src,dst)` source is the first argument),
  `overlay2_6A6500.c` pause background and mission-brief copy. `overlay2_72C680.c` RNC/level
  scratch is never written asynchronously. Texture cache clear precedes the guest CPU write;
  for current consumers no renderer job sampling the rewritten storage is submitted until
  after the guest frame completes (documented in `framebuffer_readback.h`).
- `game_glue.cpp` resets/installs the sync service before game boot; `native_main.cpp` aborts the
  handshake before shutdown.

### Scene observation and interactive START mode

- Read-only scene snapshot/marker appends `ready=%u pad=%u g00c=%u g020=%u pending=%u` after the
  existing 22 fields (`ready` = state3 + both guard zeros; `pad` raw N64 button at guard time).
  Formatter buffers raised to 768 bytes; worst-case line is 481 bytes; old-format scene markers
  are intentionally rejected as malformed. Host test covers distinct nonzero fields and
  worst-case formatting.
- `tools/hil/interactive_start.py`: separate interactive mode reusing `production_run`
  validation, `device_lock`, `nxlink_runner.run_nxlink` (canonical NRO, `input_plan=None`, no
  restore), guarded screenshots and input cleanup. It triggers exactly one direct
  `client.tap(["PLUS"], 100)` only on a source-backed start-ready marker, requires an explicit
  `ok is True` response, derives ordered causal events (`ready < startBitSeen <= state10 <=
  pending=1 <= overlay2`), reparses events/FB_SYNC from the final fresh log, requires nonzero
  `SSSV_NATIVE_FB_SYNC ok` with line index between `ready` and `transitionEntered`, and requires
  a verified `post_start` capture with fresh-log bracket before and after capture and latest
  scene still the trigger overlay-2 record. Missing/failed/unverified/transition-during-capture
  capture blocks `observerComplete`. The passive input path (`production_run.py`,
  `input_plan=None`) is unchanged.

### Verification (session 41, final r2)

- TDD: host `build_framebuffer_readback_host_test.py` -> `NEGATIVE_CONTROL: PASS legacy naive
  framebuffer copy rejected`, `RESULT: PASS checks=131 failures=0` (abort-in-flight, concurrent
  consumers, partial-read rejection, oversized geometry); scene host `RESULT: PASS checks=64
  failures=0`; staging contract 8 tests; observer tests 30 + interactive tests 13.
- Python/offline: native Python **180 OK**, HIL **161 OK**, self-check 37/37, hygiene PASS
  references=0 broken_links=0.
- Host C/C++ (logs under `out/native/evidence/session41/`): README MSVC block all PASS
  (gfx_translate 173/0, sprite2d 246/0, native_snapshot 118/0, others per README); GU compat
  62/0 + 178/0 + 29/0; LookAt 45/0; matrix 295/0; pos 71/0 canary+asan; first-load 7/0 + 6/0;
  dma-reject 4/0 + 19/0; level compat 1254/0; loader 163/0 + 161/0; RNC 2045/0; overlay2 consumer
  473/0; Dan 4697/0; deleted collision guard 75/0; cmd77 21391/0; cmd61 15/0; scene 64/0;
  framebuffer 131/0.
- Fresh isolated production candidate `out/native/build-m04a-fbsync-prod-s41-r2` (ID
  `sssv-nx-20261217-s41-fbsync-prod-r2`, `DIAGNOSTIC=OFF`, `LINK_GAME=ON`,
  `OVERLAY2_LINKED=ON`, fresh stage `out/native/staged/sssv-fbsync-prod-s41-r2`): NRO
  `54011D79197A0FE67F8929521D078958C3253F2117446EBD9C71183CC8F9A45E` (13,552,907 B), ELF
  `37323E2160B2CAECB9E2F945A94E03BAA2FC3AD70E3DE3B25AC826B2196EB3AD` (34,484,040 B), map
  `8680B91A8F395642BE273BBBC5E8A8C59F8705D20155A72F2AE37342507B20D9` (16,494,312 B), NACP
  `DDAD6FCA...5ED88`; link audit PASS bytes=16304117; UAM 13/0 trace absent; artifact audit PASS
  errors=0 nro_bytes=13552907 mapped=0x116f000 rela=638 relr=984/32739; `nm -u` empty; ELF
  contains new framebuffer/scene markers and no diagnostic marker strings. Diagnostic counterpart
  `out/native/build-m04a-fbsync-s41-r2` (ID `sssv-nx-20261217-s41-fbsync-r2`): NRO
  `53A2820FF5B8684C37CA17E1EE02E0BA6FE97417209AB83B5BB640D13F7AF153`, ELF
  `18E153B6301634C1249DAE0AD0218356E5BED3748099D838AF1E348379AF460D`, map
  `679BADCF272A97F4573D0B49DBE97E13DCCA2233FDE05310C764382B55B68A0C`; link PASS
  bytes=16345573; UAM 13/0 trace present; artifact PASS errors=0 nro_bytes=13597963
  mapped=0x117b000 rela=638 relr=984/32745; `nm -u` empty.

### Hardware evidence (one bounded non-restarting run, r2 candidate)

- Preflight `python tools\hil\switch_hil.py ready --no-reboot --timeout 180`:
  `recovery-20261217-053115-smho`, `ok=true`, `alreadyReady=true`, `canTransfer=true`,
  `state=netloader-ready`, uptime 226,310 s, battery 100%, `restartAuthorized=false`.
- Bounded `python tools\hil\interactive_start.py --nro
  out/native/build-m04a-fbsync-prod-s41-r2/sssv-nx.nro --expected-sha256
  54011D79197A0FE67F8929521D078958C3253F2117446EBD9C71183CC8F9A45E --run-id
  nxlink-20261217-s41-fbsync-int-r2 --args "--seconds=120 --stall-seconds=30" --timeout 150`:
  canonical `/switch/sssv-game/sssv-nx.nro`, on-card/local SHA matched, nxlink exit 0, elapsed
  125,498.88 ms, PASS, `RESULT: PASS`, `APP_EXIT=clean`, `inputCleared=true`, no timeout/crash/
  fatal/restart. `SSSV_NATIVE_PRECHECK PASS reason=ok frames_run=8215 game_frames=6382
  dma=0 rom=0`; `SSSV_NATIVE_GFX_REPORT accepted=6382 translated=6382 executed=6382
  presented=6382 dropped=0 rejected=0 frames=6382 fb_cpu=coherent failed=0 reason=
  sprite_frames=5541 sprite_draws=658496 sprite_rects=696050 rects_max=131 arena_peak=11974
  fb_sync_ok=1 fb_sync_fail=0`; zero diagnostic marker strings in stdout.
- Interactive observer `observerComplete=true`, `missingEvidence=[]`, `inputTapCount=1`,
  `inputTapOk=true` (one direct `PLUS` tap at elapsed 36,163.86 ms, response `{"ok": true}`):
  - ready frame 1102: `state=3 overlay_state=1 ctrl=1 tcnt=0 pwin=1 pdrawn=1 ready=1 pad=0
    g00c=0 g020=0 pending=0`;
  - START bit reached raw N64 pad frame 1119: `pad=4096` (0x1000), `state=3 tcnt=17`;
  - transition frame 1120: `state=10 g00c=31`; pending frame 1151: `state=10 g00c=0 pending=1`;
  - next overlay2 frame 1152: `src=2 state=0 overlay_state=2 level=36 overlay_id=0`;
  - `SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=65913 fnv=8B326B8A` (line index
    775, between ready and transitionEntered); `fb_sync_ok=1 fb_sync_fail=0`.
  - `post_start` capture outcome `captured`, `sceneVerified=true`, fresh-log anomalies before/
    after `[]`, localVerified true: `post_start-053158-199233.jpg` 180,641 B SHA-256
    `EA1A39423C1841A9CD00A74EA177927B27049C6CD61B99C3317806C007E373E5` (1280x720), showing the
    BANK SELECT menu with "Select a bank to save your progress." and starfield; no input was
    sent after the single START tap.
- stdout 919,203 B SHA-256 `657D01EBFBA11E190AD3A1DE12D769004C7487193A0EB4D797FA61659518C3D3`;
  fresh `native-diag.log` 3,727 B `1916BA14F3CA9C576E651EBA98FFBE4E2E2B892117AF28B548E4FBECC302F6EF`;
  stderr 26 B; raw run preserved at `out/hil/runs/nxlink-20261217-s41-fbsync-int-r2/`.
- Non-restarting restore `python tools\hil\switch_hil.py netloader --restore` ->
  `recovery-20261217-053331-c5u1`: `ok=true`, `state=netloader-ready`, `screen=home`,
  `canTransfer=true`, `inputCleared=true`, `restartAuthorized=false`, uptime 226,446 s
  continuous (no restart; preflight 226,310 s).
- Save-safety: source `overlay1_6384F0.c` START branch has no `write_eeprom`; the observer sends
  exactly one START tap and no bank/menu input; recovery HOME/X/A occurred in system UI after
  clean app exit.

### Visual audit and R65 correction (Phase B/E)

- Local evidence: `out/native/evidence/session41/{baseline-audit.md,visual-audit.md,
  visual-audit-s42.json,contact-sheet-s42.jpg,assumption-register.md,
  r65-aspect-investigation.md,hardware-run-summary.md,framebuffer-tdd.md,reviews.md}` and
  `baseline-s42/` copies.
- `sceneVerified` means JPEG integrity + run-id/fresh-log/scene bracket, **not** pixel
  correctness; named-human visual/N08 acceptance remains **NOT VERIFIED**.
- Baseline S42 capture bboxes (non-black, 1280x720): trademark `(184,23)-(1095,695)`,
  title_screen `(184,23)-(1095,699)`, press_start `(184,23)-(1095,696)`, newscaster
  `(160,24)-(1119,696)` (2D 4:3 pillarbox); overlay2_intro `(32,24)-(1183,696)`, post_intro
  `(32,24)-(1247,695)` (3D/fullscreen fills up to the 8..312 scissor scaled x4).
- R65 corrected: `GfxSpVertex` also calls `AdjXForAspectRatio` (0.75 at 1280x720), so on-screen
  3D and 2D share uniform 3x mapping; the distinct reproduced difference is that 3D/fullscreen
  content paints into the pillarbox margins (32..1247) while 2D content stops at 160..1119.
  Owner output-aspect policy decision remains open; no aspect policy changed.

### Independent reviews

- `code-reviewer` and `cpp-reviewer` both returned REQUEST CHANGES on the first GREEN/docs
  state; dispositions and evidence are in `out/native/evidence/session41/reviews.md`.
- Rejected one cpp-reviewer HIGH with source evidence: `memcpy_sssv(u8 *src, u8 *dst, u32 len)`
  (`core/string.c:151`) takes source first, so the hooks target the correct first argument.
- Assessed texture-cache invalidation ordering: clear precedes the guest CPU write; no renderer
  job sampling that rewritten storage is submitted until after the guest frame completes for
  all four staged consumers; contract comment added; future concurrent-sampling consumers would
  need a post-write cache commit.
- Fixed: abort-during-service/concurrent-consumer handshake; matching int prototype; mandatory
  verified fresh-log-bracketed post-start capture; ordered causal/fresh-log evidence; strict
  tap-ok/inputPlanAbsent; scene nonzero/worst-case tests; partial-read rejection; geometry
  overflow bounds; `fb_cpu` failure precedence; shared_ptr lifetime. Rebuilt/audited/re-ran
  hardware with r2 candidate.

## Remaining limits / open items

- Human visual/N08 acceptance is **NOT VERIFIED**; N08 remains open. R56/R59/R60 remain open;
  R64 is reduced to residual GPU/compile/coverage approximations; R65 refined as above.
- Only the title START transition framebuffer consumer was hardware-exercised; the thread6 fade
  copy and overlay-2 pause background/mission-brief consumers are source-audited and
  host/staging-tested only.
- Owner save data: no bank selection or menu input was sent; stop before inputs that could
  modify saves unless isolation/owner approval is established.
- No local exact N64 reference for post-intro/title; R65 policy decision needs owner.
- Console left verified netloader-ready; D-79 no-restart remains binding.

## Next action (one)

Obtain named-human visual/N08 review of the post-START BANK SELECT capture and transition
evidence from `out/hil/runs/nxlink-20261217-s41-fbsync-int-r2/` (including an explicit R65
output-aspect policy decision). Do not restart the console (D-79).

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh, explicit owner
instruction for that restart (D-79). Unreadable/unknown screens are not authorization. Automatic
readiness/recovery/restore paths fail closed; manual restart requires BOTH confirmation and
explicit `owner_authorized`. Owner follow-up permits closing a hung foreground NRO via the
verified non-restarting `close-app` path.

## Control-plane rules (binding)

- Never restart the console without fresh explicit owner instruction; no automatic reboot path.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native nxlink, bounded
  watchdog, input cleanup. No firmware, bootloader, NAND, sysmodule, clock or HIL-permission
  change.
- Game builds deploy only to `/switch/sssv-game/sssv-nx.nro`; probe fixtures stay under
  `/switch/sssvnx-*`.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not re-probe.
- Preserve initial 404/stale distinctions and read approved paths under lock after closure.
- Diagnostics may be read-only under lock; no ROM/save transfer.
- Pushing to existing remotes is pre-authorized by owner standing instruction (2026-12-17); no
  release. Public source only (D-14). Raw logs, captures, binaries, ROMs, assets, saves and
  credentials stay local.
