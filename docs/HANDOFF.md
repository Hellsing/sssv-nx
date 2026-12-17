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
one bounded non-restarting run. Starting HEAD was `32a684beefe8534966ea6dd99f5f267fa6399fad`;
pins unchanged (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`ebc73bafaa2d0db882be5a9da3d30d8d76f079ec`, upstream base `90af8e5...`). No SDK change.
Frozen baseline `out/native/build-m04a-sdkfinal-s42` NRO
`0F798824D2C53E32B6DD0684F9FB3763D479BE50318738F8689E64E9FFD34C0B` (13,544,715 B) remains
untouched and re-verified.

### Session 41 commits

- `66d0e85ac42801526515ef8b3071fa9f46452234` **RED** `test: add framebuffer readback and sync
  contract regression` (headers + host contract; missing production `.c/.cpp` exit 2).
- `5b0a4b5` **GREEN** `fix: restore coherent CPU framebuffer and observe START transition`.

### Framebuffer coherency (production path, on-demand only)

- `switch/native/src/framebuffer_readback.c/.h`: computes the 4:3 active content rect from the
  SDK target; validates 1280x720 fb0 (`SSSV_NATIVE_FB_MAX_SOURCE_PIXELS` safety cap); samples
  native pixel centres from the bottom-up host-order RGBA5551 SDK readback, flips to top-down and
  writes exactly 153,600 bytes of big-endian RGBA5551 into the game plane. Rejects the legacy
  naive 768,000-byte copy (0x28000 per plane read overrun) via a sentinel check and never writes
  partially on failure.
- `switch/native/src/framebuffer_sync.cpp`: guest consumer blocks; renderer-owner main pump
  services the request between frames; shutdown aborts blocked requests without false success.
- `switch/native/src/gfx_submit.cpp`: `FramebufferReadbackService` selects fb0 (or
  `mGameFbMsaaResolved`/`mGameFb` when the interpreter renders offscreen), calls
  `GfxRenderingAPI::ReadFramebufferToCPU` on the owner thread, converts, and calls
  `TextureCacheClear()` after success. Failure marks `sssv_native_gfx_mark_failure`.
  Markers: `SSSV_NATIVE_FB_SYNC ok|fail ...`, first
  `SSSV_NATIVE_GFX fb_cpu=coherent owner=fast3d source=fb0 size=1280x720`, report fields
  `fb_cpu=coherent|failed|untested failed=... reason=... fb_sync_ok=N fb_sync_fail=M`.
- `switch/native/tools/stage_game_sources.py`: insertion-only hooks before the original
  rendered-framebuffer CPU consumers: `func_80298F1C_63C5BC` (both START/timeout call sites via
  `overlay1_63C310.c`), `thread6.c` `func_8012A588` fade copy, `overlay2_6A6500.c` pause background
  and mission-brief copy. `overlay2_72C680.c` RNC/level scratch is never written asynchronously.
- `game_glue.cpp` resets/installs the sync service before game boot; `native_main.cpp` aborts the
  handshake before shutdown.

### Scene observation and interactive START mode

- Read-only scene snapshot/marker append: `ready=%u pad=%u g00c=%u g020=%u pending=%u` after the
  existing 22 fields (`ready` = state3 + both guard zeros; `pad` raw N64 button at guard time).
- `tools/hil/interactive_start.py`: separate, explicitly named interactive launcher reusing
  `production_run` validation, `device_lock`, `nxlink_runner.run_nxlink` (canonical NRO,
  `input_plan=None`, no restore), guarded screenshots, input cleanup. It triggers exactly one
  direct `client.tap(["PLUS"], 100)` only on a source-backed start-ready marker, then records
  `pad=4096` (0x1000 START_BUTTON), `state=10`, `pending=1`, next overlay2 marker, FB_SYNC
  success (`nonzero>0`), and a guarded `post_start` capture. Passive
  `tools/hil/production_run.py`/`observe_production.py` behavior is unchanged.

### Verification (session 41)

- TDD: host `build_framebuffer_readback_host_test.py` -> `NEGATIVE_CONTROL: PASS legacy naive
  framebuffer copy rejected`, `RESULT: PASS checks=113 failures=0`; scene host 60/0; staging
  contract `test_framebuffer_staging.py`; observer tests 30 + new interactive tests 8.
- Python/offline: native Python **180 OK**, HIL **156 OK**, self-check 37/37, hygiene PASS
  references=0 broken_links=0.
- Host C/C++ (logs under `out/native/evidence/session41/`): README MSVC block all PASS
  (gfx_translate 173/0, sprite2d 246/0, native_snapshot 118/0, others per README); GU compat
  62/0 + 178/0 + 29/0; LookAt 45/0; matrix 295/0; pos 71/0 canary+asan; first-load 7/0 + 6/0;
  dma-reject 4/0 + 19/0; level compat 1254/0; loader 163/0 + 161/0; RNC 2045/0; overlay2 consumer
  473/0; Dan 4697/0; deleted collision guard 75/0; cmd77 21391/0; cmd61 15/0; scene 60/0;
  framebuffer 113/0.
- Fresh production candidate `out/native/build-m04a-fbsync-prod-s41` (ID
  `sssv-nx-20261217-s41-fbsync-prod`, `DIAGNOSTIC=OFF`, `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`,
  fresh stage `out/native/staged/sssv-fbsync-prod-s41`): NRO
  `0D31D6E69B98C2ED0C4F304BB980E9225FB9A85BCA7A411F3DF71E7B7B21B7BE` (13,552,907 B), ELF
  `EC804ADB6DE2B297BBC4078213CDD10C2DCAEB58AF7C3DA09BC611059598CECC` (34,476,288 B), map
  `4F727C3C63D258098510AA19BA5F388EFDF5C96549498B9D186392B47A369F3B`, NACP
  `DDAD6FCA...5ED88`; link audit PASS bytes=16303585; UAM 13/0 trace absent; artifact audit PASS
  errors=0 nro_bytes=13552907 mapped=0x116f000 rela=638 relr=984/32739; `nm -u` empty; ELF
  contains new framebuffer markers and no diagnostic marker strings. Diagnostic counterpart
  `out/native/build-m04a-fbsync-s41` NRO
  `EC1593A700E22BF466E01F22BF606F04693C4FCD67274BCB4BE74BE5E191D863`, UAM trace present,
  artifact PASS errors=0.

### Hardware evidence (one bounded non-restarting run)

- Preflight `python tools\hil\switch_hil.py ready --no-reboot --timeout 180`:
  `recovery-20261217-050417-3fc4`, `ok=true`, `canTransfer=true`, `state=sphaira-visible`,
  `screen=sphaira`, uptime 224,692 s, battery 100%, `restartAuthorized=false`.
- Bounded `python tools\hil\interactive_start.py --nro
  out/native/build-m04a-fbsync-prod-s41/sssv-nx.nro --expected-sha256
  0D31D6E69B98C2ED0C4F304BB980E9225FB9A85BCA7A411F3DF71E7B7B21B7BE --run-id
  nxlink-20261217-s41-fbsync-int --args "--seconds=120 --stall-seconds=30" --timeout 150`:
  canonical `/switch/sssv-game/sssv-nx.nro`, on-card/local SHA matched, nxlink exit 0, elapsed
  125,295.98 ms, PASS, `RESULT: PASS`, `APP_EXIT=clean`, `inputCleared=true`, no timeout/crash/
  fatal/restart. `SSSV_NATIVE_PRECHECK PASS reason=ok frames_run=8199 game_frames=6364
  dma=0 rom=0`; `SSSV_NATIVE_GFX_REPORT accepted=6364 translated=6364 executed=6364
  presented=6364 dropped=0 rejected=0 frames=6364 fb_cpu=coherent failed=0 reason=
  sprite_frames=5523 sprite_draws=656104 sprite_rects=693596 rects_max=131 arena_peak=11974
  fb_sync_ok=1 fb_sync_fail=0`; zero diagnostic marker strings in stdout.
- Interactive observer `observerComplete=true`, `missingEvidence=[]`, `inputTapCount=1`,
  `inputTapOk=true` (one direct `PLUS` tap at elapsed 36,203.51 ms):
  - ready frame 1102: `state=3 overlay_state=1 ctrl=1 tcnt=0 pwin=1 pdrawn=1 ready=1 pad=0
    g00c=0 g020=0 pending=0`;
  - START bit reached raw N64 pad frame 1120: `pad=4096` (0x1000), `state=3`;
  - transition frame 1121: `state=10 g00c=31`; frame 1152: `state=10 g00c=0 pending=1`;
  - next overlay2 frame 1153: `src=2 state=0 overlay_state=2 level=36 overlay_id=0`;
  - `SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=65913 fnv=E8FDE225` before the
    original title tiled copy; `fb_sync_ok=1 fb_sync_fail=0`.
  - `post_start` capture `post_start-050501-404220.jpg` 110,299 B SHA-256
    `627B854E1AD612212EDEF644E5C07A2050460019CC4BE6017037CCFEEC7EE514` (1280x720) shows the
    BANK SELECT menu with "Select a bank to save your progress."; no input was sent after the
    single START tap. Source `overlay1_6384F0.c` START branch has no `write_eeprom`; recovery
    HOME/X/A occurred after clean app exit in system UI, not in game menus.
- stdout 916,193 B SHA-256 `E6B11A0A1E797E92E6BCDA0B3CD257BB93A9BFE62A0A4A1816D4ACFC19B564EB`;
  fresh native-diag.log 3,718 B `0477220EEFF89545C4D5E19C215841E5F0058944DE8B73841C0FD733D14B4F9B`;
  stderr 26 B; raw run preserved at `out/hil/runs/nxlink-20261217-s41-fbsync-int/`.
- Non-restarting restore `python tools\hil\switch_hil.py netloader --restore` ->
  `recovery-20261217-050649-6ccy`: `ok=true`, `state=netloader-ready`, `screen=home`,
  `canTransfer=true`, `inputCleared=true`, `restartAuthorized=false`, uptime 224,844 s
  continuous (no restart).

### Visual audit and R65 correction (Phase B/E)

- Local evidence: `out/native/evidence/session41/{baseline-audit.md,visual-audit.md,
  visual-audit-s42.json,contact-sheet-s42.jpg,assumption-register.md,
  r65-aspect-investigation.md,hardware-run-summary.md,framebuffer-tdd.md}`.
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

## Remaining limits / open items

- Human visual/N08 acceptance is **NOT VERIFIED**; N08 remains open. R56/R59/R60 remain open;
  R64 is reduced to residual GPU/compile/coverage approximations; R65 refined as above.
- Only the title START transition framebuffer consumer was hardware-exercised; the thread6 fade
  copy and overlay-2 pause background/mission-brief consumers are source-audited and
  host/staging-tested only.
- Owner save data: no bank selection or menu input was sent; source trace shows the single
  title START tap and idle bank-select screen do not call `write_eeprom`; stop before inputs that
  could modify saves (bank copy/delete, volume/language, gameplay completion/score) unless
  isolation/owner approval is established.
- No local exact N64 reference for post-intro/title; R65 policy decision needs owner.
- Console left verified netloader-ready; D-79 no-restart remains binding.

## Next action (one)

Obtain named-human visual/N08 review of the post-START BANK SELECT capture and transition
evidence from `out/hil/runs/nxlink-20261217-s41-fbsync-int/` (including an explicit R65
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
