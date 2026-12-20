<div align="center">

<img src="assets/logo/sssv-nx-icon.jpg" alt="sssv-nx" width="112" height="112">

# Space Station Silicon Valley

A native Nintendo Switch port of the Nintendo 64 original.

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/4133-space-station-silicon-valley/)

</div>

## Download v1.0.0

| Package | Installation |
| --- | --- |
| [**Switch ZIP**](https://github.com/Hellsing/sssv-nx/releases/download/v1.0.0/sssv-nx-1.0.0.zip) | **Recommended.** Extract `sssv-nx-1.0.0.zip` to the **root of your microSD card**. It includes the NRO in the correct folder. |
| [**NRO only**](https://github.com/Hellsing/sssv-nx/releases/download/v1.0.0/sssv-nx.nro) | Create `/switch/sssv-game/` and copy `sssv-nx.nro` into it. |

[Release notes](https://github.com/Hellsing/sssv-nx/releases/tag/v1.0.0) · [Checksums](https://github.com/Hellsing/sssv-nx/releases/download/v1.0.0/SHA256SUMS) · [All releases](https://github.com/Hellsing/sssv-nx/releases)

## Setup

You need a Switch that runs homebrew in **application mode** and your own unmodified **US 1.0** ROM (8 MiB). The Switch prepares the game data for you. No PC extractor is needed.

1. Copy your **uncompressed ROM** into the same folder as the NRO. Any filename works. The port detects `.z64`, `.v64` and `.n64` formats automatically.
2. Open your homebrew launcher in **application mode**. With the default Atmosphère setup, hold <kbd>R</kbd> while starting an installed game until the Homebrew Menu appears.
3. Launch **sssv-nx** and wait for setup to finish. Press <kbd>+</kbd> at the title screen.

A fresh install needs just two files. The ROM name below is an example.

```text
/switch/sssv-game/sssv-nx.nro
/switch/sssv-game/Space Station Silicon Valley (USA).z64
```

**Keep the ROM on the card.** The game verifies it on every launch and reuses a local cache.

<details>
<summary>Check your ROM against the supported US 1.0 dump</summary>

The expected size is **8,388,608 bytes**. The SHA-256 below applies to the big-endian `.z64` image.

```text
B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473
```

A raw `.v64` or `.n64` file has a different hash. The port normalizes byte order in memory and leaves the original file untouched.

</details>

## In-game settings

Click the **right stick** <kbd>R3</kbd> to open or close the menu. Use the D-pad or left stick to navigate, <kbd>A</kbd> to select, left/right to adjust a value and <kbd>B</kbd> to go back.

<p align="center">
  <a href="assets/screenshots/sssv-nx-menu-audio.jpg"><img src="assets/screenshots/sssv-nx-menu-audio.jpg" width="390" alt="Audio settings on Switch showing master, music and sound effects volume"></a>
  <a href="assets/screenshots/sssv-nx-menu-graphics.jpg"><img src="assets/screenshots/sssv-nx-menu-graphics.jpg" width="390" alt="Graphics settings on Switch showing the frame counter and internal resolutions"></a>
</p>

- **Audio** has separate master, music and sound effects levels. The **Sound effects** slider also controls speech, including the newscaster.
- **Graphics** lets you show the FPS counter and change the internal resolution. **Native / automatic** is the recommended starting point.
- **Controls** and **Interface** let you adjust stick deadzone, menu scale and opacity. Changes are saved automatically.

## Controls

| Nintendo Switch | In game |
| --- | --- |
| Left stick | Move |
| A / B | N64 A / B |
| X / Y | C-Right / C-Left |
| R | C-Down |
| Left stick click (L3) | C-Up |
| L / ZL / ZR | N64 L / Z / R |
| + | Start |
| Right stick click (R3) | Open or close settings |
| Hold − and ZR together | Exit the game |

## Saves and updates

Close the game and back up `/switch/sssv-game/`. To update, **replace only `sssv-nx.nro`**. Keep the ROM and your existing files in place.

| File in the game folder | Contents |
| --- | --- |
| `default.sav` | Game progress on a normal launch |
| `sssv-native.json` | Settings |
| `cache/sssv-assets.o2r` | Local game data built from your ROM |

## Troubleshooting

<details>
<summary>My ROM is missing or rejected</summary>

Check that the uncompressed US 1.0 ROM sits directly beside the NRO. If you used the ZIP, check for an extra `switch/switch/` folder. Choose **Rescan** after correcting the files.

</details>

<details>
<summary>The game cannot prepare its data</summary>

Check free space and write access on the microSD card, then choose **Retry**. If the game starts, you can also open **R3 → Game Data → Rebuild archive on next startup**, confirm and relaunch. Rebuilding the cache leaves saves intact.

</details>

[Report a bug](https://github.com/Hellsing/sssv-nx/issues/new) with the version and build ID from **R3 → About**, the level or scene and steps to reproduce it. Please keep ROMs, extracted assets, saves and personal information private.

## Credits

[Hellsing](https://github.com/Hellsing) maintains **sssv-nx**, built on the [mkst/sssv decompilation](https://github.com/mkst/sssv) and [libultraship-nx](https://github.com/Hellsing/libultraship-nx), a fork of [MintCarasique/libultraship-nx](https://github.com/MintCarasique/libultraship-nx).

*Space Station Silicon Valley* was developed by DMA Design and published by Take-Two Interactive. This unofficial port includes no ROM or extracted game assets and is independent of Nintendo and the game's rights holders.

[Build from source](docs/BUILDING.md) · [Third-party notices](THIRD_PARTY_NOTICES.txt) · [Licensing](docs/licensing/position.md)
