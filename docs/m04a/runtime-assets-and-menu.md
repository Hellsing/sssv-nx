# Runtime Assets, O2R Archive and Controller Config Menu (Session 56)

**Session date:** 2026-12-19 (offline local development only; physical Switch
unavailable this session). **Starting HEAD:** `2afb95e262b1abdf9775d9937ca2e273e703af34`
(`main`). **Pins unchanged and clean:** `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`; SDK fork
`Hellsing/libultraship-nx` `8a9928f666ac3870a3ac85aac17803d6c5d91188`.
**Session 56 also retires the special session-handoff workflow** (see
`AGENTS.md`, `docs/HANDOFF.md` archival notice and `docs/README.md`).

Nothing in this document is a hardware result. Every behavior below is
host/build/audit verified; **on-device runtime validation, R3 menu interaction,
no-ROM screen interaction, first-run extraction timing, audio listening and
human N08/N07 acceptance are NOT PERFORMED** in Session 56 and remain open.

## 1. Automatic ROM discovery and verification

* New portable core: `switch/native/src/sssvnx_rom_core.{h,c}`,
  `sssvnx_sha256.{h,c}`, `sssvnx_rom_identity.h`. Used by the Horizon loader and
  by host tests; ROM candidates are only read, never written/renamed/deleted.
* Accepted input byte orders: `z64` (canonical big-endian), `v64` (16-bit
  swapped), `n64` (32-bit little-endian). Files are normalized in memory to the
  canonical 8 MiB big-endian image; the original file is untouched.
* Identity is **SHA-256 only** over the complete normalized image:
  `B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`
  (`0x800000` bytes, US 1.0). Header name/country/CRC are diagnostics only.
  On Horizon SHA-256 uses libnx `sha256CalculateHash`; host tests use the
  portable SHA-256 implementation.
* Discovery accepts arbitrary filenames (spaces, Unicode bytes, mixed case, no
  extension) and scans non-recursively: canonical
  `sdmc:/switch/sssv-game/`, current working directory (when not a filesystem
  root) and the launch `argv[0]` directory (when reliably available and not a
  root). Duplicate directory paths are scanned once; parent-escaping (`..`) and
  root-like paths are rejected; the scan table is heap-allocated (no large
  stack array). Candidates are prefiltered by size/header then fully
  SHA-verified; selection is deterministic by sorted path; bounded candidate
  diagnostics are logged as `SSSV_NATIVE_ROM_REJECT reason=... path=...`.
* Explicit `--rom=<path>` remains exact: only that path is probed and there is
  **no discovery fallback** (including a supplied empty path, rejected as
  `argument`). A failed explicit override never silently scans.
* `rom_loader.c` wraps this core for Horizon (the CWD buffer is static, not a
  dangling stack pointer): failed attempts reset the per-attempt failure count
  and keep the state retryable (`Rescan` / `Retry`); startup failures do not
  poison run-state before `sssv_native_startup_prepare` records the specific
  first failure. Existing markers retained: `SSSV_NATIVE_ROM_PATH`,
  `SSSV_NATIVE_ROM loaded`, `SSSV_NATIVE_ROM_REJECT`, `SSSV_NATIVE_ROM_HEADER`.
* Host regression: `switch/native/tests/rom_discovery_test.c` via
  `build_rom_discovery_host_test.py` (WSL GCC ASan+UBSan) —
  `RESULT: PASS checks=42 failures=0` covering SHA vectors, all three byte
  orders, arbitrary/Unicode/no-extension/mixed-case names, wrong size,
  valid-header/corrupt-body rejection, missing/corrupt/multiple candidates,
  explicit override no-fallback (including empty explicit path), non-recursive/
  dedupe, retry and ROM immutability.

## 2. Payload-free runtime assets

`switch/native/tools/gen_runtime_assets.py` replaces every compiled build-owned
data unit with uninitialized BSS storage plus metadata/descriptors and compact
decode recipes. No game data bytes are written into C sources or linked
sections; generated metadata totals **3479 asset descriptors**: 2614 data
symbols, 333 images (176 raw, 54 palette, 102 RNC with dynamic compressed
length read from the header at extraction, 1 binary overlay-2 mip asset), 112
overlay-2 typed symbols + 73 layout pads (117 typed recipes), 33 Dan rig
recipes (and raw keyframe arrays), 4 terminal scalars + 4 explicit terminal
padding slots (preserving the original 16-byte layout at offsets 0/4/8/12,
verified in the target object with `readelf`), and `struct107[68]` + remainder
plus glyph table. Total BSS capacity **1,758,742 bytes**; total statically
sized canonical bytes **1,177,726 bytes** (RNC payload lengths are dynamic, so
the archive runtime total is larger).

Generator fail-closed/validation hardening:

* ROM SHA-256 and size are checked against `rom_assets.json` up front before
  any stage output is written; descriptor ROM-range checks run before all
  generated outputs are published from an in-memory pending-write map.
* Image records are validated against the ROM gap: bytes must not exceed the
  BSS array gap capacity; ROM start/ranges and per-asset SHA-256 are checked.
* Source conditionals are resolved only for exact supported directives
  (`AVOID_UB`, `BUGFIX`); compound conditions, `#elif`, stray `#else/#endif`
  and unknown directives fail closed. Pointer-array parsing handles multiple
  declarations per file and rejects unparsed declarations. Scalar/u8 ranges
  are bounds-checked and truncated ROM input produces a controlled error.
* When built with `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`, the generator emits no
  overlay-2/Dan/standalone/terminal descriptors or files (only base data,
  images and glyph); the audit accepts `--overlay2-disabled` for that layout.
  The pre-existing OFF game link still has unresolved overlay-2/Dan symbols
  (ON-only data closure); production/fallback use ON.

Runtime decoders in `switch/native/src/sssvnx_assets.c`: Vtx/Gfx (incl. the
`AVOID_UB` source-intent flag), RigKeyframe/DemoInput/scalars, RigAnimation
84-byte N64 header -> host LP64 layout with keyframe pointers bound to BSS
arrays and N64 pointer tokens checked, ObjectData 247 rows x `0x9C` -> host
`0xB8` with 256 pointer bindings, typed overlay data, images/glyph, RNC and
zero placeholders. Typed decoder strides are validated per element kind
(`elem_size` must equal the fixed stride and `src_size % stride == 0`), and
ObjectData binding pointers/counts are null/bounds checked. Compile-time ABI
layout asserts remain in `abi_game_contract.c`.

The 637 old `src.us/data/*.c` payload translation units, the image `.incbin`
assembly, typed generated payload C files and embedded glyph table are no
longer compiled into the game library or NRO. Source staging still generates
metadata/registration tables (`sssvnx_rom_segments.s` absolute ROM offset
constants, `sssvnx_static_tokens.c`, `sssvnx_asset_symbols.c`) containing no
game data bytes.

## 3. Local O2R archive + authenticated transactional startup store

`switch/native/src/sssvnx_archive.{h,c}` is a portable dependency-free
ZIP-STORE writer/reader/validator. The generated archive is a standard ZIP
(CRC-32, central directory, EOCD) with entries `assets/<symbol>`,
`manifest.bin` and `manifest.json`, readable by libzip/O2R tooling and Python
`zipfile` (3481 entries: 3479 assets + two manifests). Versioned manifest
(`SSSVNXA1`, version 1) records ROM SHA-256, asset count, total bytes, and
per-entry name/kind/flags/size/CRC/ROM offset; `manifest.json` exposes
`{"format":"sssvnx-o2r","version":1,...}`. Entries store only portable extracted
slices of the verified ROM (never host pointers or ObjectData/RigAnimation ABI
layouts).

Strict validation rejects truncated/malformed ZIP, non-STORE methods,
unsupported flags, local-vs-central mismatches, out-of-range offsets/sizes,
CRC mismatches, trailing central-directory bytes, missing/duplicate/misordered
manifest entries, manifest/descriptor mismatch, capacity overflow, wrong ROM
SHA-256 and malformed JSON. Additional Session 56 hardening:

* Entry names and sizes are bound to the descriptor/manifest layout **before**
  CRC hashing, bounding hash work against overlapping/oversized entries; the
  CRC implementation is stateless (no lazy shared table).
* **Payload authentication:** every archive entry is compared byte-for-byte
  with the ROM-extracted slice from the verified ROM buffer; a ZIP/manifest-
  valid archive built from mutated ROM data (or otherwise tampered) is
  rejected with `archive-rom-mismatch` and rebuilt by the store.
* A validated archive whose decode fails is closed and falls through to a
  transactional rebuild from the verified ROM instead of bricking startup.
* Archive path `sdmc:/switch/sssv-game/sssv-assets.o2r`. Startup order: if not
  rebuilding, open+validate existing archive (restore validated `.bak` when
  missing) else build `.tmp` from verified ROM -> strict-validate -> promote
  with `.bak` backup/restore-on-failure -> remove `.bak` -> reopen/validate and
  decode every asset into BSS before any game thread starts. A failed rebuild
  leaves the prior archive untouched and removes the temp file. A
  menu-requested rebuild (`sssv.gameData.rebuildNextStartup=1`) is consumed on
  the next startup, rebuilds from the verified ROM and **never touches save
  files**.

Host regression (`build_runtime_assets_host_test.py` +
`runtime_assets_host_test.c`, WSL GCC ASan+UBSan):
`RESULT: PASS checks=55 failures=0 digest=F9FCB66B96D876BA` (golden digest
pinned; regenerated deterministic outputs compared byte-for-byte with the
staged files) plus `ZIP_COMPAT: PASS entries=3481 format=sssvnx-o2r version=1`
(stdlib `zipfile.testzip()` clean). It covers full decoder vs reference,
archive round trip, wrong-ROM rejection, **tampered-ZIP-valid archive
rejection + rebuild**, corrupted/truncated archive rejection, first/second
boot, explicit rebuild, corrupt-store rebuild, `.bak` recovery, failed rebuild
preserving prior archive, and ObjectData bindings.

## 4. Startup UI and config menu

Implemented in `switch/native/src/sssv_gui.{h,cpp}` and
`sssv_startup.{h,cpp}` using the existing libultraship ImGui/deko3d/
ControlDeck/Config/CVar stack (SDK fork unmodified; builds without libultraship
or without the game target are compile-guarded).

**Startup flow:** `native_main` calls `sssv_gui_init()` after LUS init and
`sssv_native_startup_prepare(bounded, archive_path)` before
`sssv_native_game_boot()`.
* Progress screen renders throttled GUI-only frames from the archive progress
  callback (phase + completed/total + detail; 45 ms/phase/completion throttle).
  GUI close/error during progress is propagated (no further ticks after abort)
  and handled on return. Partial GUI init rolls back registered windows.
* If no verified ROM is present: normal mode shows a ROM-missing screen with
  `Rescan`/`Exit`; Rescan calls `sssv_native_rom_retry()` and retries the
  screen if still missing. **Bounded test mode fails closed immediately** with
  `game-boot-rom-rejected`.
* Asset failure: normal mode shows Retry/Exit; bounded mode records
  `asset-store` and fails closed; rebuild flag is cleared only after a
  successful rebuild.
* Startup user exit before game boot is recorded as `pre_boot_exit`; normal
  mode PASS `user-exit`, bounded mode fails closed (`run-ended-early`).
* No-ROM screen states the canonical folder, supported formats/filenames and
  expected SHA-256; no card writes occur from this screen.

**Config menu (`R3`):**
* The `SSSV Menu` `GuiWindow` is constructed with no visibility CVar and
  `isVisible=false` every launch. Its `SetVisibility` override ignores external
  `Gui::ToggleVisibility()` (Escape/GamepadBack shortcuts), so the menu cannot
  open before gameplay or persist open across launches. Only startup screens
  and the physical R3 handler call `ForceVisible`.
* Physical R3 is read directly from connected SDL gamepads in the single
  main-thread input pump (`controller_bridge.cpp`): rising edge only (held
  presses toggle once; rapid presses toggle each edge; reconnect/release reset
  edge state; ignored during startup screens and confirmation modals).
  `gControlNav` is forced to 1; ControlDeck gamepad navigation enables and
  game input is blocked; the bridge additionally zeroes published buttons and
  sticks on all ports whenever `sssv_gui_game_input_allowed()` is false.
* **R3/C-Up conflict resolution:** LUS Switch defaults map N64 C-Up to SDL
  `RIGHTSTICK`. R3 is reserved for the menu toggle; the input pump strips N64
  C-Up while physical R3 is held and synthesizes N64 C-Up from physical **L3
  (left stick click)** during gameplay. Plus/Start, Minus+ZR exit with N64 R
  suppression, sticks, A/B/X/Y and shoulders/triggers are unchanged. This is
  documented in CONTROLS.
* **Stick deadzone:** `sssv.controls.deadzone` is written to
  `GlobalSDLDeviceSettings` and **also applied directly in the input pump**
  (zero below the percentage threshold and rescale remaining travel to full
  range, clamped 0-50%), because the pinned SDK's analog axis-to-axis mappings
  do not consult that threshold. Controller host test `44/0` covers threshold
  0 passthrough, threshold 25 zeroing small X, full deflection preservation,
  and rescaled X on all ports.
* Categories/controls (all functional):
  * **AUDIO** — master/music/SFX volume 0-100%, mute all, restore audio
    defaults (confirmed). Gains are applied to the final native AL mix with an
    exact-unity fast path. Configured gains are kept outside the AL runtime
    state so the game's own `alInit()` reinitializing the synth cannot wipe
    them; `sssv_audio_runtime_reset()` explicitly restores unity and
    `game_glue.cpp` applies persisted GUI settings before game boot. Speech
    has no independent bus in the 2.0I runtime and is documented as sharing
    SFX.
  * **GRAPHICS** — Show FPS counter (HUD overlay using ImGui framerate), and
    internal render resolution mode (native/auto, N64 320x240, 240p widescreen,
    480p widescreen) mirrored to existing `gLowResMode`; verified wired to
    `Fast3dGui::CalculateGameViewport()`/`DrawGame()` in pinned SDK
    `8a9928f6` (modes 2/3 change internal dimensions).
  * **CONTROLS** — stick deadzone 0-50%, mapping/navigation help, restore
    control defaults (deadzone 25%, confirmed).
  * **INTERFACE** — menu scale 75-150% (window size + window font scale),
    panel opacity 50-100%, diagnostics footer toggle.
  * **GAME DATA** — ROM path/revision/byte order/SHA-256; archive path,
    format version, entry count, size, validation state, rebuilt/loaded and
    backup-restored status; "Rebuild archive on next startup" with
    confirmation (sets CVar only; no save touched).
  * **ABOUT** — build ID, both pinned revisions, credits/licensing note.
  * **SETTINGS** — restore all defaults with confirmation; restart notes.
* **Persistence/validation:** CVars are stored in `sssv-native.json` through
  libultraship Config/CVar. `sssv.settings.version=1`; first-run/migration/
  clamping writes once at startup; invalid/out-of-range values are repaired and
  saved once. Discrete changes request deferred
  `SaveConsoleVariablesNextFrame()`; sliders mark dirty while dragged and save
  on `IsItemDeactivatedAfterEdit()` (checked independently of current-frame
  value changes) or when the menu closes/shuts down with unsaved changes, so
  there are no per-frame SD writes. Shutdown directly saves only if dirty.

## 5. Audit of embedded payloads

`switch/native/tools/audit_runtime_payload.py` (wired as a post-build audit
after NRO packaging) now fails closed:

* Required audit inputs (`stage`, `elf`, `nro`, `map`, `metadata`, `rom` and
  object root/files) must all be present; any supplied-but-missing path,
  missing expected generated object (29 for ON: runtime data, game assets,
  asset table, glyph, Dan data/RAM aliases, terminal, standalone, 21 overlay
  units) or empty anchor set is an error.
* Generated skeleton sources (28 files, now including `sssvnx_dan_ram.s`) are
  checked for data initializers (brace, scalar, string), `.incbin`, inline-asm
  data directives, and unknown plain-asm directives; only BSS/relocation
  constructs are allowed.
* Generated object files are parsed as valid ELF64; skeleton objects must have
  no file-backed alloc data (runtime data must have exactly one 128-byte
  all-zero `.data.rel.local.*` pointer table; asset-table metadata is bounded
  and cannot carry plain writable data; other skeletons none).
* Link map checks reject compiled `src.us/data/` objects or
  `sssvnx_game_assets.s`/incbin and require runtime data/archive/asset-table.
* **192 payload anchors** are generated from verified ROM slices: raw bytes
  plus decoded host-order bytes for all descriptor kinds including ObjectData
  and RigAnimation scalar regions, guaranteeing at least one decoded and one
  raw anchor per present kind. Anchors are scanned against the NRO, ELF and
  every file-backed object data section.
* Positive control: legacy Session 55 NRO/ELF yields 8/8 hit cap; fresh NRO/
  ELF/object sections yield 0 hits. `--overlay2-disabled` adjusts the required
  skeleton/object sets for the OFF configuration.

This is a technical payload audit only; legal distribution clearance remains
a separate owner/licensing gate (public source, no binaries/releases; no ROM
data committed).

## 6. Host and artifact verification (Session 56 final)

* `python -m unittest discover -s switch/native/tests -p 'test_*.py'`:
  **254 tests OK** (232 prior + runtime/audit/GUI tooling tests, including
  fail-closed synthetic audit fixtures, terminal padding checks, golden-digest
  and deterministic-stage checks).
* Host regressions: ROM discovery **42/0** WSL ASan+UBSan; runtime asset +
  archive/store **55/0** digest `F9FCB66B96D876BA` plus stdlib ZIP compatibility
  3481 entries; audio AL **305/0** (output gains incl. survival across
  `alInit` and unity on runtime reset); audio game host base **10961/0**,
  news_sfx **9737/0**, news_music **9735/0**, news_combined **9737/0**,
  `HOST_NEWS_MIX` 2,816,000 samples 0 mismatches.
* C++ host checks: `run_verdict_test` **86/0**; `controller_bridge_test`
  **44/0** (R3/L3, blocked input, deadzone); HIL offline **270 OK**; self-check
  **37/37**; hygiene PASS.
* Build-variant checks: platform build `out/native/build-m04a-s56-platform`
  (`LUS=ON, LINK_GAME=OFF`) links and passes link/UAM audits; manual `LUS=OFF`
  platform build `out/native/build-m04a-s56-nolus` links and passes platform
  audit. `OVERLAY2_LINKED=OFF` generation/audit support is present and no
  longer adds asset-table references to unlinked units, but the pre-existing
  OFF game link still fails on ON-only overlay-2/Dan data symbols (documented
  residual, not a production/fallback configuration).
* Fresh audio-enabled candidate `out/native/build-m04a-s56-audio`
  (`m04a-s56-audio`, `SSSVNX_NATIVE_AUDIO=ON`, DIAG=OFF, LINK_GAME/
  OVERLAY2_LINKED ON, pins `1ed404c`/`8a9928f6`):
  * NRO `F88469063C7575641C1DE4B7FBD6B6F7780BEE23CCD979002ECAA1DE75DD5277`
    (12,811,531 B; Session 55 audio NRO was 13,655,307 B, -843,776 B)
  * ELF `F650C1CD6AA5617096B0261DDFDF25C0B329192C9EB7CF5E97E041D04DE657E3`
    (34,077,800 B; size text 12,091,575 / data 682,152 / bss 7,350,712)
  * map `F0AEDF0201B52E52A57C324ED192E75F47EADD1BD6CD44F0F006550E3CC5D8DE`
    (16,245,389 B)
  * NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88`
  * build audit: `AUDIT phase=native PASS bytes=16058081`; UAM isolation
    **PASS 13/0**; `AUDIT payload phase=runtime PASS errors=0
    skeleton_sources=28 objects=29 anchors=192 nro_hits=0 elf_hits=0`;
    full-native `AUDIT profile=full-native result=PASS errors=0
    nro_bytes=12811531 mapped=0x1332000 rela=645 relr_entries=1187
    relr_targets=39816`; manual payload audit with legacy positive control
    `positive_control_hits=8`; `nm -u` empty.
* Audio-disabled fallback candidate `out/native/build-m04a-s56-base`
  (`m04a-s56-fallback`, `SSSVNX_NATIVE_AUDIO=OFF`):
  * NRO `C74CBB0AD732BA4ACADCF3743D264106CFDF5FBD88A21BEDEFCAC4C02F4E3C1B`
    (12,750,091 B)
  * ELF `F4FD1B04DECF8D506E91084CC348C240DC3410864F3F16A81BF0E6E3A12C0852`
    (33,812,688 B; text 12,027,219 / data 681,952 / bss 6,545,368)
  * map `A9326514EEAAECA6599C1D173D41F597BEF57327B44B49BA779C28219CC64590`
    (16,183,790 B)
  * build audit: `AUDIT phase=native PASS bytes=15997309`; UAM isolation
    13/0; payload audit PASS (28/29/192/0/0); full-native PASS `errors=0
    nro_bytes=12750091 mapped=0x125f000 rela=638 relr_entries=1187
    relr_targets=39802`; positive control hits=8; `nm -u` empty.

## 7. Independent review dispositions (ECC)

Reviews (cpp-reviewer, security-reviewer, python-reviewer, code-reviewer)
findings and fixes:

* **Security:** archive content was not authenticated against the ROM (HIGH)
  -> fixed with byte-for-byte ROM comparison during validation; overlapping
  entry CRC DoS -> fixed by pre-CRC name/size binding; valid archive decode
  failure bricking startup -> fixed with rebuild fallback; payload audit
  failing open -> fixed fail-closed inputs/objects; root/`..` scan path guard
  -> fixed.
* **Python:** terminal 7C79C0 padding dropped -> fixed (4 pad descriptors,
  exact 16-byte layout verified in object); image capacity/layout validation
  -> fixed (gap capacity + ROM SHA checks); source conditional prefix matching
  -> fixed exact forms/`#elif` rejection; truncated ROM crash -> fixed bounds/
  exception handling; multiple pointer arrays -> fixed; ROM hash/deferred
  writes -> fixed upfront verification + pending-write publication; anchor
  coverage (ObjectData/RigAnimation/raw slices/all kinds) -> fixed; text audit
  bypasses + `sssvnx_dan_ram.s` -> fixed; invalid ELF/asset-table/runtime-data
  content checks -> tightened; host test golden digest/dead regex/bare asserts/
  stage comparison -> fixed; tooling tests fail-closed/padding/negative paths
  -> added; GUI contract vacuous checks -> fixed.
* **C/C++:** dangling stack `cwd` pointer in ROM loader -> fixed static
  buffer; typed stride/ObjectData binding safety -> fixed; persisted audio
  gains wiped by game `alInit()` -> fixed preserved static gains + reset
  unity on runtime reset; non-game/LUS-off build guards -> fixed; UAM
  isolation gate -> restored; partial GUI init cleanup, slider save
  conditions, startup GUI-close propagation, deadzone applied in input pump,
  empty explicit ROM path, large stack scan table, host gain assertions ->
  fixed. UI render modes 2/3 were confirmed functional in pinned SDK
  `Fast3dGui::CalculateGameViewport()` (review follow-up agreed with
  `gLowResMode` wiring; no change).

## 8. Residuals / not performed (also RISKS R83)

* **Hardware NOT PERFORMED:** no Switch deployment/nxlink/run this session by
  owner constraint. Not verified on device: startup progress/no-ROM screens,
  first-run extraction time and archive write to SD, ImGui menu rendering and
  gamepad navigation, physical R3 edge toggle, L3 C-Up remap, menu input
  blocking/leak behavior, deadzone feel, audio volume/mute listening, FPS HUD,
  low-res mode, settings persistence across relaunch, rebuild-next-startup.
* `OVERLAY2_LINKED=OFF` game link remains a pre-existing incomplete
  configuration (unresolved overlay-2/Dan data symbols); generator/audit only
  omit/accept those units when OFF. Production/fallback use ON.
* Archive validation integrity is ROM-bound byte comparison (local player
  cache from verified ROM), not a cryptographic signature of the ROM itself;
  the ROM identity remains the pinned SHA-256.
* Speech has no independent bus (mixed through SFX); menu-only/GUI-only tick
  paths and gamepad focus/cancel rely on the pinned ImGui/deko3d frame path
  and standard nav; startup progress abort stops further GUI ticks but cannot
  interrupt the in-progress archive build/apply call until it returns.
* Legal distribution: public source/no binaries policy unchanged; no ROM or
  ROM-derived bytes committed; generated archive/bins stay under ignored
  `out/` and the console's SD card only. No milestone closure; M04A remains
  `ACTIVE`; Session 55 hardware baseline remains the last on-device evidence.
