<h1 align="center">
  <img src="assets/logo/sssv-nx-banner.jpg" width="100%" alt="Space Station Silicon Valley">
</h1>

<div align="center">

A native Nintendo Switch port of DMA Design's Nintendo 64 game.

[**Download v1.1.0 (ZIP)**](https://github.com/Hellsing/sssv-nx/releases/download/v1.1.0/sssv-nx-1.1.0.zip) · [NRO only](https://github.com/Hellsing/sssv-nx/releases/download/v1.1.0/sssv-nx.nro) · [Release notes](https://github.com/Hellsing/sssv-nx/releases/tag/v1.1.0) · [Checksums](https://github.com/Hellsing/sssv-nx/releases/download/v1.1.0/SHA256SUMS)

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/4133-space-station-silicon-valley/)

</div>

## What's new in v1.1.0

- **Widescreen gameplay** — interactive levels use improved native 16:9 visibility, with animals, collectibles and world objects visible across more of the expanded view.
- **Optional HD textures and fonts** — add higher-resolution artwork for supported world textures, HUD/menu/title graphics and fonts. HD replacements are optional and the game keeps its original artwork wherever a replacement is unavailable.
- **New Mods menu** — customize title-screen controls, startup sequence skipping, animal detail distance, fast-forward, HD world textures, HD HUD/menu/title graphics and HD fonts under **R3 → Mods**.
- **Fast-forward** — press **Minus** to toggle 2x fast-forward and press it again to return to normal speed. You can also select 4x or switch to Hold activation in the Mods menu.
- **Graphics and compatibility** — improves terrain rendering, including behind-eye fog handling that can affect camera-dependent ground color, improves the DMA Design opening animation and world-space sprite/billboard rendering, updates the game decompilation and rendering backend, and improves texture replacement fallback.

## Installation

You'll need a Switch that can run homebrew in **application mode** and your own unmodified **US 1.0** Nintendo 64 ROM (8 MiB).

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
<summary>My ROM isn't recognized</summary>

Check that the ROM is directly beside the NRO. If you extracted the ZIP, look for an extra `switch/switch/` folder. Choose **Rescan** after moving the file.

The supported US 1.0 dump is **8,388,608 bytes**. This SHA-256 applies to the big-endian `.z64` image.

```text
B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473
```

Raw `.v64` and `.n64` files have different hashes. The port converts their byte order in memory and leaves the original files untouched.

</details>

<details>
<summary>Setup can't prepare the game data</summary>

Check the free space and write access on your microSD card, then choose **Retry**. If the game starts, you can also open **R3 → Game Data → Rebuild archive on next startup**, confirm and relaunch. Rebuilding the cache keeps your saves intact.

</details>

## Settings

Click the **right stick (R3)** to open or close settings. Navigate with the D-pad or left stick. Press **A** to select, **left or right** to adjust a value and **B** to go back. Changes save automatically.

<p align="center">
  <a href="assets/screenshots/sssv-nx-menu-audio.jpg"><img src="assets/screenshots/sssv-nx-menu-audio.jpg" width="390" alt="Audio settings with separate volume controls for music and sound effects"></a>
  <a href="assets/screenshots/sssv-nx-menu-graphics.jpg"><img src="assets/screenshots/sssv-nx-menu-graphics.jpg" width="390" alt="Graphics settings with the frame counter and internal resolution options"></a>
</p>

The **Sound effects** slider also controls voices. In **Graphics**, start with **Native / automatic** and adjust the resolution if needed. You can also show the frame rate, adjust the stick deadzone and change the menu size and opacity.

### Mods defaults

Open **R3 → Mods** to change the curated enhancements. A fresh install (or missing/invalid settings) starts with these defaults; existing valid user settings are preserved:

| Setting | Default |
| --- | --- |
| Title screen buttons | +, A or B |
| Skip startup sequences | + or A |
| Animal detail distance | Extended |
| Fast forward | 2x |
| Fast forward activation | Toggle |
| Fast forward shortcut | Minus |
| HD world textures | On |
| HD HUD, menu & title | On |
| HD text | On |

Normal gameplay starts at **1x**. Press **Minus** to activate **2x** fast-forward and press **Minus** again to return to normal speed. While fast-forward is active, game audio is temporarily muted; normal audio and your volume settings return at 1x. The **Minus + ZR** application-exit chord does not enable fast-forward.

<details>
<summary>Optional HD textures and fonts</summary>

HD artwork is optional and is **not included** in the download. The game uses its original artwork wherever a replacement is missing or cannot be loaded. The supported pack format covers selected world textures, HUD/menu/title graphics and fonts; it does not replace every original texture. Converted pack artwork is third-party/user-supplied material and is not licensed or distributed by sssv-nx; only convert and use packs you have the right to use.

1. Download the [ThreeToucans PC port source ZIP (Build 7.2)](https://github.com/ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort/archive/7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9.zip) and extract its `Textures/` folder.
2. Follow the [pack conversion guide](docs/m04a/hd-textures.md#pack-conversion-and-limits) on your computer. You'll need the staged files from a local native build and the project Python environment with `xxhash`. The PC pack won't load directly on Switch.
3. Close the game and copy the converted folder to `/switch/sssv-game/Textures/`. Check that `manifest.json` sits directly inside it, alongside the `hd-*` folders.
4. Launch the game. The HD categories are **On** by default for a fresh configuration; you can toggle them under **R3 → Mods**. To compare the title logo, toggle **HD HUD, menu & title** on the title screen.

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
| Minus | Toggle fast-forward (default) |
| Hold - and ZR together | Exit the game |

## Updating

Close the game, back up `/switch/sssv-game/` and **replace only `sssv-nx.nro`**. Leave the ROM, save file (`default.sav`), settings (`sssv-native.json`), `cache/` and optional `Textures/` folder in place. Saves and valid settings carry over from v1.0.0 and v1.0.1; the game may automatically regenerate its asset cache after updating.

[Report a bug](https://github.com/Hellsing/sssv-nx/issues/new) with the version and build ID from **R3 → About**, the level or scene and the steps to reproduce it. Please keep ROMs, extracted data, saves and personal information private.

## How I built the port

I built **sssv-nx** with coding agents running **100% on DeepSeek**. I planned the changes and tested builds on my Switch.

| API requests | Tokens | Cost (USD) |
| ---: | ---: | ---: |
| 48,497 | 17,841,055,937 | $133.01 |

Between 22 November and 21 December 2026, I spent an average of **$2.74 per 1,000 API requests**.

## Credits

[Hellsing](https://github.com/Hellsing) maintains this port. It builds on the [mkst/sssv decompilation](https://github.com/mkst/sssv) and [libultraship-nx](https://github.com/Hellsing/libultraship-nx), a fork of [MintCarasique/libultraship-nx](https://github.com/MintCarasique/libultraship-nx). Optional HD packs can be converted from the [ThreeToucans PC port](https://github.com/ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort) texture layout.

*Space Station Silicon Valley* was developed by DMA Design and published by Take-Two Interactive. This unofficial port does not include the original ROM or any extracted asset archive; game data is prepared on your Switch from your own ROM. It is independent of Nintendo and the game's rights holders.

[Build from source](docs/BUILDING.md) · [Third-party notices](THIRD_PARTY_NOTICES.txt) · [Licensing](docs/licensing/position.md)
