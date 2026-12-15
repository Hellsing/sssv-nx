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
level-data/DMA rejection defects and built/audited production+diagnostic
session-25 artifacts. **Session 26 (host-only plus blocked hardware baseline)
confirmed and fixed the little-endian `Pos` fixed-point layout defect on the
spawn/collision-grid path**; fresh production candidate
`out/native/build-m04a-ov2-posfix-s26` is built and audited, **NOT DEPLOYED**.
The hardware baseline of the unchanged session-25 production artifact was
**NOT PERFORMED** because one `ready --no-reboot --timeout 180` failed with
`cannot reach the console: TimeoutError` (`canTransfer=false`, no restart under
D-79); no app run ID, on-card SHA or trace markers were obtained. N08
visible/pixel evidence for the trademark was captured in-window in session 21,
but named human panel evidence is NOT OBSERVED and no Overlay-2 hardware run
exists. Open risks: R47, R48, R49, R50, R51, R52, R53 (N08 open; hardware level
validation NOT PERFORMED; same-class `FracIntHelper` big-endian union hazard
noted out of scope in session 26, not fixed, not linked to any hang).

## Session 26 (2026-12-15, host-only plus blocked hardware baseline; no deployment/restart)

Starting HEAD `e0201aa9655ef8f964bd6042cbd52f3cc1201b8c` clean. Pins verified
clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream
`a4dbfe40e205bd804c76db62227e94f6d5858a9b`. Session-25 production NRO
`BB1D4B2310FE9ABB6A86CC7F7A6575DED4D0B8037CDBB73306B8654AC522BD28`
(13,533,240 B), ELF `71F99D0BAE6CBA29AC092D5B3DA523B854E0C74E48B607F5DF7D1019F9BB1CD4`
(33,876,368 B), map `DF0EDD6576EA139E3511A3310B09C020CFA6A2347EB2A4BEA5CDA1F1E468DBA1`
(16,472,297 B), build `m04a-ov2-levelfix-20261215-s25`, `LINK_GAME=ON`,
`OVERLAY2_LINKED=ON`, `DIAGNOSTIC=OFF` verified. Frozen s24/s23a/sprite/
shadertrace artifacts re-hashed unchanged before and after.

**Hardware baseline NOT PERFORMED.** One `ready --no-reboot --timeout 180` at
2026-12-15T18:43:17Z (`recovery-20261215-184317-66j3`,
`out/hil/runs/recovery-20261215-184317-66j3/result.json`) returned
`ok=false`, `canTransfer=false`, `state=checking-service`, error
`cannot reach the console: TimeoutError`, elapsed 122,374 ms,
`restartAuthorized=false`, `steps=[]`. No `nxlink-run` was launched; no app
run ID, on-card SHA, input, ROM/save transfer or cleanup was performed; no
restart. Expected session-25 trace events (`SSSV_NATIVE_OVERLAY load=0
state=linked entry=2`, `SSSV_NATIVE_LEVEL enter level=36`, DMA tokens, level
return/failure, first sticky error, frame progression/exit) were NOT
OBSERVED; last confirmed event and first missing observable are NOT OBSERVED.
The actual attract/level call path was verified in staged/pinned source:
`overlay2_7A0DA0.c:353-362` `load_intro` sets `gGameState.level = DMA_INTRO`
(36) and calls `init_level`; `overlay2_6A6500.c:397-428` `init_level` resets
objects (`func_802C9834_6DAEE4` -> `init_and_spawn_evo_microchip`,
`overlay2_6D9AF0.c:19` calls `spawn_animal`), calls `load_level_data` at
line 419, and sets `D_803F2D50.ready = 1` at line 425 even after a nested
level failure (the failure is sticky and returns only from `load_level_data`).
Staged `overlay2_72C680.c:432-459,473-1250` bounds the stream and calls
`spawn_object` at `:586` and `spawn_animal` at `:650`.

**Confirmed Pos defect and fix.** Pinned `include/structs.h:18-27` defines
`Pos` as `union { s16 h; s32 w; }` and `Position` as 12 bytes; big-endian N64
puts `h` in the high 16 bits, while little-endian AArch64 put it at offset 0.
`spawn_animal` (`overlay2_6D9330.c:177-184`) writes `position.*.w`, velocities
and `yVelocity.w=-1`, then registers collision; `spawn_object`
(`objects.c:156-164`) writes `position.*.h`, `newPosition.*.w`, velocities and
registers collision; `register_entity_collision` (`collist2.c:181-206`) calls
`update_entity_collision_grid` (`collist2.c:83-89` reads `position.xPos.h`
and `zPos.h` to choose grid cells). Synthetic `(x,z,y)=(1536,2560,384)`
therefore had primary cell 0 instead of 11, and object current words
`0x00000600` instead of `0x06000000`. No positional `Pos`/`Position`
initializers exist in the pinned sources; `.h`/`.w` lvalue pointer/value uses
(including `overlay2_6B5A40.c:1747` velocity word pointers and
`collision.c:16,400+` by-value `Pos` parameters) were audited. AAPCS64 2026Q3
§5.9 Byte order and §5.10 Composite Types (union members share an address,
size/alignment from largest member) confirm the required overlay. TDD RED
`e84576b`: `build_pos_layout_host_test.py` (actual staged header + real
spawn/registration/grid, canary and MSVC ASan) checks=67 failures=39;
supplied `sssv_pos_probe.py` pinned and pre-fix staged headers both failed
7 checks and 65,536/65,536 read/write mismatches. GREEN `deee051` plus
coverage `e0c4f07` and review hardening `8b2f72c`: staged
`transform_pos_little_endian` requires exactly one pinned definition and
rejects missing/duplicate/mixed/already-transformed input, producing
`union { struct { u16 fraction; s16 h; }; s32 w; } Pos;`; `abi_game_contract.c`
asserts little-endian target, `sizeof(Pos)==4`, `_Alignof(Pos)==4`,
`offsetof(Pos,w)==0`, `offsetof(Pos,h)==2`, `sizeof(Position)==12` and
position field offsets, compiled in both `sssvnx_game` and
`sssvnx_libultra_compat`.

**ECC/tooling and boundary checks.** Installed ECC skills/commands/agents
discovered under `~/.config/opencode`; `search-first` (repo/pinned search;
no existing implementation), `deep-research` (Firecrawl/Exa MCP unavailable,
official Arm AAPCS64 raw RST fetched with webfetch), `tdd-workflow`,
`verification-loop`, architect call-path challenge, tdd-guide, independent
cpp-reviewer and code-reviewer reviews applied; global configuration unchanged.
Shipwright-NX `ac8b23a` (`CMakeLists.txt:186` `F3DEX_GBI_2`,
`OTRGlobals.cpp:1857,1878,1885`) and libultraship-nx `90af8e5`
(`Fast3dWindow.cpp:213-236`, `interpreter.cpp:5152-5222`,
`gfx_deko3d.cpp:898-899`) cross-checked at the graphics boundary; SSSV
`gfx_submit.cpp:178,227,365` translates 8-byte GBI1 to 16-byte F3DGfx and
calls the same pinned `DrawAndRunGraphicsCommands`; renderer/scheduler/assets
untouched. Out-of-scope same-class `FracIntHelper` (`structs.h:29-42`) is
noted as a hypothesis/hazard for separate work, not fixed and not linked to
any hang.

**Verification.** `build_pos_layout_host_test.py`: canary/ASan **71/0** both;
probe with fixed staged header PASS (7 checks/0, 65,536/0 mismatches);
`test_pos_staging.py` 6/6 (missing, duplicate, mixed, member-order and spacing
drift fail closed); `test_level_staging.py` 5/5; `test_level_all.py` 3/3;
`build_level_compat_test.py` canary/ASan 1254/0; `build_level_loader_host_test.py`
canary 163/0 and ASan 161/0 (INTRO `segment=0 textureBank=6 sourceFovY=75
fovY=75.0 nearClip=5 farClip=7000 animalId=61 primDepth=43`, 8 DMAs, 425
commands, 122 faces, texture hash `0x41F3D46A6CA3B62F`, grid hash
`0x3420907746402BC4`); `build_level_rnc_all_test.py` canary/ASan 2045/0;
`build_first_load_host_test.py` 7/0 + 6/0; `build_dma_reject_host_test.py`
4/0 + 19/0; `test_dispatch_logging_gap.py` PASS; `run_verdict_test.exe`
35/0; `overlay_dispatch_test.exe` 4/0; existing 19 native suites 1,559/0;
`rom_identity_test.exe` 11/0; Python discovery 111 tests OK; HIL offline 80
OK; self-check 31/31. UBSan NOT PERFORMED (MSVC ignores
`/fsanitize=undefined`; no usable host clang/GCC).

**Fresh production candidate (NOT DEPLOYED).**
`out/native/build-m04a-ov2-posfix-s26` (`m04a-ov2-posfix-20261215-s26`, fresh
stage `out/native/staged/sssv-ov2-posfix-s26`, LUS/ImGui fresh stages,
Diagnostic OFF, Overlay2Linked ON): NRO
`C72D801D80F91932AB38345F8F3301919D0DA43DA58A894C090608AFC8E45708`
13,533,240 B; ELF
`D2B6730492BE074F2A0A9974A45CDC7C9D20B80AE9B57E59EA5763D7465AB00D`
33,880,560 B; map
`95D7B5E7078166F5E62A891D2D185FA0A7B17D026AF7DD67B15BFCF39EB11845`
16,472,203 B; NACP `2E7FD5E0F88A100DD4693321802AB2EFF9003807EE331D5DAD5FB7C10B72C950`.
Effective definitions and preprocessor dependency for both ABI targets show
staged `include/structs.h` with the fixed Pos; `nm -u` 0; `audit_link` PASS
bytes=16,282,287; UAM isolation PASS 13/0 (trace absent); `audit_artifact`
full-native PASS errors=0 `nro_bytes=13533240 mapped=0x116e000 rela=638
relr_entries=984 relr_targets=32735`. Logs/audits/evidence under
`out/native/evidence/session26/`. Session-25 and all frozen artifacts remain
unchanged. No deployment, second launch, push, release or milestone closure.

## Next action (one)

With the console reachable again (session-26 `ready --no-reboot --timeout 180`
failed `cannot reach the console: TimeoutError`, `canTransfer=false`; restore
network/power without restarting under D-79) and isolated save cwd
`/switch/sssvnx-hil/`, run exactly one bounded hardware baseline of the
unchanged session-25 production artifact
`out/native/build-m04a-ov2-levelfix-s25/sssvnx-native.nro`
(`BB1D4B2310FE9ABB6A86CC7F7A6575DED4D0B8037CDBB73306B8654AC522BD28`, build
`m04a-ov2-levelfix-20261215-s25`) with `--seconds=60 --stall-seconds=30`,
timeout 90 s, `--no-restore`, no input/ROM/save; trace
`SSSV_NATIVE_OVERLAY load=0 state=linked entry=2`, `SSSV_NATIVE_LEVEL enter
level=36`, DMA tokens, level return/failure, first sticky error, frame
progression and exit. Falsified by a crash, invalid DMA, or stall before
bounded level markers, or by failure to transfer; do not attribute any hang
to `Pos` without evidence and do not deploy the session-26 candidate until
this earlier baseline/failure is observed.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 25 did not touch the
console; session 26 attempted only one non-restarting `ready` probe and did not
deploy, run an application, or restart.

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
