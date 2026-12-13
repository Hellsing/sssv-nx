# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

`mkst/sssv` `1ed404c` and `libultraship-nx` `90af8e5` are pinned out-of-tree and
verified clean at configure time. The owner installed the Switch portlibs.

## What this session established

1. **N03 is complete on the host.** The regular native build now compiles and
   links libultraship-nx (Context, Fast3D/deko3d, ControlDeck, SDL2 window,
   audio, config/CVars, ImGui, uam + DKSH cache) together with
   `switch/native/src/lus_platform.cpp`. Fresh configure from an empty
   directory, then reconfigure and rebuild in the same directory, both pass:
   `AUDIT phase=platform result=PASS`. Artifacts NRO `9F06CF11...`,
   ELF `0E9CC200...` (`ELF64 DYN`, `Machine: AArch64`), map `385EE587...`.
2. **ImGui patch failure root-caused.** Global `core.autocrlf=true` plus no
   `.gitattributes` in libultraship-nx makes its patch CRLF (5145 B,
   `9F3F01B0...`) while pinned ImGui `4806a192...` is LF; canonical blob is
   5033 B `DBFC9D14...`. `git apply --check` and `--reverse --check` fail on all
   four files; the LF blob applies. Fixed with `switch/native/tools/stage_imgui.py`
   and `FETCHCONTENT_SOURCE_DIR_IMGUI`. **Both pins untouched.**
3. **Toolchain environment is now explicit.** `switch/native/tools/build_native.ps1`
   puts Git for Windows, VS CMake/Ninja and `C:\devkitPro\msys2\usr\bin` on the
   configure/Ninja PATH. `sh`/`awk`/`grep` resolve to MSYS2 GNU tools; the
   default PATH had none and an Embarcadero grep.
4. **uam isolation verified:** 3578 private symbols renamed to `uamp_*`, the 3
   public `uam::` symbols retained, 0 leaks.
5. **Seven real build defects fixed** (see the record §11.4), including
   `__SWITCH__` missing from the whole dependency subtree (which had compiled
   libultraship's Switch port out), prism's non-PIC flags, and the
   `osSetThreadPri` handle bug. Thread handles now close only after a bounded
   completion wait.
6. **N04 data pipeline is reproducible:**
   `switch/native/tools/stage_game_data.py` verifies the ROM (XXH3-64
   `912a068aadb0d0c5`), runs splat 0.40.1 + spimdisasm 1.40.3 twice with
   `fixup_tlut.py`, produces 1,857 `.inc.c`, and leaves the pin tracked-clean.

## The boundary that stops the game link

**579 of 637 data segments embed `(u32)&symbol` inside static `Gfx`
initializers** (`gsSPDisplayList`, `gsSPVertex`, `gsDPLoadTextureBlock`, ...).
On a 64-bit PIE that is not a constant, and the truncated host pointer is not
the original N64 VRAM address. This is N05: the display-list address-token model
plus translation to libultraship's `F3DGfx` stream and a segment table so
`SegAddr` resolves. `-DSSSVNX_NATIVE_LINK_GAME=ON` measures the count at
configure time and fails closed; `-DSSSVNX_NATIVE_DEFER_DL_DATA=ON` links the
rest only to measure the undefined-symbol closure (not runnable).

After that: libultraship has **no N64 scheduler** (`osCreateScheduler`,
`osScAddClient`, `osScGetCmdQ`, `osSpTaskStartGo`). The project stub returns an
empty queue, so thread 6 has no retrace/work source. That is the second half of
N05.

## The two pointer-in-s32 sites (traced, not fixed)

- `overlay2_78E970.c:17` `s32 D_803B5764_7C6E14[1] = {D_803B5750_7C6E00};` is a
  32-bit N64 address token table; its only consumer
  (`empty_8037D32C_78E9DC` at `overlay2_6A6500.c:260`) is an empty stub.
- `overlay1_6384F0.c:970` `func_8013328C(0x2C23, ...)`: the first parameter
  reaches `get_sound_by_object_and_id(s32)` and is compared with `Sound.object`
  (`s32` at `structs.h:1080`). It is an opaque audio-source identity token,
  never dereferenced.

Both need an explicit token type applied to a disposable staged copy of the pin
(the pinned checkout must stay clean). Do not paper over with casts.

## The one thing to know

**The regular build is the native route, and the decomp is out-of-tree.**
Do not commit game source, `.inc.c` files, assets, ROM data, saves or builds.
`switch/native/pins.cmake` fails configure on a pin mismatch.
`switch/native/tools/audit_link.py` fails the build if Recompile, RT64, plume,
NVK or MIPS libultra code enters the native executable (its `nvk`/`rt64`/`plume`
patterns are boundary-aware so deko3d's `NvKind` does not false-positive).

**The Recompile evidence is the N06 oracle, not a fallback.** Baseline
`7659E1FA...` shows four retraces and zero done messages before
`func_8012A400` clears `D_80152EBC` with fc0 outstanding, then the wrap at
79692 and no Level 1. Corrected `F738106C...` keeps the counter at 1 after the
same drain and reaches Level 1 at 90005. The native frame design must exercise
both the zero-done and real-completion cases. Nothing in this session changed
that evidence.

**Do not re-run patch `0007`, do not patch guest state, and do not retest
`--perf-idle-work=off`.** RT64 idle work must stay enabled.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, netloader restore. No
  firmware, bootloader, NAND, sysmodule, clock or HIL-permission change. A new
  explicit stop is obeyed immediately.
- **No HIL run was performed this session** because the regular build is not yet
  a runnable game.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not sleep. Always `clear` input after failures.
- No push, no release. Public source only (D-14).

## Immediate next action

**One action:** implement N05's display-list address-token model: make the 579
data segments carry the original N64 VRAM tokens (derived from their symbol
names), translate the token stream to libultraship's `F3DGfx` at the
Fast3dWindow/deko3d boundary, and set the segment table `SegAddr` needs. Then
add the N64 scheduler so thread 6 can run. Full record:
[`m04a/native-source-route.md`](m04a/native-source-route.md) §11; milestone:
[`M04A`](milestones/M04A-native-source-route.md).
