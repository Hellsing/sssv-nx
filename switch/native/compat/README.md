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
| `compat/PR/os.h` | Wraps the pinned `PR/os.h` so its IDO `bcopy`/`bcmp`/`bzero` declarations do not collide with newlib's `size_t` signatures. |
| `compat/sssvnx_al_audio.h` | Independently authored MIT-licensed narrow 2.0I AL ABI for the native audio runtime (`audio_al_*.c`, `audio_mixer.c`, `audio_ai.c`) and its host tests. It replaces the pinned `<PR/libaudio.h>`/`seqp.h`/`cseq.h` dependency for those units and matches the pinned public header layout (host ABI comparison test `audio_al_abi_compare_host_test.c`, 316 entries). Game translation units, `audio_task.c` and the game-host integration test still include pinned public SDK headers; that boundary is documented open scope, not cleared. |
| `compat/sssvnx_audio_hooks.h` | Project-owned game/native audio boundary hooks and read-only diagnostics. |

The remaining game translation units still include the pinned N64 SDK headers
(`include/2.0I`, e.g. `ultra64.h`, `PR/os.h`, `PR/sched.h`), and
`switch/native/src/audio_task.c` still uses `<ultra64.h>`/`<PR/sched.h>` for the
OSScTask M_AUDTASK ABI check. Those game-side and task-ABI header dependencies
remain open scope and are reported by `tools/audit_audio_provenance.py`; they are
not claimed cleared.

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
- **Audio.** `core/audiomgr.c` needs the AL library types and implementation.
  The synthesis half of libaudio is only present as a MIPS `libultra_rom.a` in
  the pinned checkout, so the native audio path owns a source-backed runtime:
  `audio_al_*.c`/`audio_mixer.c`/`audio_ai.c` (clean-room sequential/synth/
  mixer), `audio_al_csplayer.c` (independently authored MIT-licensed
  ALCSPlayer), `audio_al_music_bridge.c` (game music handshake/beat/flags) and
  `sssvnx_al_audio.h`. The pinned proprietary `src.us/libultra/audio/csplayer.c`
  is never compiled or staged by this repository; `al_stubs.c` + the fatal
  `alCSPNew` stub remain only for the audio-disabled fallback build.
