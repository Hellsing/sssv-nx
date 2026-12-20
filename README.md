<p align="center">
  <img src="assets/logo/sssv-nx-logo.png" alt="sssv-nx" width="460">
</p>

# Space Station Silicon Valley for Nintendo Switch

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/4133-space-station-silicon-valley/)

**sssv-nx** is a native Nintendo Switch port of the Nintendo 64 game
*Space Station Silicon Valley*. It is **source-only** at this stage: no public
binary or NRO release is available. Builds are produced from your own verified
US 1.0 ROM and the pinned out-of-tree sources described in
[docs/BUILDING.md](docs/BUILDING.md).

> **Source-only status.** A native, audio-enabled development build exists
> locally and passes the repository's build and hardware harnesses, but
> public binary distribution is not cleared. The compiled game code is
> derived from the original copyrighted game, and game translation units plus
> native compatibility/generated units (including
> `switch/native/src/audio_task.c`, `controller_compat.c` and
> `eeprom_switch.c`) still compile against the pinned proprietary-notice 2.0I
> SDK headers. Those rights are unresolved; see
> [docs/licensing/position.md](docs/licensing/position.md) and
> [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt). No tag, binary asset or
> GitHub release has been published from this tree.

## What is in this repository

- **Native source route:** original game C from the pinned
  [`mkst/sssv`](https://github.com/mkst/sssv) decompilation checkout compiled
  for ARM64 Horizon OS and hosted on the pinned
  [`Hellsing/libultraship-nx`](https://github.com/Hellsing/libultraship-nx) SDK
  fork (descended from `MintCarasique/libultraship-nx`). It is not an
  emulator, not a Linux/Android port and not a recompilation rewrite. No game
  source, ROM data or ROM-derived generated data is committed to this
  repository.
- **First-launch ROM verification and game data preparation:** the built NRO
  discovers the player's own US 1.0 ROM (`.z64`, `.v64` or `.n64`, any
  filename), verifies it in memory and builds a reusable local
  `cache/sssv-assets.o2r` archive on the Switch; no PC extractor is needed.
- **Audio and in-game menu:** an audio-enabled configuration uses the
  clean-room native audio player and bridge (music, sound effects and
  newscaster speech) and an `R3` menu for audio, graphics, controls,
  interface, game data, about/notices and settings. The owner confirmed
  audible audio on the Session 59 development build; a full playthrough and
  extended sessions remain unverified.
- **Third-party notices:** the full notice set for shipped dependencies,
  including the pinned libultraship-nx MIT notice and the complete newlib
  `COPYING.NEWLIB` text, is in
  [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt) and is also embedded in
  the NRO's About screen. Historical notices remain in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and `LICENSES/`.

## Build from source

The complete developer instructions — toolchain and pinned out-of-tree
checkouts, private build ROM requirements, private asset preparation, the
audio-enabled build command, release-version/NACP options, host audits and
tests — are in [docs/BUILDING.md](docs/BUILDING.md). Hardware deployment and
the non-restarting HIL workflow are in [docs/HIL.md](docs/HIL.md). Current
verified state and the single next action are tracked in
[docs/PROGRESS.md](docs/PROGRESS.md).

## Project and credits

**Hellsing** maintains this unofficial port. It builds on the
[mkst/sssv decompilation](https://github.com/mkst/sssv) and
[libultraship-nx](https://github.com/Hellsing/libultraship-nx), forked from
[MintCarasique/libultraship-nx](https://github.com/MintCarasique/libultraship-nx).

*Space Station Silicon Valley* was developed by DMA Design and published by
Take-Two Interactive. This project is independent of Nintendo and the game's
rights holders. No license is granted for the original game or for the
project's own material; see
[docs/licensing/position.md](docs/licensing/position.md).

[Build from source](docs/BUILDING.md) · [Third-party notices](THIRD_PARTY_NOTICES.txt) · [Licensing](docs/licensing/position.md)
