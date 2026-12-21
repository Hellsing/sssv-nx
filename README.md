<h1 align="center">
  <img src="assets/logo/sssv-nx-banner.jpg" width="100%" alt="Space Station Silicon Valley">
</h1>

<div align="center">

A native Nintendo Switch port of DMA Design’s Nintendo 64 game.

[**Download v1.0.1 (ZIP)**](https://github.com/Hellsing/sssv-nx/releases/download/v1.0.1/sssv-nx-1.0.1.zip) · [NRO only](https://github.com/Hellsing/sssv-nx/releases/download/v1.0.1/sssv-nx.nro) · [Release notes](https://github.com/Hellsing/sssv-nx/releases/tag/v1.0.1) · [Checksums](https://github.com/Hellsing/sssv-nx/releases/download/v1.0.1/SHA256SUMS)

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/4133-space-station-silicon-valley/)

</div>

## Installation

You’ll need a Switch that can run homebrew in **application mode** and your own unmodified **US 1.0** Nintendo 64 ROM (8 MiB).

1. Extract the **ZIP** to the root of your microSD card. If you downloaded just the NRO, put it in `/switch/sssv-game/`.
2. Put your **uncompressed ROM** in the same folder. Any filename works. The port reads `.z64`, `.v64` and `.n64` files.
3. Open the Homebrew Menu in **application mode**. With the default Atmosphère setup, hold <kbd>R</kbd> while starting an installed game until the menu appears.
4. Launch **sssv-nx**. Your Switch prepares the game data on first launch. Press <kbd>+</kbd> at the title screen.

```text
/switch/sssv-game/sssv-nx.nro
/switch/sssv-game/SSSV.z64
```

**Keep the ROM on the card.** The port verifies it on every launch and reuses the cached game data.

<details>
<summary>My ROM isn’t recognized</summary>

Check that the ROM is directly beside the NRO. If you extracted the ZIP, look for an extra `switch/switch/` folder. Choose **Rescan** after moving the file.

The supported US 1.0 dump is **8,388,608 bytes**. This SHA-256 applies to the big-endian `.z64` image.

```text
B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473
```

Raw `.v64` and `.n64` files have different hashes. The port converts their byte order in memory and leaves the original files untouched.

</details>

<details>
<summary>Setup can’t prepare the game data</summary>

Check the free space and write access on your microSD card, then choose **Retry**. If the game starts, you can also open **R3 → Game Data → Rebuild archive on next startup**, confirm and relaunch. Rebuilding the cache keeps your saves intact.

</details>

## Settings

Click the **right stick (R3)** to open or close settings. Navigate with the D-pad or left stick. Press **A** to select, **left or right** to adjust a value and **B** to go back. Changes save automatically.

<p align="center">
  <a href="assets/screenshots/sssv-nx-menu-audio.jpg"><img src="assets/screenshots/sssv-nx-menu-audio.jpg" width="390" alt="Audio settings with separate volume controls for music and sound effects"></a>
  <a href="assets/screenshots/sssv-nx-menu-graphics.jpg"><img src="assets/screenshots/sssv-nx-menu-graphics.jpg" width="390" alt="Graphics settings with the frame counter and internal resolution options"></a>
</p>

The **Sound effects** slider also controls voices. In **Graphics**, start with **Native / automatic** and adjust the resolution if needed. You can also show the frame rate, adjust the stick deadzone and change the menu size and opacity.

<details>
<summary>Optional HD textures (development builds only)</summary>

**v1.0.1 does not support HD packs.** If your build has HD settings under **R3 → Mods**, you can replace selected textures, menu graphics and lettering.

1. Download the [ThreeToucans PC port source ZIP (Build 7.2)](https://github.com/ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort/archive/7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9.zip) and extract its `Textures/` folder.
2. Follow the [pack conversion guide](docs/m04a/hd-textures.md#pack-conversion-and-limits) on your computer. You’ll need the staged files from a native build. The PC pack won’t load directly on Switch.
3. Close the game and copy the converted folder to `/switch/sssv-game/Textures/`. Check that `manifest.json` sits directly inside it, alongside the `hd-*` folders.
4. Launch the game and turn on the categories you want under **R3 → Mods**. To compare the title logo, toggle **HD HUD, menu & title** on the title screen.

The game uses the original artwork wherever a replacement is missing or can’t be loaded.

</details>

## Controls

| Switch | Action |
| --- | --- |
| Left stick | Move |
| A / B | N64 A / B |
| X / Y | C-Right / C-Left |
| R | C-Down |
| Press the left stick (L3) | C-Up |
| L / ZL / ZR | N64 L / Z / R |
| + | Start |
| Press the right stick (R3) | Open or close settings |
| Hold − and ZR together | Exit the game |

## Updating

Close the game, back up `/switch/sssv-game/` and **replace only `sssv-nx.nro`**. Leave the ROM, save file (`default.sav`), settings (`sssv-native.json`) and `cache/` in place.

[Report a bug](https://github.com/Hellsing/sssv-nx/issues/new) with the version and build ID from **R3 → About**, the level or scene and the steps to reproduce it. Please keep ROMs, extracted data, saves and personal information private.

## How I built the port

I built **sssv-nx** with coding agents running **100% on DeepSeek**. I planned the changes and tested builds on my Switch.

| API requests | Tokens | Cost (USD) |
| ---: | ---: | ---: |
| 48,497 | 17,841,055,937 | $133.01 |

Between 22 November and 21 December 2026, I spent an average of **$2.74 per 1,000 API requests**.

## Credits

[Hellsing](https://github.com/Hellsing) maintains this port. It builds on the [mkst/sssv decompilation](https://github.com/mkst/sssv) and [libultraship-nx](https://github.com/Hellsing/libultraship-nx), a fork of [MintCarasique/libultraship-nx](https://github.com/MintCarasique/libultraship-nx).

*Space Station Silicon Valley* was developed by DMA Design and published by Take-Two Interactive. This unofficial port includes no ROM or extracted game assets and is independent of Nintendo and the game’s rights holders.

[Build from source](docs/BUILDING.md) · [Third-party notices](THIRD_PARTY_NOTICES.txt) · [Licensing](docs/licensing/position.md)
