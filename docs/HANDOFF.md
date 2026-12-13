# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

`mkst/sssv` `1ed404c` and `libultraship-nx` `90af8e5` are pinned out-of-tree and
verified clean at configure time. This session started at `3305d5b`; the
corrective commits `a3e5fbd` and `92f0f2d` are preserved.

## What this session established

1. **Both Sprite2D gaps are reproduced and closed on the host.** The staged C
   fixture emits `E4 B4 B3 B8` (and `E5 B4 B3 B8`), which the old translator
   rejected at offset `0x10` on the `B3` payload; the sprite macros emit
   `09 BE BD`, which under F3DEX are the reserved 0x09 and CULLDL/POPMTX.
2. **The translator now tracks the source microcode separately.** F3DEX and
   Sprite2D are distinct; `BASE`/`SCALEFLIP`/`DRAW` are expanded into standard
   F3DEX/RDP texture loads and textured rectangles. No raw sprite command is
   emitted. S2DEX and unknown ucodes fail closed; the old boolean classifier
   fallback is gone. The output is always F3DEX, including an initial Sprite2D
   task.
3. **Descriptors are snapshotted.** The compat header stages a 32-byte copy
   into a 512-slot ring at BASE send time, so the guest worker never reads the
   live `sprites[]` array the game resets and rewrites every frame. The
   translator validates the LP64 layout, image pointer, stride/offsets,
   RGBA16/I8 and TLUT, and rejects unsupported forms explicitly.
4. **DRAW expansion is complete for the title shapes.** 320x240 at 1:1, 160x128
   -> 320x241 clipped, 256x128 -> 256x126 at (32,32) with primitive depth,
   I8, independent X/Y flips (negative `dsdx`/`dtdy`, not `TEXRECTFLIP`),
   guard rows, scissor clipping, 4 KiB TMEM bands and exact shared edges are
   host-proven. Arena exhaustion restores the arena and returns no list.
5. **Diagnostics are bounded and truthful.** `SSSV_NATIVE_GFX_SPRITE_LIST` is
   printed per translated sprite list; `SSSV_NATIVE_GFX_SPRITE_PRESENTED` only
   after Fast3D executed and presented the frame; the report carries the
   sprite/rect/peak-arena totals and `APP_EXIT=clean` is printed on a clean
   native verdict.
6. **Build and audit pass.** `out/native/build-m04a-sprite2d`, options
   `SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`,
   `SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
   `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`; `AUDIT phase=native result=PASS`;
   `nm -u` = 0. NRO
   `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE`
   (12,312,632 B), ELF
   `CDBEFA39003E7AACBD369A227DF54A7DAA89CE7D1E1E00191EC80A3EAFDBC1FE`
   (26,816,208 B). Host: gfx 68/68, sprite2d 200/200, sched 38/38, verdict
   19/19, DMA 32/32, overlay 4/4, f3dex accept 22/22. devkitA64 probe:
   `sizeof(uSprite)=32`, BASE length `mov w0,#0x20`.

## The exact boundary

**Hardware: NOT PERFORMED for the app.** Run `m04a-sprite2d-20261213-1`
deployed the exact NRO over native nxlink. The console reports the **same
SHA-256 for the on-card file** (the upload is complete), but nxlink's
transaction stalled at `5,660,625` bytes (45.97%) for 300 s, exited 1, and
Sphaira never launched the NRO: no `RUN_ID`, no `RESULT`, no application log.
The post-exit capture is the HOME menu with Sphaira as the active title. This is
a **post-transfer launch stall in the receiver**, not an application failure.

Recovery: `switch_netloader_restore` failed (silent discovery, then `0xe0ce`
(`foreground-unverified`); `switch_recover` used the authorized power restart.
The console booted (status at uptime 62 s) and then slept at HOME. The netloader
is **not restored**; a physical wake and a Sphaira launch are required. No
further nxlink attempt was made (deterministic stall; anti-loop/recovery limits).

## The one thing to know

**Do not treat the on-card hash match as a launch.** The file is complete; the
app never ran. A compile/link, a transfer or a screenshot of Sphaira is not a
frame. The first title frame needs a clean `RUN_ID`, `SSSV_NATIVE_VERDICT PASS`,
at least one `SSSV_NATIVE_GFX_SPRITE_PRESENTED` line, and a clean
`APP_EXIT=clean`, plus independent visual evidence.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native
  nxlink, bounded watchdog, isolated save, netloader restore. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. A new explicit stop
  is obeyed immediately.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not sleep. Always `clear` input after failures.
- No push, no release. Public source only (D-14).

## Immediate next action

**One action:** with the owner, physically wake the console and launch Sphaira to
restore the NXLink receiver; then run one bounded title-only nxlink session on
the frozen NRO `300EDE65...5EBE`. Do not attempt a gameplay run until the
overlay-2 data closure is defined. Full record:
[`m04a/native-source-route.md`](m04a/native-source-route.md) §14; milestone:
[`M04A`](milestones/M04A-native-source-route.md).
