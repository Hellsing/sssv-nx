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
DONE on the host 2026-12-15 (session 23)**. Session 24 (host-only) fixed the
proven `gWaterTextureBuffer` img_water overflow in separate production and
diagnostic builds. **Session 25 (host-only) closed the serialized level-data
boundary and DMA rejection defects**: the `.dat` big-endian decode, LUT
bank/level bounds, chunk framing/capacities, gfxspecific capacity `0x9C40`,
command copy size, bounded RNC Method-1 decoder, and rejected-DMA unbounded
write are fixed and host-verified with canaries/MSVC ASan. Fresh production
and diagnostic session-25 builds were built and audited; **neither is
deployed** and **no hardware/console interaction occurred**. N08 visible/pixel
evidence for the trademark was captured in-window in session 21, but named
human panel evidence is NOT OBSERVED and no Overlay-2 hardware run exists.
Open risks: R47, R48, R49, R50, R51, R52, R53 (N08 open; hardware level validation NOT PERFORMED).

## Session 25 (2026-12-15, host-only; no deployment/restart)

Starting HEAD `6ebf2719bdafe117dd9b7146af04e8408f4db820` clean. Pins verified
clean: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`; verified ROM SHA-256
`B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`; frozen
session-24/s23a/sprite/shadertrace artifacts re-hashed unchanged.

**Confirmed defects and fixes.** Red reproducers `bcf1487` and `8d7f006`
proved (a) rejected DMA memset 4096 bytes over a 16-byte destination (canary
guard byte 0 + MSVC ASan `global-buffer-overflow WRITE` at `dma_contract.c:24`)
and (b) INTRO `.dat` native-endian reads (`textureBank=0`, `sourceFovY=19200`,
`nearClip=1280`, `farClip=22555`, LUT index 510 OOB -> ASan read at
`overlay2_72C680.c:354`). Green `e61a03b` removes the rejection write while
keeps exactly one completion/failure accounting; green `b090e6f` adds
`switch/native/compat/sssvnx_level.h` and `switch/native/src/level_compat.c`
plus staged bounded `overlay2_72C680.c`, `core/rnc.c` bounded Method-1 entry,
`buffers/gfxspecific.c[0x9C40]`, function/header/declaration updates,
`sssv_native_level_fail` sticky reporting, ABI asserts and CMake wiring. The
boundary decodes 24 defined BE16 `.dat` fields over 0xA0 bytes while preserving
opaque bytes and runtime fields; validates chunk framing, per-section exact
lengths/counts, command union endianness, `.paf` 64/1100 capacity and pad,
`.geo` 24 cell ends + 4-byte zero tail, `.cam`, type14/15, texture bank/level
LUT mapping (including the jungle 21-slot biome mipmap overflow into the
enclosing `D_800BA760` capacity), and all RNC input/output/backref/Huffman
bounds. `.cmd` copies/decodes exact `(byte_count-2)` bytes into the 1666×10
table and `gfxspecific` covers the max `0x9990` levelObjects span.

**Verification.** `build_level_compat_test.py`: canary/ASan 1254/0;
`build_level_loader_host_test.py`: canary 163/0, ASan 161/0 (INTRO values
`segment=0 textureBank=6 sourceFovY=75 fovY=75.0 nearClip=5 farClip=7000
animalId=61 primDepth=43`; 8 DMA calls; 425 commands; 122 faces; texture hash
`0x41F3D46A6CA3B62F`; grid hash `0x3420907746402BC4`; malformed raw streams
fail closed with exact reasons and no invalid DMA); `build_level_rnc_all_test.py`:
508 unique verified-ROM RNC blobs (36 outer, 504 inner, 98 textures + model
collision; 2,644,315 B), canary and ASan 2045/0; `test_level_all.py` 3/3 and
`test_level_staging.py` 5/5; Python discovery 105 tests OK; existing 19 native
suites 1,559/0; `rom_identity_test` 11/0; `first_load_host_test` canary 7/0 +
ASan 6/0; `dma_reject_host_test` canary 4/0 + ASan 19/0;
`test_dispatch_logging_gap.py` PASS; overlay2 consumer 473/0; Dan host 4,697/0;
HIL offline 80 OK; self-check 31/31. UBSan NOT PERFORMED (MSVC ignores
`/fsanitize=undefined`; no host clang/gcc).

**Post-review hardening (`889e01a`).** Independent reviews found and this
follow-up fixed the `.cob` reference boundary (`>` not `>=` so `cmds[count]`
is one-past rejected while valid last-command boundaries pass), exact
per-slot texture capacities/offsets, `.geo` max-face bound, `.can`/`.cob`
count/id/cmdIndex and spawn-NULL guards, `.joi`/`.cha` reference bounds,
command semantic index checks (including animal command ids), type15 host
count writeback, bounded RNC lookahead clamped to compressed size, complete
LevelConfig field ABI asserts, shared failure helper, and expanded malformed
host fixtures. Residual downstream consumer/caller risks are tracked as R52/R53.

**Post-review hardening (`889e01a`).** Independent reviews found and this
follow-up fixed the `.cob` reference boundary (`>` not `>=` so `cmds[count]`
is one-past rejected while valid last-command boundaries pass), exact
per-slot texture capacities/offsets, `.geo` max-face bound, `.can`/`.cob`
count/id/cmdIndex and spawn-NULL guards, `.joi`/`.cha` reference bounds,
command semantic index checks (including animal command ids), type15 host
count writeback, bounded RNC lookahead clamped to compressed size, complete
LevelConfig field ABI asserts, shared failure helper, and expanded malformed
host fixtures. Residual downstream consumer/caller risks are tracked as R52/R53.

**Fresh builds (NOT DEPLOYED).** Production
`out/native/build-m04a-ov2-levelfix-s25` (`m04a-ov2-levelfix-20261215-s25`,
fresh stage `out/native/staged/sssv-ov2-levelfix-s25`, LUS/ImGui fresh stages,
Diagnostic OFF, Overlay2Linked ON): NRO
`BB1D4B2310FE9ABB6A86CC7F7A6575DED4D0B8037CDBB73306B8654AC522BD28`
13,533,240 B; ELF
`71F99D0BAE6CBA29AC092D5B3DA523B854E0C74E48B607F5DF7D1019F9BB1CD4`
33,876,368 B; map
`DF0EDD6576EA139E3511A3310B09C020CFA6A2347EB2A4BEA5CDA1F1E468DBA1`
16,472,297 B; NACP `2E7FD5E0...C950`. ELF `gfxspecific` size `0x9c40`,
`D_800BA760` size `0x224c0`, `D_80100000` size `0x40000`, `D_803E4D40` size
`0x4114`, `D_803F2D50` size `0x148`, `gWaterTextureBuffer` size `0x2200`;
`nm -u` 0; zero diagnostic Overlay2/GFX marker strings; `audit_link` PASS
bytes=16,282,381; UAM isolation PASS 13/0 (trace absent); `audit_artifact`
full-native PASS errors=0 `nro_bytes=13533240 mapped=0x116e000 rela=638
relr_entries=984 relr_targets=32735`. Diagnostic
`out/native/build-m04a-ov2-leveldiag-s25` (`m04a-ov2-leveldiag-20261215-s25`,
Diagnostic ON): NRO
`88DF06A70FB8E8E3CB8F23C838C5A680A3B81B9CC114D55563EA034DF6E23445`
13,541,432 B; ELF
`369552C1A80602E67EA95CA80BEAC1FC063349DC3C9DC780F6D3C700513EAA6A`
34,432,808 B; map
`E4CF6C4183EA2A030E5264D923466A4C9D95360F46AEE35BC4F8AF625580FDA6`
16,482,944 B; NACP `A35F1E24...0242`; `nm -u` 0; diagnostic Overlay2/GFX
markers present; `audit_link` PASS bytes=16,292,982; UAM isolation PASS 13/0
(trace present); `audit_artifact` full-native PASS errors=0
`nro_bytes=13541432 mapped=0x1170000 rela=638 relr_entries=984
relr_targets=32735`. Both compile once from their respective staged sources
(`compile_commands.json` confirms staged `overlay2_72C680.c`, `core/rnc.c`,
`buffers/gfxspecific.c`; project-owned `switch/native/src/level_compat.c` is
compiled directly). Logs and audits under
`out/native/evidence/session25/` (final evidence: `final-evidence.txt`).

**No hardware run, deployment, nxlink, restart or push in session 25.**
Session 24/25 builds remain undeployed; failure paths stay sticky; D-79
remains binding.

## Next action (one)

After non-restarting readiness (`ready --no-reboot --timeout 180`; never
restart without fresh explicit owner instruction under D-79) and isolated
save cwd `/switch/sssvnx-hil/`, run exactly one bounded hardware validation
of the fresh session-25 production artifact
`out/native/build-m04a-ov2-levelfix-s25/sssvnx-native.nro`
(`BB1D4B2310FE9ABB6A86CC7F7A6575DED4D0B8037CDBB73306B8654AC522BD28`, build
`m04a-ov2-levelfix-20261215-s25`, unchanged), with `--seconds=60
--stall-seconds=30`, timeout 90 s, `--no-restore`, no input/ROM/save
transfer. Predict Overlay-2 `load_intro`/`load_level_data(DMA_INTRO=36)`
progresses past the `.dat` decode and texture/object DMAs to the bounded
level sections/first level frame or the next exact sticky failure (no invalid
DMA/OOB); falsified by a crash, invalid DMA, or stall before the first
bounded level markers. Do not deploy either session-24 build; preserve D-79.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 25 did not touch the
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
