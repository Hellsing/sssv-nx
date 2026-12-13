# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

`mkst/sssv` `1ed404c` and `libultraship-nx` `90af8e5` are pinned out-of-tree and
verified clean at configure time. HEAD before this session's commit is `3dc0784`;
the tree carries the session's source changes (see the commit).

## What this session established

1. **The 169-symbol link boundary is closed.** `switch/native/tools/
   gen_rom_segments.py` derives **686** absolute `_<name>SegmentRomStart/End`
   symbols for 343 segments from the pinned yaml + ld, validates every range
   against the verified ROM, and cross-checks all 20 published
   `symbol_addrs.us.txt` values (0 mismatches). The ROM SHA-256
   `B125BF0D...` is enforced at configure and the header CRC/name/country are
   re-checked at boot.
2. **The asset closure is measured, not assumed.** `gen_game_assets.py` emits
   **332** image arrays (176 raw, 102 RNC, 54 TLUT; 941,261 B). Every raw array
   is byte-identical to the ROM slice, every RNC header/size matches its declared
   dimensions, and all 332 arrays in the ELF `.rodata` match the staged blobs.
   The dict-form images (`{ name: img/eyes, ... }`) and all `*_pal` TLUTs are
   included; all 218 code-referenced `img_*` identifiers are defined.
3. **The LP64 RNC and DMA contracts are fixed.** `pp.h` `ULONG` is 32 bits (static
   assertion); `core/dma.c` receives into an `OSMesg` instead of a four-byte
   `s32`; `osPiStartDma` performs bounded reads and delivers exactly one
   completion on success and failure; a rejected read is counted and fails the
   run at the next pump.
4. **Audio is disabled for this run (N07 deferred).** `initialise_audio` is not
   called, `gAudioInitialized` stays 0, and every unguarded game path only passes
   NULL to no-op stubs. The AL stubs use the exact SDK signatures; dead-section
   elimination removed 44 of 56 definitions. No PCM is claimed.
5. **The graphics hook exists.** `sssv_native_gfx_submit_task` translates one
   `OSScTask` on the guest worker and hands it to the main thread, which owns
   Fast3D/deko3d. A task is retired **only** after
   `DrawAndRunGraphicsCommands` executed and presented it. The opcode scan uses
   `w0 >> 24`; `G_LOAD_UCODE` is classified by the game's own ucode identifiers;
   `K0_TO_PHYS` interns full host pointers; S2DEX fails closed with the exact
   opcode; the CPU framebuffer is explicitly unavailable.
6. **Build, audit and host proofs pass.** `nm -u` = 0, `AUDIT phase=native
   result=PASS`, 332 image symbols and 686 absolute segment symbols; NRO
   `F0698BBB...` (12,296,248 B), ELF `6791F70F...`; `gfx_translate_test` 44/44,
   `sched_core_test` 26/26, `rom_identity_test` 11/11.
7. **Two independent ECC reviews were applied.** The ROM name-trim bug, the
   unenforced SHA-256 gate, the wrong opcode byte, the null ucode classifier,
   `K0_TO_PHYS`, the dropped dict/palette assets, the AL signature mismatches and
   the shutdown/producer guards are fixed. Open: CPU framebuffer, S2DEX executor,
   `SEGMENT_OFFSET` fallback, shared-stage wipe, `--whole-archive` audit.

## The exact boundary

The regular NRO is **built and audits clean**, but it has not been executed on the
console. Three bounded nxlink runs were attempted:

- `m04a-native-20261213-1` (`2C05EAE8...`) reached an on-card hash match but had no
  host log because that NRO predated `nxlinkStdio`.
- `m04a-native-20261213-2/3` (`F0698BBB...`) stalled at 5,653,737 / 5,650,130 B
  (45.98 % / 46.01 % of 12.3 MB) for 300 s and timed out.

No `RUN_ID` or `RESULT` line was received. **No game boot, frame, image, title,
menu, level or audio result is claimed.**

The black screen / `0xe0ce` captures after the last run were a **Sphaira-not-closed
state (owner clarification)**, not an app failure. The console is back at HOME
with Sphaira suspended and input cleared; the ROM's presence on the SD card is
unverified.

## The one thing to know

**Do not treat a console capture failure as an app result.** Sphaira's NXLink
receiver must be in a verified ready state and the transfer must complete before
any runtime claim. Run 1 proved the receiver can accept the file, but the app's
log was not connected; the current NRO calls `nxlinkStdio`, so the next successful
transfer will show `RUN_ID=...` and `RESULT: ...`.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native
  nxlink, bounded watchdog, isolated save, netloader restore. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. A new explicit stop
  is obeyed immediately.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not sleep. Always `clear` input after failures.
- No push, no release. Public source only (D-14).

## Immediate next action

**One action:** restore a verified netloader and transfer the 12.3 MB
`F0698BBB...` NRO by a path that completes (a receiver that accepts >6 MB, or the
documented FTP/file-browser fallback with a durable SD log), then run one bounded
`--seconds=120` session with `RUN_ID`/`RESULT` capture. The first log line states
whether the ROM is on the card; the app refuses to boot without it. Full record:
[`m04a/native-source-route.md`](m04a/native-source-route.md) §12; milestone:
[`M04A`](milestones/M04A-native-source-route.md).
