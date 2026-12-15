# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the N06 regression
oracle), **M04A `ACTIVE`** (native source route - production path since
ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized,
HIL §5.1; **D-79 console restart prohibited without fresh explicit owner
instruction**).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete
(overlay 2 open), N05 Sprite2D host proof 200/200, N06 host oracle, N07
deferred by owner, **N08 first native hardware frame NOT achieved (title
sprite translation/presentation now hardware-validated, but visible content
and original gameplay entry are not proven).** Open risks: R47, R48, R49,
R50.

## Session 20 (2026-12-15, hardware + host)

Starting HEAD `89ee11f82ffb8a16831cab81e262b543f2d04bd6` clean; pins clean
(`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright ref
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`).

**Confirmed defect and narrow fix.** Targeted pin comparison confirmed
Shipwright reuses the existing `Fast3dWindow::DrawAndRunGraphicsCommands`
path already used by production `switch/native/src/gfx_submit.cpp:166-205`;
Shipwright sets `F3DEX_GBI_2`, while SSSV keeps 8-byte `F3DEX_GBI` (GBI1)
widened by `gfx_translate.cpp` and runtime `ucode_f3dex`. LUS
`f3dexHandlers` has no 0x09 and maps 0xBE/0xBD to CULLDL/POPMTX; the existing
GBI1->F3DEX Sprite2D adapter, token registry, snapshot ring, Fast3D/deko3d
and UAM isolation were preserved; no upstream legacy GBI1 Sprite2D
implementation was found.

The confirmed production caller defect was pinned `main_10DC0.c:127,185`
passing `OS_K0_TO_PHYSICAL(&...sprites[...])` into production compat
`gSPSprite2DBase` -> `sssvnx_sprite_stage(s)`. Staged `PR/os.h:1005` expands
`OS_K0_TO_PHYSICAL` to a u32 registry token; preprocessing, object
disassembly and linked ELF show `sssvnx_sprite_stage` receives that
zero-extended token and `gu_compat.c:315` `memcpy` dereferences it; focused
`-Werror=int-conversion` probe failed rc=1 with four errors at both lines.
Same-wrapper calls in unlinked `overlay2_7A0DA0.c:2385` and
`sssv/ui_main_menu.c:1340` were left unchanged under the narrow scope and
remain a latent enablement risk. Fix removes only the two outer
`OS_K0_TO_PHYSICAL` wrappers in a build-owned staged copy of `main_10DC0.c`,
supplies the live descriptor to the existing snapshot helper and encodes
the stable copy in `w1`; per-function brace-depth exact-match and drift
guards, manifest `code_files`, and CMake mandatory staged-source list
updated; global conversions unchanged. TDD RED `5c0c7ef` (`sprite2d_path_test`
207/2) -> GREEN `45c22ae` (220/0) + hardening `0119d6d`; test compiles the
actual staged `main_10DC0.c` with production header, real `gfx_token.c`
registry and real `gu_compat.c` snapshot behind a guarded identity spy.
All 19 native C++ suites passed 1,540/0; rom_identity 11/0; Python 36 OK;
HIL offline 71 OK; self-check 31/31; frozen `build-m04a-shadertrace`
hashes unchanged.

**Fresh artifacts.** Production `out/native/build-m04a-sprite-prod`
(`m04a-sprite-prod-20261215`, diagnostic OFF, fresh stage
`out/native/staged/sssv`): NRO
`3EEC125E46D78DCE78C0572D0D39518155AB5F1BBB34F0B278AF227EC8F603C4`
12,337,208 B; ELF
`660992EF895867E46D928F260FB0A3E9338482A91EB7EAC85B7DD8B85EBEC593`;
map `69C392856A95757E56826331959BBF7F9B6C04FAA4B1E3080FEBCEE918618EA9`;
manifest `7438865F8F6A311DC041DB1C20D2C41A2823ED909A16A4AF6F85970F10BD4D28`;
build log `F16020092AD969558F34B5B30A99D0FABE546B55027DF8F93A5611C4B2A45D61`;
isolation only, trace markers absent, UAM audit PASS slots
`0x6b6820/0x6b6840`, link audit PASS bytes 14,577,444, artifact audit PASS
`mapped=0xf78000 rela=74 relr=804/30,893`, `nm -u` 0. Diagnostic
`out/native/build-m04a-sprite-diag` (`m04a-sprite-diag-20261215`, separate
fresh stage `out/native/staged/sssv-diag`, trace present): NRO
`B4507FF4F7543026CBA4CD295953716A5E28264B498EE541AEC02033005CC4DE`
12,357,688 B; ELF
`8DDC100C92197CE2E639A0571F12B1713AF487B27C4585F0BF3A9309D8287766`;
map `72A8A5601FD79BFDE3161CA7075455BBE5F4C225B08CFF1CE2F4CEDE0FA95B4C`;
manifest `91C999BFE3EFC0FE19A2975DFA8CD83A5B4125286F1D9CB2497A17D4CD6F70C0`;
build log `F431D6EA1D762904E20A12913C391F80513D5F72727ED9FF4BE7228627F2EDA6`;
UAM audit PASS slots `0x6b9c60/0x6b9c80`, link 14,606,046, artifact PASS
`mapped=0xf7e000 rela=74 relr=805/30,978`, `nm -u` 0. Both compile staged
`main_10DC0.c` exactly once (SHA
`DE126D99BA25AEBBDD7E76129BCCE2DCABDF8408CBB97283FC2B62EDE1C25296`).
The fresh production build, not the deferred unchanged `2BB30D…8955`, was
deployed once.

## Hardware result and cleanup

Readiness `ready --no-reboot --timeout 180` at 11:33:43Z: `ok=true`,
`canTransfer=true`, `state=sphaira-visible`, `restartAuthorized=false`,
uptime 75,262 s. One bounded production run
`nxlink-20261215-113348-ci5k` (remote
`/switch/sssvnx-hil/sssvnx-native-sprite.nro`, on-card SHA matched, args
`--seconds=60 --stall-seconds=30`, log
`/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no
input/ROM/save): elapsed 9,827.52 ms, nxlink exit 0, `timedOut=false`,
`processLeaked=false`, `inputCleared=true`, verdict FAIL
`overlay2-not-linked`, marker `SSSV_NATIVE_APP_EXIT status=clean`.
Exact `APP_EXIT=clean` is PASS-only, so runner `app_exit_clean` check and
post-exit screenshot were not met/performed.

Live stdout 44,720 B SHA
`448CD74DCDF111C6ED77FD53E84DD65FFE9ACC6CB98952B68BEAD844819CCCAA`;
stderr 26 B SHA
`B2CF22C8B53F1D41222A72A5B608ED0EA0157162E85DFFF9698B5A5865607BFC`;
fresh `native-diag.log` 3,757 B SHA
`BC341F1D8FDEBDA428B8FBF9C621866522B256665CD3A69C8D87BB783FE95601`
ends VERDICT FAIL; `native-boot.log` retrieved was stale session-19
`688A9D785B5904CB2290807A8D78E9619DC8D28415A61A64EAA4E389AF964828`
(production early-boot diagnostic OFF). Ordered markers: language=2/
messages=20, region=US, controller connected=0x0F, overlay1 frame; first 8
logged `GFX_TASK` seq=1..8 (cap; all 208 B/28 packets/sprite_draws=0);
0 `GFX_TRANSLATE_FAIL`; first `GFX_SPRITE_LIST seq=11 draws=1 rects=38
arena_peak=784`; 238 `GFX_SPRITE_LIST` (seq 11..248) and 238
`GFX_SPRITE_PRESENTED` (frame 11..248; job seq 10..247; draws=1 rects=38
arena_peak=784); `GFX_REPORT accepted=262 translated=262 executed=262
presented=262 dropped=0 rejected=0 frames=262 sprite_frames=238
sprite_draws=238 sprite_rects=9044 rects_max=38 arena_peak=784`; 11
`ImportTexture` warnings (not a frame count); no 10 s PROGRESS because exit
occurred before cadence at overlay-0 dispatch (`SSSV_NATIVE_OVERLAY load=0
state=gameplay-unlinked entry=2`; `SSSV_NATIVE_GAME failure
reason=overlay2-not-linked`; `frames_run=264 game_frames=262`). Visible
content was **NOT OBSERVED** (no in-run capture; presented frames are not
pixel proof). No crash/fatal/timeout; cache state: production has no
shader-trace output, and session-19 wrote `./cache/dksh/...` in isolated
`/switch/sssvnx-hil/`; no manual cache change was made.

Cleanup: post-run status uptime 75,296 s; crashes/fatals newest mtime
1796973392 unchanged. Non-restarting `netloader --restore`
(`recovery-20261215-113423-cjgx`) failed closed `screen-unverified`
(`inputCleared=true`, `restartAuthorized=false`, uptime 75,301 s). Final
non-restarting `ready --no-reboot` (`recovery-20261215-113528-0dhb`)
returned `ok=true`, `canTransfer=true`, `state=sphaira-visible`, screenshot
`F95BDB8574C2DA9A51F37672169349A00100799A46F1520971F85212CD0ECB76`,
uptime 75,367 s; final status uptime 75,382 s, battery 78%, FW 22.5.0/AMS
1.12.2/sys-autopilot 1.6.0; lock absent, port 28771 free, nxlink process
gone. Uptime continuous 75,262->75,382 s, **no restart**; isolated
`/switch/sssvnx-hil/` cwd kept saves untouched (R48 open). Console left
Sphaira-visible.

## Next action (one)

Obtain independent visible-content evidence for the presented title sprite
in exactly one bounded hardware experiment of unchanged production
`out/native/build-m04a-sprite-prod/sssvnx-native.nro`
(`3EEC125E46D78DCE78C0572D0D39518155AB5F1BBB34F0B278AF227EC8F603C4`) from
isolated `/switch/sssvnx-hil/sssvnx-native-sprite.nro`, after non-restarting
readiness (`ready --no-reboot --timeout 180`; never restart under D-79),
using a named-owner panel observation of the title-sprite window (or an
approved valid in-window capture that does not block the run), args
`--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`,
timeout 90 s, `--no-restore`, no input plan/ROM/save transfer/manual cache
change. Prediction: the 320x240 title sprite is visibly non-uniform during
the 238 sprite frames (seq 11..248). Falsified by a valid observation or
capture showing uniform black or absent title-sprite content despite
presented frames. Preserve raw evidence; visible content remains NOT
OBSERVED until proven; N08/R50 stay open. The next engineering blocker
after visible proof is N04 overlay-2 linkage (`overlay2-not-linked`).

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground
NRO via the verified non-restarting `close-app` path. Session 20 used
`ready --no-reboot --timeout 180` (`ok=true`, `canTransfer=true`,
`restartAuthorized=false`), one bounded `nxlink-run --no-restore`, failed
non-restarting restore, final `ready --no-reboot`; **no restart was
performed** (uptime continuous 75,262 -> 75,382 s). Console is left verified
Sphaira-visible.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.**
  D-79; automatic recovery/restore fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. Never transfer
  ROMs/save/ROM-derived data through HIL; metadata-only `hash_file` under lock
  is permitted (compare returned hash locally; server ignores `expected`).
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure`.
- Both native diagnostic logs can be HTTP 404 immediately and become readable
  later; they may remain invisible until the hung app is closed via verified
  non-restarting `close-app`. Re-read exact approved paths under explicit
  `hil.device_lock` after closure; preserve initial 404 evidence.
- `--no-restore` skips netloader restoration but still captures diagnostics
  and clears input. A clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT
  status=clean`; exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot do not identify foreground or
  sleep state and never authorize restart. A hung foreground project NRO may
  be closed only through the verified non-restarting `close-app` path.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
