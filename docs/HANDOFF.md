# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

`mkst/sssv` `1ed404c` and `libultraship-nx` `90af8e5` are pinned out-of-tree and
verified clean at configure time. Baseline for the corrective pass was
`3bff27d`; the tree now contains the session's source and documentation changes.

## What this session established

1. **The ABI is now a compile-time contract.** devkitA64 measurements before the
   fix: game `Gfx` 16, `Gsetcolor` 16/8, `TexRect` 32, `OSScTask` 160 vs a
   120-byte `FrameContext` slot, compat `Mtx` 128. After the fix: `Gfx` 8,
   `Gsetcolor` 8/4, `TexRect` 16, `Mtx` 64 in both targets, `OSContPad` 6,
   `OSScTask`/slot/stride 160, `FrameContext.dl` at 0x780. Both target compile
   units assert this; the game target pre-fix failed exactly on the reported
   types.
2. **Failure is decisive.** `native_main.cpp` uses one `SssvRunFacts` verdict.
   A non-zero `sssv_native_game_run_frame()`, zero frames, an early exit, a
   stall after the first frame, or any recorded failure cannot produce PASS.
   The first reason is sticky and is re-read after shutdown.
3. **DMA is observable.** The portable `dma_contract.c` posts exactly one
   completion per request (including rejection), zeroes a rejected
   destination, and increments a counter the run frame checks. The old private
   `s_dma_failures` is gone.
4. **The real scheduler now uses the tested rule.** Staged `func_8012A400`
   calls `sssv_native_transition_drain`; `thread6` uses the production `u16`
   counter helpers. The done message is posted only after execution, and a
   full completion queue is a visible failure.
5. **Controller storage is typed.** LUS's 20-byte pads live in the bridge; the
   game's 6-byte pads are filled from a main-thread snapshot. The previous
   `osContGetReadData` overran the game's 24-byte array by 56 bytes.
6. **Translation is stricter and endian-aware.** Unsupported opcodes fail at
   their exact source offset, including nested lists. Sprite2D and S2DEX are
   distinct and fail closed. ROM-backed lists, `Vtx`, `Mtx` and viewport
   operands are read/swapped as big-endian; host operands are untouched.
7. **Overlay dispatch is explicit.** ID 1 selects overlay 1, ID 0 selects
   overlay 2, host-tested. Overlay 2 is not linked by default because its entry
   pulls an incomplete overlay-2 data closure; the runtime records
   `overlay2-not-linked` instead of running the wrong overlay.
8. **Build and audit pass.** Fresh `out/native/build-m04a-fix`:
   `SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`,
   `SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
   `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`; `AUDIT phase=native result=PASS`,
   map 14,522,390 B; `nm -u` = 0. NRO
   `940E487FC7E222CCDD2AD704FAA012A90056F9BFE49B3CAE815DCDDFB231115F`
   (12,304,440 B), ELF
   `D847B1AADC71B1D62701BB510E3E5B3D8C9FEE95C42E0FC70E0DEF026CEE83F5`.
   Host tests: gfx 67/67, sched 38/38, verdict 19/19, DMA 32/32, overlay 4/4, f3dex accept 22/22.
9. **The legacy N64ModernRuntime requirement is gated.** With
   `SSSVNX_BUILD_GAME=OFF` and a deliberately nonexistent runtime path, configure
   succeeds. The frozen legacy build itself still needs its staged RT64/shader
   arguments and was not re-run.

## The exact boundary

**Hardware: NOT PERFORMED in this pass.** No NRO was transferred or launched.
The previous nxlink stall at ~5.65 MB is unresolved; the new NRO is 12.3 MB and
needs a receiver path that completes. No boot, frame, input or overlay
progression is claimed.

The first title/attract frame will hit **Sprite2D** (`init_sprite2d_render` /
`draw_sprite` in overlay 1). The translator now fails closed there with the
list offset and `Sprite2D microcode`; it does not present a partial frame. The
gameplay overlay is additionally blocked by its **data closure** and is not
linked by default.

Other open risks from the independent review: ROM-derived structured buffers
outside the three registered big-endian ranges (R42), token inference for high
host pointers (R43), and the fixed 64 KiB native guest stack (R44).

## The one thing to know

**Do not treat a console capture failure as an app result, and do not treat a
compile/link as a frame.** The verdict now distinguishes `PASS`, `FAIL` and
`PLATFORM_ONLY`; a game PASS requires at least one frame actually executed and
presented by Fast3D and a clean bounded run. The first failure reason survives
shutdown and is printed as `SSSV_NATIVE_FIRST_FAILURE`.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native
  nxlink, bounded watchdog, isolated save, netloader restore. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. A new explicit stop
  is obeyed immediately.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not sleep. Always `clear` input after failures.
- No push, no release. Public source only (D-14).

## Immediate next action

**One action:** implement Sprite2D as a translator expansion to standard
F3DEX/RDP commands (texture load + scaled/flipped textured rectangle), host-test
the overlay-1 sprite shape, rebuild through `build_native.ps1 -LinkGame`, then
run one bounded title-only session through the authorized nxlink path. Do not
attempt a gameplay run until the overlay-2 data closure is defined. Full record:
[`m04a/native-source-route.md`](m04a/native-source-route.md) §13; milestone:
[`M04A`](milestones/M04A-native-source-route.md).
