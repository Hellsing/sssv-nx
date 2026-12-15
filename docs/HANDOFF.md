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

M04A status: N01/N02/N03 host-complete, **N04 overlay-2 data/link closure
DONE on the host 2026-12-15 (session 23)**: all 112 residual data names are
generated from pinned asm/YAML/ld/ROM, the ON link reaches zero unresolved
references, and the first ON ELF/NRO is built and audited (not deployed;
runtime overlay-2/levels not hardware-tested). N05 Sprite2D host proof 200/200
and title-sprite presentation hardware-validated; N06 host oracle; N07
deferred by owner; N08 visible/pixel evidence for the trademark captured
in-window but named human panel evidence NOT OBSERVED, and the new ON artifact
has not yet run on hardware. Open risks: R47, R48, R49, R50 (N08 open).

## Session 23 (2026-12-15, host-only; no console access/deployment/restart)

Starting HEAD `7dd69f59a51e7c0cb7671bec360d0f42ef4f29cf` clean; compared equal
to the requested baseline (no newer work). Pins re-verified clean:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`,
Shipwright `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport
`7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`; frozen NROs re-hashed unchanged
(sprite-prod `3EEC125E...603C4`, shadertrace `7A500461...0C9D`, sprite-diag
`B4507FF4...C4DE`, uamiso-prod `2BB30DB0...8955`, uamiso-diag `8D8EB5...7D88`).

**Baseline.** Fresh isolated ON baseline reproduced exactly **112 unique / 453
references** (`out/native/evidence/session23/on-baseline.log`, SHA
`0B07D871...C9B8D`); effective `SSSVNX_NATIVE_OVERLAY2_LINKED=1` in
`compile_commands.json` and `bl func_80294E50_6A6500` at
`sssv_native_overlay_frame+0x40`.

**Generator and staged fixes.** `gen_standalone_data.py` gained strict generic
`parse_asm_region` (multi-label, checked ROM/VRAM offsets, directives, strings,
alignment, fail-closed drift). New ON-only `gen_overlay2_data.py` validates
pinned `sssv.us.yaml`/`sssv.us.ld`, every pinned asm region, the verified ROM
and the current build's `rom_assets.json`; writes deterministic manifest +
21 C units under the staged `src/` directory only. Batches: Gorilla 20, pose
56, independent 32 (including the verified unreferenced `D_803A5590` table),
particles 4; the independent group also carries the separate contiguous `D_803A5330_7B69E0` counter next to the 18-word `D_803A52E8_7B6998` table (no overlapping objects; staged `overlay2_707310.c` helper preserves the original N64 BE over-read of elements 18/19);
total 112 names. `D_803A231C_7B39CC` is not a separate generated symbol: the
staged `overlay2_6DCA10.c` reads `D_803A20C0_7B3770[25].unk4`; the overlapping
D20C0/D2C00 particle views are preserved explicitly. Review hardening added
complete struct offset/width/alignment asserts, alignment fail-closed checks,
consistent group normalization/per-group CMake staged checks, and aborting
host-only doubles. ON-only staged transforms also correct Gorilla/rabbit/scorpion pose
declarations (`overlay2_7312E0.c`, `rabbit.c`, `scorpion.c`) and compile
clean against `-Werror=incompatible-pointer-types` for the targeted hazards
(staged rabbit retains only pre-existing unrelated lines 118/280). CMake runs
the generator after `gen_rom_segments`, adds all generated sources and
configure dependencies, and checks mandatory staged fixes; default ON output
is all groups, with a build-only `--overlay2-groups` incremental gate.
Evidence in `out/native/evidence/session23/`.

**Exact incremental ON relinks** (work build `out/native/build-m04a-ov2-s23a`;
logs recorded before the final review-hardening rebuild; removed/added sets
are unchanged):
`112/453 -> 92/307` (removed exactly 20 Gorilla names, added 0; log
`F1F8185D...C66C52`) -> `36/115` (removed exactly 56 pose names, added 0; log
`26F93C07...74CD`) -> `5/16` (removed exactly 31 independent names, added 0;
log `A50DCC7B...7DB8`) -> **0 unresolved** (removed exactly 5 particle/alias
names, added 0; `m04a-ov2-20261215-s23`). Target objects: 21 files, 112
symbols, 0 aliases, 73 pads, `VERIFY_GENERATED_OBJECTS PASS checks=297`; final
ELF separate contiguous symbols `D_803A5330 0xcbfb80` vs `D_803A52E8 0xcbfb38` (+0x48);
`D_803A231C` absent.

**First ON ELF/NRO.** Build exit 0: NRO
`DA835166C03C9ED9696C222BC6668F2320A9580021A43C8D5A84CD01F606D73A`
13,516,856 B; ELF `27FF177B11A6FC1A22325C504D52FB0F152000D09A4B716D0BB5E8ED07AC1035`
33,787,984 B; map `4E171032F1948C1FE29D0474E2DF50D4718E7E042F4B493D46278962B72F1831`
16,458,540 B; NACP `2E7FD5E0F88A100DD4693321802AB2EFF9003807EE331D5DAD5FB7C10B72C950`.
Audits: `audit_link` PASS map bytes 16,268,811; UAM isolation PASS 13/0;
`audit_artifact --profile full-native` PASS errors=0 `nro_bytes=13516856
mapped=0x1162000 rela=638 relr_entries=984 relr_targets=32735`; `nm -u` 0.
**NOT DEPLOYED on hardware.**

**Tests/audits and OFF.** New `test_overlay2_generated.py` 10 tests and 6
staging transform tests; full Python discovery **95 OK** (59 targeted overlay2
tests). New `overlay2_consumer_host_test` compiles generated pose/particle data
with real staged `overlay2_6DCA10.c` and pinned `pose_interpolation.c`:
**RESULT PASS checks=473 failures=0** (all 13 pose triples, steps
0/1/16/17/30/31/32; particle record 25/124 and views; test-only doubles).
Existing 19 native host suites **1,559/0**, Dan host harness **4,697/0**,
offline HIL **80 OK**, self-check **31/31**. Fresh isolated OFF regression
`out/native/build-m04a-ov2-off-reg-s23` (`m04a-off-reg-20261215-s23`) exit 0:
NRO `3D5B46B645FA12771CF09BF4F3CB0AE606D48E9B3CE90AC32C22FC4202ADB1A1`
12,341,304 B; ELF `020D7365A96655C87A94F248CDBCA679C5EA58501442279A917D5CFEDC230500`
26,961,256 B; map `25491185F01D85F5857668B84B7B31546E1313DC9ACD20D2B4A45931219317E4`
14,742,881 B; link PASS 14,578,148; UAM PASS 13/0; artifact full-native PASS
errors=0 `nro_bytes=12341304 mapped=0xf79000 rela=74 relr=804/30,893`; `nm -u`
0; OFF stage has no ON data/transforms/bin and no overlay2 define. N08/human
acceptance/R47-R50 remain open; no push/release/renderer/dependency change.

## Next action (one)

After non-restarting readiness (`ready --no-reboot --timeout 180`; never
restart under D-79; stop/report if safe readiness cannot be established and no
console access is assumed), run exactly one bounded hardware validation of the
new ON artifact `out/native/build-m04a-ov2-s23a/sssvnx-native.nro`
(`DA835166...D73A`, build `m04a-ov2-20261215-s23`, unchanged) from isolated
`/switch/sssvnx-hil/`, args `--seconds=60 --stall-seconds=30`, timeout 90 s,
`--no-restore`, no input/ROM/save; expect overlay-2 linked/load/entry
(`SSSV_NATIVE overlay=2 linked=native`, `OVERLAY_FRAME enter id=2`) and first
graphics task/frame or the next exact blocker. Claim no overlay-2 gameplay or
frame without hardware evidence; preserve delayed logs. If hardware is
unavailable this session, keep the host evidence and record the hardware
validation as NOT PERFORMED.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh,
explicit owner instruction for that restart (D-79). Unreadable/unknown
screens are not authorization. Automatic readiness/recovery/restore paths
fail closed; manual restart requires BOTH confirmation and explicit
`owner_authorized`. The owner follow-up permits closing a hung foreground NRO
via the verified non-restarting `close-app` path. Session 23 did not touch the
console; no deployment or restart was performed.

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
