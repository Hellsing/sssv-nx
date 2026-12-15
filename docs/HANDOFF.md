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
DONE on the host 2026-12-15 (session 23)**. Session 24 (host-only) proved a
concrete out-of-bounds write in the first Overlay-2 load path of the session-23
ON artifact (`gWaterTextureBuffer[2000]` receiving the 0x2200-byte `img_water`
DMA), so **hardware validation was withheld / NOT PERFORMED**. The proven
first-load defect is fixed only in a separate production-fix build; a separate
diagnostics-only build with corrected Overlay-2 markers was also built and
audited. Neither build is deployed. N05 Sprite2D host proof 200/200 and
title-sprite presentation hardware-validated; N06 host oracle; N07 deferred by
owner; N08 visible/pixel evidence for the trademark captured in-window but
named human panel evidence NOT OBSERVED and no Overlay-2 hardware run exists.
Open risks: R47, R48, R49, R50 (N08 open).

## Session 24 (2026-12-15, host-only; hardware run withheld; no deployment/restart)

Starting HEAD `3ecdd0f8f0ddc4e5d118021d1faaf62767a49803` clean. Pins verified
clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`; session-23/frozen artifacts
re-hashed unchanged. Frozen candidate `out/native/build-m04a-ov2-s23a`
(build `m04a-ov2-20261215-s23`, NRO
`DA835166C03C9ED9696C222BC6668F2320A9580021A43C8D5A84CD01F606D73A` 13,516,856 B;
ELF `27FF177B11A6FC1A22325C504D52FB0F152000D09A4B716D0BB5E8ED07AC1035`
33,787,984 B; map `4E171032F1948C1FE29D0474E2DF50D4718E7E042F4B493D46278962B72F1831`
16,458,540 B) still carries staged `variables.us.h` `gWaterTextureBuffer[2000]`,
no staged `src.us/buffers/images.c`, zero `SSSVNX_NATIVE_DIAGNOSTIC` definitions
and 12 `SSSVNX_NATIVE_OVERLAY2_LINKED` definitions.

**Proven unsafe first-load write (candidate s23a).** Real staged
`sssv/init.c` `load_water_texture()` computes
`_img_waterSegmentRomEnd - _img_waterSegmentRomStart = 0x546BC0-0x5449C0 =
0x2200` (8704 B) and copies it to `gWaterTextureBuffer`, declared `u8[2000]`
(`0x7d0`). Overflow = `0x1a30` (6704) bytes. The ELF places
`gWaterTextureBuffer` at `0xfbc570` size `0x7d0` immediately before
`D_800BA760` (`TEXTURES_BASE_ADDRESS`) at `0xfbcd40` size `0x224c0`, so the DMA
overwrites `D_800BA760[0..0x1a30)`. `D_800DD3F0`/`D_800DE390` are before
`gWaterTextureBuffer` in the native link layout (GCC emitted `images.c` BSS in
reverse source order) and are not touched by this write; N64 source order
placed them after it (`0x7d0+0xfa0+0xa90=0x2200`). The old staged assert
compared against `sizeof(WaterTexture)` (extern `u8[0x2200]`), and
`dma_read`/`sssv_dma_transfer` checks only ROM bounds before `memcpy`. This is
concrete OOB write/UB and wrong-object corruption; a causal link to the prior
hardware hang is **not** proven (water reads stay contiguous and the menu path
may overwrite `D_800BA760` soon after). TDD RED `29710cd` reproduces with
canary (checks=7 failures=1, delta=2000, dma_bytes=8704) and MSVC ASan
(`global-buffer-overflow WRITE of size 8704 0 bytes after global variable
'gWaterTextureBuffer' defined in images.c size 2000`). TDD GREEN `7c896d1`
stages `buffers/images.c` and `include/variables.us.h` with
`gWaterTextureBuffer[0x2200]`, binds the staged `init.c` assert to
`sizeof(gWaterTextureBuffer)`, adds CMake mandatory staged-source and staging
drift guards; GREEN canary checks=7/0 (delta=8704) and ASan checks=6/0. UBSan
NOT PERFORMED (MSVC ignores `/fsanitize=undefined`; no host clang/gcc).

**Additional proven later-path defect (not fixed).** `load_level_data(DMA_INTRO=36)`
`.dat` payloads are big-endian (BE); native LE reads of the first INTRO section
(tag 12 `.dat`, 160 B) give `textureBank` BE 6 / LE low byte 0 and counts
`.cmd` 4252 vs 39952, `.cob/.can` 7 vs 1792, `.rng/.paf` 1 vs 256, `.cam` 3 vs
768, type15 1 vs 256. `load_level_texture_data(u8 bank=0, u8 level=0)` does
`level--` -> 255 -> LUT index 510 past the 82-pointer table -> reads `0xc87030`
and issues invalid DMA (`dev=0x01380138`, `bytes=0xF8C8F8C8`) -> giant memset.
`copy_or_extract` claims swap but does raw `memcpy`/`UnpackRNC`; `svle` packs
big-endian. This is a separate later path after the first init sequence, not
claimed executed before the water overflow and not fixed in session 24.

**Corrected overlay-2 marker semantics.** `overlay_dispatch.h` maps runtime ID
1 to Overlay 1 and ID 0 to Overlay 2 (entry 2). `sssv_native_overlay_load(0)`
emits `SSSV_NATIVE_OVERLAY load=0 state=linked entry=2`; optional staged
`main_7770.c` emits `SSSV_NATIVE overlay=0 linked=native`. The session-23
expectations `SSSV_NATIVE overlay=2 linked=native` and
`OVERLAY_FRAME enter id=2` are **impossible** and are corrected in
`PROGRESS.md`/milestone handoff. `libultra_compat.c` uses process-wide static
one-shots `g_overlayFrameLoggedEnter`/`Return`; the first Overlay-1 menu frame
consumes them, so later ID 0 calls emit no `enter id=0`/`return id=0`. Host
regression `test_dispatch_logging_gap.py` calls the actual extracted dispatch
for sequence `1,1,0,0`: `CALLS menu=2 game=2`, only id=1 enter/return in
production; diagnostic build adds one-shot `SSSV_NATIVE_OVERLAY2 callee_return`
once. Overlay-2 transition source evidence: `overlay1_6384F0.c` title timer
`D_80299E08` sets `D_80152E90=0`, `gOverlayState=4`, `gAttractModeState=10`;
`thread6.c` `phi_s1==3` sets `D_80152E98=1` and calls `load_overlay(0)`;
`thread7` calls `sssv_native_overlay_frame(D_80152E90)`; staged
`overlay2_6A6500.c:61` sees `D_80152E98==1` and calls
`func_8038FD74_7A1424` -> lang33 text -> generate_stars ->
load_ingame_objects -> load_water_texture -> load_intro (DMA_INTRO=36).
Checked safe on that first sequence: lang33 compressed 11,664 <= scratch
14,000, decompressed 38,088 <= `D_80235410[40400]`, language 2 offset 4984 /
215 messages / 4002 s16 <= caps 350/7000; `generate_stars` writes 180/1024
Star entries; `load_ingame_objects` 286,400 <= `gfxdlist[320000]`; no proven
32-bit N64-token-as-pointer defect in the transition. Diagnostic-only commit
`18cb847` adds guarded one-shot `callee_enter`/`init_return`/`callee_return`
and sequence-correlated `OVERLAY2_GFX_SUBMIT/DEQUEUED/DRAW/PRESENT` markers;
production preprocessor/markers are unchanged and confirmed absent from the
production-fix ELF/NRO.

**Session-24 builds (not deployed).**
- Separate production-fix build `out/native/build-m04a-ov2-waterfix-s24`
  (`m04a-ov2-waterfix-20261215-s24`, `SSSVNX_NATIVE_DIAGNOSTIC=OFF`,
  `OVERLAY2_LINKED=ON`): NRO
  `371B144A4D3EE21B3072CF4277E2356B21B33227337ACEBC0C3EB84220074353` 13,516,856 B;
  ELF `7CD00B2E981CA6E818C61DE8EAEB4340ABCD40A7388DA682B43FBDCD92A7D1CF`
  33,792,912 B; map
  `A8F8EC2C22C728505F87FE35F7A82609C15370E4F349D1DEBA9AA5FE01AB2F84`
  16,458,916 B; NACP `2E7FD5E0...C950`. ELF `gWaterTextureBuffer` size
  `0x2200` at `0xfbc570`, `D_800BA760` at `0xfbe770`; zero
  `SSSV_NATIVE_OVERLAY2`/`OVERLAY2_GFX_*` marker strings; `audit_link` PASS
  bytes=16,269,187; UAM isolation PASS 13/0 (trace absent); `audit_artifact
  --profile full-native` PASS errors=0 `nro_bytes=13516856 mapped=0x1164000
  rela=638 relr_entries=984 relr_targets=32735`; `nm -u` 0.
- Separate diagnostics-only build `out/native/build-m04a-ov2-diags24`
  (`m04a-ov2-diag-20261215-s24`, `SSSVNX_NATIVE_DIAGNOSTIC=ON`,
  `OVERLAY2_LINKED=ON`; first fresh attempt hit a transient devkitA64
  `cc1plus` ICE on `ControlDeck.cpp`, incremental rebuild without source change
  succeeded, both logs preserved): NRO
  `3DED3FF833DF0BC8492C8C7EAF21C5FD94B0E8DFDCEAC383C6BB49CF19706B30` 13,525,048 B;
  ELF `4A641D844A41452F91D72F974C9065558D9211D4E8528E55C83262A72D026998`
  34,346,272 B; map
  `6001BA715A80B3E8874D4EE4E7F7567D92834693596FA0F48169C2CD110FEC27`
  16,469,232 B; NACP `A35F1E24...0242`. ELF `gWaterTextureBuffer` size
  `0x2200` at `0xfbe590`, `D_800BA760` at `0xfc0790`; 7
  `SSSV_NATIVE_OVERLAY2`/GFX marker strings present; `audit_link` PASS
  bytes=16,279,459; UAM isolation PASS 13/0 (trace present); `audit_artifact`
  PASS errors=0 `nro_bytes=13525048 mapped=0x1166000 rela=638 relr_entries=984
  relr_targets=32735`; `nm -u` 0.

**Tests/evidence.** Python discovery **97 OK**; `first_load_host_test` PASS
canary 7/0 + ASan 6/0; `test_dispatch_logging_gap.py` PASS; existing 19 native
suites **1,559/0**; `rom_identity_test` 11/0; `overlay2_consumer_host_test`
473/0; Dan host harness 4,697/0; offline HIL **80 OK**; self-check **31/31**.
Logs under `out/native/evidence/session24/`. Hardware run **NOT PERFORMED /
WITHHELD** (no `ready`, no nxlink-run, no run ID, no console interaction or
restart); evidence is host/offline only.

## Next action (one)

Run one offline host reproduction of the next proven hazard — the Overlay-2
`load_level_data` `.dat` big-endian decode — against the real staged consumer
with canaries and MSVC ASan (no hardware, no deployment, no changes outside
test/fix scope): drive the first INTRO `.dat` payload through
`load_level_data_sections`/`load_level_texture_data` and predict the observed
`textureBank=0`/`level -> 255`/LUT index 510 OOB read (`0xc87030` bytes) and
invalid DMA (`dev=0x01380138`, `bytes=0xF8C8F8C8`) or an earlier fail-closed
guard; falsified if the actual staged consumer bounds/validates bank/level and
returns a safe failure without OOB read, LUT escape or invalid DMA. Do not
deploy either session-24 build; hardware validation remains withheld until the
proven unsafe accesses are closed and separately authorized. Never restart
under D-79.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 24 did not touch the
console; no deployment, hardware run, or restart was performed.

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
