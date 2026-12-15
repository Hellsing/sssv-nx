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
(overlay 2 still open; first link obstacle removed locally), N05 Sprite2D
host proof 200/200 and title-sprite presentation hardware-validated,
N06 host oracle, N07 deferred by owner, **N08 visible/pixel evidence now
captured in-window for the trademark, but named human panel evidence is
NOT OBSERVED and the full first native frame/UI acceptance is not complete;
overlay-2 entry still unlinked.** Open risks: R47, R48, R49, R50 (N08 open).

## Session 21 (2026-12-15, hardware + host)

Starting HEAD `2517b589f234358660920eff27491cd88db882be` clean; pins re-verified
clean (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright ref
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream `a4dbfe40...`). Frozen
production `build-m04a-sprite-prod` NRO `3EEC125E...603C4`, ELF `660992...C593`,
map `69C392...EA9`, manifest `743886...D28`, build log `F16020...5D61`; frozen
shadertrace NRO `7A500461...0C9D` and diag NRO `B4507FF4...C4DE` re-hashed
unchanged. Session-20 raw logs verified against hashes: stdout `448CD74D...CCCAA`,
stderr `B2CF22C8...7BFC`, diag `BC341F...5601`, stale boot `688A9D...4828`.
ECC `search-first` loaded; primary sources checked in pinned checkouts and online
GitHub raw (`Shipwright-NX/soh/src/code/code_800FC620.c` at `ac8b23a`,
`libultraship-nx/src/fast/backends/gfx_deko3d.cpp` at `90af8e5`).

**Hardware observation (unchanged production build).** New observer
`tools/hil/observe_trademark.py` (`eligible(text, run_id)` exact predicate,
one-shot callback requiring marker_seen + unused flag + eligible, fresh log
termination recheck, short temp client timeout restored in finally, guarded
`client.save_screenshot(force=False)`, local capture error handling) and thin
launcher `tools/hil/trademark_run.py` calling the existing
`run_nxlink(conditional=observe)` under `hil.device_lock("nxlink-run")` with
the same `hil.new_run_id("nxlink")`; no fork/second operator/NRO change.
TDD RED `53797a5` -> GREEN `1cd3717`; 9 observer tests (replay on growing
prefixes of actual session-20 stdout plus partial/stale/late/duplicate/error/exit
fake-client cases), HIL offline 80 OK, self-check 31/31.

One preflight `ready --no-reboot --timeout 180` (`recovery-20261215-115919-qswj`):
ok=true, canTransfer=true, state=sphaira-visible, restartAuthorized=false,
uptime 76,798 s. One bounded run `nxlink-20261215-115924-r7ga` (remote
`/switch/sssvnx-hil/sssvnx-native-sprite.nro`, on-card SHA matched, args
`--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`,
timeout 90 s, `ensure=false`, `restore=false`, `input_plan=None`): nxlink exit 0,
timedOut=false, processLeaked=false, elapsed 9,896.68 ms, inputCleared=true,
verdict FAIL `overlay2-not-linked`, `SSSV_NATIVE_APP_EXIT status=clean` (exact
`APP_EXIT=clean` is PASS-only and absent; `restore=false` skips post-exit
capture so `post_exit_screenshot` NOT_PERFORMED). Logs: stdout 44,720 B
`9EE2C1F14C5CF115F5DC995478A075190218D38B3EDDEBCD0D1F33F4DEB3C61A`,
stderr 26 B `B2CF22C8B53F1D41222A72A5B608ED0EA0157162E85DFFF9698B5A5865607BFC`;
fresh `native-diag.log` 3,757 B
`685B1FB7E9B3F068A38B41366A91EB2F78BB2B2D0B470A158C35F505D0F25087` (68 lines,
ends VERDICT FAIL); retrieved `native-boot.log` was stale session-19
`688A9D...4828` (early-boot diag OFF). 262 accepted/translated/executed/presented
frames; 238 sprite frames seq 11..248/job seq 10..247; no 10 s PROGRESS because
the clean exit preceded cadence; no crash/fatal.

Observer timing: eligible frame 13/seq 12 at 4,323.08 ms; request 4,325.08 ms
(11:59:28Z), return 5,960.83 ms (11:59:30Z), temp timeout 5.0 s restored to
15 s, `force=False`, guard not refused. Capture
`out/hil/runs/nxlink-20261215-115924-r7ga/trademark-115930-382246.jpg`
173,290 B 1280x720 SHA-256
`9EF35451D619B5401569B1B1AB4CF7693FCB93FC9981CF3F9689C236CDBE018D`. Latest
frame before request 13; 235 subsequent presented frames 14..248 logged; no
exact frame assigned to the asynchronous JPEG. Source verified:
`sssv.us.yaml:3973` (`img/menu/trademark`, ROM `0x698340`, 320x240 RGBA16),
`overlay1_6384F0.c:544` unpack, `:891-922` counter/fade/scissor
`(8,8)-(312,232)`. Comparison with local extraction
`out/native/evidence/session16-analysis/menu_trademark.bin` (bilinear 3x
pillarbox + scissor, allowing JPEG): full-frame MAE 1.537, RMSE 4.459,
correlation 0.99683; non-dark bbox `(193,24)-(1095,695)` equals mapped reference
bbox; 99.995% outside scissor <=8 dark; 92,293 JPEG colors vs 1,486 source.
Credible visible-title evidence obtained; **named human panel evidence NOT
OBSERVED — formal acceptance still pending.** Cleanup: status uptime 76,867 s
(continuous 76,798->76,867 s), battery 73%, FW 22.5.0/AMS 1.12.2/
sys-autopilot 1.6.0, lock absent, port 28771 free, nxlink gone; final guarded
non-forced screenshot returned `0xe0ce` (foreground unverified; not restart
authority); no close-app (app exited cleanly), no restart/input/ROM/save/cache
change; isolated `/switch/sssvnx-hil/` preserved saves (R48 open); newest
crash/fatal mtime 1796973392 unchanged.

**Overlay transition/local investigation.** Source + architect review traced
overlay1 `:912-922` (counter >260 -> 761 -> `D_80152E90=0`, `gOverlayState=4`,
`gAttractModeState=10`) -> `thread6.c:267-296` (state 4 -> 2, after 3 frames
`D_80152E98=1`, `load_overlay(0)`) -> `overlay_dispatch.h`/`libultra_compat.c`
(ID 0 -> overlay 2) -> `overlay2_6A6500.c:61-64` (`D_80152E98==1` calls
`func_8038FD74_7A1424`) -> `overlay2_7A0DA0.c:437-441` (`gAttractModeState==10`
-> `load_intro()` -> `gGameState.level = DMA_INTRO` (`levels.h:41`=36)).
Statical reachability confirmed; entry call unexecuted in the failing run
because `overlay2-not-linked` fires before call. Shipwright `code_800FC620.c:23`
`Overlay_Load` is a no-op with static host objects; SSSV N64 loader DMA-reloads
overlay text/data/rodata and `bzero`s BSS on every load, while native staged
`main_7770.c` disables DMA/bzero: overlay `.data/.rodata/.bss` initialize once
at process load and persistent overlay state is not reset on re-entry.

**ON cross-build + first obstacle.** `build_native.ps1` gained
`-Overlay2Linked` and explicit `-GameStageDir/-LusStageDir/-ImGuiStageDir`
(default overlay OFF). Fresh isolated ON cross-build:
`out/native/build-m04a-ov2` with fresh stages `out/native/staged/sssv-ov2`,
`out/native/deps/lus-staged-ov2`, `out/native/deps/imgui-staged-ov2` (seeded
from existing ImGui clone), build id `m04a-ov2-link-20261215`, LinkGame+Overlay2
ON, Ninja/devkitA64. Effective define verified in `compile_commands.json` and
object: `libultra_compat.c.obj` has `bl func_80294E50_6A6500` at
`sssv_native_overlay_frame+0x40` (overlay1 path +0x28). First link failed:
**215 unique unresolved / 619 references** (`out/native/evidence/session21/`,
before log SHA `2410208944...BBC`, map `E7C57C50...BE257`, cref map
`72F38763...9B51EB9B`); `nm -A`/readelf/`--cref`/`--trace-symbol` show
`terminal_background.c.obj` U for `D_803B6310_7C79C0`, `gTerminalFadeStep`,
`gTerminalPhase`, `gTerminalTransitionCounter`, `D_803B58E0_7C6F90`.
Ownership of the first group is pinned raw
`asm/data/7C79C0.data.s` (not C data files), `sssv.us.ld:7469-7470`,
`sssv.us.yaml:4180-4181`, `symbol_addrs.us.txt:1928-1930`: types/offsets
u16@0 size4 slot, s16@4, u8@8, u8@12, total 16 bytes, padding spans
`(2,4),(6,8),(9,12),(13,16)`. Not archive ordering/local symbols; raw
`asm/data/*.s` is excluded from the native source set (native links 637 generated
`src.us/data/*.c`); OFF `nm -u=0` is not evidence for ON.

First verified obstacle removed locally: new `gen_standalone_data.py` parses the
pinned asm, fails closed on label/offset/overlap/drift, decodes BE fields into
typed writable C definitions plus explicit padding, generated into the ON build
stage only (`src/sssvnx_terminal_data_7C79C0.c`); no unknown zero-fill or
hardcoded ROM values. `stage_game_sources.py --overlay2-linked` emits it;
CMake adds it with `-fno-toplevel-reorder` only when ON. Target object
`nm -n -S`: symbols at 0,2,4,6,8,9,12,13 (fields 0,4,8,12 sizes 2,2,1,1; pads
2,6,9,13), section size 0x10, bytes all zero (actual pinned values). Synthetic
nonzero/signed/padded fixtures tested (`test_overlay2_staging.py` 6 emitter tests;
host C fixture writable PASS; target compile exact layout verified). After local
fix rebuilt ON with same build dir/config: **215 -> 211 unique, 619 -> 589 refs,
removed exactly the four symbols, none added** (after log SHA
`3E98CFF1...0BB1`); link still fails. Remaining blockers exact: 211 unique =
144 raw data/global symbols + 66 `__7D...Segment*` link symbols + 1 binary asset
symbol `D_010084A0_41D70_bin`; next direct overlay-2 group is
`D_803B58E0_7C6F90` (`asm/data/7C6F90.data.s`, 2 refs in
`terminal_background.c.obj`) plus other raw asm data groups/segment symbols.
No ON NRO/ELF produced; no deployment of any Overlay-2 build.

**R47/R49 + remaining BASE wrappers.** `text_compat.c`: every successful decode
clears full `msg_offsets` table; zero-message success installs EOM at `data[0]`
(not `data[1+]`). `text_compat_test` RED 80/4 -> GREEN 80/0 with canaries,
200 vs 201 offsets, 6000+32 -> 6016 words vs 6000+34 -> 6017 words, malformed
rollback, signed s16. Staged `main_78F0.c` and staged `include/functions.h`
take `msg_offsets_count, data_capacity`; all 8 callers in
overlay1_6384F0/overlay1_63C660/overlay2_7A0DA0/ui_main_menu pass 350/7000
(`D_8022E3F0`) or 200/0x1780 (`D_803F3330`/`D_803F34C0`) by destination;
UnpackRNC failure/clear loops bounded by capacity; scorpion.c declarations
guarded. BASE wrappers at overlay2_7A0DA0.c:2385 and ui_main_menu.c:1340
removed under per-function exact-match guards preserving coordinate units
(overlay2 passes 4x coords directly; UI uses `p_screen_x * 4`). Full host:
45 Python tests OK (including 9 `test_overlay2_staging`), HIL offline 80 OK,
self-check 31/31, 19 native suites **1,559/0** (`sprite2d_path_test` 220/0,
`text_compat_test` 80/0). Frozen production artifact audit PASS
(`m04a-sprite-prod-20261215`, relr 804/30,893, `nm -u` 0). **OFF regression:** fresh isolated cross-build `out/native/build-m04a-ov2-off-reg`
(`m04a-ov2-off-reg-20261215`, LinkGame ON, Overlay2 OFF, fresh stages
`sssv-ov2-off`/`lus-staged-ov2-off`/`imgui-staged-ov2-off`, no
`-DSSSVNX_NATIVE_OVERLAY2_LINKED=1`, no standalone data file in OFF stage)
succeeded exit 0: NRO `CB3C4E6BD3E32FEB334C4B520BB6B628F06B388E0E9592D63FE1916DD606B09B`
12,341,304 B; ELF `3F7861F81EEF8352D414B30F2BE0D486746AFE1982497FDC5777888725C28E0E`
26,960,848 B; map `21D65037F9198339E9B6A15581167EBA6F38A92C72368F5B58E45C9BA598BFEC`
14,742,577 B; link audit PASS bytes 14,577,843; UAM isolation audit PASS
13/0; artifact audit PASS errors=0 `mapped=0xf79000 rela=74 relr=804/30,893`;
`nm -u` 0; NOT DEPLOYED. Final code-reviewer re-review: APPROVE (no blocker;
fixes commit `835b299`: canary buffer 352, out/-confined stage dirs in
build_native.ps1/stage_game_sources.py/stage_imgui.py, observer record OSError
handling). N08/R47/R48/R49/R50 remain OPEN; no runtime safety claim
from the failed link; no push/release/milestone closure.

## Next action (one)

Extend the ON local staging from the verified pinned raw asm data source for
the next real missing group `D_803B58E0_7C6F90` (and then the remaining raw
`asm/data/*.s` groups/`__7D...Segment*` linker symbols) using typed writable
generation with fail-closed layout checks, then rebuild the isolated ON
cross-build and recapture unresolved unique/reference counts; prediction:
unresolved unique drops below 211 and the next concrete missing group surfaces,
falsified if the count does not drop or the symbol ownership/diagnostic
classification disagrees. Do not deploy any Overlay-2 build; formal N08
acceptance still needs named human panel evidence of the trademark capture.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground
NRO via the verified non-restarting `close-app` path. Session 21 used
`ready --no-reboot --timeout 180` (`ok=true`, `canTransfer=true`,
`restartAuthorized=false`), one bounded nxlink run with
`restore=false`, no close-app because the app exited cleanly, and **no
restart was performed** (uptime continuous 76,798 -> 76,867 s; later status
77,697 s, newest crash/fatal mtime unchanged).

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
