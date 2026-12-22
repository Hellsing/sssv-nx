# Optional HD texture packs (native Switch route)

**As of:** 2026-12-22 (Session 68, v1.1.0 release).
**Scope:** optional, user-supplied Replacement art for the native source route.
Stock rendering remains the fallback and the only path when no pack is present.
No ROM data, extracted assets, pack artwork or generated packs are committed or
included in the NRO/archive. Converted pack artwork is third-party/user-supplied
material and is not licensed or distributed by sssv-nx. The pinned `mkst/sssv` and libultraship-nx
checkouts are clean at `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` and
`7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` (both publicly available on their
remotes; see `docs/deps.lock.md` §10).

## Install layout

Copy the pack to the console so the manifest sits at:

```text
/switch/sssv-game/Textures/
  manifest.json
  hd-world/*.png
  hd-hud/*.png
  hd-menu/*.png
  hd-title/*.png
  hd-font/*.png
```

Open R3 → `MODS`, then set `HD world textures`, `HD HUD, menu & title` or
`HD text` to `On` (Session 67 fresh/missing-key defaults enable all three, full
mask `0x1F`; explicit valid saved values are preserved). Changing a row only
queues the new category mask; the pack is loaded at the next safe frame boundary
outside the draw callback (`sssv_native_hd_sync_renderer()` before the render
draw, or after `gui->EndDraw()` in the GUI-only startup tick). That transition
reads/decodes/hashes the requested categories on the main thread, then the next
draw clears the interpreter texture cache once. There is no disk I/O in draw
callbacks. A missing directory is reported as `manifest-absent` (cached per
mask/root); a malformed manifest/category reports a distinct failure and falls
back to stock art; neither prevents startup or the game from running. With a
category off, its files/manifest are not read or decoded.

Absent manifests are not retried every frame for the same mask/root; an Off
transition or a different mask clears/bypasses the cache so installing a pack
while running can be picked up without SD polling. Malformed configurations
still fail closed and are retried at the Manager level after repair; adapter
same-mask requests are coalesced to avoid per-frame re-reads. Toggling the
affected row Off and On also retries. There is no runtime pack hot-reload or
per-draw disk access.

## Manifest format

`manifest.json` (max 1 MiB) is a JSON object:

```json
{
  "format": "sssvnx-hd-textures",
  "version": 1,
  "entries": [
    {
      "category": "hd-title",
      "asset": "D_80302E88",
      "offset": 327680,
      "format": "rgba16",
      "source_width": 256,
      "source_height": 128,
      "width": 1024,
      "height": 512,
      "file": "hd-title/logo.png",
      "sha256": "<64 hex chars of the PNG bytes>",
      "source_probe": "<64 hex chars: first 32 source bytes of the shared buffer image>"
    }
  ]
}
```

- `category` is one of `hd-world`, `hd-hud`, `hd-menu`, `hd-title`, `hd-font`.
- `asset` is a game symbol (or the fixed runtime buffers `fontbuffer` /
  `D_80302E88`); `offset` is the byte offset inside that source buffer.
- `format` is the original N64 texture format (`rgba16`, `rgba32`, `i4`, `i8`,
  `ia4`, `ia8`, `ia16`, `ci4`, `ci8`). It must match the format bits of the
  runtime `G_SETIMG` command, so a replacement is unambiguous.
- `source_width/source_height` are the original dimensions; `width/height` are
  the replacement PNG dimensions. Only integer scales 1..64 are accepted;
  both source and HD dimensions are capped at 2048. `file` must be a simple
  relative path under the entry's category directory ending in `.png`.
- `source_probe` is an optional 32..64 hex-char string (16..32 bytes) naming
  the expected first bytes of the source image. It is required for the shared
  scratch buffer `D_80302E88` (reused by overlapping intro images) and for
  `gfxspecific` segment-5 level-object images (`img/levels/` provenance);
  a live content mismatch falls back to the stock texture. Static asset
  symbols and `fontbuffer` may omit it.
- At most 256 entries, max 8 MiB per PNG and max 64 MiB of decoded RGBA bytes
  across loaded entries. Duplicate source identities, duplicate files or
  duplicate content+dimension resource identities are rejected.

Validation is fail-closed: manifest structural errors (missing/wrong header or
JSON field types, invalid entry, traversal path, duplicate identity/file/
resource, too many entries) fail all requested categories; a bad file/hash/
PNG/dimension/format/source-bounds or budget failure rejects only that category
and unregisters any resources it had already registered, while a valid
category in the same request can still load. Requested categories with no
manifest entries are not counted active; an entirely empty request result
reports `no-entries`/`!ok` and renders stock.

## Runtime design

- `switch/native/src/hd_texture_core.{h,cpp}` is the portable core: JSON
  manifest validation, bounded file reads, one-shot SHA-256, PNG decode/
  register callbacks, source address + GBI format + optional content-probe
  lookup, stable resource identities, revision counter and category-atomic
  configuration. Draw-time `resolve()` is in-memory only under a mutex; it
  compares the exact source pointer, GBI format bits and (when present) the
  source probe, and never touches disk. Path-string generations are bounded to
  current + previous so in-flight translated pointers stay valid across
  toggles. `configure()` is exception-safe for malformed JSON types and only
  caches successful configurations; invalid masks/missing callbacks route
  through the same fail-all cleanup/revision path.
- `switch/native/src/hd_textures.cpp` is the production adapter. It resolves
  asset symbols through `g_sssvnx_assets` (allowed raw/image kinds) plus weak
  game-linked buffers `fontbuffer[57008]` and `D_80302E88[0xad578]`, decodes
  PNG through the pinned SDK's `stb_image` (`stbi_info_from_memory` first,
  dimension check, then `stbi_load_from_memory`), and registers a
  `Fast::Texture` (`RGBA32bpp`, `TEX_FLAG_LOAD_AS_IMG`) through
  `ResourceManager::CacheExternalResource`. Old resources are unloaded via
  `ResourceManager::UnloadResource` on transitions and shutdown. GUI changes
  call the non-blocking `sssv_native_hd_request(mask)`; the actual
  `sssv_native_hd_process_pending()` runs only at a frame boundary before draw
  or after a GUI-only frame.
- The translator (`gfx_translate.cpp`) gives the optional callback the
  resolved source image pointer and `G_SETIMG w0` for both regular F3DEX
  `G_SETIMG` packets and Sprite2D-emitted `G_SETIMG` (`EmitTextureImage`, used
  by the title logo/trademark sprites). On a hit it substitutes the stable
  operand string `__OTR__hdtex/<sha256>_<w>x<h>` (the stock operand is kept
  when the callback returns null or is absent). The existing SDK
  `gfx_set_timg_handler_rdp` path resolves that cached texture and uploads the
  RGBA image; no SDK fork change or duplicate renderer/RT64 code is used.
- `HByteScale = (hd_width/source_width) * (4/source_bytes_per_pixel)` and
  `VPixelScale = hd_height/source_height` so the existing N64 TMEM/UV sizing
  code addresses the full HD upload while keeping the original UV geometry.
- `gfx_submit.cpp` installs the resolver callback and calls
  `sssv_native_hd_sync_renderer()` before each draw; that function pumps any
  queued mask change first, then clears the interpreter texture/resolved-
  resource cache once when the revision changes. `sssv_gui_tick()` pumps
  pending changes after `gui->EndDraw()` during startup GUI-only frames;
  `lus_platform.cpp` calls `sssv_native_hd_shutdown()` after the GUI shuts
  down.
- `sssv_gui.cpp` appends three rows after the six existing Mods rows
  (`kCounts` becomes `{5,5,2,3,1,1,1,9}`; existing indices 0-5 unchanged):
  item 6 `HD world textures` (`sssv.mods.hdWorld`), item 7
  `HD HUD, menu & title` (`sssv.mods.hdInterface`), item 8 `HD text`
  (`sssv.mods.hdText`). `sssvnx_mods.h`/`mods.c` pack the validated legacy
  fields in the low 32 bits and the three HD bits in the high 32 bits of one
  atomic 64-bit snapshot word; invalid values fall back to the enhanced On
  default. Restore-all resets all nine mod rows.
- Pack source identity is asset symbol + offset + `G_SETIMG` format bits (+
  source content probe for `D_80302E88`), not path or picture similarity.
  Runtime-buffer sprites (title logo, menu trademark) and the Comic Sans glyph
  tile atlas map to fixed offsets (`D_80302E88 + 0x50000` / `+0x74050`;
  `fontbuffer` tile `(0x110 + code) * 128`). The shared `D_80302E88` buffer
  is reused by overlapping intro images; the source probe ensures only the
  intended image is replaced and all other pointer collisions render stock.

## Pack conversion and limits

`switch/native/tools/convert_hd_pack.py` converts the local PC-port HD pack
(`..\sssv-native\pcport\Textures`, read-only user content, never committed)
into the native layout. It hashes each staged native image using the same
TMEM v5 identity as the PC pack, verifies the game source bounds, converts
I4/I8 art to RGBA intensity (glyph PNGs keep white+alpha coverage), adds
32-byte source probes for shared runtime-buffer entries and `gfxspecific`
segment-5 level-object entries, crops the square SV
test card into its top/bottom 64x32 sources, resizes the title logo to
1024x512, and skips entries whose aspect/UV transform would change alignment
(particle atlases, trails, paired alpha, 3:1 title starfield, unmatched menu
art). Third-party pack paths are contained under the pack root (no absolute/
drive/traversal paths, symlinks or components escaping the category), input
PNGs are header-checked against a dimension/pixel cap before decoding, output
category directories are cleaned before writing, and `--sssv` imports
`tools/rncu.py` only from a clean checkout matching the `mkst/sssv` pin. Run
with the project venv that has `xxhash`:

```powershell
& out\native\tools\venv-splat310\Scripts\python.exe switch\native\tools\convert_hd_pack.py `
   --pack ..\sssv-native\pcport\Textures `
   --stage out\native\staged\release-1.1.0 `
   --table out\native\staged\release-1.1.0\rom\rom_assets.json `
   --out out\native\evidence\hd-pack
```

The local converted pack contains **91 entries** (`hd-font: 70`,
`hd-hud: 5`, `hd-menu: 3`, `hd-title: 1`, `hd-world: 12`), **42.31 MiB**
decoded (`44,367,872` bytes), manifest SHA-256
`3B6B6F02CFD990BA5DEDA13C305B47B345A8D09F80C337D245B443D5A797E18C`, and
skips 6 pack sources for aspect/transform reasons. The title logo, menu
trademark and two Smashing Start signpost entries carry 32-byte source probes.
It is verified by `test_hd_pack_tool.py` (manifest/files/hash/dim/bounds/
probes/no orphan PNGs) and `build_hd_texture_pack_host_test.py` (real PNG
decode with pinned stb, 91 entries registered/resolved incl. probe collision
fallback/off→on→off and the `gfxspecific` level-object mappings, 389 checks).

Known limits / non-goals:

- The native route intentionally implements a validated full-canvas
  replacement subset, not the PC pack's arbitrary RT64 `artworks.json` UV
  rectangles, paired colour/opacity shader pairs, dynamic starfield panorama
  or custom texture-name metadata. Unsupported entries fall back to stock.
- Pack load is synchronous at the frame boundary before draw (outside the
  draw callback); keep packs within the documented limits. There is no
  background streaming; a hostile/oversized pack is bounded by the size/
  dimension/budget limits and fails closed to stock.
- HD replacements preserve original texture dimensions/UVs/alpha/combiner and
  font metrics; no new font layout, textless frames or 16:9 panorama is included
  in the HD pack layer itself. Session 67 adds native gameplay 16:9 visibility
  and bounded-original framing in the rendering layer (see
  `docs/m04a/rendering-investigation.md` §7 and R92).
- Hardware verification evolved across sessions: Session 64 exercised the
  default-off path and missing-pack fallback; Sessions 65/66 installed the
  local converted pack via the approved FTP route and captured title/HUD/
  Mission Brief and Smashing Start signpost off/on/off evidence (see the
  Session 65/66 records below). HD artwork is not part of the release and
  hardware coverage remains limited to the tested pack entries; every original
  texture is not replaced and no complete-game HD coverage is claimed.

## Verification (Session 64)

- `switch/native/tests/build_hd_texture_host_test.py`: `RESULT: PASS
  checks=56 failures=0` — off performs no callbacks/I/O, valid pack scaling
  (`HByteScale`/`VPixelScale` including I4 bpp conversion), exact address +
  format lookup, source-bounds/probe checks, SHA-256 known vectors, malformed
  JSON field types/versions, oversized manifest/file, duplicate identity/file/
  resource, empty category/manifest, malformed/traversal/hash/budget failures,
  category isolation, register failure rollback, retry after failure, invalid
  mask cleanup, same-mask different-root reload, off→on→off unregister/
  re-register and unchanged-config cache.
- `switch/native/tests/build_hd_texture_pack_host_test.py`: `RESULT: PASS
  checks=381 failures=0 entries=91 decoded_bytes=44367872` against the local
  converted pack with pinned stb (including source-probe collision checks).
- `python -m unittest discover -s switch\native\tests -p "test_hd_*"`
  (12 tests OK; 1 skipped only in the system interpreter because `xxhash` is
  absent; project venv runs all 5 converter tests OK) and
  `test_rendering_investigation_contract.py` (4 OK).
- `build_runtime_assets_host_test.py`: `RESULT: PASS checks=127 failures=0
  digest=F9FCB66B96D876BA`, `ZIP_COMPAT ... entries=3481`; full native Python
  discovery on the final tree: **301 tests OK** (1 skipped in the system
  interpreter, covered by project venv).
- Native build `out/native/build-s63-pin` (`sssv-nx-dev-mods`, AUDIO ON,
  LINK_GAME/OVERLAY2_LINKED ON): NRO `13,190,810 B` SHA-256
  `1BEC095FF83886982A847DA098B159B968F514723F7CB08F409E91C341FCD964`; ELF
  `38,231,344 B` `E068E6B6C842E0FE762DC364D0229F8957337F5DF218F99A442AE08E3C2B3CF5`;
  map `16,427,405 B` `7C8CF3CD12047A0418E68DE96B5ADF2BC081B91EC20B9E93E36D868FBAF5A855`;
  full-native artifact audit PASS `errors=0 mapped=0x138a000 rela=645
  relr_entries=1192 relr_targets=39929`; link audit PASS `bytes=16238485`;
  UAM 13/0; payload PASS; audio provenance `issues=0`; `nm -u` count 0. ELF
  symbols: `sssv_native_hd_request=0x47160`, `sssv_native_hd_apply=0x471b0`,
  `sssv_native_hd_process_pending=0x472e0`,
  `sssv_native_hd_resolve_texture=0x47350`,
  `sssv_native_hd_shutdown=0x47380`,
  `_Z28sssv_native_hd_sync_rendererPN4Fast11InterpreterE=0x474a0`,
  `D_80302E88=0x101fc50`, `fontbuffer=0x1339f70`.
- Other focused host checks on the final tree: `gfx_translate_test.cpp`
  WSL ASan/UBSan **191/0** (incl. Sprite2D replacement), `build_mods_host_test.py`
  **83/0**, `test_mods_staging.py` **3 OK**, `test_sssv_gui_contract.py`
  **14 OK**, `build_gui_imguihost_test.py` functional **138/0 x2** + layout
  **4598/0 x2** (markers bad=0), `build_config_persistence_host_test.py`
  **CONFIG_RELAUNCH: PASS failed_processes=0**, `build_lookat_pointer_host_test.py`
  **48/0**, `test_sdk_consumer.py` **5 OK**, `build_audio_bridge_ff_host_test.py`
  **51/0** (2x/4x silence intentional; immediate 1x audio/volume recovery).
- Hardware (D-79 non-restarting; exact final NRO on card, canonical path,
  isolated saves, no save-slot selection/load, no title confirm, no world
  entry):
  - `nxlink-20261221-s64-smoke-r2`: **PASS** 121,897.09 ms, on-card SHA
    matched, `SSSV_NATIVE_HD configured mask=0x0 active=0x0 entries=0 failed=0
    rev=1 ok=1 reason=-`, 6,077 presented frames, `RESULT: PASS`,
    `APP_EXIT=clean`, restore netloader-ready/home, console not restarted.
  - `nxlink-20261221-s64-hd-r3`: **PASS** 121,634.18 ms, 12/12 inputs,
    R3 menu → MODS → item 6 (`HD world textures`) toggled On then Off. Logs:
    startup `mask=0x0 ... rev=1 ok=1`; On
    `mask=0x1 active=0x0 entries=0 failed=1 rev=2 ok=0 reason=open-failed`
    (pack absent on console, stock fallback); Off `mask=0x0 ... failed=0 rev=3
    ok=1`; menu closed; 6,068 presented frames; `RESULT: PASS`,
    `APP_EXIT=clean`; restore netloader-ready/home, `inputCleared=true`,
    `restartAuthorized=false`, controller detached, uptime 16,131 s continuous,
    console **not restarted**.
  - Earlier pre-review NRO exploratory runs (`smoke-r1`/`hd-r2`, plus cold-pad
    `hd-r1` which hit the console system controller screen and was recovered
    non-restartingly) remain archived under `out/hil/runs/` but are not
    evidence for the final NRO.
- Raw final runs: `out/hil/runs/nxlink-20261221-s64-{smoke-r2,hd-r3}/`; local
  pack/host evidence under `out/native/evidence/session64/`.


## Session 65 hardware rendering and UI fixes (2026-12-21, local unreleased)

The locally converted Session 64 pack was verified locally (`91` PNGs,
`44,367,872` decoded bytes, manifest SHA-256
`8E6EE95BA80E1290CA475A34E466DE56CE07ECEB529FA91BF9B68134E96C8102`),
installed on the console through the owner-supplied helper kept outside the
tracked tree (`/switch/sssv-game/Textures/manifest.json` + category folders,
`92` files verified/read back; later `--verify` reported `ALREADY INSTALLED 92
verified files no writes`), and left installed.

Runtime fixes found/validated on hardware:

- **HD Sprite2D full-image fix:** the SDK uploads an HD replacement as one
  texture, while the stock Sprite2D expansion split large images into TMEM
  bands. Large HD replacements (title logo and other full-image sprites) are now
  emitted as a single rectangle, fixing the shifted/garbled striped title logo;
  callback resolution still runs once per full-image sprite draw. Full-image
  use now additionally requires
  `offset_s == 0 && offset_t == 0 && width == stride && !flip_x && !flip_y`:
  subimage, offset, cropped-width and
  flipped-X/Y descriptors fail closed to the stock tiled path without querying
  or emitting a replacement (`gfx_translate_test.cpp` **201/0** MSVC and WSL
  ASan/UBSan, including subimage and flipped-X/Y checks). A height-only crop
  from a taller source cannot be distinguished from a full image by the
  `uSprite` fields alone (only stride/width/offset and drawn height are
  present); the resolver keys on full source image and stride, so manifests must
  map complete images.
- **Discrete MODS choice repeat fix:** enabling HD decodes textures at the next
  frame boundary and can stall a frame beyond ImGui's key-repeat delay; a held
  Right press could therefore toggle a binary row On and immediately back Off.
  Discrete choice rows now consume edge-only Left/Right press flags (the repeat
  path remains for sliders), with a real-ImGui long-frame regression
  (`build_gui_imguihost_test.py` functional 142/0 x2, layout 4598/0 x2).
- **R3 status and counters:** MODS shows per-group `HD world`, `HD interface`,
  `HD text` `OK/PARTIAL/FAIL/Off` with loaded/expected entries and translation
  resolution hit counts; the adapter logs `SSSV_NATIVE_HD configured`,
  `group=...` lines and a bounded shutdown summary. Counters count
  translation-resolution hits (not presented-frame proof by themselves).
- **Safety/format fixes:** `draw_text_wrapped("%s", ...)` for the runtime status
  string, nav edge flags reset alongside existing nav state, `sssvnx_scene_observe.h`
  comments updated.

Final source build `out/native/build-s63-pin` (`sssv-nx-dev-s65`, built after the
verification-review flip guard): NRO `13,203,098 B` SHA-256
`FE78FA3E7DB9C0000BC1CA05D20C1E7893E438070DBE55B949D21207DE3B3FA6`,
ELF `38,302,616 B`
`89476CA3F528602053A8C74F89A56F00DFBAC83983E3C7118876E5049C4415CC`,
map `16,428,802 B`
`66C6F0AAB7E9454CC0C4569BFF036182F4D6C653A7BBBEB6E672730BFC4FD953`;
native link audit PASS `bytes=16239847`, UAM 13/0, payload PASS
`28/29/192/0/0`, audio provenance issues=0 (`out/native/evidence/s65/build-final2.log`);
matching copies in `out/native/evidence/s65/final-artifact/`. The pre-flip build
used for the longer masks/gameplay runs is preserved in
`out/native/evidence/s65/pre-flip-artifact/` (NRO
`78C8E2C8D5FD284BB1FE19506072D83892F4D668D9B5B1017AC70CBC4A8C36A5`; differs
only by the flip fail-closed guard).

Hardware validation (D-79 non-restarting, canonical path, isolated
`--save-id=m04-*`; pack left installed; owner config backup `13,183 B` SHA-256
`917BAAE620C021F8E307AE968BF24731AA6FE3974C6B1432B675FBC8500320ED` was
restored after staged runs and FTP read-back matched the backup byte-for-byte,
and read-back after the final persistence re-run also matched byte-for-byte;
the final persistence re-run used the restored all-on owner config without
staging/writing settings). All run summaries record
`restorePerformed=false, restoreRequired=true`; final console restoration was
done separately with the non-restarting `switch_ready`/manual HOME close path,
not claimed as automatic per-run restore.

- `nxlink-20261221-s65-hd-persist-r4` **PASS** on final NRO `FE78...`, no menu
  input: startup `SSSV_NATIVE_HD configured mask=0x1F active=0x1F entries=91
  failed=0 rev=1 ok=1 reason=-`; capture `title_persist_on`; shutdown
  `requested=0x1F active=0x1F loaded=91 hits_world=1738 hits_interface=361
  hits_text=40714`; on-card SHA matched, clean exit, input cleared.
- `nxlink-20261221-s65-hd-masks-r3` **PASS** (pre-flip artifact `78C8...`):
  masks `0x00`, `0x0E` (9 entries), `0x01` (12), `0x10` (70), `0x1F` (91)
  plus transitions all reported `failed=0 ok=1 reason=-`; shutdown summary
  requested/active `0x1F`, loaded `91`, hits_world `0`, hits_interface `53`,
  hits_text `530`. Captures include `title_off_0`, `r3_interface_on`,
  `title_interface_on`, `r3_world_on`, `r3_text_only`, `title_text_only`,
  `r3_all_on`, `r3_all_status`, `title_all_on`, `r3_all_off_final`,
  `title_all_off_2`; on-screen R3 status shows world `12/12`, interface `9/9`,
  text `70/70` loaded with live draw-hit counts.
- `nxlink-20261221-s65-hd-persist-r3` **PASS** (pre-flip artifact `78C8...`)
  with no menu input: startup `mask=0x1F active=0x1F entries=91 rev=1 ok=1`;
  capture `title_persist_on`; shutdown `loaded=91 hits_world=1738
  hits_interface=354 hits_text=40644`.
- `nxlink-20261221-s65-gameplay-r3` **PASS** (pre-flip artifact `78C8...`):
  30/30 terrain captures + 78/78 HD toggle steps, isolated save clean, on-card
  SHA matched; live level 1 with brief dismissed; masks `0x01`, `0x0F`,
  `0x1F`, back to `0x00`, final all-on summary `requested=0x1F active=0x1F
  loaded=91 hits_world=212 hits_interface=530 hits_text=0`. HUD ROI
  `228,548,295,112` scale 2, panels `gp_off_1`/`gp_on_0`/`gp_off2_0`:
  raw `changedOn=6806` incl. 4 animated, static changed `6802/32210` all
  restored, mean abs diff `55.383`/channel, off-pair diff `0.255`.
- `nxlink-20261221-s65-gameplay-r2` **PASS** (pre-flip artifact `78C8...`,
  Mission Brief overlay screen, **not live world gameplay**): same-run
  off/on/off panels `gp_rest_1`/`gp_on_0`/`gp_off2_0`, ROI
  `200,50,900,500`: raw `changedOn=53296` incl. 409 animated, static changed
  `52887/449217` (11.8%) all restored, raw restoration `99.23%`, mean abs diff
  `136.462`/channel. r2 exited HD-off so no shutdown summary; numeric in-game
  text hit count is therefore **NOT VERIFIED** (visible HD Mission Brief text
  and stock restoration are verified; title/menu text hits are confirmed by
  `hits_text=530`, `40644`, `40714`).
- Title crops (pixel-matched source panels): logo ROI `240,80,800,440` scale 1
  (`title_off_0`/`title_interface_on`/`title_all_off_2`): raw `changedOn=162109`
  incl. 26732 animated, static changed `135377/320582` (`42.2%`) all restored,
  mean abs diff `78.334`/channel; text ROI `460,580,360,70` scale 2
  (`title_off_0`/`title_text_only`/`title_all_off_2`): static changed `4273`
  vs interface-only control static changed `0`. Background/spacecraft
  animation differs between title captures; the off-pair mask excludes animated
  pixels, so only static-pixel change/restoration is claimed. Crops in
  `out/native/evidence/s65/final-crops/`.

**Visible world-asset limitation (NOT VERIFIED):** the pack's `hd-world`
category contains 10 I4 shadow-bank textures and 2 Smashing Start signpost
RGBA16 textures (`img_levels_SMASHING_START_{silicon_valley,earth}_sign_*`,
object 137 at `x=3360 z=5830 y=1402`). `loaded=12/12` and `hits_world=212`
verify mapped world replacement resolution during gameplay, but no visible
paired off/on/off crop of a mapped world asset was obtained in the bounded run:
shadow-map changes were below visual/JPEG separation at this render scale and
the distant signpost was not reached. This is recorded as **NOT VERIFIED** rather
than claimed as visible world rendering.


## Session 66 hardware validation and fixes (2026-12-22, local unreleased)

TDD commits `58ff92e` -> `de3a9e0`, `6143735` -> `0b9ac4f` and `9e0758d` -> `bb5c66a` fixed the concrete world-texture source mapping defect found during Session 66 review and bounded the source-probe read in the portable core:

- **Segment-5 level-object mapping:** Smashing Start signpost textures `img_levels_SMASHING_START_{silicon_valley,earth}_sign_*` are original segment-5 VMAs (`0x05004210`, `0x05004A10`) and draw-time operands resolve to `gfxspecific + 0x4210/0x4A10`, not to the static BSS extraction arrays. `convert_hd_pack.py` now maps raw level-object images with `img/levels/` provenance in the `gfxspecific` VMA range (`0x05000000..+0x9C40`) to `asset=gfxspecific`, `offset=vma-0x05000000` with a 32-byte stock-content `source_probe`; the adapter resolves the weakly linked runtime `gfxspecific[0x9C40]` buffer. The probe is mandatory for `gfxspecific` manifests and causes other levels' data at the same offset to fail closed to stock; non-level actor images that also carry segment-5 VMAs (for example Dan actors) are excluded after review. `test_hd_pack_tool.py` (6 OK), `hd_texture_host_test.cpp` (71/0), `hd_texture_pack_host_test.cpp` (389/0, four probes) and `test_hd_texture_contract.py` (8 OK) cover this.
- **Probe bounds and converter hardening:** `Manager::configure()` rejects a `source_probe` longer than the source image, or extending past asset capacity/data size (`source-probe-bounds`), closing the up-to-31-byte OOB read possibility for malformed manifests. Removed the duplicate `load_rncu` definition in `convert_hd_pack.py` so the clean-pinned checkout symlink check is effective; corrected the docstring to state source probes are local out-of-tree content.
- **Pack:** regenerated `out/native/evidence/s66/hd-pack` (91 entries: `hd-font 70`, `hd-hud 5`, `hd-menu 3`, `hd-title 1`, `hd-world 12`; decoded `44,367,872` B; 6 sources skipped; manifest 32,930 B SHA-256 `3B6B6F02CFD990BA5DEDA13C305B47B345A8D09F80C337D245B443D5A797E18C`). Same PNG bytes as Session 64; two signpost files renamed `hd-world/0016-gfxspecific.png` / `0017-gfxspecific.png`. Installed on console with FTP readback: 92/92 referenced files verified; Session 65 manifest readback retained locally as `installed-manifest-s65.json`.
- **Final artifact:** `out/native/build-s63-pin` (`sssv-nx-dev-s66`), NRO `5D56298357396F436630D34EEC9137997393A1AEF12DD723EDAE2A0ECC90A99B` (13,199,002 B), ELF `BB782800F9F5BA5B665CDB577DFA1C006ECE589186C78DE355C99B6868253A5B` (38,291,296 B), map `BF770C3CF003CF69BD4580D180B7C12835B8F001071432A8A32581B4B2B79CCC` (16,427,983 B), link audit PASS `bytes=16239035`, UAM 13/0, payload PASS, provenance PASS, full-native artifact audit PASS. Copies in `out/native/evidence/s66/final-artifact/`.
- **World visible off/on/off (D-79 non-restarting):** final-NRO fresh-save Smashing Start intro-cutscene runs `nxlink-20261222-s66-cut-off-r4` (HD off), `cut-on-r3` (world only `mask=0x1 active=0x1 entries=12`, summary `hits_world=4456`) and `cut-off-r5` (HD off) all **PASS** clean exit / on-card SHA match / input cleared. At static cutscene shots with camera near the Smashing Start signpost (`x=3360 z=5830 y=1402`), HD-on captures show sharp wood grain and clean `EARTH` / `SILICON VALLEY` text vs stock blurry sign textures; the second off run returns stock. Paired crops: `out/native/evidence/s66/world-crops-final/cut_{3568,3365,3232}_off_on_off2_x*.png`. World-only shutdown summary `hits_world=4456`; there is no per-entry counter, so attribution relies on the modified sign region plus the probed `gfxspecific` manifest entries. Live walking route to signpost remains unreachable by collision; no live-gameplay signpost claim is made.
- **In-game Mission Brief text accounting:** fresh-save `nxlink-20261222-s66-brief-r5` **PASS**: held at `mscreen=40`, toggled HD text `0x0 -> 0x10 -> 0x0 -> 0x10` (70 entries), captured off/on/off/on and R3 status; live status `HD text: OK 70/70 loaded, 65,484 draw hits`; shutdown `hits_world=0 hits_interface=0 hits_text=76612`. Brief text ROI `150,100,1100,540` mean abs diff off-vs-on `17.749`, off-vs-off `0.138`, on-vs-on `0.126`; crop `out/native/evidence/s66/brief-crops-final/mission_brief_off_on_off_on_2x2.png`. This resolves Session 65's unverified in-game text hit counter.
- **Blue-ground opportunity:** stock `nxlink-20261222-s66-world-r1` `nav_wp00..10` frames on the Session 65 artifact `FE78...` (HD-off; no rendering-path change in Session 66) show normal brown/green/dark terrain and normal game objects; no intermittent blue ground reproduced. Blue-ground causal diagnosis remains **NOT VERIFIED**; no fix made.
- **Independent verification:** `code-reviewer` final read-only verification returned PASS with no blocking issue after checking TDD history, final artifact/pack/config hashes, hardware summaries, crops and D-79 evidence; non-blocking LOW residuals (skip/update stdout logs not saved raw, probe-bounds branches exercised together, 16-32 vs 32-byte probe wording, unsynchronized probe memcmp, hardcoded capacity cross-check) are recorded in `out/native/evidence/s66/reviews.md`.
- **Architecture/performance review (read-only):** `configure()` holds `Manager::mutex_` across disk I/O, PNG decode and SDK registration; the guest graphics worker calls `resolve()` under the same mutex (translation-worker stall risk during toggles; synchronous decode remains the accepted bounded path). `resolve()` is an in-memory sorted-pointer lookup plus optional 32-byte probe under mutex; cache invalidation uses one `TextureCacheClear()` per revision; resources reuse SDK `CacheExternalResource`/`UnloadResource` (upstream `UnloadResource` returns 0, ignored); per-category hits reset on every configuration transition; group summary is duplicated in adapter and GUI; probe memcmp reads mutable runtime buffers without explicit synchronization (fail-closed/stale risk). No second backend/resource manager added. Residuals: world pack still only 12 entries, no terrain/LCD conversion coverage, duplicate converter format gaps for ci4/ci8/ia4/rgba32 remain if future pack art uses them; named-human visual/audio acceptance remains **NOT VERIFIED**.

Hardware safety: owner config restored byte-exactly (`13,183 B`, SHA-256 `917BAAE620C021F8E307AE968BF24731AA6FE3974C6B1432B675FBC8500320ED`) and read back; pack 92/92 verified; on-card NRO matched; console restored netloader-ready/home with input cleared via non-restarting `switch_ready`; uptime continuous 77,529 s, **no restart (D-79)**.


## Session 67 Mods/HD default and fallback update (2026-12-22, local unreleased)

- **Mods defaults:** title screen buttons `+, A or B` (value 1), skip startup `+ or A` (2), animal detail `Extended` (1), fast-forward `2x` (choice 1), activation `Toggle` (1), shortcut `Minus` (1), and HD world/interface/text all `On` (mask `0x1F`). Shared definitions in `compat/sssvnx_mods.h` feed `mods.c` and `sssv_gui.cpp`; fresh/missing-key/reset/invalid values use these defaults while explicit valid saved values remain preserved. Fast-forward remains inactive at 1x until Minus toggles it; the Minus+ZR exit chord keeps physical Minus with cancel so releasing ZR cannot enable fast-forward. Tests: `build_mods_host_test.py` 93/0, `controller_bridge_test` 226/0, actual ImGui functional 146/0 x2 + layout 4598/0 x2, `test_sssv_gui_contract.py` 14 OK, config persistence `CONFIG_RELAUNCH: PASS failed_processes=0`, audio bridge fast-forward 51/0.
- **HD absent/malformed fallback:** `read_file_bounded` distinguishes `ENOENT` as `manifest-absent` from malformed `manifest-json`; `Manager::configure` caches success or absent for the same mask/root, Off/mask transition bypasses the cache, and adapter same-mask requests coalesce while preserving pending requests during configure. `build_hd_texture_host_test.py` 77/0, real-pack `build_hd_texture_pack_host_test.py` 389/0 (91 entries, 44,367,872 decoded bytes), `test_hd_texture_contract.py` 8 OK.
- **Final artifact/hardware context:** Session 67 final development build is `out/native/build-s67-final` NRO `1EB59B1AFA01E1FBD00FA879555AE7393278505A85C4D82B16CF9E763D17DEBE` (13,194,906 B). Bounded non-restarting hardware run `nxlink-20261222-s67-intro-r1` passed startup/intro/title with HD pack loaded (`mask=0x1F active=0x1F entries=91 failed=0 rev=1 ok=1`; summary `hits_world=1738 hits_interface=1863 hits_text=55734`), isolated save, `ff_discarded_frames=0`, config readback preserved byte-exactly (`5C887F09...AB802`). Actual visual/gameplay/Mods-menu verification remains **NOT VERIFIED**; owner's explicit saved config was preserved rather than replaced by test defaults.
