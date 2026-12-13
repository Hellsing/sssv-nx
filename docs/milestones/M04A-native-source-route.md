# M04A - Native source route

- **State:** `ACTIVE` - opened 2026-12-13 by owner directive (D-73, ADR 0004).
- **Gate type:** production-target builds + host compile/link evidence + bounded
  hardware runs on the existing HIL path.
- **Owner:** agent for N01-N08 implementation; user for the dependency
  authorization (N03) and acceptance.
- **Definition of done (route):** the regular `SSSV-NX` build compiles the
  pinned `mkst/sssv` game C for AArch64 Horizon OS, links it against
  `MintCarasique/libultraship-nx`, reaches the original title, accepts Plus as
  N64 Start through ControlDeck, completes the original countdown/overlay
  request, enters Game Select and Level 1 under player control, with the real
  title capture/draw path executed.
- **Predecessor:** M03 `DONE`; M04 `ACTIVE` (legacy Recompile artifact, frozen
  as the regression oracle).

---

## Why this milestone exists

The owner changed the production foundation (ADR 0004). The Recompile port
proved the game runs on Switch but cannot carry the frame-ownership correction
without generated game code (D-72), and its renderer path is the measured
bottleneck. The native source route compiles the original game C for ARM64 and
uses the maintained Switch host (`libultraship-nx`) for the platform surface.

This milestone is the migration itself. It does not reopen M03/M04; those
records stay valid for their artifact.

---

## Tasks

| ID | Task | Depends on | State |
|---|---|---|---|
| N01 | Pins, licence audit, reference checkpoint, governance | - | **DONE (host)** |
| N02 | `NintendoSwitch` toolchain, native build target, fresh-dir build, link audit | N01 | **DONE (host, platform image)** |
| N03 | libultraship-nx platform boot (Context, lifecycle/window, Fast3D/deko3d, ControlDeck, audio, config/CVars, shader cache, file APIs, ImGui, ResourceManager) | N02 + `switch-sdl2` | **DONE (host)** - builds and links; console run NOT PERFORMED |
| N04 | Game source integration: address model, data/asset pipeline, overlays | N02 | **IN PROGRESS** - data pipeline reproducible; 579/637 DL data segments are the N05 boundary |
| N05 | Display-list translation to F3DGfx, title capture/draw, Level 1 checkpoint | N03/N04 | `PENDING` |
| N06 | Frame ownership (zero-done and real-completion cases), frame context lifetime | N04 | `PENDING` |
| N07 | Original sequencing/synthesis to libultraship PCM; Eep4k save path | N05 | `PENDING` |
| N08 | Bounded hardware verification and evidence freeze | N03-N07 | `PENDING` |

---

### N01 - Pins, licence audit, reference checkpoint

**Scope.** Verify the local Recompile HEAD/worktree, the commits named by the
last report, both frozen evidence sets, and the restored generated game code.
Pin the native sources, record licences, and write the owner route decision into
the existing governance.

**Done.** HEAD `ccc64fbd58ba6324c85919a82f56008e5df567c0`, clean tree; commits
`aaf73c9`, `1ab3351`, `ccc64fb` present (investigation start `4d31746e`);
`out/frozen/m04-sp-trace-20261213/` (29 entries) and
`out/frozen/m04-sp-drain-20261213/` (20 entries) verify with 0 mismatches;
generated code restored to the baseline zero store; baseline NRO/ELF/map
reproduced (`7659E1FA...` / `94A4E542...` / `4058F7AD...`). Pins and licence
facts are in [deps.lock.md](../deps.lock.md) §10 and the
[migration record](../m04a/native-source-route.md) §2.

**Evidence.** [migration record](../m04a/native-source-route.md) §1-§2.

---

### N02 - Switch toolchain and native build target

**Scope.** Keep the devkitPro compiler/linker/NRO tools but state
`CMAKE_SYSTEM_NAME NintendoSwitch`, because libultraship gates platform code on
it. Build the pinned game C for ARM64 into a static library, build a platform
bring-up NRO, audit the link map, and verify from a fresh output directory.

**Done.**

- `switch/toolchain-nintendo-switch.cmake` + `switch/cmake/Platform/NintendoSwitch.cmake`.
  Two defects were found and fixed: passing `-specs` twice duplicates the link
  script (`.tls.align LMA overlaps .text`), and devkitPro's platform module
  injects a TLS link flag libnx 4.12 rejects.
- `switch/native/CMakeLists.txt` builds `sssvnx_game` (144 compile units),
  `sssvnx_libultra_compat`, and `sssvnx-native` (NRO + map + audit).
- Fresh-directory configure/build: 153 targets, 0 errors, audit
  `phase=platform result=PASS`.
- Artifact identity: NRO `98B1DA95...E5920`, ELF `4AC66BBC...5EB3`, map
  `4FF06C98...F5D9`, NACP `C8C7E21B...C73F`.

**Not done.** The game objects are not linked into the executable yet; that is
the N04 boundary. The image is a platform checkpoint, not a playable build.

---

### N03 - libultraship-nx platform boot

**Scope.** Host the route on `Ship::Context` with the deko3d Fast3D backend,
ControlDeck, PCM audio, config/CVars, uam shader compiler + DKSH cache, file
APIs, ImGui and `ResourceManager`. Isolated config/cache/save paths.

**State. DONE (host), console run NOT PERFORMED.** The owner installed the
portlibs, the ImGui CRLF/autocrlf defect was root-caused and repaired without
touching either pin, and the platform image now builds from an empty directory,
reconfigures and rebuilds in place. Record and evidence:
[migration record](../m04a/native-source-route.md) §11.1-§11.5.

Artifacts: NRO `9F06CF11...BC51`, ELF `0E9CC200...7024`, map `385EE587...BA7C`,
NACP `C8C7E21B...C73F`; `AUDIT phase=platform result=PASS`. ELF is AArch64 DYN
and contains `GfxRenderingAPIDeko3d`, `uam::init/compile`, `sssv_native_lus_*`
and `Ship::Context` init entry points.

**Not done.** No console boot of this image, so `Ship::Context` init is not
proven on hardware. That belongs to N08.

---

### N04 - Game source integration

**Scope.** Resolve the two address-model files, the 637 generated data
segments, overlay loading and the ROM/asset pipeline, then link the game into
the production executable.

**Measured now (2026-12-13, session 2).**

- 144/146 game code files compile for ARM64; `entrypoint.c` is the only MIPS
  assembly and is replaced by `switch/native/src/game_glue.cpp`.
- The 637 data segments have a reproducible local extraction:
  `switch/native/tools/stage_game_data.py` (ROM XXH3-64 verified, splat
  0.40.1 / spimdisasm 1.40.3, two passes + `fixup_tlut.py`) produces 1,857
  `.inc.c` fragments and leaves the pin clean.
- **579 of 637** data segments embed `(u32)&symbol` inside static `Gfx`
  initializers. That is the N05 address-token/translation boundary; the link
  now measures it at configure time and fails closed.
- `overlay1_6384F0.c:970` and `overlay2_78E970.c:17` are traced: the first is
  an opaque audio-source identity token compared against `Sound.object` (s32,
  `structs.h:1080`), the second a 32-bit N64 address token table consumed only
  by an empty stub. Neither is a dereferenceable pointer; the fix is an
  explicit token type applied through the same disposable staging mechanism
  used for ImGui (designed, not yet implemented).
- libultraship provides no N64 scheduler (`osCreateScheduler` / `osScAddClient`
  / `osScGetCmdQ` / `osSpTaskStartGo`), so thread 6 has no work source yet.
  This is the next boundary after the display-list tokens.

---

### N05 - Display lists and the first gameplay checkpoint

**Scope.** Convert the game's 32-bit F3DEX display-list words to the native
F3DGfx stream Fast3D consumes; verify F3DEX and the Sprite2D FIFO commands
individually; execute the real title capture/draw path; validate the 240-line
framebuffer, the 256-line tile traversal and the original scissor with bounded
storage; supply synchronized RGBA5551 bytes at actual CPU read boundaries.

**Acceptance (first checkpoint).** Normal start into the original title, Plus as
N64 Start through ControlDeck, the original countdown/overlay request, Game
Select, and Level 1 under player control. Use the legacy input mapping (D-53).

---

### N06 - Frame ownership

**Scope.** Retire each graphics submission once and keep its frame context and
data owned until the consumers finish, using the frozen M04 oracle: baseline
`7659E1FA...` (four retraces, zero done messages, `D_80152EBC` cleared with fc0
outstanding, wrap at 79692, no Level 1) and corrected `F738106C...` (counter 1
after the same drain, overlay 2 at 80300, Level 1 at 90005).

**Acceptance.** Both the zero-done drain and real completion are exercised in
the native design; game updates, render completion and presentation are
independently observable; no submission is retired twice.

---

### N07 - Audio and save

**Scope.** Connect the original sequencing and synthesis path to libultraship
PCM output. The pinned checkout carries only `csplayer.c` plus AL headers; the
synthesis half is a MIPS `libultra_rom.a`, so a source-backed synthesis layer is
required. Verify the 512-byte Eep4k layout, checksums, finalization, backup
fallback and reload with isolated fixtures.

---

### N08 - Hardware verification

**Scope.** Bounded handheld HIL runs with the exclusive device lock, verified UI
state, native nxlink deployment, isolated saves, watchdog and documented
cleanup. Compare the same scene, save and inputs. Freeze decisive builds with
source and dependency identities, NRO and on-card SHA-256, matching ELF/map,
run ID, raw logs, scene, fixture, acceptance evidence, `APP_EXIT` and cleanup.

---

## Non-goals

- Optional gameplay/visual improvements (deferred until stable vanilla
  gameplay; only `SpaceStationSiliconValley-PCPort` may be a source).
- M05 renderer correctness, M06 first playable, M08 full playthrough ratings.
- Public binaries, releases, or pushes.

## Risks

| Risk | Mitigation | Evidence needed |
|---|---|---|
| Address model requires rewriting pointer-bearing structs | Measure first: only 2 files fail today; solve storage/arena explicitly | Link + runtime test |
| Asset pipeline produces big-endian data | Convert at load boundary or byte-swap; never patch gameplay | Title/Level 1 image |
| `switch-sdl2` version changes libultraship behaviour | Pin dkp package versions in deps.lock; re-run the audit | Build log |
| Fast3D cannot consume F3DEX 1 opcodes | Verify per-command; translate at the producer or configure `GBI_UCODE` | Per-command coverage |
| Audio synthesis has no source | Locate a compatible source-backed synth; otherwise record the blocker | Audio capture |
