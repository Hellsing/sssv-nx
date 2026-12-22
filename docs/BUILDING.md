# Building sssv-nx

This guide covers the native source route that compiles the game C from the
pinned [`mkst/sssv`](https://github.com/mkst/sssv) checkout for AArch64 Horizon OS
and hosts it on the pinned [`Hellsing/libultraship-nx`](https://github.com/Hellsing/libultraship-nx)
SDK fork (descended from `MintCarasique/libultraship-nx`). It is not the legacy
Recompile target. Build trees, staging trees, ROMs, generated game data and
release artifacts stay under gitignored paths and are never committed.

Hardware deployment, console safety (D-79: never restart the console without a
fresh explicit owner instruction), the canonical `/switch/sssv-game/` layout and
HIL automation are documented in [`HIL.md`](HIL.md). Installation/player
instructions and credits are in the top-level [`README.md`](../README.md).
Distribution/rights status, including the 2026-12-20 owner-confirmed
clearance for the public v1.0.0 native release (§11), the 2026-12-21
authorization of the same scope for v1.0.1 (§12) and the 2026-12-22
authorization of the same scope for v1.1.0 after owner hardware acceptance
(§13), is recorded in [`licensing/position.md`](licensing/position.md) and
[`THIRD_PARTY_NOTICES.txt`](../THIRD_PARTY_NOTICES.txt).

## Requirements

- **Windows host with PowerShell 7 (`pwsh`)** and the repositories' paths. The
  build helper resolves the toolchain explicitly:
  - Git for Windows at `C:\Program Files\Git\cmd` (used for pin/status checks
    and byte-preserving Git operations);
  - CMake and Ninja bundled with Visual Studio 18 BuildTools under
    `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake`;
  - Python 3 on `PATH`;
  - devkitPro at `C:\devkitPro` with devkitA64 GCC 16.1.0, libnx 4.12.0,
    deko3d, `switch-mesa`, `switch-sdl2`, `switch-glad`,
    `switch-libdrm_nouveau`, `switch-zlib`, `nacptool`, `elf2nro` and
    `nxlink` (`C:\devkitPro\tools\bin`, `C:\devkitPro\devkitA64\bin`).
- **Pinned out-of-tree checkouts** beside this repository (relative to the
  repository root, i.e. `..\sssv-native\`):
  - `..\sssv-native\sssv` - `mkst/sssv` at
    `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` (PR #170);
  - `..\sssv-native\libultraship-nx-fork` - `Hellsing/libultraship-nx`,
    branch `switch`, at `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` (Session 67
    commits, published on `origin/switch`; upstream base
    `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`).

  Both checkouts must be at the exact pinned revision with no staged,
  unstaged or untracked changes. Pins live in
  [`switch/native/pins.cmake`](../switch/native/pins.cmake) and are verified at
  configure time; the SDK is consumed directly from its clean checkout and is
  never staged or patched by this consumer. A fresh build also lets
  libultraship's CMake fetch its pinned dependencies (ImGui, spdlog, tinyxml2,
  libzip, nlohmann_json, stb, prism, Monocypher, ThreadPool) into the build
  tree's `_deps/` directory.
- **Your own verified US 1.0 ROM for building** (private, never committed):
  - 8,388,608 bytes, big-endian `.z64`, at the default path
    `rom/SpaceStation Silicon Valley (USA).z64` (gitignored; see
    [`rom/README.md`](../rom/README.md)) or passed with `-RomPath`.
  - XXH3-64 `912a068aadb0d0c5`; SHA-256
    `B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`.
  - This is a **build-time** requirement in canonical big-endian form.
    The built NRO's runtime loader is more flexible: it scans
    `/switch/sssv-game/` (plus the launch/CWD directory) for any filename with
    a valid `.z64`/`.v64`/`.n64` content header, converts byte order only in
    memory, and verifies the same SHA-256 without modifying the original file.
- **A Python 3.10 venv with the decomp extraction/conversion packages** for
  preparing the private data stage and image conversion. The default expected
  interpreter is `out/native/tools/venv-splat310/Scripts/python.exe`
  (`splat64[mips]==0.40.1`, `spimdisasm==1.40.3`, `pypng`, `xxhash` and the
  other entries in the pinned checkout's `requirements.txt`). Override with
  `-ImagePython` if needed.
- **WSL with GCC** for the portable host-test builder scripts, or MSVC as
  described in [`switch/native/tests/README.md`](../switch/native/tests/README.md).
  The builder scripts under `switch/native/tests/build_*_host_test.py` use
  WSL GCC with ASan/UBSan; several test sources can also be compiled with
  MSVC using the commands in that README.

## Prepare the private data stage

Run this once per pinned checkout/ROM (or when the ROM changes). It verifies
the ROM first, stages `baserom.us.z64` inside the out-of-tree checkout, runs
splat `split` + `fixup_tlut.py` + splat `split` (the decomp's `make extract`
sequence), and checks the pinned checkout remains tracked-clean. The generated
`src.us/data/inc/*.inc.c` fragments stay out-of-tree and untracked/gitignored.

```powershell
python switch/native/tools/stage_game_data.py `
  --python out/native/tools/venv-splat310/Scripts/python.exe `
  --checkout ..\sssv-native\sssv `
  --rom "rom/SpaceStation Silicon Valley (USA).z64"
```

`gen_glyph_widths.py` is invoked during source staging; it parses the pinned
`asm/data/2FA70.data.s` and writes a verified initialized `D_80154370[400]`
definition into the build stage (never committed). `gen_runtime_assets.py`
then emits the final staged `src/sssvnx_glyph_widths.c` as a payload-free
BSS-only `D_80154370[400]` skeleton; the 400-byte table is populated from the
verified ROM at runtime and is not embedded in the NRO. `gen_game_assets.py`
invokes the pinned decomp
`tools/image_converter.py` with `SSSVNX_IMAGE_PYTHON` (default:
`out/native/tools/venv-splat310/Scripts/python.exe`) for the raw image assets.

## Configure and build

From the repository root, the default build (audio disabled) is:

```powershell
pwsh switch/native/tools/build_native.ps1 `
  -BuildDir out/native/build-sssv-nx `
  -BuildId sssv-nx-20261216 `
  -LinkGame -Overlay2Linked `
  -GameStageDir out/native/staged/sssv-sssv-nx
```

Routine development reuses the stable build tree `out/native/build-sssv-nx`
incrementally with the paired stage `out/native/staged/sssv-sssv-nx`: omit
`-Fresh` while pins, toolchain, flags and generated inputs match (configuring
still regenerates the stage from the pinned sources), and keep a separate
stable pair for an incompatible configuration instead of mixing flags in one
tree. `-Fresh` deletes the specified build directory and configuring
regenerates the entire stage; reserve it for intentional clean rebuilds and
isolated release or clean-build trees such as the release example below, and
never use `-NoConfigure` to bypass required staging or regeneration. Keep
published release trees immutable. Name task-owned scratch build/stage
directories for the task and remove only those exact paths when the task ends
after confirming no build or test uses them; keep the stable pair, fixtures,
releases, evidence and HIL state. No tooling sweeps `out/`; scratch deletion is
explicit.

The audio-enabled release configuration adds `-NativeAudio`. The narrow
release-version option selects the NACP display version and the About screen
version while keeping the separate build ID; it is valid only for a normal
linked game build (not diagnostic/early-boot diagnostic builds). The v1.1.0
release build (the v1.0.0/v1.0.1 release trees remain preserved):

```powershell
pwsh switch/native/tools/build_native.ps1 -Fresh `
  -BuildDir out/native/release-1.1.0 `
  -GameStageDir out/native/staged/release-1.1.0 `
  -BuildId sssv-nx-1.1.0 `
  -ReleaseVersion 1.1.0 `
  -LinkGame -Overlay2Linked -NativeAudio
```

Key build facts:

- `SSSVNX_NATIVE_AUDIO=OFF` is the default; `-NativeAudio` enables the
  clean-room native audio route. `SSSVNX_NATIVE_DIAGNOSTIC=OFF` and
  `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=OFF` are the production defaults.
- `-ReleaseVersion` is validated as `[A-Za-z0-9._-]{1,15}`; `-BuildId` is
  validated as `[A-Za-z0-9._-]{1,64}`. NACP fields are length-checked at
  configure time (title <= 511 bytes, author <= 255 bytes, display version
  <= 15 bytes because its field is 16 bytes including NUL). Without
  `-ReleaseVersion`, diagnostic-aware identities remain `0.1.0-m04a`,
  `0.1.0-m04a-diag` and `0.1.0-m04a-bootdiag`.
- NACP visible identity: title `sssv-nx`, author `Hellsing`; the approved
  256x256 baseline 4:4:4 RGB JPEG icon is embedded from
  [`assets/logo/sssv-nx-icon.jpg`](../assets/logo/sssv-nx-icon.jpg). It is
  converted from the maintainer-supplied square source
  `assets/logo/sssv-nx-icon-source.jpg` by `tools/brand/make_logo.py`; the
  normal build uses the checked-in JPEG directly (no artwork tool required).
  The icon is listed in the target's `LINK_DEPENDS`, so changing only the JPEG
  relinks the target and regenerates the NRO.
- Outputs in the build directory:
  - `sssv-nx.nro` — canonical game NRO (stable executable name);
  - `native/sssvnx-native.elf` — matching ELF with symbols;
  - `sssvnx-native.map` — matching linker map;
  - `sssvnx-native.nacp` — packaged NACP (16 KiB);
  - `evidence/tools.txt` — resolved tool report.
  `sssvnx-stub.nro` is a separate non-game control artifact. The build's
  POST_BUILD steps run the link, UAM isolation, runtime payload and audio
  provenance audits and fail closed on any violation.
- The staged game source and generated runtime metadata/skeletons live under
  the isolated `-GameStageDir` (gitignored `out/`); they are inputs to the
  build, not committed files or release assets.

## Verify an artifact

Run the full native audit with the exact build ID, NRO, ELF and map (add
`--expect-nacp-version` to assert the packaged display version, and
`--expect-icon assets/logo/sssv-nx-icon.jpg` to assert the embedded ASET icon
byte-for-byte against the approved JPEG):

```powershell
python switch/native/tools/audit_artifact.py --profile full-native `
  --expect-build-id sssv-nx-1.1.0 `
  --expect-nacp-version 1.1.0 `
  --expect-icon assets/logo/sssv-nx-icon.jpg `
  --nro out/native/release-1.1.0/sssv-nx.nro `
  --elf out/native/release-1.1.0/native/sssvnx-native.elf `
  --map out/native/release-1.1.0/sssvnx-native.map
```

Check undefined symbols with the matching devkitA64 binutils (`nm -u` must be
empty):

```powershell
& C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe -u `
  out/native/release-1.1.0/native/sssvnx-native.elf
```

The build's automatic POST_BUILD audits are:

- `audit_link.py --phase native` — archive/link closure and absence of legacy
  runtime/code sources;
- `audit_uam_isolation.py` — UAM symbol/COMDAT isolation and diagnostic marker
  state;
- `audit_runtime_payload.py` — generated skeleton/BSS-only and 192-anchor
  ROM-payload absence checks on the NRO, ELF and generated objects;
- `audit_audio_provenance.py` — clean-room audio provenance and rejection of
  proprietary `csplayer.c` reintroduction via sources, staging, stale objects,
  archives, map, ELF or NRO (it also records the remaining pinned 2.0I header
  boundary, including `audio_task.c`, as open scope).

### Host checks

From the repository root:

```powershell
python -m unittest discover -s switch\native\tests -p "test_*.py"
python -m unittest discover -s tools\hil -p "test_*.py"
python tools/hil/switch_hil.py self-check
python tools/hygiene/check_references.py
python switch/native/tools/gen_embedded_notices.py --check
```

#### Change-to-check selection

Use the smallest check that covers the change and expand only along real
dependencies. Assign each check to one runner; reviewers read the recorded
results instead of repeating passed commands. A skipped case, a zero-test
invocation or exit code 77 is not a pass. Keep the full release verification
path above and the release build/audit path in this guide for releases and
relevant integration changes; retain all mandatory binary, provenance,
isolation, save and data-safety checks and respect CMake POST_BUILD audits.

| Change | Default check (reuse existing commands) |
|---|---|
| Prose, README, links, notices, metadata, branding | `git diff --check` plus `python -m unittest discover -s switch\native\tests -p "test_repo_references.py"` (hygiene scanner and active-doc links); `python -m unittest discover -s switch\native\tests -p "test_release_metadata.py"` for README, notice-rendering/branding and release-metadata contracts (it already checks embedded-notice sync, so do not run `gen_embedded_notices.py --check` again on unchanged inputs). |
| Focused Python tooling or staging transform | Run only the smallest affected test module under `switch/native/tests`, for example `python -m unittest discover -s switch\native\tests -p "test_cmd61_staging.py"` or `python -m unittest discover -s switch\native\tests -p "test_pos_staging.py"`, plus its matching behavior test. Keep standalone entry points such as `python switch/native/tests/test_dispatch_logging_gap.py` explicit for relevant changes. |
| GUI contract, menu, startup or config behavior | `python -m unittest discover -s switch\native\tests -p "test_sssv_gui_contract.py"` plus `python switch/native/tests/build_gui_imguihost_test.py` (actual ImGui behavior) and, for SDK persistence/relaunch changes, `python switch/native/tests/build_config_persistence_host_test.py`. |
| Optional HD texture pack core/adapter/converter or Mods rows | `python switch/native/tests/build_hd_texture_host_test.py`, `python switch/native/tests/build_hd_texture_pack_host_test.py` (returns 77 if the local converted pack is absent), `python -m unittest discover -s switch\native\tests -p "test_hd_*.py"`, and `python switch/native/tests/build_mods_host_test.py`; see [`m04a/hd-textures.md`](m04a/hd-textures.md) for the converter command. |
| Rendered asset layout or lighting/shadow investigation | `python -m unittest discover -s switch\native\tests -p "test_rendering_investigation_contract.py"`, `python -m unittest discover -s switch\native\tests -p "test_runtime_assets_tooling.py"` plus `python switch/native/tests/build_runtime_assets_host_test.py`; details in [`m04a/rendering-investigation.md`](m04a/rendering-investigation.md). |
| Native audit, provenance, payload, UAM or runtime-assets tooling | Matching gate/behavior tests: `test_uam_isolation.py` for UAM fixtures, `test_runtime_assets_tooling.py` plus `python switch/native/tests/build_runtime_assets_host_test.py`, `test_audio_provenance.py` for audio provenance. A built target also runs its CMake POST_BUILD audits. |
| HIL offline automation, observers, markers or device contracts | Only the affected module(s) under `tools/hil`, for example `python -m unittest discover -s tools\hil -p "test_interactive_menu.py"`; add `python tools/hil/switch_hil.py self-check` only when its CLI/self-check contract changed. Use the full offline HIL suite for release or relevant integration changes. |
| Release, cross-cutting or integration change | Full Host checks block above plus the release build/audit/verification path in this guide. |

Do not run a blanket audio, graphics, save, asset, GUI or hardware sweep for a
focused change. Repeat a passed check only when its inputs changed, a failure
needs diagnosis or repeatability is itself the requirement.

The buildable host regressions are listed in
[`switch/native/tests/README.md`](../switch/native/tests/README.md). The HD
converter check requires the project Python venv (with `xxhash`) so it is not
skipped; system Python reports one skip for that test. The frequently used
scripts include:

```powershell
python switch/native/tests/build_rom_discovery_host_test.py
python switch/native/tests/build_runtime_assets_host_test.py
python switch/native/tests/build_filesystem_safety_host_test.py
python switch/native/tests/build_config_persistence_host_test.py
python switch/native/tests/build_gui_imguihost_test.py
python switch/native/tests/build_mods_host_test.py
python switch/native/tests/build_hd_texture_host_test.py
python switch/native/tests/build_hd_texture_pack_host_test.py
python switch/native/tests/build_audio_bridge_ff_host_test.py
python switch/native/tests/build_audio_al_host_test.py
python switch/native/tests/build_audio_al_csplayer_host_test.py
python switch/native/tests/build_audio_al_abi_compare_host_test.py
python switch/native/tests/build_audio_game_host_test.py
python switch/native/tests/build_audio_sfx_coverage_host_test.py
python switch/native/tests/build_audio_sfx_mixed_coverage_host_test.py
```

Some scripts need the local verified ROM (they return skip code 77 when it is
absent) or cached dependency sources under `out/native/build-*/_deps`
(`build_gui_imguihost_test.py` / `build_config_persistence_host_test.py`).
Audio host tests compare the native clean-room AL player against the synthetic
suite, ABI entries, game newscaster/SFX mixing and the full SFX bank coverage.
The test suite README carries the complete historical matrix and the MSVC
compile commands for the C++ suites.

## Runtime layout and launch

On the console the canonical game folder is `/switch/sssv-game/`:

| Path | Purpose |
|---|---|
| `/switch/sssv-game/sssv-nx.nro` | the one canonical game NRO (overwritten per deployment) |
| `/switch/sssv-game/rom.z64` (or any filename in that folder) | the player's verified US 1.0 ROM (any filename/format; the runtime discovers it) |
| `/switch/sssv-game/default.sav` | game progress on a normal launch (cwd-relative `./default.sav`) |
| `/switch/sssv-game/sssv-native.json` | menu settings (safe alternate names may be chosen if it conflicts with a non-config file) |
| `/switch/sssv-game/cache/sssv-assets.o2r` | game data archive generated from the verified ROM on first launch (rebuilt transactionally when requested/corrupt) |
| `/switch/sssv-game/native-{diag,boot,snapshot}.log` | owned durable diagnostic logs (boot/snapshot only for diagnostic builds) |
| `/switch/sssv-game/saves/<save-id>/default.sav` | isolated disposable saves for HIL runs (`--save-id=m04-*`) |
| `/switch/sssv-game/Textures/` | optional user-supplied HD texture pack (`manifest.json` + category PNGs); never required and never part of the base archive or release |

The NRO embeds no ROM image or extracted runtime-asset payload and needs only
the NRO plus the player's ROM for a fresh install; initialized upstream C data
tables are compiled game translation units (see `THIRD_PARTY_NOTICES.txt`).
Runtime settings and saves are
described in the README; deployment, NXLink/HIL commands, recovery and safety
rules are in [`HIL.md`](HIL.md). Never restart the console under D-79; use the
established non-restarting workflow and isolated save IDs for tests.

## Notices and release files

- [`THIRD_PARTY_NOTICES.txt`](../THIRD_PARTY_NOTICES.txt) is the current
  companion notice file and is embedded in the NRO (shown in `R3 -> About`,
  paginated). Keep it in sync with
  `switch/native/src/sssv_embedded_notices.h` via
  `python switch/native/tools/gen_embedded_notices.py`.
- [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md) and `LICENSES/` retain
  the historical notices and license texts; `LICENSES/libultraship-nx-MIT.txt`
  is the complete MIT notice from the pinned SDK fork, and
  `LICENSES/newlib-COPYING.NEWLIB.txt` is the verbatim `COPYING.NEWLIB` from
  the newlib-4.6.0.20260123 source release (also reproduced in
  `THIRD_PARTY_NOTICES.txt` and the embedded notices).
- The public releases are published at
  <https://github.com/Hellsing/sssv-nx/releases/tag/v1.0.0>,
  <https://github.com/Hellsing/sssv-nx/releases/tag/v1.0.1> and
  <https://github.com/Hellsing/sssv-nx/releases/tag/v1.1.0> under the
  owner-confirmed clearances recorded in
  [`licensing/position.md`](licensing/position.md) §11, §12 and §13. Release
  staging produces `sssv-nx.nro`, the versioned archive (for v1.1.0,
  `sssv-nx-1.1.0.zip`, containing only `switch/sssv-game/sssv-nx.nro` so
  extraction to the microSD card root places the NRO in the canonical folder),
  `THIRD_PARTY_NOTICES.txt` and `SHA256SUMS`; never include ELF/map files,
  logs, saves, ROMs, generated archives, caches or build trees. No binaries or
  ROM-derived files are committed to this repository.
