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

M04A status: N01/N02/N03 host-complete, N04 asset/address closure still open
(overlay-2 ON link now fails at **112 unique unresolved names / 453
references**, down from 211/589; remaining 112 are grouped by 15 pinned
`asm/data` owner files), N05 Sprite2D host proof 200/200 and title-sprite
presentation hardware-validated, N06 host oracle, N07 deferred by owner,
N08 visible/pixel evidence for the trademark captured in-window but named
human panel evidence NOT OBSERVED and overlay-2 entry still unlinked. Open
risks: R47, R48, R49, R50 (N08 open).

## Session 22 (2026-12-15, host-only; no console access/deployment/restart)

Starting HEAD `eadaa384dab2449e51cea2846e940acdcba21d23` clean; compared equal
to the requested baseline (no newer work). Pins re-verified clean:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`,
Shipwright `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`; frozen artifacts re-hashed
unchanged (sprite-prod NRO `3EEC125E...603C4`, ELF `660992...C593`, map
`69C392...EA9`; shadertrace `7A500461...0C9D`; sprite-diag `B4507FF4...C4DE`;
uamiso-prod `2BB30D...8955`; uamiso-diag `8D8EB5...7D88`).

ECC used: `search-first` loaded, local pinned-tree search plus primary GitHub
raw checks (Shipwright `AnimationFactory.cpp` `ac8b23a`, `mkst/sssv` `dan.c`
`1ed404c`); architect ownership/lifetime trace; tdd-guide wrote RED suite;
cpp-reviewer ABI/bounds/relocation review; code-reviewer final diff review;
verification-loop applied manually for ON/OFF comparison.

**Baseline ON and exact failure set (verified).** Fresh isolated ON command:

```
build_native.ps1 -Fresh -LinkGame -Overlay2Linked `
  -BuildId m04a-ov2-link-20261215-s22a `
  -BuildDir out/native/build-m04a-ov2-s22a `
  -GameStageDir out/native/staged/sssv-ov2-s22a `
  -LusStageDir out/native/deps/lus-staged-ov2-s22a `
  -ImGuiStageDir out/native/deps/imgui-staged-ov2-s22a `
  -Seed out/native/deps/imgui-staged/imgui-src
```

Link failed exit 1: **211 unique / 589 references**, log `58AE1155...929C`,
exact set/counts equal session-21 after log `3E98CFF1...0BB1`; session-21
recorded hashes re-verified (before log `2410208944...5BBC`, map
`E7C57C50...BE257`, cref map `72F38763...9B51EB9B`; no post-fix map exists
because link fails). Effective `SSSVNX_NATIVE_OVERLAY2_LINKED=1` in
`compile_commands.json`; `libultra_compat.c.obj` has `bl func_80294E50_6A6500`
at `sssv_native_overlay_frame+0x40`. Local sorted inventory
`out/native/evidence/session22/inventory_on_baseline.tsv` (name, refs,
referring objects, category, provider/owner, source interval, reason);
residual 112 grouped by owning asm file in
`inventory_remaining_groups.txt` (15 groups; gorilla 20, kangaroo 16,
polar_bear 15, overlay2_707310 12, evo 11, scorpion 9, ...). Archive
per-object `nm -A -u` had 2,951 unique/6,492 lines vs 211/589 final link
(2,740 resolved before final link).

**Dan clip group.** Joined `dan.h` 91–134 / 273–308 with YAML, `symbol_addrs`
1248–1281, generated ld and current-build `rom_assets.json`: all 33
identities/offsets valid and ROM/VRAM offset equality holds; clips 13 and 21
both `0x803FE52C` but distinct `D_803FE52C_7D6DDC`/`_7D9ECC`. First two rigs
provided by `7D1AD0.c.obj`/`7D2F50.c.obj`; other 31 raw. Intersected exactly
66 `__7D...SegmentStart/DataEnd` + 31 raw `RigAnimation` names. New
`switch/native/tools/gen_dan_data.py`: validates N64 in-segment rig (BE s16
leading, 10x8-byte descriptors at +4, segment-relative pointers, alignment/
bounds/count/null/header-overlap/sharing, clip/offset errors), verifies both C
controls keyframe-for-keyframe, checks leading==count-sum all 33, emits 31
typed native `RigAnimation` + static owned keyframe arrays and one asm unit
with two BSS banks (`0x1480`/`0x840`) + 66 section-relative aliases (no
absolute N64 RAM addresses). `stage_game_sources.py` stages `dan.c` and a
declaration-compatible `dan.h` (33 scalar externs + `&` ClipData table refs;
clip/sfx/selection logic otherwise unchanged). devkitA64 ABI probe rc=0:
`offsetof(RigAnimation,boneTrack)=8`, `sizeof(BoneTrack)=16`,
`sizeof(RigKeyframe)=14`, ten tracks=0xA8; ABI asserts added. Target objects:
`VERIFY_DAN_TARGET checks=742 failures=0` (31 rigs size 0xA8; 66 aliases in
`.bss.sssvnx_dan_banks` size 0x1cc0 align 16; `dan.c.obj` 165
`R_AARCH64_ABS64` five-field table relocs). Focused host harness
(`switch/native/tests/build_dan_host_test.py`, test-only doubles): **RESULT
PASS checks=4697 failures=0** for exact `func_80397734_7A8DE4(10,0)`, slot
offsets 0/23/10, both banks, clips 13/21, repeated loads, long-then-short
transfers with canaries, signed extremes, null tracks, fixed 10-track loop.
Host-only; no claim the menu call ran on hardware; separate attract-state 10
`load_intro` at overlay2_7A0DA0.c:438 remains untested.

**Independent data cases.** `D_803B58E0_7C6F90`: extent 0x440 = 68
`struct107` rows (7 signed s16, stride 0x0E) `0x3B8` + explicit 0x88 verified
remainder; YAML/ld boundaries checked; `gen_standalone_data.py` extended
(`--group 7C6F90`) with typed `struct107[68]` + remainder array; rows match
pinned `behaviours.c`; target object symbol 0x3B8 + remainder 0x88 in 0x440
section align 2. `D_010084A0_41D70_bin`: `[0x41D70,0x43DA0)` = 0x2030 bytes,
VMA 0x010084A0, `overlay2_6AE5A0.c:1175` uses `frame*0xAB8` (frames 0..2 =
0x2028 + 8 zero tail); ON-only whitelisted aligned blob/manifest/registration
in `gen_rom_segments.py --overlay2-linked` + `gen_game_assets.py`; object
bytes equal verified ROM slice (`A09D068D...B550`). CMake consumes current
build `rom_assets.json` after `gen_rom_segments.py` succeeds; all new inputs
in configure deps; deterministic stage hashes recorded in
`out/native/evidence/session22/final-evidence.txt`.

**Exact relink sets.** 211/589 -> **114/459** (removed exactly 66 RAM +31 rig
=97; added 0; refs unchanged; log `5A8BEE95...E3D`) -> **113/457** (removed
exactly `D_803B58E0_7C6F90`; added 0; log `60A57E72...DFD`) -> **112/453**
(removed exactly `D_010084A0_41D70_bin`; added 0; log `4BFF3EB7...22B`).
Final 112 = baseline 112 raw data/global exactly. Map object diff: three new
generated objects, zero discarded objects. ON link still fails; no ON
ELF/NRO/link/artifact audit.

**Tests/audits and OFF.** TDD RED `f9f9138` -> GREEN; Python **79 OK** (45+34),
existing 19 native host suites **1,559/0**, Dan host harness **4,697/0**,
offline HIL **80 OK**, self-check **31/31**. Fresh isolated OFF regression
`out/native/build-m04a-ov2-off-reg-s22` (`m04a-off-reg-20261215-s22`, fresh
stages `sssv-ov2-off-reg-s22`/`lus-staged-ov2-off-reg-s22`/
`imgui-staged-ov2-off-reg-s22`, Overlay2 OFF) exit 0: NRO
`9E667A0AADCF6F4EE089AA7B9716E0E843117DE4F71D9BBFDDC9C5A84118BC54`
12,341,304 B; ELF `6FF98AB2D67D1293CF28E2992796FD2F838C4B0B7FCA0BCE1EA5A7015F4DD995`
26,961,256 B; map `3A6579CE3A173C74878FC07049397570A24C44A22C8B0A116019EDDA62C63FDD`
14,742,881 B; link audit PASS map bytes 14,578,148; UAM isolation PASS 13/0
(slots 0x6b6860/0x6b6880); artifact audit full-native PASS errors=0
`mapped=0xf79000 rela=74 relr=804/30,893`; `nm -u` 0; OFF stage has no ON
Dan generated C/ram, 7C6F90 file, bin blob or overlay2 define. N08/human
acceptance/R47–R50 remain open; no push/release.

## Next action (one)

Implement the next whole residual raw-data owner group
`asm/data/sssv/animals/gorilla.data.s` (20 unresolved symbols) through the
same fail-closed typed writable generation and fresh ON restage/relink.
Prediction: unresolved unique 112 -> 92 and references 453 -> 307, removing
exactly those 20 names with no added names. Falsified if the removed set
differs, any new name appears, or symbol ownership/provider evidence disagrees.
Do not deploy any Overlay-2 build; formal N08 acceptance still needs named
human panel evidence of the trademark capture.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 22 did not touch the
console; no restart was performed.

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
