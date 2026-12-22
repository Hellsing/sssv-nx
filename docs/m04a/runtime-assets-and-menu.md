# Runtime Assets, O2R Archive, Controller Config Menu and Session 57 Hardening

**Session dates:** Session 56 (2026-12-19) and Session 57 (2026-12-20,
offline local development plus one bounded non-restarting hardware run recorded
in §9). **Starting HEAD:** Session 56
`2afb95e262b1abdf9775d9937ca2e273e703af34`; Session 57
`96006990febb837979989444104d37cdcf8d15ad` (`main`). **Pins:** `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` unchanged; SDK fork
`Hellsing/libultraship-nx` advanced in Session 57 from
`8a9928f666ac3870a3ac85aac17803d6c5d91188` to
`43bca98634e93f7f4ef7eddec4be12f70d74f0a2`.
**Session 56 also retires the special session-handoff workflow** (see
`AGENTS.md`, `docs/HANDOFF.md` archival notice and `docs/README.md`).

Sections 1-8 record the Session 56 baseline (kept as history; statements
superseded by Session 57 are corrected in place where they would mislead and
the complete Session 57 changes and verification are in §9). Hardware results,
if any, are only those explicitly recorded in §9; everything else is
host/build/audit verified and human N08/N07 acceptance remains open.

**Update 2026-12-22 (Session 68, v1.1.0 release):** pinned `mkst/sssv` PR #170
now initializes several original data tables directly in ordinary upstream C
definitions (for example `behaviours.c` and animal headers); those are compiled
game translation units, not generated runtime-asset descriptors. The
separately generated runtime assets remain payload-free BSS skeletons populated
from the verified ROM at startup, now **3,323 descriptors** (golden digest
`B591A01E708B0456`, 3,325-entry v2 archive) following the removal of obsolete
7C6F90/animal/pose/Gorilla artifacts. `audit_runtime_payload.py` scopes its
closure accordingly (14 skeleton sources, 15 objects, 192 ROM anchors, 0 hits
in NRO/ELF/generated object data). The 3,479-descriptor Session 56/57 numbers
in the historical sections below remain dated records.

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
(`SSSVNXA1`; Session 56 used version 1, Session 57 bumps the binary format to
version 2 with an SDK-compatible strict JSON schema: `name` string
`SSSV-NX Runtime Assets`, `version` string `1.0`, numeric `format_version=2`,
`code_version`, `rom_sha256`, `asset_count`, `total_bytes`) records ROM
SHA-256, asset count, total bytes, and per-entry
name/kind/flags/size/CRC/ROM offset. Entries store only portable extracted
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
* **Session 57 archive location and ownership:** the canonical archive is
  `sdmc:/switch/sssv-game/cache/sssv-assets.o2r` (application-owned cache
  directory). The Session 56 path `sdmc:/switch/sssv-game/sssv-assets.o2r` is
  only a migration source: if present and strictly valid it is renamed into
  the cache; if invalid/foreign it is left untouched. Temp files are unique
  exclusive siblings `*.tmp.N`, backups `*.bak.N`; an unknown file at the
  archive path or a file occupying the cache directory causes a fail-closed
  conflict and is never overwritten, truncated, deleted or renamed. External
  crash-recovery only restores a strictly validated backup; unknown/invalid
  backups are left untouched. Ownership is established only by strict
  validation or the strong `assets/<first-asset>` owned-ZIP prefix for a
  corrupt own archive. Every archive open is read-only (`ZIP_RDONLY |
  ZIP_CHECKCONS`); SDK bulk archive writes use one `WriteFiles` transaction.
  Startup order: if not rebuilding, open+validate existing archive (restore
  validated `.bak` when missing; else migrate valid legacy archive) else build
  unique `.tmp.N` from verified ROM -> strict-validate -> move existing owned
  archive to unique `.bak.N` -> promote -> reopen/validate -> decode every
  asset into BSS -> only then remove backup; any failure restores the prior
  archive. Host fault injection (`SSSVNX_ARCHIVE_TEST_HOOK=1`) covers write,
  backup/promote/recover rename and post-promotion decode failures. A failed
  rebuild leaves the prior archive untouched. After validation/decode, the
  validated archive is mounted through the SDK ResourceManager read-only
  (`sssv_native_lus_mount_archive`); the SDK no longer scans `.`/`./mods` for
  arbitrary archives at startup. A menu-requested rebuild
  (`sssv.gameData.rebuildNextStartup=1`) is consumed on the next startup,
  rebuilds from the verified ROM and **never touches save files**.

Host regression (`build_runtime_assets_host_test.py` +
`runtime_assets_host_test.c`, WSL GCC ASan+UBSan; Session 57 final):
`RESULT: PASS checks=115 failures=0 digest=F9FCB66B96D876BA` (golden digest
pinned; regenerated deterministic outputs compared byte-for-byte with the
staged files) plus `ZIP_COMPAT: PASS entries=3481 format=sssvnx-o2r version=2`
(stdlib `zipfile.testzip()` clean). Session 56 baseline was 55/0 version 1; Session 57 final is 115/0 version 2;
Session 57 adds cache-path/foreign-file/directory-conflict/legacy-migration
and fault-injection/ownership cases (see §9). It covers full decoder vs
reference, archive round trip, wrong-ROM rejection, **tampered-ZIP-valid
archive rejection + rebuild**, corrupted/truncated archive rejection,
first/second boot, explicit rebuild, corrupt-store rebuild, `.bak` recovery,
failed rebuild preserving prior archive, ObjectData bindings, and the Session
57 safety cases.

## 4. Startup UI and config menu

Implemented in `switch/native/src/sssv_gui.{h,cpp}` and
`sssv_startup.{h,cpp}` using the existing libultraship ImGui/deko3d/
ControlDeck/Config/CVar stack (builds without libultraship or without the game
target are compile-guarded). Session 57 moves the menu to explicit controller
navigation (`ImGuiWindowFlags_NoNav`, app-owned focus index/outline) and adds
SDK fork support for non-saving deadzone updates and application-owned
`SDL_PumpEvents()`; see §9.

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
* Physical R3 is read directly from connected SDL gamepads per port in the
  single main-thread input pump (`controller_bridge.cpp`, which owns the one
  `SDL_PumpEvents()` call; the SDK's internal pump is disabled with
  `ControlDeck::SetPumpEventsOnWrite(false)`): rising edge only (held presses
  toggle once; rapid presses toggle each edge; reconnect/device change resets
  edge/latch/held state). R3 closes the menu and safely cancels a pending
  confirmation (never accepts it); ignored during startup screens. Input
  ownership: after any button/axis is used for the menu or transitions across
  the menu boundary, the corresponding game input stays suppressed until
  released/neutral, so a held button cannot leak into gameplay and popped-up
  menu input cannot activate a new control. The bridge additionally zeroes
  published buttons and sticks on all ports whenever
  `sssv_gui_game_input_allowed()` is false.
* **R3/C-Up conflict resolution:** LUS Switch defaults map N64 C-Up to SDL
  `RIGHTSTICK`. R3 is reserved for the menu toggle; the input pump strips N64
  C-Up while physical R3 is held and synthesizes N64 C-Up from physical **L3
  (left stick click)** during gameplay. Plus/Start, Minus+ZR exit with N64 R
  suppression, sticks, A/B/X/Y and shoulders/triggers are unchanged. This is
  documented in CONTROLS.
* **Stick deadzone:** `sssv.controls.deadzone` (default 20%, range 0-50%) is
  the single authoritative value passed to both SDK `ControllerStick` objects
  through `SetDeadzone(percent, false)`; the SDK circular deadzone in
  `ControllerStick::Process` is the only analog post-processing (the bridge no
  longer applies a second deadzone, and the SDL axis-to-button threshold is
  independent). Live menu edits update the controller in memory/cvar state and
  use deferred `SaveConsoleVariablesNextFrame()` rather than per-frame
  `Config::Save()`/SDK writes. The actual SDK `ControllerStick.cpp` host test
  (`build_controller_stick_sdk_host_test.py`) is **53/0**, including zero
  length, NaN/zero-deadzone, 100% clamp, rescale and non-saving setter cases;
  the menu deadzone path is additionally covered by the actual ImGui harness
  (`gui_imguihost_test`, **62/0**).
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
    `Fast3dGui::CalculateGameViewport()`/`DrawGame()` in the pinned SDK
    (re-verified at `43bca986`; modes 2/3 change internal dimensions).
  * **CONTROLS** - stick deadzone 0-50% (default 20%), mapping/navigation help,
    restore control defaults (deadzone 20%, confirmed). Explicit navigation:
    D-Pad/Left Stick move focus, Left/Right adjust sliders/choices, A
    activates/toggles, B returns to sidebar/closes dialogs/cancels, R3 closes
    the menu safely; dialogs default focus to Cancel.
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
  `SaveConsoleVariablesNextFrame()`; sliders mark dirty while held/adjusted
  (`any_adjust_key_down()`) and save once the adjust keys/item are released or
  when the menu closes/shuts down with unsaved changes, so there are no
  per-frame SD writes. Shutdown directly saves only if dirty. Session 57 adds
  fail-closed full-JSON-object config path validation, alternate safe config
  filenames, and SDK safe unique temp/backup save (see §9).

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
  paths use the pinned ImGui/deko3d frame path with Session 57 explicit
  controller navigation (no ImGui gamepad nav dependence); startup progress
  abort stops further GUI ticks but cannot interrupt the in-progress archive
  build/apply call until it returns.
* Legal distribution: public source/no binaries policy unchanged; no ROM or
  ROM-derived bytes committed; generated archive/bins stay under ignored
  `out/` and the console's SD card only. No milestone closure; M04A remains
  `ACTIVE`; Session 55 hardware baseline remains the last on-device evidence.

## 9. Session 57 - user-file safety, SDK ownership/deadzone, explicit menu
navigation, O2R v2/SDK integration (2026-12-20)

Starting HEAD `96006990febb837979989444104d37cdcf8d15ad`; `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` clean/unchanged; SDK fork advanced
`8a9928f6` -> `43bca98634e93f7f4ef7eddec4be12f70d74f0a2` (four commits
`76f3b3de`, `60c86992`, `51816d64`, `43bca986`; normal fast-forward to
`origin/switch`, clean). Evidence `out/native/evidence/session57/`.

### 9.1 User-file protection (P0)

* **Portable filesystem safety helpers:** new `switch/native/src/sssvnx_fs.{h,c}`
  provides FAT-style normalized, case-folded path comparison (`sdmc:`, relative
  CWD including `sdmc:/` and drive-letter CWD, dot segments clamped at root,
  overflow rejected instead of truncated), safe probe/ensure-dir (device/drive
  root prefix never created as an ordinary component, file occupying a
  directory fails closed), unique `.tmp.N`/`.bak.N` sibling selection that never
  reuses/removes existing files, owned-prefix checks, strict complete
  JSON-object validation, and 8 MiB N64 ROM image detection.
* **Archive ownership/transactions:** canonical archive moved to
  `sdmc:/switch/sssv-game/cache/sssv-assets.o2r`; Session 56 path
  `sdmc:/switch/sssv-game/sssv-assets.o2r` is only a strict-validated
  migration source (unknown/invalid legacy files untouched). Unique exclusive
  temp (`open_new_exclusive`), strict validation, unique backup, promotion,
  reopen/validate/decode; backup removed only after full decode; every failure
  restores the prior archive. A foreign primary path or file occupying the
  cache dir fails closed (`archive-path-conflict`/`archive-dir-conflict`)
  untouched; ownership re-checked at promotion time (mid-build foreign file
  injection test). External `.bak` recovery restores only strictly validated
  backups; invalid backups untouched. Corrupt own archive is recognized only by
  exact owned ZIP local-header prefix (version 20, flags 0/UTF-8, STORE,
  `assets/<first-asset>`) documented as a trust heuristic. Host fault injection
  (`SSSVNX_ARCHIVE_TEST_HOOK=1`) covers write/backup/promote/recover-rename/
  post-promotion-apply failures.
* **Archive format v2 + SDK compatibility:** binary manifest version 2 and
  strict JSON manifest (`name: "SSSV-NX Runtime Assets"`, `version: "1.0"`,
  `format: "sssvnx-o2r"`, `format_version: 2`, `code_version: 1`, ROM SHA-256,
  counts/bytes, printable-ASCII strings only with exact name/version match).
  Actual pinned SDK reader test compiles real `O2rArchive.cpp`/`Archive.cpp`
  (libzip) -> **11/0** (3481 entries, name/version parsed, missing read-only
  open creates nothing, bulk `WriteFiles` readback). SDK `O2rArchive` opens
  read-only with `ZIP_RDONLY|ZIP_CHECKCONS`; ResourceManager initialization is
  deferred (`allowEmptyPaths=true`, no `.`/`./mods` scan) and the validated
  archive is mounted only after startup validation+decode via
  `sssv_native_lus_mount_archive` with exact manifest name/version/CodeVersion
  and non-empty entry check (rollback removes archive on mismatch).
* **EEPROM/save protection:** explicit verified-ROM path equality plus
  probe-error fail-closed, non-regular/>512-byte-file/N64-ROM-shape refusal on
  read/write/prepare; short own saves still zero-extend to 512 bytes;
  isolated-save semantics unchanged (`eeprom_store_test` **99/0** MSVC and WSL
  ASan/UBSan clean; 600-byte foreign file preserved).
* **Diagnostic logs:** `platform_diag_store` ownership pre-check requires the
  exact header prefix (`SSSV-DIAG v1\n`, `SSSV-BOOT-DIAG v1\n`,
  `SSSV-SNAP v1\n`) before truncate/delete on all three logs, via new libnx
  `read_prefix` callback; foreign/oversized/short files preserved byte-for-byte;
  missing `read_prefix` fails closed (`platform_diag_store_test` **80/0**,
  `boot_store_integration_test` **36/0**, `native_snapshot_switch_test`
  **99/0** WSL ASan/UBSan including foreign/owned snapshot log cases).
* **Config safety:** app selects a safe config filename only after strict
  complete JSON-object validation (alternate names `sssv-native.alt*.json`,
  fail closed when none safe; no conflicting-path fallback). SDK `Config`
  uses unique temp/backup siblings, preserves invalid/unreadable configs under
  unique `.invalid.*` (JSON-shaped) or leaves non-JSON-shaped foreign
  files/backups untouched, refuses invalid regular targets and non-regular
  paths, and recovers valid backups (`tests/run_config_save_host_test.py`
  **30/0**). SDK spdlog file sink/rotation only proceeds for absent/empty or
  owned-format log files and rotation siblings; otherwise it skips the file
  sink preserving unknown files.
* **ImGui ini/log:** `sssv_gui_init` clears `IniFilename`/`LogFilename`;
  NoSavedSettings windows.

### 9.2 Deadzone and controller/menu input ownership

* **SDK deadzone:** `ControllerStick::Process` now clears outputs, guards
  zero/NaN/zero-deadzone and clamps to 100%; `SetDeadzone(percent, bool
  saveToConfig=true)` supports non-saving runtime updates. GUI
  `sssv.controls.deadzone` (default 20%, range 0-50%) updates all four ports'
  `ControllerStick` objects via `SetDeadzone(dz,false)`; the bridge no longer
  applies a second analog deadzone and no longer writes
  `GlobalSDLDeviceSettings`; SDL axis-to-button threshold stays independent.
  Settings version bumped to 2: v1 default 25% migrates once to SDK default
  20%, explicit non-default values preserved. Actual pinned
  `ControllerStick.cpp` host test **53/0** (ASan/UBSan; diagonal sign source
  corrected to `uy`).
* **Single pump/latches:** `controller_bridge` owns the single
  `SDL_PumpEvents()` call (`ControlDeck::SetPumpEventsOnWrite(false)`),
  reads physical R3/L3 per port with deterministic sorted device signature,
  resets edge/latch/ownership on device-set change, blocks game input via SDK
  blocker plus zeroed pads when menu/modal/startup active, latches held buttons
  and non-neutral sticks across transitions until release/neutral, and strips
  N64 C-Up while R3 is held/L3 synthesizes C-Up per port. `controller_bridge_test`
  **162/0** (MSVC).
* **Explicit menu navigation:** config menu windows use
  `ImGuiWindowFlags_NoNav` with app-owned focus index/outline/scroll; D-Pad or
  Left Stick navigates, Left/Right adjusts sliders/choices, A
  activates/toggles, B goes back/cancels/closes from sidebar, dialogs default
  focus to Cancel. R3 opens menu; when visible R3 closes it predictably and
  safely cancels a pending confirmation without accepting; `sssv_gui_game_input_allowed()`
  also blocks input while a confirmation modal is open. Actual ImGui harness
  **74/0** exercises navigation, modal Cancel/Confirm/R3-cancel, held-key
  deferred save and dirty shutdown single save, SDK deadzone updates,
  startup progress/no-ROM/error screens, and one input pump per tick. Persistence
  tracks pending deferred saves and flushes pending/dirty state on shutdown;
  ImGui ini/log writes disabled.

### 9.3 Provenance

SGI proprietary `csplayer.c` analysis is recorded in
`docs/licensing/position.md` §9 and `THIRD_PARTY_NOTICES.md` §2: the
audio-enabled ELF includes only-build csplayer functions (`alCSPNew`,
`__CSPHandleMIDIMsg`, `__CSPHandleNextSeqEvent`, `__CSPVoiceHandler`,
`__CSPRepostEvent`, `__CSPPostNextSeqEvent`, `__setUsptFromTempo`,
`func_801352E8`, object text 6104/bss 12); the audio-disabled fallback ELF
contains none of them. No permissively licensed 2.0I ALCSPlayer drop-in was
found; audio-enabled candidates are local-only/not distributable until
clean-room replacement or written SGI permission. The icon/logo assets at
that time were original deterministic project artwork (`tools/brand/make_logo.py`,
`test_brand_assets.py` 3 OK; NACP hash `DDAD6FCA...5ED88`); they were replaced
for v1.0.1 by maintainer-supplied artwork (see `docs/licensing/position.md` §12).

### 9.4 Verification, candidates and hardware

* Host final: native Python **255 OK**; ROM discovery **42/0**; runtime
  assets/archive/store **115/0** digest `F9FCB66B96D876BA` + ZIP compat 3481
  v2; filesystem safety **59/0**; controller stick SDK **53/0**; controller
  bridge **162/0**; GUI ImGui host **74/0**; GUI contract **8 OK**; O2R SDK
  reader/writer **11/0**; EEPROM **99/0** (MSVC + WSL ASan/UBSan);
  platform diag store **80/0**; boot store **36/0**; native snapshot switch
  **99/0** (WSL ASan/UBSan); audio AL **305/0**, mixer **85/0**, AI
  **36064/0**, scheduler route **18/0**, game host base **10961/0**,
  news_sfx **9737/0**, news_music **9735/0**, news_combined **9737/0**, exact
  mixed 2,816,000 samples 0 mismatches; SDK config **30/0**; SDK tools **27 OK
  (2 optional skips)**; `test_sdk_consumer.py` **5 OK**; HIL offline **270 OK**;
  self-check **37/37**; hygiene PASS; `nm -u` 0.
* Candidates: audio `out/native/build-m04a-s57-audio` (`m04a-s57-audio`)
  NRO `9670B5A46AADFD26F465308AB3C603C2402FF72519BB62F27FC636AB9E1F74D0`
  (12,877,067 B), ELF `71B09E2D502CDFFC347DE454146C32F0B48278DEC131B8D46D5E56A93FBF3FF1`
  (34,573,056 B; text 12,149,251/data 682,728/bss 7,351,816), map
  `D7919C30FD49802353AC917AB58B54388FE0C2FE5E802CCC6850ECDA89BEA592`
  (16,293,367 B), NACP `DDAD6FCA...5ED88`; full-native PASS errors=0
  `nro_bytes=12877067 mapped=0x1343000 rela=645 relr_entries=1188
  relr_targets=39863`, link PASS bytes=16,105,582, UAM 13/0, payload PASS
  (28/29/192/0/0, manual legacy positive control 8), `nm -u` 0. Fallback
  `out/native/build-m04a-s56-base` rebuilt in place (`m04a-s57-fallback`)
  NRO `9B2ACAC58ED2B368086BE554051AF181C493AA395205E76984AADF8E0749BA17`
  (12,807,435 B), ELF `F6E00876CB821D92611F2514653F2F382B10B4BD884D789AD430CC15B4A93B38`
  (34,299,728 B; text 12,084,811/data 682,560/bss 6,546,472), map
  `6722CC55ECF37596D6AD1E7DCC41E193159FC6AEEB089706390ECB8332918AF1`
  (16,231,528 B); full-native PASS errors=0 `nro_bytes=12807435
  mapped=0x126d000 rela=638 relr_entries=1186 relr_targets=39849`, link PASS
  bytes=16,044,575, UAM 13/0, payload PASS, `nm -u` 0. Platform variant
  (`m04a-s57-platform`, LUS ON/LINK_GAME OFF) NRO
  `73867D712C456BF4BFF121980C2E31DC362E464D2E7F844B7E2FE46EE63D1BCC`
  (11,177,227 B) link PASS bytes=14,384,398, UAM 13/0; no-LUS variant
  (`m04a-s57-nolus`) NRO `8A828FF900FF90ACB9A3BDBE169336F477F0D6339C52FB1D149E812D46AEE2DD`
  (298,251 B) link PASS bytes=1,057,817.
* **Bounded non-restarting hardware run (D-79):** final audio NRO
  `9670B5A4...9E1F74D0` at canonical `/switch/sssv-game/sssv-nx.nro`,
  run `nxlink-20261220-s57-audio-r1` (`--seconds=110 --stall-seconds=30
  --save-id=m04-s57-audio-r1 --run-id=...`; input plan 2/2 R3 `RSTICK` taps at
  45 s/50 s): **PASS**, elapsed 122,783.15 ms, nxlink exit 0, on-card SHA
  matched, `RESULT: PASS`, `APP_EXIT=clean`, inputCleared=true. First-run
  archive created and mounted at `sdmc:/switch/sssv-game/cache/sssv-assets.o2r`
  (`source=rebuilt`, version 2, entries 3479, bytes 1,748,139, SDK mount
  entries 3481 name `SSSV-NX Runtime Assets` version `1.0`,
  `migrated_legacy=0`, no backup recovery); ROM discovered
  `sdmc:/switch/sssv-game/rom.z64`; isolated save `m04-s57-audio-r1` reads=4/
  writes=6/write_fail=0/io_failed=0; GFX presented 5,775/0 failed; audio
  frames 3,519,792, failures=0, clipped=0, SFX/music nonzero frames present,
  bridge accepted 3,519,264/3,519,264; playback/restoration evidence: readiness
  `netloader-ready` uptime 506,376 s -> restored `netloader-ready`/home uptime
  506,500 s (**+124 s continuous; console restarted NO**). Raw run
  `out/hil/runs/nxlink-20261220-s57-audio-r1/`. Detailed visual menu screens,
  audio listening, named-human N08/N07 acceptance remain NOT VERIFIED.
* Independent ECC reviews (security, cpp, code, python) found and all fixes
  were verified: `sdmc:` directory creation, vacuous tests (modal block,
  shutdown save), eeprom ASan stack overflow, broken snapshot fake/read-prefix,
  CWD path normalization, config strict JSON/foreign preservation, SDK log
  ownership, `ControllerStick` diagonal sign, eeprom >512-byte protection,
  manifest string hardening, deterministic controller signature, settings v2
  migration and pending-save shutdown flush, archive promotion re-check and
  existing-temp test. Documented residuals in R84 (including small <=512-byte
  save-path ambiguity, strict diag-log zero-byte fail-closed, latent SDK
  O2rArchive WriteFiles in-place rewrite, csplayer local-only provenance).
  This technical work is not legal clearance; no binaries/releases, no
  milestone closure.

## 10. Session 58 - responsive menu, confirmed dialogs and real-SDK persistence (2026-12-20)

**Scope and starting state.** HEAD `8059b8a` clean; pins unchanged
(`mkst/sssv` `1ed404c`, SDK `43bca986`; no SDK fork or game source change).
Code/tests commit `0507d7b`; docs commit follows.

**Menu/UI fixes.** `sssv_gui.cpp` now sizes the R3 menu and modals from live
ImGui metrics instead of fixed pixel constants while leaving SDK global
scaling (`ScaleAllSizes(2.0)`, `FontGlobalScale=2.0`) untouched: local menu
style variables x menu scale plus `SetWindowFontScale(menu_scale)`,
line-wrapped buttons/checkboxes/radios/sliders/footer, `NoScrollbar` sidebar
and modal with fixed modal width constraints, content scroll reset on category
switch, boundary/wrap scrolling, and read-only controller scrolling for ABOUT.
The startup dialog uses `SetKeyboardFocusHere` + `SetNavCursorVisible(true)`
so the first physical A activates Rescan/Retry immediately (held-input
guarded), with friendly explanations for ROM/archive problems. Confirmation
modals use Cancel-left (safe default) / Confirm-right spatial layout,
Up/Down vertical navigation when narrow, B/R3 safe cancellation, visible focus
outline, wrapped labels and cover all four confirmations. GAME DATA now
reports distinct archive format version, SDK manifest name/version, asset
descriptor count, total archive entry count, archive file size and extracted
payload bytes. Bounded change-only `SSSV_NATIVE_GUI_STATE` (with
`modal_vertical`), `SSSV_NATIVE_GUI_SETTINGS` and `SSSV_NATIVE_GUI_CONFIRM`
markers are main-thread-only, reset on `sssv_gui_init`, and share one
64-entry confirm cap.

**Persistence/relaunch and host coverage.** New
`build_config_persistence_host_test.py` compiles the actual pinned SDK
`Config.cpp` + `ConsoleVariable.cpp` with production `sssv_gui.cpp` + real
ImGui (C++17, ASan/UBSan, pin HEAD/clean checked, ImGui >= 1.91.4) and runs
separate processes: save -> new process verify -> cleared relaunch, v1->v2
settings migration for default 25->20 and explicit 33, missing-primary +
valid-backup recovery, corrupt JSON-shaped primary quarantine with valid
backup restore, and invalid backup preservation; the SDK stick fixture now
records `saveToConfig` and all live deadzone changes assert non-saving
`SetDeadzone(..., false)`. `CONFIG_RELAUNCH: PASS failed_processes=0`
(10 process phases, 125 checks). Actual-ImGui host harness (unscaled + Switch
2x profiles): functional 131/0 x2, layout 4070/0 x2 including vertical narrow
modal Up/Down and raw-emitter marker format checks (138/143/282/282 lines,
bad=0). `runtime_assets_host_test.c` adds `entry_count = descriptors + 2`
and archive file-size assertions -> 126/0 digest `F9FCB66B96D876BA` + ZIP
3481 v2; GUI contract tests 12 OK.

**Token classification fix found on hardware.** An intermediate rebuild
exposed an ASLR-dependent title-init failure: `sssvnx_gfx_token_from_ptr`
mistook host pointers below 4 GiB with the high bit set (Switch
NRO/heap around `0xCD..`/`0xCE..`) for original N64 KSEG tokens, emitting raw
host pointer tokens for `gSPLight` operands. The registry now passes through
as KSEG only values inside registered static N64 VRAM ranges and interns all
other host pointers dynamically; LookAt host regression is 48/0 (legacy
control 15/48). Final artifacts were rebuilt after the fix.

**Final candidates.** Audio `out/native/build-m04a-s58-audio` (`m04a-s58-audio`):
NRO `A02FC77CA1FFB9DFED544C07F3189DBC32D170056FA563258631E592ACB6A897`
(12,893,451 B), ELF `A9D7EF2C...39EB3E` (34,804,400 B; text 12,170,131 /
data 683,656 / bss 7,351,832), map `BC145206...52C120` (16,300,188 B),
NACP `DDAD6FCA...5ED88`; full-native PASS errors=0 mapped=0x1347000
rela=645 relr=1188/39870; link PASS bytes=16,112,316; UAM 13/0; payload PASS
28/29/192/0/0; `nm -u` 0. Fallback `out/native/build-m04a-s58-fallback`
(`m04a-s58-fallback`): NRO
`CAF58B07D9642FC3DA59C9F877E46A1C6C7981FAAE800EBDE63075752A88F7E5`
(12,827,915 B), ELF `10355F5D...3F77677` (34,527,864 B; text 12,105,115 /
data 683,488 / bss 6,546,488), map `84B7EBD2...1E4507A` (16,242,457 B),
NACP `DDAD6FCA...5ED88`; full-native PASS errors=0 mapped=0x1272000
rela=638 relr=1186/39856; link PASS bytes=16,055,413; UAM 13/0; payload PASS;
`nm -u` 0. Prior Session 57 audio candidate remains retained as reference.

**Hardware validation (D-79 non-restarting).** `tools/hil/interactive_menu.py`
ran nine bounded interactive passes on the final artifacts (warm, menu tour
with 54 captures across all seven categories, settings change / relaunch
verify / final verify, rebuild schedule / rebuild verify / warm after rebuild,
fallback warm): all PASS with `observerComplete=true`, empty missing
evidence, clean exit, on-card SHA match and `inputCleared=true`; settings
master 99/muted 1/fps 1/diag 1 persisted across real app relaunches and were
restored, originals persisted on a third launch, rebuild=1 persisted after
modal accept and the next launch rebuilt the archive (source=rebuilt,
entries 3479, v2, 1,748,139 B) clearing the flag, and the following launch
reused archive source. Non-restarting restores returned netloader-ready/HOME
with uptime continuous 519,662 -> 522,317 s (**no console restart**).
Screenshots/evidence: `out/native/evidence/session58/hardware/`.
**Not verified:** Scenario E no-ROM/error screens on hardware (no safe
normal-mode HIL path; host harness only), named-human N07/N08 visual/audio
acceptance, audio listening; SGI `csplayer.c` local-only licensing blocker,
R65 output-aspect deferral and `OVERLAY2_LINKED=OFF` limitation remain;
residual R85.

**Independent reviews (ECC cpp/python/security reviewers on the Session 58
change set):** all CRITICAL/HIGH/MEDIUM findings were addressed or recorded:
state-file fail-open/schema/path checks, callable step serialization, failure
exit policy gating, intro overlay-2 classification, duplicate plan steps,
settings-change placeholder/final state writes, fresh-log re-derivation and
capture file re-verification, last-moment sent-after baseline, control-scroll
wrap acceptance, strict build-script pins/timeouts/JSON assertions, real
emitter marker checks, token reset/unified confirm cap, vertical modal test
and negative `vsnprintf` handling. Residuals in R85.

---

## 11. Session 59 clean-room ALCSPlayer replacement (2026-12-20)

Session 59 removes the proprietary pinned `src.us/libultra/audio/csplayer.c` from every build and test path and replaces it with independently authored MIT-licensed `switch/native/src/audio_al_csplayer.c` plus `audio_al_seq_common.c`, `audio_al_music_bridge.c` and `compat/sssvnx_al_audio.h`. CMake excludes the pinned audio source directory before recursive classification/staging, rejects staged `csplayer.c` fail-closed, enforces the exact native-audio source allowlist and removes the pinned audio-internal include directory from game includes. POST_BUILD `tools/audit_audio_provenance.py` verifies source hygiene, clean-room rodata marker in ELF+NRO, staging/build/archive/map/ELF/NRO provenance and repository artifact cleanliness, with 11 negative-control tests; the contract probe no longer reads the pinned file.

Host results: synthetic ALCSPlayer **244/0**, AL runtime **305/0**, ABI comparison **316 entries/0**, game integration base **10961/0** + news **9737/9737/9735/9737** + exact 2,816,000-sample mix 0 mismatches, existing host WAVs **bit-identical** to the prebuilt old-provider baseline, SFX coverage **662/0**, mixed **38/0**, native Python **270 OK**, HIL offline **290 OK**, self-check **37/37**. Final audited candidates: audio NRO `10A92308...EB8DA4` (12,897,547 B) and fallback NRO `924DECF4...D0BDBA5` (12,827,915 B). Bounded non-restarting hardware (D-79, no restart): audio `nxlink-20261220-s59-audio-r2` **PASS** 116,797.50 ms (title state 3 frame 4149, R3 menu open at 95 s, audio failures=0 clipped=0, AI errors/rejects/drops/underruns=0) and fallback `nxlink-20261220-s59-fallback-r2` **PASS** 116,407.34 ms (title state 3 frame 4149); uptime continuous 531,234->531,485 s, console restarted NO.

**Remaining boundary/residuals:** no complete NRO legal clearance is claimed. Game translation units still include pinned out-of-tree `include/2.0I` SDK headers; `audio_task.c` still includes `<ultra64.h>`/`<PR/sched.h>` for the OScTask ABI; game-host tests compile pinned original `audiomgr.c`/public headers and SFX tests include pinned `pitch.h`. Owner/user audible confirmation (2026-12-20): after the user reported the fallback NRO lacked audio, the final audio NRO (`10A92308...EB8DA4`) was relaunched as `nxlink-20261220-s59-audio-verify`; the user confirmed "Yes, this version has audio now" and closed the NRO themselves; that interactive run lacks `RESULT`/`APP_EXIT` (manual close, not a formal harness PASS; bounded r2 on the same NRO is formal PASS), on-card SHA matched, console restored non-restartingly to netloader-ready/Sphaira (uptime 532,288 s continuous, no restart). Full named-human N07/N08 visual/audio review and Session 58 named-human acceptance remain NOT VERIFIED beyond this owner audible confirmation; generalized sequence/controller parity beyond tested scenarios, long-session clock saturation (~35.8 min), in-place sequence division conversion, non-atomic cross-thread game globals and single-player bridge assumption are recorded in R86. Evidence `out/native/evidence/session59/`, raw runs `out/hil/runs/nxlink-20261220-s59-{audio,fallback}-r2/` plus `out/hil/runs/nxlink-20261220-s59-audio-verify/`, `docs/HIL.md` §11.32, `docs/licensing/position.md` §9, `THIRD_PARTY_NOTICES.md` §2.


---

## 12. Session 64 - rendering investigation and optional HD texture packs (2026-12-21)

Session 64 is recorded in its own active reference documents to keep this
asset/archive procedure focused:

- [`docs/m04a/rendering-investigation.md`](rendering-investigation.md):
  contiguous generated image banks fix the dark wreck/Evo metal selection;
  LookAt/light coefficient boundary in the unchanged SDK pin is documented
  and host-pinned; the older blue-ground hypothesis is inspected and remains
  open without speculative fixes.
- [`docs/m04a/hd-textures.md`](hd-textures.md): optional
  `/switch/sssv-game/Textures/` pack format, converter, runtime wiring through
  the pinned SDK resource/texture path, limits, host tests and bounded
  hardware default-off/fallback evidence.
- [`docs/m04a/pcport-build-7.2-audit.md`](pcport-build-7.2-audit.md):
  working/partial/absent matrix against the PC port Build 7.2, preserving the
  six existing Mods rows, controller/R3 ownership, current aspect default and
  R65 deferral.

No archive format/version, ROM verification, save path, release artifact or
SDK pin changed. `docs/PROGRESS.md` carries the current Session 64 status and
next action.
