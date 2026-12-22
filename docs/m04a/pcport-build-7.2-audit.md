# Feature audit: native sssv-nx vs ThreeToucans PC port Build 7.2

**As of:** 2026-12-21 (Session 64; the dated table rows below are retained as
Session 64 history, and the v1.1.0 release update block below supersedes them
where they differ).
**Reference:** local PC port checkout
`..\sssv-native\pcport` at `7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`
(clean), `README.md`/`CHANGELOG.md`/`docs/RELEASE-NOTES.md` Build 7.2
(26 November 2026), and its `Textures/` pack metadata. This is a behavior
audit only: no PC code, RT64/RecompFrontend, pack artwork, fonts, shaders or
Recompile code was added, and no PC feature was silently assumed to exist.

> **v1.1.0 release update (2026-12-22, Session 68):** the owner accepted the
> Session 67 build on hardware for release. Native widescreen gameplay now
> expands horizontal visibility in interactive levels while non-interactive
> scenes (including the DMA intro) use bounded original framing; there is
> still no user-facing aspect-mode selector (R65 policy unchanged). Fresh
> Mods defaults are enhanced: title `+, A or B`, skip `+ or A`, Extended animal
> detail, fast-forward `2x` Toggle on `Minus`, and all three HD categories
> `On`; explicit valid saved values are preserved. HD pack hardware evidence
> includes title/HUD/Mission Brief/signpost off/on/off captures from Sessions
> 65/66. The rows below retain their Session 64 wording where dated; use this
> update and `docs/PROGRESS.md` for current release status.

Status vocabulary: **working** = implemented and covered by native
staging/host/hardware evidence; **partial** = a bounded subset implemented;
**absent** = not implemented/exposed; **deferred** = intentionally reserved
pending an owner/verification gate. Hardware entries remain bounded by D-79
(no restart; the Session 64 hardware run only exercised startup/Intro/Title/
R3 and the Mods menu, without world entry).

## Launch, files and platform behavior

| PC Build 7.2 behavior | Native sssv-nx status | Evidence / difference |
|---|---|---|
| Uses own US 1.0 ROM; optional `--rom` path; PC copies a chosen ROM into `assets/` | **working** | Native auto-discovers any `.z64/.v64/.n64` name in `/switch/sssv-game/` (plus explicit `--rom` exact) and verifies SHA-256 in memory without copying/modifying the ROM. `build_rom_discovery_host_test.py` 42/0; runtime boot passes. |
| Portable saves beside executable; imports original-version save only when portable save absent | **working (different layout)** | Native Eep4k save at `/switch/sssv-game/default.sav`; HIL `--save-id=m04-*` isolated saves; never auto-migrates or deletes legacy owner saves. `docs/evidence` Sessions 56-64 hardware saves. |
| File picker on missing ROM; error/close on invalid ROM | **working (different UI flow)** | Native startup R3/ImGui no-ROM/error screens with Rescan/Retry/Exit; host actual-ImGui and launch contract tests; hardware Scenario E not tested (normal-mode HIL limitation R85). |
| Windowed/fullscreen, Alt+Enter, live FPS in title, Inter settings GUI | **working (platform adaptation)** | Horizon OS docked/handheld presentation; R3 ImGui menu (8 categories); Show FPS HUD toggle; no desktop window/taskbar. |
| Direct startup / no launcher | **working** | NRO starts directly in title-override/bounded mode; Sphaira/netloader deployment. |
| --rom, save import/dog icon, Linux/Windows-specific fixes | **absent** | Not applicable or not ported (platform-specific PC fixes). |

## Graphics and aspect ratios

| PC Build 7.2 behavior | Native sssv-nx status | Evidence / difference |
|---|---|---|
| Aspect modes: Original, Expand/16:9, ultrawide; adaptive layouts; title background panorama; TV report 4:3 bars; pause/chunk foreground scaling; Build 7.2 full-frame clears/fades in Original mode | **working (native 16:9 visibility; no aspect-mode selector)** | Interactive levels expand native horizontal visibility from the live SDK viewport/scissor/aspect snapshot; non-interactive scenes (including the DMA intro) use bounded original 320-wide framing with compressed scissor. No user-facing output-aspect selector/pillarbox/ultrawide option is exposed (R65 policy unchanged). Host widescreen 32/0, world texrect 19/0, gfx translate 239/0; owner accepted gameplay on hardware. |
| DMA white background extended; TV report/scene-specific widescreen fills; intro glass extended across widescreen | **working (bounded original framing)** | Non-interactive DMA intro uses bounded original framing rather than scene-specific fills; no aspect-policy selector change (R78). |
| Fixed Dan floating hair/Evo detached visor, stretched world sprites, flower/scenery interpolation/stability, clipped HD flowers | **partial** | Native uses original game C and F3DEX/Sprite2D/RDP semantics; no PC recomp-specific patches. Some issues are covered by engine fixes (RDP task defaults, viewport Z, asset layout, texture import/caching fixes in Sessions 34-53); PC-specific geometry/UV fixes were not ported. |
| Fixed blank world in Sting in the Tail (separate tail matrix buffer) | **absent** | PC-specific matrix-buffer fix not ported; native staging/modelview guards (PR #169) and overlay2 fixes are separately verified. |
| Expanded opaque display-list buffers / dense scene overflow fixes | **working (native analogue)** | Native has its own bounded arena/translation/scheduler and session fixes; host suites cover; no PC buffer patch imported. |
| Pause menu preview, black rectangle after skipping startup, TV static/dither corrections, glass dome reflections, trails, animated static, fences writing depth, collectible visibility | **partial / absent** | Native reports stock/overlay-2 rendering behavior; some broader renderer correctness was investigated in Sessions 39-53 (I4/TMEM, depth, Sprite2D), but the PC general-fix list is not fully audited or implemented. Behind-eye fog handling (`Fast::n64_fog_factor`) addresses clipped-vertex blue fog (host-verified); live blue-ground reproduction remains NOT PERFORMED (`docs/m04a/rendering-investigation.md`). |
| Mirror Mode (experimental) with readable HUD/text `Mirror.tex` | **absent / deferred** | Requires verified mirror renderer/matrix/culling/presentation; no fake Mods option exposed. |

## Texture packs and HD art

| PC Build 7.2 behavior | Native sssv-nx status | Evidence / difference |
|---|---|---|
| HD Text default on; HD fonts + menu header live text; textless frames | **partial (optional; fresh-config default On, explicit saved values preserved)** | Native `hd-font` category replaces Comic Sans glyph tiles via `fontbuffer` (70 mapped glyphs in local converted pack; 16x16 I4 sources -> 256x256 RGBA preserving coverage). No live HD text engine, textless menu frames, or changed metrics. Host real-pack tests 389/0 (91 entries incl. 32-byte source probes); hardware title/Mission Brief off/on/off captures verified in Sessions 65/66. |
| HD Textures (HUD/menu/title) default on; HUD bars, LCD digits, title logo, title panorama, copyright/menu/bank/zone select art, thumbnails | **partial (optional; fresh-config default On)** | Native `hd-hud` (5 mapped HUD assets), `hd-menu` (2 test-card halves + menu trademark mapping), `hd-title` (title logo 1024x512) via exact source symbol/offset/format identity. No arbitrary RT64 art/UV transforms, separate textless frames, panorama, bank/zone/thumbnail art. Local converted pack: 5 HUD + 3 menu + 1 title entries; skipped aspect/unsupported items. Hardware title/HUD captures verified. |
| HD World Textures default on; world sprites/plants/flower/butterflies/collectibles/effects/signs, paired colour+opacity, UV normalization, mipmap variants | **partial (optional; fresh-config default On)** | Native `hd-world` supports 12 mapped full-canvas sources (10 I4 shadow/ground/ring/footprint assets + 2 SMASHING_START signs) with intensity replication; particle atlases/trails/paired-alpha/starfield aspect/transform entries are skipped so alignment is never guessed. Local pack 42.31 MiB decoded; host core/enumeration passes; hardware signpost off/on/off verified in intro cutscene (Session 66). |
| Pack folder `Textures/` beside executable, `name.txt` heading, hide settings when absent | **different but supported** | Native looks at `/switch/sssv-game/Textures/` when a HD row is On (default On for fresh config); missing/malformed pack fails closed to stock; no `name.txt` heading/hiding logic (rows always present). |
| Settings toggle preservation during transitions; pack switching cache behavior | **working (host + pack hardware)** | Off performs no pack I/O; on load category-atomically registers resources and bumps revision; next draw clears interpreter texture cache; Off unregisters resources and restores stock; unchanged config is cached. Host core 77/0 + real pack 389/0; deferred frame-boundary load outside draw callbacks; hardware `hd-r3` shows rev 1→2→3 fallback and Sessions 65/66 show off/on/off restoration. |

## Gameplay and QoL features

| PC Build 7.2 behavior | Native sssv-nx status | Evidence / difference |
|---|---|---|
| Title A/B advance “Press Start”; startup/new-game intro skip | **partial** | Native Mods rows: `Title screen buttons` (default `+, A or B`; options `+ only` / `+, A or B`), `Skip startup sequences` (default `+ or A`; options `Original` / `+` / `+ or A`), with consumed-button latch, fresh-save guard and EEPROM protection. No new-game cutscene skip (transition/save safety unverified). Host Mods 93/0 (one atomic 64-bit snapshot) + staging 3 OK; owner accepted enhanced Mods behavior on hardware. |
| Fast Forward Disabled/2x/4x/8x/16x default 4x, Tab keyboard, Held/Toggle + safeguards, accelerator keeps audio, HUD indicator | **partial** | Native defaults: Fast forward `2x` / `4x` / `Off` with default `2x`, `Hold` / `Toggle` with default `Toggle`, shortcut `Minus` (only offered binding, ignored during Minus+ZR exit chord/menu/focus loss/disconnect). Normal gameplay starts at 1x; while active game PCM is discarded and audio is temporarily quiet; normal audio + user volume return at 1x (deliberate divergence). Host FF 51/0, audio AI 36681/0; 8x/16x omitted (Switch throughput unmeasured); no Switch performance run. |
| Extended animal detail distance | **working** | Native `Animal detail distance` Original/Extended (default Extended): scales two squared-distance LOD thresholds 4x, falls back to original when `usedModelViewMtxs >= 200`; Mods 93/0; owner accepted on hardware. |
| Controller bindings/menu input mapping; mouse bindings; menu vs gameplay priority | **working (different input surface)** | Native uses libultraship ControlDeck/SDL with explicit R3 menu ownership, per-port L/R3 latches, no mouse remapping; existing controller mappings unchanged. R3 owns menu visibility, B/R3 cancel modals safely, game input blocked while menu/modal open. Host controller/GUI tests pass; hardware R3 navigation passed in Sessions 62/63/68. |
| Mods menu category structure | **working** | Existing six Mods rows remain indices 0-5 and `kCounts` appends three HD rows (item count 9); fresh/missing/invalid values use enhanced defaults including all HD rows On, explicit valid saved values preserved; Restore defaults resets all; config relaunch/migration tests pass. |
| Save-slot selection/world progression verification | **partial (fresh isolated saves only; no full-playthrough claim)** | Session 65/66 fresh isolated `--save-id=m04-*` runs reached level 1 Smashing Start, auto-dismissed the Mission Brief and captured gameplay/HD evidence; owner accepted gameplay on hardware. No save-slot selection, completion audit or full playthrough verification is claimed. |

## Native-only/non-goals and follow-up decisions

- Keep the six original Mods rows and indices; only the verified HD rows were
  appended. Fresh defaults are enhanced while explicit valid saved values are
  preserved. Native 16:9 gameplay visibility is implemented; a user-facing
  output-aspect selector remains future policy work (R65).
- The PC pack's full asset count and RT64 shader/UV rules are not claimed;
  the native HD route is a validated subset with strict fallback.
- No PC general-fix audit completion is claimed beyond the rows above; the
  remaining PC-specific scene/geometry/pause/reflection/transparency fixes
  are **absent/partial** and require separate scoped work.
- No change to controller mappings, R3 menu ownership, saves, ROM
  verification, archive layout, published releases or global configuration.
