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

M04A status: N01/N02/N03 host-complete; **N04 overlay-2 data/link closure
DONE on the host 2026-12-15 (session 23)**. Session 24 fixed the proven
`gWaterTextureBuffer` img_water overflow; session 25 closed the serialized
level-data/DMA rejection defects; session 26 fixed the little-endian `Pos`
layout. **Session 27 obtained the bounded hardware baseline of the unchanged
session-25 production artifact, fixed the confirmed little-endian
`FracIntHelper` layout defect and the big-endian `G_VTX` tail-byte defect, and
built/audited fresh production candidate `out/native/build-m04a-ov2-gfxfix-s27`
(NOT DEPLOYED)**. The session-25 baseline (`nxlink-20261215-191852-77uu`,
on-card SHA matched) reached overlay 0/level 36 enter+return and two six-DMA
texture sequences, then stopped after `SSSV_NATIVE_WARN token_low_pointer
host=0x5e9f0a0 token=0x20220000` until the 90.16 s timeout; no RESULT/APP_EXIT,
no new fatal/crash, no restart. A non-restarting `close-app` failed closed
`screen-unverified` on black frames after one HOME; final status uptime
103,293 s continuous, battery 51%. N08 visible/pixel evidence for the trademark
was captured in-window in session 21, but named human panel evidence is NOT
OBSERVED and the level-frame stall remains unlocalized. Open risks: R47, R48,
R49, R50, R51, R52, R53; signed left-shift UB in pinned `mtx.c` remains
reported but unfixed (out of scope).

## Session 27 (2026-12-15, hardware baseline + host fixes; no restart/deployment of new candidate)

Starting HEAD `1eba2efeb5c7ee38222e33cc4861f443404b6620` clean. Commits:
`8053df1` (matrix RED tests), `1b5cb52` (FracIntHelper fix), `23624f0` (G_VTX
RED tests), `e354793` (G_VTX typed vertex fix), `4e46710` (host-order G_VTX
count validation + restored tests), `ec23661` (matrix harness/PDB/gu-decode
hardening), plus the docs/README commit. Pins verified clean: `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream
`a4dbfe40e205bd804c76db62227e94f6d5858a9b`. Frozen session-25 NRO
`BB1D4B2310FE9ABB6A86CC7F7A6575DED4D0B8037CDBB73306B8654AC522BD28` and
session-26 NRO `C72D801D80F91932AB38345F8F3301919D0DA43DA58A894C090608AFC8E45708`
plus maps re-hashed unchanged.

**Hardware baseline OBTAINED (no restart; no input/ROM/save).** Effective HIL
configuration came from `CONFIG_PATH` with a valid host, port 4150 and token
loaded from the token file; legacy specific files were absent;
`HIL_SWITCH_HOST`/`HIL_SWITCH_TOKEN` were unset in process/user/machine.
`load_config` gives a non-empty `HIL_SWITCH_HOST` precedence over the configured
host (`hil_switch.py:411-412`) and `HIL_SWITCH_TOKEN` over the config/token
file; the CLI uses `SwitchClient()` -> `load_config()`. The two session-26
failure paths were independently reproduced with real `Recovery` +
`SwitchClient`, a simulated clock and mocked transport
(`out/native/evidence/session27/repro_recovery.py`): both pre-401 (no HTTP
response) and post-401 (HTTP 401 accepted then authenticated status timeout)
produced 35 timeouts, 122,000 ms elapsed, `state=checking-service` and the
identical `cannot reach the console: TimeoutError` (`steps=[]`,
`restartAuthorized=false`). Thus the session-26 result cannot establish sleep,
power loss, authentication failure or application failure.

`ready --no-reboot --timeout 180` (`recovery-20261215-191849-kzkk`) at
2026-12-15T19:18:49Z returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, `elapsedMs=153`, uptime 103,168 s, battery 50%,
firmware 22.5.0/Atmosphere 1.12.2/version 1.6.0, `restartAuthorized=false`.
The unchanged session-25 production NRO was verified locally and on card
(`BB1D4B23...BD28`, 13,533,240 B) and launched once as
`nxlink-20261215-191852-77uu` (remote
`/switch/sssvnx-hil/sssvnx-native-s25.nro`, args
`--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`). It completed
19:20:23Z with `verdict=FAIL failureCategory=timeout elapsedMs=90160.53
timedOut=true nxlink exit=1 processLeaked=false inputCleared=true
run_marker_seen=true`, no RESULT/APP_EXIT. Live stdout 44,731 B SHA
`AC8087DCD1C8B6C452D608987096CB4C0C7E328960FDDA68AAD33188C89FF10A` (594 lines)
recorded boot/engine/input/ROM/threads/scheduler, overlay-1 title/text
(`language=2 messages=20`), 238 title sprite frames (frame 11..248, 38 rects
each), then `SSSV_NATIVE_OVERLAY load=0 state=linked entry=2`,
`SSSV_NATIVE overlay=0 linked=native`, `PUMP idle=3`,
`SSSV_NATIVE_TEXT language=2 messages=215`, `SSSV_NATIVE_LEVEL enter level=36
bytes=4224`, six DMA tokens (texture-dma 30336/9200/5536/20720/48 and
texture-objects 28848), `Path thingies: 22 (1100).`,
`SSSV_NATIVE_LEVEL return level=36`,
`SSSV_NATIVE_WARN token_low_pointer host=0x5edb9d0 token=0x20180000`, a second
`Bank - 0 Texture - 0` + six DMA tokens, and finally line 594
`SSSV_NATIVE_WARN token_low_pointer host=0x5e9f0a0 token=0x20220000`. No
`SSSV_NATIVE_FATAL`, no `SSSV_NATIVE_LEVEL fail`, no RESULT/APP_EXIT and no
level graphics task/frame occurred. Production omits diagnostic-only
overlay-2 callee markers (`callee_enter`/`init_return`/`callee_return`), and
the `OVERLAY_FRAME` one-shots were consumed by id=1 (production logs only
id=1); the level markers prove the overlay-2 callee/loader path executed while
`load=0` alone only proves selection. Source mapping: `load=0` at
`libultra_compat.c:296-305`/staged `main_7770.c`; level enter/return + DMA at
staged `overlay2_72C680.c:280-295,432-459`; the second texture reload matches
pinned `overlay2_6A6500.c:297` followed by `load_water_texture()` at `:298`;
`token_low_pointer` is warning-only at `gfx_token.c:158-163`.

Immediate `native-diag.log` capture and delayed locked re-read both returned
HTTP 404; `native-boot.log` returned stale session-19 2,669 B
`688A9D785B5904CB2290807A8D78E9619DC8D28415A61A64EAA4E389AF964828`. Fatal
report listing contained only the old mtime 1796973392 entry; crash listing
returned a transport `ConnectionResetError` (not retried). A verified
non-restarting `close-app` (`recovery-20261215-192040-k9sr`) failed closed
`state=screen-unverified` after two black frames, one HOME and ten black
frames; `inputCleared=true`, `restartAuthorized=false`. Final status showed
continuous uptime 103,293 s (103,168 -> 103,278 -> 103,293), battery 51%, no
restart, no ROM/save/input transfer.

**Confirmed/fixed FracIntHelper.** Pinned `include/structs.h:29-42` placed
`h.unk0/2/4/6` at little-endian offsets 0/2/4/6 so `h.unk0` aliased the low
half of `w.unk0`; the N64 big-endian layout needs `h.unk0/unk4` high halves
and `h.unk2/unk6` low halves. Audit found only nine automatic locals in
`src.us/core/mtx.c`, no positional initializers elsewhere; target uses
`F3DEX_GBI` without `GBI_FLOATS`, staged `Mtx_t` is `s32` (`sizeof(Mtx)=64`),
and the pinned interpreter fixed-point decode branch is active. RED `8053df1`:
`build_mtx_layout_host_test.py` canary/ASan checks=230 failures=65; supplied
`sssv_mtx_probe.py` original/staged-old headers produced
`mismatches=65536/65536 bad_producers=4/4 gu=PASS be=5/5` and exit 1. GREEN
`1b5cb52`: exact-one-match `transform_fracint_little_endian` orders the
physical fields `unk2,unk0,unk6,unk4`, preserving size 8/alignment 4/word
offsets 0 and 4; ABI asserts added in `abi_game_contract.c`. Final matrix
regression canary/ASan **295/0** (layout offsets + 65,536 read/write aliases +
all 16 packed words, all 16 interpreter-decoded and all 16 `guMtxL2F` values for
axis/joints/z-window/x-window/gu-control, native and big-endian translator
paths); fresh staged header probe PASS (`mismatches=0/65536
bad_producers=0/4 gu=PASS be=5/5`, h offsets 2,0,6,4, axis d00=1, joints
d32=0.375, z-window d22=-1/d32=16, x-window d00=-1/d32=16). Staging tests
`test_mtx_staging.py` + `test_pos_staging.py` 12 tests OK; devkitA64 syntax
compile of `abi_game_contract.c` PASS in both targets. Signed-shift
verification via installed x64 `clang-cl` UBSan reproduced pre-existing pinned
`mtx.c:600,621` left-shift UB (broader same-class sites listed in
`out/native/evidence/session27/signed-shift-audit.txt`); signed right shift of
negative is implementation-defined, not UB; pinned checkout untouched; UB not
fixed (out of scope); `gfx_translate.cpp` UBSan clean 173/0.

**Confirmed/fixed G_VTX.** The big-endian path used `CopyBigEndian(unit=2)`
across all 16 bytes of each Vtx; N64 Vtx has six 16-bit fields followed by
four independent RGBA or normal/alpha bytes. RED `23624f0`:
`gfx_translate_test` checks=173 failures=23 including RGBA `11 22 33 44` ->
`22 11 44 33`, normal/alpha `80 7F 01 FE` -> `7F 80 FE 01`, multi/32-vertex
copy checks and host invalid-count bypass. GREEN `e354793`: dedicated
`CopyBigEndianVertices` swaps only the first 12 bytes per 16-byte vertex and
copies the final 4 bytes verbatim, preserving source immutability and arena
alignment/bounds/failure rollback; generic matrix (unit=4) and viewport
(unit=2) paths are unchanged. Review hardening `4e46710` moved G_VTX count
validation (`0 < n <= 32`, shared `kMaxVtx`) before the endianness branch,
restored the host-order invalid-count tests, and updated existing
address-resolution fixtures to valid `VtxPacket(1)`; `ec23661` hardened the
matrix harness (`/Fd` PDB containment, selected-toolset ASan discovery with
fallback, clean-lus guard, staged macro extraction, compile/run timeouts, true
full field-order check) and expanded `guMtxL2F` checks to all samples. Final
`gfx_translate_test` **173/0**, UBSan 173/0, `sprite2d_path_test` 220/0.

**Verification.** Matrix/Pos layout canary+ASan 295/0 and 71/0; level compat
1254/0 both; level loader 163/0 + 161/0; RNC all 2045/0 both; first_load
7/0 + 6/0; dma_reject 4/0 + 19/0; dispatch PASS; `rom_identity_test` 11/0;
19 native host suites **1,664/0**; Python discovery **117 tests OK**; HIL
offline **80 tests OK**; self-check **31/31**; Dan host 4,697/0; overlay-2
consumer 473/0. Signed-shift UBSan logs under
`out/native/evidence/session27/`.

**ECC and reviews.** search-first, deep-research (Firecrawl/Exa MCP
unavailable; official jrra.zone gSPMatrix/gSPVertex docs fetched), architect,
code-explorer, tdd-guide, general runtime/HIL investigation, cpp-reviewer,
code-reviewer and verification-loop applied; global config unchanged.
cpp-reviewer found High missing host-order G_VTX count validation/deleted host
tests (fixed `4e46710`) and two Low test issues (fixed `ec23661`). Code
reviewer found High uncommitted follow-up/docs (committed here), Medium README
1,650 -> 1,664 arithmetic, PDB containment `/Fd`, and `guMtxL2F` only on
identity (all fixed); Low ASan discovery, dirty-lus guard, staged extraction
and timeouts fixed. No critical findings; pinned checkouts and unrelated files
untouched.

**Fresh production candidate (NOT DEPLOYED).**
`out/native/build-m04a-ov2-gfxfix-s27` (`m04a-ov2-gfxfix-20261215-s27`, fresh
stages `out/native/staged/sssv-ov2-gfxfix-s27`,
`out/native/deps/lus-staged-gfxfix-s27`,
`out/native/deps/imgui-staged-gfxfix-s27`; `LINK_GAME=ON`,
`OVERLAY2_LINKED=ON`, `DIAGNOSTIC=OFF`, `EARLY_BOOT_DIAGNOSTIC=OFF`): NRO
`8876113763D6AA0CAB7439F1717E0AE52A2C70A38374F1A7358DCDC793990292`
13,533,240 B; ELF
`63D8F35049B87D34CB216BCE6A335676798BD19D244D29DDA2072DFD31BF3958`
33,881,744 B; map
`34A2B4FC9348111DA49FFC26B69DEA74BDFD067AD554B8EF4DB53B6BAA93C176`
16,472,251 B; NACP `2E7FD5E0F88A100DD4693321802AB2EFF9003807EE331D5DAD5FB7C10B72C950`.
`audit_link` PASS bytes=16,282,334; UAM isolation PASS 13/0 trace absent;
`audit_artifact` full-native PASS errors=0 `nro_bytes=13533240 mapped=0x116e000
rela=638 relr_entries=984 relr_targets=32735`; `aarch64-none-elf-nm -u` 0
lines; both ABI targets preprocessed staged `include/structs.h` with fixed Pos
and FracIntHelper; incremental build no work. Evidence/logs under
`out/native/evidence/session27/`. No deployment, push, release or milestone
closure.

## Next action (one)

After non-restarting readiness/foreground recovery on the console (status
currently answers but the screen is black/screen-unverified; close-app failed
closed after one HOME; D-79 no restart), run exactly one bounded hardware run of
the fresh Session-27 production candidate
`out/native/build-m04a-ov2-gfxfix-s27/sssvnx-native.nro`
(`8876113763D6AA0CAB7439F1717E0AE52A2C70A38374F1A7358DCDC793990292`, build
`m04a-ov2-gfxfix-20261215-s27`) from isolated save cwd `/switch/sssvnx-hil/`
with `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, no
input/ROM/save; capture whether any post-level marker, graphics task/frame,
RESULT or APP_EXIT appears after the second texture reload observed as the last
session-25 event. Falsified by crash/fatal, invalid DMA, timeout before any
post-second-reload event, or readiness/transfer failure; do not attribute any
hang to the FracIntHelper/G_VTX fixes without runtime evidence.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 27 performed one
bounded non-restarting readiness probe and one unchanged session-25 baseline
run; close-app failed closed `screen-unverified`; no restart occurred.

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
- Both native diagnostic logs can be HTTP 404 immediately and become readable
  later; preserve initial 404/stale distinctions. Re-read approved paths under
  explicit `hil.device_lock` after closure.
- `--no-restore` skips netloader restoration and post-exit capture but still
  cleans input; clean FAIL teardown prints `SSSV_NATIVE_APP_EXIT status=clean`;
  exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce` / transport errors on screenshot are not foreground/sleep proof and
  never authorize restart.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
