# Native-route compatibility boundary

`switch/native` compiles the original game C from the pinned `mkst/sssv`
checkout for AArch64 Horizon OS. The game TUs include the decomp's own N64 SDK
headers (`include/2.0I`), not libultraship's libultra headers: the game casts
`OSMesg` values from pointers, stores fixed 32-bit words in display lists and
uses its own `Gfx`/`OSThread` layouts, while libultraship's headers type those
differently (for example `OSMesg` is a union).

## What this directory overrides

| File | Why |
|---|---|
| `compat/PR/ultratypes.h` | The SGI header types `u32`/`s32` as `unsigned long`/`long`, which are 64-bit on AArch64. The game's structs, display-list words and the 512-byte Eep4k save format are 32-bit. The replacement keeps the names and signedness with fixed-width types. |

Nothing else is overridden. The remaining headers, macros and inline functions
come from the pinned checkout unchanged.

## What the implementation must guarantee

- **Pointer width.** `osVirtualToPhysical()` refuses to truncate a host pointer
  above 4 GiB (fail-closed with a log and an app exit). N04 must place
  game-visible memory in a 32-bit arena, or introduce an explicit arena base,
  before display lists and segment pointers can be produced for Fast3D.
- **Byte order.** N64 data is big-endian. The asset pipeline (N04) must convert
  or byte-swap at the load boundary; the game code itself is not rewritten.
- **libultra gaps.** `src/libultra_compat.c` implements the 13 entry points
  libultraship-nx does not provide at pin `90af8e5`:
  `osInitialize`, `osContSetCh`, `osCreateScheduler`, `osCreateThread`,
  `osDpSetStatus`, `osLogEvent`, `osPfsInit`, `osScAddClient`, `osScGetCmdQ`,
  `osSetThreadPri`, `osStartThread`, `osSyncPrintf`, `osVirtualToPhysical`.
  Message queues, VI, AI, PI, EEPROM, controller and cache operations are
  libultraship's.
- **Audio.** `core/audiomgr.c` and `libultra/audio/csplayer.c` need the AL
  library types/implementation. The synthesis half of libaudio is only present
  as a MIPS `libultra_rom.a` in the pinned checkout, so the native audio path
  needs its own source-backed synthesis layer. This is the N07 work item, not a
  compile flag.
