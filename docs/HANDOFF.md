# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

The owner changed the production foundation on 2026-12-13: the regular
`SSSV-NX` build and launch path now **compiles the original game C** from the
pinned `mkst/sssv` checkout directly for ARM64 Horizon OS and uses
`MintCarasique/libultraship-nx` for the platform surface. The Recompile build
(`-DSSSVNX_BUILD_GAME=ON`) is retained as a frozen, reproducible legacy target.

## What this session established

1. **Recompile checkpoint verified, not rebuilt.** HEAD `ccc64fb`, clean tree,
   commits `aaf73c9`/`1ab3351`/`ccc64fb` present, investigation start
   `4d31746e`. Both frozen evidence sets verify with 0 mismatches (29 + 20
   entries). Generated code is restored to the baseline
   `MEM_H(0X2EBC, ctx->r1) = 0;` store; baseline NRO/ELF/map `7659E1FA...` /
   `94A4E542...` / `4058F7AD...` and the corrected diagnostic `F738106C...` are
   preserved.
2. **Route decision recorded.** [ADR 0004](adr/0004-native-source-port.md),
   [D-73](PROGRESS.md), [deps.lock §10](deps.lock.md),
   [licensing §9](licensing/position.md). Pins: `mkst/sssv` `1ed404c`,
   `libultraship-nx` `90af8e5`, `Shipwright-NX` `ac8b23a` (reference),
   `BM64Switch` `41ae393` (reference), `SSSV-PCPort` `7a4a7d0` (behaviour
   reference; it is a Recompile fork with no root licence).
3. **Native production target wired.** `switch/toolchain-nintendo-switch.cmake`
   states `CMAKE_SYSTEM_NAME NintendoSwitch`; `switch/native/` builds
   `sssvnx_game` + `sssvnx_libultra_compat` + `sssvnx-native` (NRO, map, link
   audit). `switch/CMakeLists.txt` defaults `SSSVNX_BUILD_NATIVE=ON` and keeps
   the legacy target explicit.
4. **Measured porting surface.** 785 C files: 637 generated data, 2 AL audio,
   146 game code. **144 of 146 game code files compile for ARM64** with one
   fixed-width `PR/ultratypes.h` shim. The 2 failures
   (`overlay1_6384F0.c`, `overlay2_78E970.c`) store pointers in `s32` fields -
   the address-model work item, not a cast.
5. **Fresh-directory build.** 153 steps, 0 errors,
   `AUDIT phase=platform result=PASS`; NRO `839FC5E4...45227`, ELF
   `4AC66BBC...5EB3`, map `4FF06C98...F5D9`, NACP `C8C7E21B...C73F`. This is a
   **platform checkpoint** (Horizon init, nxlink, identity log, bounded run,
   clean exit), not a playable build.
6. **13 libultra gaps implemented** in C against the game's SDK headers:
   `osInitialize`, `osContSetCh`, `osCreateScheduler`, `osCreateThread`,
   `osDpSetStatus`, `osLogEvent`, `osPfsInit`, `osScAddClient`, `osScGetCmdQ`,
   `osSetThreadPri`, `osStartThread`, `osSyncPrintf`, `osVirtualToPhysical`.
   Pointer width is fail-closed (no silent truncation).

## The blocker that needs the owner

`libultraship-nx`'s Switch build calls `find_package(SDL2 REQUIRED)`.
`C:\devkitPro\portlibs\switch` contains only `bin`; **`switch-sdl2` is not
installed**. The exact configure failure is recorded in
[`m04a/native-source-route.md`](m04a/native-source-route.md) §5.4 and the
requested package set in §8:

```
dkp-pacman -S switch-sdl2 switch-sdl2_net switch-zlib switch-libpng switch-glad
```

Installing devkitPro packages is an approval-gated, system-wide action. Until
it is authorized, N03 (libultraship Context/Fast3D/deko3d/ControlDeck/audio/
config/ImGui) cannot compile, and N05/N07/N08 stay behind it. `uam` and
`deko3d` are already installed; `switch-sdl2` is the first missing package.

## The one thing to know

**The regular build is now the native route, and the decomp is out-of-tree.**
Do not commit game source, generated data segments, extracted assets, ROM data,
saves or builds. `switch/native/pins.cmake` fails configure on a pin mismatch.
The link guard (`switch/native/tools/audit_link.py`) fails the build if
Recompile, RT64, plume, NVK or MIPS libultra code enters the native executable.

**The Recompile evidence is the N06 oracle, not a fallback.** Baseline
`7659E1FA...` shows four retraces and zero done messages before
`func_8012A400` clears `D_80152EBC` with fc0 outstanding, then the wrap at
79692 and no Level 1. Corrected `F738106C...` keeps the counter at 1 after the
same drain and reaches Level 1 at 90005. The native frame design must exercise
both the zero-done and real-completion cases.

**Do not re-run patch `0007`, do not patch guest state, and do not retest
`--perf-idle-work=off`.** RT64 idle work must stay enabled (it hung the
console). The render-to-RAM-off diagnostic is withdrawn.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, netloader restore. No
  firmware, bootloader, NAND, sysmodule, clock or HIL-permission change. A new
  explicit stop is obeyed immediately.
- B-only wake; never use HOME as a wake button. After an app exit, close
  (`HOME` -> `X` -> `A`), launch fresh (`A`), verify. `0xe0ce` = capture
  unavailable, not sleep. Always `clear` input after failures.
- `tools/hil/switch_hil.py` is authoritative over the MCP process. The HIL game
  folder is write-only for ROM and saves.
- No push, no release. Public source only (D-14).

## Immediate next action

**One action:** implement the N04 32-bit address model (explicit arena/base,
no silent truncation), port the two failing sites into it, wire the 637
generated data segments from the user's own ROM, then link the game into
`sssvnx-native` and switch the audit to `phase=native`. The owner decides the
`switch-sdl2` authorization in parallel; do not install it first.

Full record: [`m04a/native-source-route.md`](m04a/native-source-route.md);
milestone: [`M04A`](milestones/M04A-native-source-route.md).
