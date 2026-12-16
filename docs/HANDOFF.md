# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route, production path since ADR 0004
/ D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL 5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 37 (2026-12-16 UTC): **PARTIAL / PASS with explicit scene and title
limitations**. Starting HEAD `200609c9810c75ab5e8d583f44fcb74e3526fd30`
clean; pins verified clean and unchanged; no dependency changes. Independent
ECC investigations A-D established the original state machine, graphics/task
ownership, observer defects, and upstream reuse/licensing findings.
Corrected the observer semantic defect with authoritative production read-only
scene evidence:
- New compat/src module `sssvnx_scene_observe.h` / `scene_observe.c` captures a
  thread-7 producer snapshot keyed by the FrameContext framebuffer, carries it
  in the job, and emits edge-triggered `SSSV_NATIVE_SCENE_PRESENTED` only after
  successful presentation. Staged overlay1/overlay2/thread7 hooks are exact-
  anchor, read-only, and production-visible (DIAGNOSTIC=OFF); staging tests and
  target audits pass (`nm -u` 0, no diagnostic markers).
- `tools/hil/observe_production.py` now has six stages (`trademark`,
  `overlay2_intro`, `post_intro`, `newscaster`, `title_screen`, `press_start`),
  requires unique matching RUN_ID freshly before and after capture, validates
  the exact scene marker, rejects transitions/termination overlapping capture,
  rejects duplicate/stale/malformed/unpresented records, separates local JPEG
  verification from scene verification, and gates PRESS START on the connected
  controller + exact draw branch. Session 36 newscaster false positive is a
  negative-control replay test. HIL offline **140 tests OK**.
- Independent ECC code/TDD review hardening (`98f4f51`, `5894aa0`, `4578319`):
  markerless trademark fallback removed; all overlay-1 predicates require
  `overlay_state==1`; trademark post-capture validation rejects advancement to
  frame >=248 (source state 0 visible timer window 11..248, blank gap
  249..260); scene-stream anomalies are persisted as
  `freshLogAnomaliesBeforeCapture`/`freshLogAnomaliesAfterCapture` and
  `finalSceneAnomalies`; `production_run.py` requires `finalLogIdentityValid`
  for `observerComplete` and exit 0; snapshot payload fields use atomic
  loads/stores inside the seqlock; formatter/emitter use 512-byte buffers and
  format before committing dedup state.
- Source/timing verified: `gIntroSceneState` u8 state machine; title is state
  3; PRESS START only in state 3 while `D_80299E1C < 1800 && gControllerConnected != 0`;
  fresh/reset-EEPROM path after level-36 DMA intro is 6->1->2->9->2->generic
  transition->5->3 = 3126 frame intervals = 52.10 s at 60 Hz after reload;
  expected first title frame 4165 ~ 82.8 s app (~88 s after host launch), with
  PRESS START visible to ~112.8 s app. 60 s runs cannot reach title.

Fresh production candidate `out/native/build-m04a-scene-s37` (`m04a-scene-20261216-s37`,
DIAGNOSTIC=OFF, OVERLAY2_LINKED=ON, LINK_GAME=ON): NRO
`DDFF9879357507A1D01EF6EDC8DA2D3D6E6B099398705AD63ECDB7009DAA09A4`,
ELF `5F2E34F363F1E8CD26AB6736B29465261A3EDB92C6671A547C3B5E1E986168AD`,
map `03ACA772FE795D52ED2121F8ED03837902F44DEAC511115D1AE7399A1FED8359`;
all audits PASS (`audit_link` 16,286,724; full-native errors=0 mapped=0x116e000
rela=638 relr=984/32735; UAM 13/0 trace off; `nm -u` 0); manifest pin 1ed404c
data=637 include=78 code=32 collision in code_files; frozen Session 36 CmdType77
candidate rehashed unchanged and NOT redeployed.

One bounded production hardware deployment `nxlink-20261216-s37-scene` of
that candidate (after non-restarting ready `recovery-20261216-173534-pakd`
`ok=true canTransfer=true state=sphaira-visible uptime=183370 s`; remote
`/switch/sssvnx-hil/sssvnx-native-scene-s37.nro`, args
`--seconds=120 --stall-seconds=30`, timeout 150 s, `--no-restore`, on-card SHA
matched) elapsed 87,679.29 ms, nxlink exit 0, `RESULT: FAIL` with clean app
teardown (`SSSV_NATIVE_APP_EXIT status=clean`), inputCleared=true, no
timeout/crash, uptime continuous (no restart). Observed authoritative scene
progression: trademark state0 frame1, overlay switch frame261, overlay2 level36
frames 262-263, overlay1 reload state6 frame1039, CH0 broadcast state1 frame1040,
newscaster state2 frame1476, newsflash state9 frame3171, newscaster state2
frame3472, spin tail frame4055. In-window captures: trademark (173,290 B
`9EF35451...018D`, byte-identical to S21/S36), overlay2_intro (62,694 B
`D9E5DE2F...8757`, actual level-36 3D hill/tree/cow scene), post_intro CH0
(32,311 B `AC94DC72...556E`, byte-identical to S36), newscaster (90,378 B
`72807AFD...C0F7`, coherent broadcast scene). Raw run observer recorded
`captured`/`sceneVerified=true` for overlay2_intro, post_intro and newscaster;
trademark JPEG was localVerified but raw pre-fix observer marked
transitioned-during-capture due its obsolete window recheck. Fixed-observer
host prefix replay detects trademark at frame13; fixed validator acceptance of
the actual post-capture snapshot is not reconstructible because the raw
observer did not retain that snapshot, and is covered by unit regressions. At
the first state-5 logo pop-in frame (attempted frame4103), translation failed:
`G_SPRITE2D_SCALEFLIP scale 21845/32768 is not a positive s5.10 value`
(`opcode=0xBE token=0x55558000 offset=0x1B0`), `SSSV_NATIVE_GFX_TRANSLATE_FAIL`,
`SSSV_NATIVE_FATAL gfx_task_failed status=-1`, `SSSV_NATIVE_GAME failure
reason=gfx-translate`, `SSSV_NATIVE_RESULT FAIL`, presented=4103 rejected=1.
Actual title (expected frame~4165) and PRESS START were NOT reached/observed.

Post-run host TDD fix: RED `827ef34` sprite2d_path_test
`RESULT: FAIL checks=222 failures=2` on 0x8000; GREEN `589832d`
`RESULT: PASS checks=224 failures=0`; strengthened test-only commit `98f4f51`
corrects the exact state-5 fixture to stride 256/width 256/height 128 and adds
0x7FFF/0xFFFF/flipped boundary checks; final `sprite2d_path_test` PASS
**checks=246 failures=0**. Sprite2D SCALEFLIP scale is an unsigned 16-bit value
(nonzero; MIT RT64 reference stores uint16 and clamps TEXRECT deltas to signed
s16). `gfx_translate.cpp` accepts 0x8000 and saturates dsdx/dtdy to s16.
Intermediate candidate `out/native/build-m04a-titlefix-s37` was built and
audited but superseded by the final hardened candidate (neither deployed).

Final separately identified candidate `out/native/build-m04a-title-harden-s37`
(`m04a-title-harden-20261216-s37`, DIAGNOSTIC=OFF, OVERLAY2_LINKED=ON,
LINK_GAME=ON, fresh stages `sssv-titleharden-s37` /
`lus-staged-titleharden-s37` / `imgui-staged-titleharden-s37`, seed
`out/native/deps/imgui-staged/imgui-src`):
- NRO `5CE561811BE9C3E97C88D42B84CBC042732159958C45A9AF525FE3D25FF33F44`
  (13,533,240 B)
- ELF `770EAD36DD0C9B55A59E2DA4717F9069D167965B6E7BB48DE764E7D107DA8C50`
  (33,900,184 B)
- map `D9BBFC76CF106AC7386E84FC3E1E775C3D4BF8447B1875193C0FA66957211A62`
  (16,477,126 B)
- NACP `2E7FD5E0F88A100DD4693321802AB2EFF9003807EE331D5DAD5FB7C10B72C950`
- build log 191,171,701 B
  `E50CBE64C2B018F1959A49B91F2B4FA7A599F4FFD15E7337A080554D000DF9CF`
- audits PASS: link bytes 16,287,143; full-native errors=0, mapped=0x116e000,
  rela=638, relr=984/32735; UAM 13/0 trace off; `nm -u` 0; target strings:
  `SSSV_NATIVE_SCENE_PRESENTED frame=` present, `overflows the TEXRECT delta`
  absent, diagnostic markers absent; staged diff vs scene-s37 only manifest and
  asset path strings (1116 files, pin 1ed404c data=637 include=78 code=32);
  **NOT DEPLOYED** (one bounded deployment used).

Host verification (final): native Python discovery **166 tests OK**, HIL
offline **140 tests OK**, self-check **31/31**, scene_observe_host WSL GCC
ASan/UBSan **60/0** (incl. pthread seqlock stress + worst-case formatting),
staging **8/8**, sprite2d_path_test **246/0**, gfx_translate_test **173/0**,
deleted collision guard **75/0**, CmdType77 **21,391/0**, all 19 existing MSVC
suites PASS; `native_snapshot_test` not built/present (diagnostic-only,
NOT PERFORMED). RED/GREEN review-fix evidence:
`reviewfix-red-hil.txt` (failures=2 errors=2), `reviewfix-red-host.txt`
(failures=2), `reviewfix-green-hil.txt` 140 OK, `reviewfix-green-host.txt`
60/0. Independent reviewers: `cpp-reviewer` APPROVE (initial + follow-up),
`tdd-guide` APPROVE (initial test hardening + follow-up), `code-reviewer`
initial WARN resolved -> APPROVE. Console restored non-restartingly via
`netloader --restore` `recovery-20261216-173955-3731` (`ok=true
state=netloader-ready canTransfer=true screen=home inputCleared=true
uptime=183631 s` continuous, no restart). Visual/title acceptance remains
incomplete; R61 stays OPEN; R62 records the Sprite2D unsigned-scale blocker
(host-fixed, hardware validation pending in hardened candidate); R63 records
post-hardware observer/emitter hardening (host-validated only, hardware
validation pending); R56/R59 (CmdType89)/R60 remain open; no push/release/
milestone closure.

## Next action (one)

With fresh supervisor/owner authorization for the next supervised bounded
hardware run (no restart), run one bounded 120 s validation (timeout 150 s) of
the final hardened candidate `out/native/build-m04a-title-harden-s37` (NRO
`5CE561811BE9C3E97C88D42B84CBC042732159958C45A9AF525FE3D25FF33F44`) using the
fixed `tools/hil/production_run.py` / `observe_production.py` observer, verify
all six in-window scene-verified captures including actual title (expected ~83 s
app) and PRESS START (~83-113 s app), compare against a same-scene original
N64/desktop oracle, and do not close N08 without visual and named human
acceptance. Keep CmdType89/R56/R60 separate; no restart under D-79.

## Session 37 evidence

Under `out/native/evidence/session37/`: `research-and-ecc.md`,
`visual-analysis.md`, `scene-identity.json`, `titlefix-identity.json`,
`titleharden-identity.json`, `observer-replay-s37.json`, build logs/audits for
candidates, final test logs (`reviewfix-*-hil/host.txt`, `host-suites-final.txt`,
`native-python-final.txt`, `hil-self-check-final.txt`), `hardware/` (raw
Session 37 run copy incl. observer.json, stdout, diag, four captures),
`ready.json`, `netloader-restore.json`. Hardware raw run remains at
`out/hil/runs/nxlink-20261216-s37-scene/`. Candidate build IDs
`m04a-scene-20261216-s37` (deployed once), `m04a-titlefix-20261216-s37`
(superseded, not deployed), `m04a-title-harden-20261216-s37` (final, not
deployed).

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown screens
are not authorization. Automatic readiness/recovery/restore paths fail closed;
manual restart requires BOTH confirmation and explicit `owner_authorized`. The
owner follow-up permits closing a hung foreground NRO via the verified
non-restarting `close-app` path; Session 33 resolved R57 and Session 34
extended the exact frozen-frame allowlist after a fresh verified frame. Never
bypass the close-app gates with blind HOME/X/A input.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.**
  D-79; automatic recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL; metadata-only `hash_file` under lock
  is permitted.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure`.
- Both native diagnostic logs and the snapshot log can be HTTP 404 immediately
  and become readable later; preserve initial 404/stale distinctions. Re-read
  approved paths under explicit `hil.device_lock` after closure.
- `--no-restore` skips netloader restoration and post-exit capture but still
  cleans input; clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`;
  exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot are not foreground/sleep proof and
  never authorize restart. If screen is `unknown`, stop device actions.
- The running MCP adapter process may lag behind source commits; use fresh CLI
  processes for state-changing recovery until its operator restarts it.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
- close-app classification is German-1280x720-specific; default close-app
  still treats only `black`/`unavailable` as NO_FRAME and fails closed on a
  non-black rendered `unknown` frame. The opt-in `--sssv-frame` path
  requires two live JPEGs >=0.5 s apart matching the SAME exact fingerprint
  (`28153 B`/`A7AC8D8F...7161` from S30/S31 or
  `25812 B`/`CA1AAA94...0D41` from S34) before one HOME; it never accepts a
  caller hash and retains verified `_close` X/A gates. Record any unmatched
  screen and never bypass these gates with blind input.
