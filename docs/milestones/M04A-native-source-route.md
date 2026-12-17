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
| N04 | Game source integration: address model, data/asset pipeline, overlays | N02 | **IN PROGRESS** - data pipeline reproducible; token transform and two address-model sites done; asset/ROM link closure DONE (332 arrays, 686 absolute segments); **overlay-2 data/link closure DONE on host 2026-12-15 (session 23): 0 unresolved, first ON ELF/NRO built and audited (NRO `DA835166...D73A`)**; **Session 30 hardware-validated overlay-2 execution of level 36 on the unchanged ksegfix candidate: 552 overlay-2-era frames presented by `elapsed=30` (8 explicit tracked retired seq=261..268); sustained level rendering confirmed (outcome A); next post-30 s main-thread stall open (R55)** |
| N05 | Display-list translation to F3DGfx, title capture/draw, Level 1 checkpoint | N03/N04 | **IN PROGRESS** - F3DEX hook executes and presents through Fast3D/deko3d; Sprite2D BASE/SCALEFLIP/DRAW now expand to standard F3DEX/RDP (246-check host proof; session 37 fixed unsigned 0x8000 scale with s16 delta saturation per MIT RT64 reference; strengthened exact state-5 fixture/boundaries -> 246 checks), descriptors staged and validated, no raw sprite command emitted; S2DEX still fails closed; the 2026-12-14 hardware run launched the app but stayed black; Session 37 hardware reached overlay2 level36 DMA intro, post-intro/newscaster and state5 logo (frame4103) before failing Sprite2D scale 0x8000 translation, so the actual title/PRESS START frame is still NOT OBSERVED; **Session 30** executed the LookAt/level-36 display-list path (KSEG fix passed LOOKATX/LOOKATY; 552 overlay-2-era frames presented by 30 s) but visual/geometry/lighting correctness is NOT VERIFIED and `guLookAtHilite` remains a zeroing stub; no gameplay input |
| N06 | Frame ownership (zero-done and real-completion cases), frame context lifetime | N04 | **IN PROGRESS** - host oracle 38/38; the staged drain uses the tested production rule; done message follows actual execution only; hardware oracle not re-run |
| N07 | Original sequencing/synthesis to libultraship PCM; Eep4k save path | N05 | `PENDING` - explicitly deferred for the first native run (audio disabled) |
| N08 | Bounded hardware verification and evidence freeze | N03-N07 | **IN PROGRESS** - the frozen NRO was re-verified and one bounded title-only run was made on 2026-12-14. The app launched (owner-observed) but produced no `SSSV_NATIVE_BOOT`/`RUN_ID`/`RESULT`, stayed on a black screen, and was still active after the 300 s host timeout. No confirmed frame/title/verdict. The old 5.65 MB transfer-limit reading is retired. Console restored to HOME + Sphaira; one frozen-title attempt used. **Session 9 (host only):** durable startup diagnostics, checked logging lifecycle, build-ID/pin defs and HIL read-only diagnostic path implemented/reviewed; diagnostic NRO `out/native/build-m04a-diag` (build `m04a-diag-20261214`, NRO `1CA4790D...FC2BF`) built with `AUDIT phase=native result=PASS`, `nm -u`=0. **Session 10 (2026-12-14, hardware):** one bounded run of that reviewed diagnostic NRO (`m04a-diag-20261214-143846-l2wk`) transferred completely with matching on-card SHA-256, no live `RUN_ID`/`RESULT`/`APP_EXIT`, timeout 300,774 ms; **no durable `/switch/sssvnx-game/native-diag.log` file was created** (HTTP 404 pre- and post-run) and screenshots returned `0xe0ce` (capture unavailable; not proof of app identity/black content) with no new crash/fatal report; automatic recovery rebooted and restored Sphaira/netloader-ready with input cleared. Boundary localized to before successful durable file creation (`fsOpenSdCardFileSystem`/`fsFsCreateFile`) in `userAppInit()` (pre-`userAppInit` libnx `__appInit` including strong `__nx_win_init` and Application focus wait, or FS create/open failure/block; a later open/write failure is ruled out by the stat 404); H2-H6 not testable. Host nine suites re-verified 551 checks total (not 1,181); HIL one-shot/`--ensure` re-probe behavior corrected in `HIL.md`; earlier pre-`userAppInit` durable markers implemented in the reviewed diagnostic artifact (see `startup-diagnostics.md` §13). **Session 11 (2026-12-14, one bounded hardware launch):** append-mode fix (`FsOpenMode_Write\|Append` mode 0x6) and diagnostic-only strong `__appInit`/boot trace `/switch/sssvnx-game/native-boot.log`; artifact `out/native/build-m04a-bootdiag` NRO `59108D5F...E987`; run `m04a-bootdiag-20261214-1441` transferred/on-card matched, no live `RUN_ID`/`RESULT`/`APP_EXIT`, timeout 300,046 ms, both logs HTTP 404, no new crash/fatal, screenshot `0xe0ce`; no recovery/restart after the owner D-79 directive; 14 suites 850 checks, HIL 56 tests, self-check 31/31. **Session 12 (2026-12-14, host-only):** complete NRO/ELF/MOD0/relocation audit (NRO layout valid; RELA 74 `R_AARCH64_NONE`; RELR 805 entries/30,902 targets; mapped 0xF79000) confirmed a concrete runtime symbol-provider defect: `libsssvnx_game.a(string.c.obj)` overrode libc `strncpy`/`strcmp`/`strcpy`/`strcat`/`rand` with IDO semantics; libnx `argvSetup` corrupted argv before `__appInit`/`main` (strong observer's `sssv_diag_parse_run_id` dereferences `argv[0]` before file open; frozen title `main` dereferences `argv[1]` before platform init). Corrected by renaming game helpers to `sssvnx_game_*` + map provider gate; corrected artifact `out/native/build-m04a-symfix` NRO `9B64D9F4...0498BD` `/` ELF `58957823...16872` `/` map `32006653...3B5CE`, `audit_artifact.py` PASS, `nm -u`=0; added validator (`audit_artifact.py`, 21 tests) and minimal libnx-only C0 control `out/native/build-m04a-control-c0` NRO `10E23A47...5490` (42 core checks); HIL D-79 fail-closed enforcement (71 tests OK, self-check 31/31), reboot-NRO deploy/run-test guards; 15 native C++ suites 892 checks 0 failures. No hardware interaction in session 12; corrected artifact/C0 not deployed; N08 remains open. Record [`startup-isolation.md`](../m04a/startup-isolation.md). **Session 17 (2026-12-14, hardware + host):** unchanged `m04a-textfix-20261214` ran once as `m04a-textfix-20261214-2023-1`; text endian fix hardware-validated because title_init/font_init/lang markers completed (`SSSV_NATIVE_TEXT language=2 messages=20`), `OVERLAY_FRAME return id=1`, and first F3DEX task accepted/translated (`GFX_TASK seq=1 packets=28 used_words=98 sprite_draws=0`). Then entered first `DrawAndRunGraphicsCommands` (ImportTexture null-tile warning + deko3d default-template warning) and stopped before `PUMP call=2 rc`/`FIRST_GRAPHICS_PRESENT`/10 s PROGRESS/RESULT; timeout 90.17 s, no new crash/fatal; logs 404 until verified non-restarting `close-app` succeeded, then delayed reads recovered `native-diag.log` 3,148 B `048C8ADB...AC77` (#53 `FIRST_GRAPHICS_DRAW_ENTER`) and `native-boot.log` 2,624 B `BE623269...2E89` (#41 `MAIN_ENTER`); final uptime 20,721 s continuous, no restart. Blocker localized inside first draw (exact sub-stage unresolved; release LUS logger warn hides deko3d INFO). TDD `563a55c` (RED) -> `92de3ef` (GREEN) added diagnostic-only first-draw stage mirror (`SSSV_NATIVE_GFX_STAGE`, 59th diag checkpoint `FIRST_GRAPHICS_STAGE`) and diagnostic LUS info logging; 19 suites 1,520/0, rom_identity 11/0, validator 21, HIL 71, self-check 31/31. New candidate `out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`, NRO `591F161A...8072`, ELF `A3E540CE...E36D3`, map `D56CB0E0...BEB5D`, manifest `BD8B27D9...BCEB`) built/audited PASS, **NOT DEPLOYED** (no second hardware launch); R47/R48/R49 remain OPEN (R50 added). **Session 30 (2026-12-16):** fresh CLI `ready --no-reboot --timeout 180` `recovery-20261216-051531-x9et` (`ok=true canTransfer=true state=netloader-ready screen=home uptime=138969 s restartAuthorized=false`); one bounded unchanged run `nxlink-20261216-051542-d0cy` of `out/native/build-m04a-ov2-ksegfix/sssvnx-native.nro` (`m04a-ov2-ksegfix-20261215`, NRO `897393E5DC5BC1DEC1E7BB3A1C1C3A66B01DDBED2D5F26552A80274454ECD2C7`, on-card SHA matched; args `--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input/ROM/save) hardware-validated the KSEG LookAt fix (`step n=76488 op=0x03 w0=03840010 w1=df4c3a00` + `run_step_done`; `step n=76489 w0=03820010 w1=df4c3a10` + `run_step_done`; no `token_low_pointer`), entered level 36 and presented 552 overlay-2-era frames by `elapsed=30` (`PROGRESS game_frames=284/541/813`, 8 explicit tracked retired tasks seq=261..268 with DRAW_RETURN ok=1/PRESENT/WORKER_RETURN 0/SCHED_DONE; delayed `native-diag.log` 5,335 B `8DEBB073...F542` `#0..#90` includes `FIRST_GRAPHICS_PRESENT value=1`), then stalled inside one main-thread `sssv_native_game_run_frame()` call after `elapsed=30` (no RESULT/APP_EXIT, host timeout 90,141.45 ms, no crash/fatal; R55). Post-run `close-app` `recovery-20261216-051814-835j` failed closed `ok=false state=unknown screen=unknown` on frozen rendered foreground (capture SHA `A7AC8D8F...7161`, 2.352% nonblack; R57); no restart, uptime 139,618 s continuous, lock absent/nxlink gone/port 28771 free; console NOT ready for next run; visual correctness/gameplay NOT VERIFIED. Semantic regression commit `c89420d` + hardening `61cad2f` (`build_lookat_pointer_host_test.py`) PASS 45/0 plus controlled RED `--legacy-producer` `RESULT: FAIL checks=45 failures=15`; 19 existing suites 1,664/0; targeted staging 21 OK; Python 129 OK; HIL 91 OK; self-check 31/31. Linked pointer-narrowing audit found `sssv/animals/scorpion.c:203/205/208` (R56, not reached/fixed); evidence `out/native/evidence/session30/`. **Session 37 (2026-12-16, host + one bounded hardware run, no restart):** read-only production scene observation (`SSSV_NATIVE_SCENE_PRESENTED`) implemented via producer snapshot keyed by framebuffer/job and emitted only after presentation; fixed six-stage observer with fail-closed fresh identity/transition/termination and Session36 newscaster negative-control replay; original state machine/timing established (fresh-EEPROM title ≈82.8 s app, PRESS START 30 s window). Candidate `m04a-scene-20261216-s37` (`DDFF9879...09A4`) ran once `nxlink-20261216-s37-scene` (120 s args/150 s timeout, on-card SHA matched, no restart) and captured overlay2 intro / post-intro CH0 / newscaster / trademark scenes with authoritative state, then failed at first state-5 logo frame (frame4103) on Sprite2D SCALEFLIP scale 0x8000 (`gfx-translate`); host TDD fix `827ef34`->`589832d` (sprite2d_path_test 224/0, hardened 246/0) intermediate titlefix candidate superseded by final separately identified hardened candidate `out/native/build-m04a-title-harden-s37` (`m04a-title-harden-20261216-s37`, NRO `5CE56181...3F44`) including Sprite2D fix + observer/emitter hardening commits `98f4f51`/`5894aa0`/`4578319`; final reviews cpp/tdd/code APPROVE; HIL 140 OK, scene host 60/0, staging 8/8, sprite2d 246/0, native Python 166 OK; final candidate NOT DEPLOYED; title/PRESS START still NOT OBSERVED; R61/R62/R63 open |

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

---

## N04/N05/N06 host progress (2026-12-13, session 3)

Baseline HEAD `7e93247`, clean. Pins re-verified: `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, both tracked-clean.

### What was implemented

**Staged source transform (N04).** `switch/native/tools/stage_game_sources.py`
copies the pinned include tree and the transform targets into a build-owned
tree. It does not modify the pin. Measured:

```
SSSV_NATIVE_STAGE pin=1ed404c... data_files=637 replacements=2181 include_files=75
```

- 637/637 generated data segments compile for AArch64 after every
  address-position symbol is replaced with its original 32-bit token. The
  previous failure was 579/637; it is gone.
- The 2,180 tokenized operands are the 2,173 direct list operands plus seven
  composite `gsDPLoad*` operands. No `(u32)&symbol` survives in an address
  position (configure-time check fails closed if one does).
- Nine code files are staged and patched:
  `main_C770.c` (full-width `uintptr_t data_ptr`), `overlay2_78E970.c`
  (original `0x803B5750` token table), `overlay1_6384F0.c` (sound literal
  namespace plus its static Gfx arrays), `core/audiomgr.c`
  (`Sound.object` is `uintptr_t`, lookup takes `uintptr_t`), `main_7770.c`
  (overlay code is linked, not DMA'd over a code buffer), `sssv/init.c`,
  `sssv/animinit.c`, `core/fontinit.c`, `main_78F0.c` (segment buffers are the
  linked arrays).
- `2.0I/PR/gbi.h` is staged with `Mtx_t` changed from `long` to `s32`. On LP64
  the original type doubles `Mtx` to 128 bytes and breaks `gSPMatrix`'s
  `sizeof(Mtx)` and every extracted matrix.
- All 9 staged code files pass the AArch64 syntax check.

**Address contract (N05).** `switch/native/src/gfx_translate.{h,cpp}` converts
8-byte N64 GBI1 packets to 16-byte `F3DGfx` packets. It resolves segmented
tokens through the stream's own `G_MW_SEGMENT` state, absolute `0x80xxxxxx`
tokens through the registry, and dynamic tokens through the project registry;
it recurses through `G_DL`, guards cycles/depth, preserves scalar words
exactly, consumes the two `gSPLoadUcodeEx` packets, and logs the list pointer,
packet offset, opcode, token and microcode on failure. The game's GBI is
verified against `libultraship-nx/include/fast/f3dex.h`: `G_MTX=1`, `G_VTX=4`,
`G_DL=6`, `G_ENDDL=0xB8`, `G_TRI2=0xB1`; the architect's `F3DEX_GBI_2`
concern does not apply to this compile.

`switch/native/src/gfx_token.c` interns full 64-bit host pointers as
`0x20000000`-range tokens and resolves static absolute ranges. It interns a
low host pointer instead of mistaking its high byte for a segment number; only
the original `0x80xxxxxx` and `0x20000000` token ranges pass through unchanged.
Runtime macros
in `compat/sssvnx_gbi_compat.h` tokenize only address positions
(`G_DL/G_VTX/G_MTX/G_MOVEMEM/G_SPRITE2D_BASE/G_SET*IMG`, segment moveword,
ucode loads); scalars and `G_POPMTX` stay numeric. `OS_K0_TO_PHYSICAL` is
overridden before it can narrow a pointer.

**Scheduler boundary (N06).** `libultra_compat.c` now provides blocking
`osCreateMesgQueue/osSendMesg/osRecvMesg/osJamMesg/osSetEventMesg`, a 60 Hz
retrace thread, a client queue table (`osScAddClient`, max 8), and a graphics
worker that receives `OSScTask` from `osScGetCmdQ`, calls the weak
`sssv_native_gfx_submit_task` hook, then posts `task->msg` to `task->msgQ`.
The two libultraship implementations with the wrong contract are renamed to
`lus_*` on that target. The worker posts done only after the hook returns.
`libultra_native_extra.c` supplies `osViModeTable`, `osTvType`, the ucode
identifier arrays, the ROM-file PI DMA path, and the small missing OS calls.
`gu_compat.c` supplies the source-backed gu math. The full link now has no
undefined OS, gu, ucode or font-buffer symbol.

### Measured host proofs

```
gfx_translate_test  RESULT: PASS checks=44 failures=0
sched_core_test     RESULT: PASS checks=26 failures=0
staged data         637/637 compile (AArch64 -fsyntax-only)
staged code         9/9 compile (AArch64 -fsyntax-only)
```

The scheduler test exercises the frozen N06 shape: submit fc0, four retraces
with zero done messages, `func_8012A400` drains four retraces without zeroing a
live frame, then a delayed legitimate completion; a duplicate done is recorded
and never wraps the counter. The translator test covers a static nested list,
the same token in two banks, an in-list rebind, a 0x80 token, exact scalar byte
order, a full 64-bit native reference, unbound segment, unclassified ucode,
S2DEX switch, nested cycle, and child rebind persistence.

### The exact link boundary

`cmake --build out/native/build-n05` compiles every game/data/audio source and
reaches the final link. The remaining undefined set is **169 unique symbols**:

| Category | Unique |
|---|---|
| `img_*` extracted image assets | 32 |
| AL audio/synthesis (`al*`, `__vs*`, `__seqp*`, ...) | 56 |
| `*_SegmentRomStart/End` ROM offsets | 81 |
| anything else | **0** |

This is a clean boundary, not a cast or a dropped segment. It is N04 asset
staging (images and ROM layout) plus N07 audio synthesis. The link does not
produce an ELF/NRO, so no `AUDIT phase=native` result is claimed.

### Not performed

- No `sssv_native_gfx_submit_task` implementation yet. The worker has a valid
  mailbox and done ordering, but it does not translate/draw a task, so the
  scheduler test is a core proof, not a rendered frame.
- No S2DEX executor. libultraship's `s2dexHandlers` lacks
  `G_SPRITE2D_BASE/SCALEFLIP/DRAW`; the title/menu/HUD path is not renderable
  through Fast3D yet.
- No host window or console run. No HIL run; the image has no ELF/NRO.
- No N04 asset/ROM closure and no N07 audio.

### Next action

Close the 169-symbol boundary in this order:

1. `switch/native/tools/gen_rom_segments.py`: parse the top-level
   `sssv.us.yaml` entries (the 81 names are all derivable there; `symbol_addrs`
   supplies the six non-language starts as a cross-check) and emit absolute
   `.set` symbols, e.g. `.globl _fontsSegmentRomStart` /
   `.set _fontsSegmentRomStart, 0x12A390`. Do not define them as C objects.
2. `switch/native/tools/gen_game_assets.py`: 19 raw assets are
   `image_converter.py rgba16|i8` conversions (byte-identical to the ROM); the
   13 intro/logo assets are RNC streams, so slice `baserom.us.z64` at
   `[yaml start, next asset start)` and emit exact `.incbin` globals. The PNGs
   are the decompressed splat output and are not the bytes the game's
   `UnpackRNC` expects.
3. Stage `src.us/core/thread6.c` and replace the `initialise_audio` call with
   the N07-deferred comment; add `switch/native/src/al_stubs.c` with the 56
   symbols (`alHeapDBAlloc`->NULL, `alSndpAllocate`->-1,
   `alSndpGetState`->0, `alAudioFrame` writes `*cmdLen=0`, `alGlobals` points at
   zeroed storage, the rest no-op). Do not enable the audio thread until N07.
4. Wire the generated `.s`/`.incbin` objects into `switch/native/CMakeLists.txt`,
   re-link with `SSSVNX_NATIVE_LINK_GAME=ON`, run `AUDIT phase=native`, then
   implement the graphics mailbox hook and the S2DEX executor before hardware.

The first baseline command is:

```powershell
pwsh switch/native/tools/build_native.ps1 -BuildDir out/native/build-n05 2>&1 |
    Tee-Object -FilePath out/native/build-n05/build-log11.txt
```

The work stays in the build-owned stage; the pin stays clean.

**Platform regression with staging on.** A fresh platform build
(`out/native/build-platform-n05`, `LINK_GAME=OFF`) completed 632 steps with 0
errors: `AUDIT phase=platform result=PASS`, map 14,050,738 B. Artifacts NRO
`578541AF...2B65`, ELF `47B7D749...2B93`, map `9E97AFDA...D3A2`. The staged
static-token table is guarded by `LINK_GAME=ON`, so the N03 image does not pull
the game symbols. This is the N03 regression check; it is not a game image.

**Static 0x80 table.** `stage_game_sources.py` also emits
`out/native/staged/sssv/src/sssvnx_static_tokens.c` from the 60 absolute
`0x80xxxxxx` operands found in the data and overlay1. `game_glue.cpp` registers
the ranges before `func_80125950`; the table is built only when
`SSSVNX_NATIVE_LINK_GAME=ON`.

**Byte-order caveat for the next link step.** `osPiStartDma` currently copies
the ROM bytes unchanged. The ROM is big-endian; a bank consumed by the
translator must be byte-correct per data type (32-bit Gfx/Mtx, 16-bit Vtx and
textures, bytewise CI4/CI8) or assembled from the staged host-endian arrays.
This is not yet done, so a ROM-backed bank must not be called renderable. The
staged static arrays are host-endian and are the safer first source.

### Review corrections applied

The independent `cpp-reviewer` pass found six issues that would have made a
green link meaningless. Applied in the follow-up commit:

- **GBI1 `G_MOVEWORD` layout:** the override now emits
  `offset<<8 | index` (`gImmp21`), not the F3DEX_GBI_2x `index<<16 | offset`
  layout. The translator and host fixture use the same GBI1 form.
- **F3DEX handler selection:** a translated runtime list can prepend the
  F3DEX2-encoded `G_LOAD_UCODE` header (`w0 & 0xFFFFFF = 2`) plus the dummy
  command libultraship skips, so the interpreter selects `f3dexHandlers`
  instead of decoding every GBI1 command as F3DEX2. Host check 12 covers it.
- **`guMtxF2L`/`guMtxL2F`:** fixed to the N64 `[8 integer words][8 fraction
  words]` layout that `GfxSpMatrix` decodes, not 16 contiguous 16.16 words.
- **Low host pointers:** `sssvnx_gfx_token_from_ptr` now interns every host
  pointer below the dynamic range instead of passing a low value through as a
  segmented token. Only `0x80xxxxxx` and `0x20000000`-range values pass
  unchanged. This removes the 0x01..0x0F host-pointer aliasing.
- **No-execution PASS:** the worker records `gfx_hook_missing` when the weak
  hook is absent; `native_main` fails the run on that flag or on
  `sssv_native_game_frames() == 0`. A native PASS now requires a real
  game-frame count, not host loop iterations.
- **Client-queue publication:** the retrace thread snapshots the client table
  under the message-queue mutex; `osScAddClient` publishes under the same
  lock.

Remaining review findings, not fixed: unknown address opcodes can still be
copied as scalars; static-token spans are inferred from symbol gaps; the
`LookAt`/`Hilite` helpers zero their outputs; the native game counter is not
incremented because the hook is not implemented. They are listed for the next
task rather than hidden.

The platform and game images also carry distinct NACP titles now:
`SSSV-NX (platform checkpoint)` versus `SSSV-NX (native game)`, so a platform
image cannot be mistaken for a runnable game by its metadata.

Final link run: `out/native/build-n05/build-log13.txt`, 169 unique undefined
symbols (32/56/81, zero other). Platform regression after the final code changes:
`AUDIT phase=platform result=PASS`.

---

## N04/N05/N06 closure and the first hardware attempt (2026-12-13, session 4)

Baseline HEAD `3dc0784`, clean. Pins re-verified and clean:
`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`. The frozen N06 oracle
(29 + 20 entries) still verifies with 0 mismatches.

### What was implemented

* **ROM/asset closure.** `gen_rom_segments.py` derives 686 absolute segment
  symbols from the pinned yaml + ld, validates every range against the verified
  ROM (XXH3-64 `912a068aadb0d0c5`, SHA-256 `B125BF0D...`, now enforced at
  configure), and cross-checks all 20 published `symbol_addrs` values (0
  mismatches). `gen_game_assets.py` generates **332** image arrays (176 raw + 102
  RNC + 54 TLUT, 941,261 B): every raw array is byte-identical to the ROM slice,
  every RNC header/size agrees with the declared dimensions, and all 332 ELF
  arrays match the staged blobs.
* **LP64 RNC.** `pp.h` `ULONG` is 32 bits with a static assertion; the header
  offsets (4/8) are correct and the generator parses the same layout.
* **DMA contract.** `core/dma.c` receives into an `OSMesg` (the original 4-byte
  s32 slot is N64-only); `osPiStartDma` performs bounded reads and delivers
  exactly one completion on success and failure; a failed read zeroes the
  destination, is counted, and fails the run at the next pump.
* **Audio disabled (N07 deferred).** `initialise_audio` is not called;
  `gAudioInitialized` stays 0; the unguarded game paths only pass NULL to no-op
  stubs. The AL stubs use the exact SDK signatures (including `seqp.h`/`cseq.h`
  internals); dead-section elimination removed 44 of 56 stub definitions.
* **Graphics hook.** `sssv_native_gfx_submit_task` translates one task on the
  guest worker and hands it to the main thread, which owns Fast3D/deko3d. A task
  is retired only after `DrawAndRunGraphicsCommands` actually executed and
  presented it. The opcode scan uses `w0 >> 24`; `G_LOAD_UCODE` is classified by
  the game's own ucode identifiers; `K0_TO_PHYS` preserves full host pointers as
  tokens; S2DEX fails closed with the exact opcode; the CPU framebuffer is
  explicitly unavailable.

### Evidence

```
SSSV_NATIVE_ROM_SEGMENTS segments=343 assets=3510 images=332 published_checked=20
SSSV_NATIVE_ASSETS raw=176 rnc=102 palette=54 bytes=941261
AUDIT phase=native result=PASS
nm -u: 0, R img_*: 332, A segments: 686
host: gfx 44/44, sched 26/26, rom identity 11/11
```

Artifacts: NRO `F0698BBB...F36DC` (12,296,248 B), ELF `6791F70F...7BB36`
(26,318,376 B), map `9BEF352B...995EB`. The map contains the game archive,
Fast3D/deko3d and uam; no Recompile/RT64/plume/NVK/MIPS content.

### Independent reviews

`cpp-build-resolver` and `cpp-reviewer` reviewed the three boundaries. Applied:
the ROM name trim bug, the unenforced SHA-256 gate, the wrong opcode byte, the
null ucode classifier, `K0_TO_PHYS`, the dropped dict-form/palette assets, the
AL signature mismatches, the shutdown/pending-job and producer guards, and the
dropped-frame success path. Open: CPU framebuffer write-back, the S2DEX
executor, `SEGMENT_OFFSET`'s silent fallback for unregistered pointers, the
shared stage directory wipe, and a future `--whole-archive` audit (the 44 image
symbols it would expose are now generated).

### Hardware attempt (bounded, authorized)

The netloader was verified ready from Sphaira. Three nxlink runs were attempted:

- `m04a-native-20261213-1` (`2C05EAE8...`) completed the compressed upload
  (5,650,130 B / 12,279,864 = **46.01 %**, 481 blocks), printed `starting server`
  / `server active`, matched the on-card hash, produced no application output,
  and timed out at 180 s. Launch unconfirmed. The earlier "that NRO predated
  `nxlinkStdio`" sentence is **withdrawn**: `platform_switch.c` already called
  `socketInitializeDefault()`/`nxlinkStdio()` in the first native-route commit
  (`36a884c`). The `2C05...` artifact is not preserved.
- `m04a-native-20261213-2` (`F0698BBB...`) failed to connect in 2.3 s
  (`Connection to <configured-switch-address> failed`); no upload; the on-card
  file remained `2C05...`. This was a connection failure, not a transfer stall.
- `m04a-native-20261213-3` (`F0698BBB...`) completed the compressed upload
  (5,653,737 B / 12,296,248 = **45.98 %**, 483 blocks), printed `starting server`
  / `server active`, matched the on-card hash, produced no application output,
  and timed out at 300 s. This build had a duplicate
  `socketInitializeDefault()`/`nxlinkStdio()` in `native_main.cpp.obj` as well
  as `platform_switch.c.obj`, so it is not the same logging build as the later
  sprite2d artifact.

The ~46 % values are **compressed size / original size**, not a transfer limit.
No `RUN_ID` or `RESULT` was received, so no game boot/frame is claimed. The black
screen and `0xe0ce` captures after the last run were a Sphaira-not-closed state
(owner clarification), not app evidence. The console was back at HOME with
Sphaira suspended and input cleared.

### Next action

This next action was carried out in session 7: restore the receiver physically,
then one bounded title-only run on the sprite2d artifact. The app launched but
stayed black; see the session 7 record below.

---

## Corrective integration pass (2026-12-13, session 5)

Baseline HEAD `3bff27d`, clean. Pins re-verified clean:
`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`. ADR 0004 and
the native-source route are unchanged. No hardware run was attempted.

### Confirmed and corrected

* **Packet ABI.** The staged `Gsetcolor.color` and `TexRect` words were still
  `unsigned long`; game `Gfx` measured 16 bytes while the reader stepped by 8.
  The stage now fixes both widths. `Gfx=8`, `Gsetcolor=8`, `color` at +4,
  `TexRect=16`, `Mtx=64` in both targets, `OSContPad=6`, `Vtx=16`, `Vp=16`.
* **Task/controller storage.** `submit_graphics_task` carries `void *msg` and
  `uintptr_t data_ptr`; `FrameContext.tasks` is exactly 12 x 160 bytes; the
  LUS 20-byte pads are converted to the game's 6-byte pads through a
  main-thread snapshot; the game's 24-byte array can no longer be overrun.
* **Verdict and DMA.** One sticky first-failure record, a monotonic deadline,
  a stall watchdog, zero-frame/early-exit failures, and one completion per DMA
  request. A rejected DMA is now visible to the run verdict.
* **Scheduler.** The staged `func_8012A400` calls the same tested drain rule;
  the `u16` counter helpers clamp/record instead of wrapping; the worker
  checks the completion send; shutdown aborts the pending job and stops the
  scheduler threads before libultraship teardown.
* **Translation.** Unsupported opcodes fail at their exact source offset,
  including nested lists. Sprite2D and S2DEX are distinct and fail closed.
  ROM-backed (big-endian) lists, `Vtx`, `Mtx` and viewport operands are handled.
* **Overlay dispatch.** ID 1 -> overlay 1, ID 0 -> overlay 2, host-tested.
  Overlay 2 is **not linked by default**: its entry pulls an incomplete
  overlay-2 data closure. The gate is explicit and records
  `overlay2-not-linked` at runtime.

### Evidence

`out/native/build-m04a-fix`:

```
SSSVNX_BUILD_NATIVE=ON SSSVNX_NATIVE_LUS=ON
SSSVNX_NATIVE_LINK_GAME=ON SSSVNX_BUILD_GAME=OFF
AUDIT phase=native result=PASS  map=14,522,390 B
nm -u = 0
NRO  940E487F...B231115F  12,304,440 B
ELF  D847B1AA...6CEE83F5  26,769,200 B
host: gfx 67/67, sched 38/38, verdict 19/19, dma 32/32, overlay 4/4, f3dex accept 22/22
```

The legacy N64ModernRuntime requirement is gated behind
`SSSVNX_BUILD_GAME`; a configure with a nonexistent runtime path and both game
targets OFF succeeds. The frozen legacy build itself needs its staged RT64 and
shader arguments and was not re-run.

### Remaining blockers

1. Sprite2D executor/translation (overlay 1 uses it on the title/attract path).
2. Overlay-2 data closure (the gameplay entry cannot link).
3. ROM-backed texture/font endianness against Fast3D's importer.
4. CPU-visible RGBA5551 framebuffer (`ReadFramebufferToCPU` evaluated, not
   wired: no public game-frame accessor and no 320x240 downsample).
5. Hardware boot/frame/input/progression: **NOT PERFORMED**.

### Next action

Implement Sprite2D as a translator expansion to standard F3DEX/RDP commands,
host-test the overlay-1 sprite shape, rebuild, then run one bounded title-only
session. Do not attempt gameplay until the overlay-2 data closure is defined.

---

## Sprite2D expansion and the first title-screen build (2026-12-13, session 6)

Baseline HEAD `3305d5b`, clean; pins re-verified clean. ADR 0004 route and the
legacy Recompile/RT64 artifact are unchanged.

**Reproduced.** A staged-macro C fixture emitted `E4 B4 B3 B8`; the translator
failed at the `B3` payload (`offset=0x10`). The flip variant emitted
`E5 B4 B3 B8`; the sprite macros emitted `09 BE BD`; Sprite2D failed closed.

**Implemented.** Three-packet TEXRECT units; F3DEX/Sprite2D source-mode FSM with
F3DEX-only output; 512-slot descriptor staging at BASE send; descriptor
validation (LP64 layout, image pointer, stride/offsets, RGBA16/I8, TLUT);
DRAW expansion (scale, signed position, stride/offsets, independent flips,
scissor clipping, guard rows, <=4 KiB TMEM bands); arena budgeting/restore;
sprite diagnostics and `APP_EXIT=clean`. The `uSprite`/`TexRect` ABI is
asserted in both targets.

**Host.** gfx 68/68, sprite2d 200/200, sched 38/38, verdict 19/19, DMA 32/32,
overlay 4/4, f3dex 22/22. The sprite proof includes exact fields, all three
title shapes, I8, one-row handling, flips, repeated draws, descriptor reuse,
segment resolution, malformed payloads, opcode collisions and arena exhaustion.

**Build.** `out/native/build-m04a-sprite2d`: native/LUS/link game ON,
`SSSVNX_BUILD_GAME=OFF`, overlay2 OFF; `AUDIT phase=native result=PASS`;
`nm -u` = 0. NRO `300EDE65...5EBE`, ELF `CDBEFA39...C1FE`, map
`9908BE5D...F62C`. devkitA64 probe: `sizeof(uSprite)=32`, BASE length 0x20.

**Hardware (2026-12-13).** Run `m04a-sprite2d-20261213-1` completed the
compressed upload (5,660,625 B / 12,312,632 = **45.97 %**, 482 blocks), printed
`starting server` / `server active`, and matched the on-card hash; no application
output arrived. Timeout 300 s. The earlier "Sphaira never launched it" is
**withdrawn** for this run: the HOME image is not launch evidence. The console
was power-restarted in recovery and then slept at HOME; the netloader was not
restored. No frame is claimed.

**Session 7 (2026-12-14).** The frozen artifact was re-verified (NRO/ELF/map
match §14.4) and one bounded title-only run was made:
`m04a-title-20261214-110509`, complete compressed send 45.97 %, on-card SHA
match, `starting server` / `server active`, no `SSSV_NATIVE_BOOT`/`RUN_ID`/
`RESULT`/confirmed frame, timeout 300.2 s. The owner observed the NRO launch and a
persistent black screen; the app was still active after the timeout and the
console was not asleep. The owner closed it and restored HOME + Sphaira + NXLink.
No crash report was found for this run. The full record is
[`../m04a/native-source-route.md`](../m04a/native-source-route.md) §15.

**Next action.** Host-side localization of the launched app's pre-first-marker
black-screen hang. Audit `sssv_native_gfx_job_init`,
`sssv_native_platform_init`/`socketInitializeDefault`/`nxlinkStdio`,
`sssv_native_lus_init` and the first `sssv_native_game_run_frame`; add a durable
pre-logging marker or SD log only in a new reviewed artifact. Do not repeat the
deployment or attempt gameplay until that artifact is reviewed.

**Session 8 (2026-12-14, session 9) — N08 diagnostic instrumentation (host
only).** Implemented the durable SD startup diagnostic core/backend
(`/switch/sssvnx-game/native-diag.log`, `userAppInit()` before constructors,
58 ordered checkpoints + sanitized notes, bounded/stale-safe, fail-closed into
verdict before result output), corrected the single-owner logging lifecycle in
`platform_switch.c`/`platform_logging.c` (recorded `Result` for auto-sleep,
socket init and nxlink fd/errno; close fd before `socketExit`; partial cleanup;
continue without nxlink), fixed native build/pin compile definitions, shared
validated run-ID parsing, CMake/script `BuildId`/pin validation, diagnostic NACP
and HIL exact read-only log policy. Host: TDD RED `bec4097`; GREEN 9 native
suites (including `startup_diag` 91/0, `platform_logging` 61/0, `run_verdict`
35/0), HIL 48 tests OK, self-check 30/30. New fresh build
`out/native/build-m04a-diag`: `AUDIT phase=native result=PASS`, `nm -u`=0,
NRO `1CA4790D...FC2BF` 12,324,920 B, ELF `CD8A8A51...A366` 26,896,864 B, map
`B6CB40DD...2B63A` 14,705,997 B, NACP `A35F1E24...40242`; build
`m04a-diag-20261214`, NACP title `SSSV-NX (native diag)`; frozen
`build-m04a-sprite2d` hashes unchanged. Independent reviews applied (late-write
false PASS, build injection/cache, fail-closed diagnostics, errno normalization,
chronology, cleanup). **Hardware run NOT PERFORMED**; N08 remains open. Record
[`../m04a/startup-diagnostics.md`](../m04a/startup-diagnostics.md).

**Next action (one).** Run one bounded title-only hardware diagnostic session
with the reviewed artifact exactly as in
[`../m04a/startup-diagnostics.md`](../m04a/startup-diagnostics.md) §10; collect
`/switch/sssvnx-game/native-diag.log` and classify the last completed checkpoint.
Do not repeat the frozen title run or attempt gameplay/overlay2/audio.

**Session 10 (2026-12-14, hardware) — reviewed diagnostic NRO run, no durable header.**
Baseline HEAD `72240cd`, clean; pins clean; diagnostic artifact hashes/sizes and
frozen title artifact hashes verified unchanged. Preflight: HIL self-check 30/30
PASS, unittest 48 tests OK, auth 401/200, `ready` 61 ms `canTransfer=true`
(FW 22.5.0/AMS 1.12.2/battery 62 % charging); lock absent, port 28771 free. Host
nine suites re-run: all PASS, **551 checks** (68/200/38/35/32/4/22/91/61); the
1,181 aggregate was wrong and docs were corrected. `nxlink-run --ensure` after
positive `ready` repeated recovery on the consumed one-shot discovery reply and
failed `no_netloader`/`screen-unverified` in 1.464 s without transfer or launch
(run `m04a-diag-20261214-143821-j0z1`); preserved, not the app run. The single
bounded run `m04a-diag-20261214-143846-l2wk` (diagnostic NRO `1CA4790D...FC2BF`,
remote `/switch/sssvnx-game/sssvnx-native-diag.nro`, args `--seconds=240
--stall-seconds=30`, host timeout 300 s) completed transfer (5,669,484 compressed
bytes = 46.00 %, 482 blocks), printed `starting server`/`server active`, matched
on-card SHA-256, then timed out at 300,773.57 ms with no live output
(`RUN_ID`/`RESULT`/`APP_EXIT` absent). `/switch/sssvnx-game/native-diag.log`
returned HTTP 404 pre-run and post-run (file never created); no new
crash/fatal/fatal_error report (latest 2026-12-11). During recovery every
screenshot returned `0xe0ce`; after 6 s unavailable, authorized HTTP power
restart restored HOME, Sphaira and netloader (`ok=true`,
`state=netloader-ready`, `canTransfer=true`, `inputCleared=true`); post-run
`clear` `{"ok": true}`, status healthy, lock absent, no nxlink process, port
free. No frame/title/graphics/owner observation for this run. Compiled ELF
confirmed libnx `__appInit` calls strong `__nx_win_init` (from
`default_window.o`, GOT `0xba17e8 -> 0x5f19f0`) **before** strong
`userAppInit` (GOT `0xba1d90 -> 0x18ef0`), correcting the earlier call graph;
boundary is before successful durable file creation
(`fsOpenSdCardFileSystem`/`fsFsCreateFile`) in `userAppInit()`
(`_appletInitialize` unbounded focus/AM-busy wait, service/`__nx_win_init`, or
FS create/open failure/block; a later open/write failure is ruled out by the
stat 404; launch failure weakly possible). H1 weakened as sole explanation;
H2-H6 not testable; H7/H9/H10/H11/H12 classified. N08 remains open. Full
evidence, hashes, upstream research and falsifiable next experiment:
[`../m04a/startup-diagnostics.md`](../m04a/startup-diagnostics.md) §13 and
[`../m04a/native-source-route.md`](../m04a/native-source-route.md) §17.

**Session 11 (2026-12-14, host + one bounded hardware launch) - Horizon append fix, early `__appInit` observer, no durable boot file.** Baseline HEAD `1c6ba255...` clean; pins clean; frozen session-10/title artifacts unchanged. Confirmed the session-10 diagnostic backend lacked `FsOpenMode_Append` (Horizon extension of a zero-length file needs Write|Append; `0x307202` otherwise) and fixed it in `platform_diag_store.c/.h/.switch.c` with host TDD RED 66/14 (13 append defects after test assertion correction) -> GREEN 66/0. Added bounded `native-boot.log` (`boot_diag.c/.h`, 256 records/64 KiB/32 pending, sticky failures) and diagnostic-only strong `__appInit`/`userAppExit` (`early_boot_diag.c`, `early_boot_sequence.c/.h`) preserving libnx v4.12.0 order/aborts; option `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC` default OFF (requires `SSSVNX_NATIVE_DIAGNOSTIC=ON`; production weak `__appInit` preserved). Added HIL exact boot-log read allowlist, diagnostic-log write deny/FAT alias and save alias hardening, strict `--seconds`, pre-restore raw capture and stale-stdout validation. Reviews (security, cpp, code) no blocking findings; nonblocking fixes applied. Final host: **14 suites, 850 checks/0 failures**, HIL **56 tests OK**, self-check **31/31 PASS**. Committed code `d7093ed865dde5a0b5d1c214543b76c73dee4c2b`; fresh artifact `out/native/build-m04a-bootdiag` (build `m04a-bootdiag-20261214`): NRO `59108D5F...E987` 12,337,208 B, ELF `44232F1B...E704` 26,990,576 B, map `273EA2FC...169F` 14,735,764 B, NACP `A319F8C6...B378` 16,384 B; `AUDIT phase=native result=PASS`, `nm -u`=0, strong `__appInit` `0x20720`/`userAppExit` `0x20830`, weak `__libnx_init` calls project `__appInit`, `__appExit` calls project `userAppExit`, store mode `#0x6`; normal option-OFF control `build-m04a-bootdiag-offcheck` has weak `__appInit` and no early symbols/boot strings. Preflight `ready --timeout 180` returned `screen=unknown`/`screen-unverified` (`ok=false`, `canTransfer=false`, 1.489 s); agent wrongly ran `reboot --confirm` (`recovery-20261214-143840-5uqe`, 58.1 s, netloader-ready); **owner prohibited any further restart** (D-79). After the owner explicitly ordered testing, one bounded launch was run with post-run restore/recovery disabled: run `m04a-bootdiag-20261214-1441` (native nxlink, remote `/switch/sssvnx-game/sssvnx-native-bootdiag.nro`, args `--seconds=240 --stall-seconds=30`, timeout 300 s): 5,675,550 B sent (46.00 %, 484 blocks), on-card SHA matched `59108D5F...E987`, `starting server`/`server active`, no live `RUN_ID`/`RESULT`/`APP_EXIT`, timeout 300,046 ms, no leak. **Both `native-boot.log` and `native-diag.log` HTTP 404 pre/post; no accessible diagnostic file established.** No new crash/fatal (newest 2026-12-11); post-run screenshot `0xe0ce`; status 14:46:11Z uptime 412 s (no further restart); recovery NOT PERFORMED by design. Early observer runs before `appletInitialize` and would create `native-boot.log`; absence means stop/failure at or before early `fsFsCreateFile` in `__appInit` (pre-`__appInit` launch/loader, `smInitialize`/early `fsInitialize`, or early SD delete/create/open; later stages possible only if early attach failed). Append fix not exercised on hardware; N08 open; no frame/title. Record `../m04a/startup-diagnostics.md` §14 and `../m04a/native-source-route.md` §18.

**Next action (one).** Host-only with no console restart (fresh explicit owner instruction required for any restart): investigate why even the earliest strong-`__appInit` observer leaves no accessible `native-boot.log`; verify on-card launch/chainload path with non-restarting evidence and design a reviewed mechanism to emit durable evidence before/without `fsFsCreateFile`/`fsp-srv`. Do not repeat session-10/11 diagnostic runs, do not rebuild frozen artifacts, do not attempt gameplay/overlay2/audio, keep the legacy Recompile/RT64 artifact frozen, claim no frame/title until hardware evidence establishes it. See `../m04a/startup-diagnostics.md` §14.11.

**Session 13 (2026-12-14, hardware) - corrected symbol-provider artifact produces live output and a complete `native-diag.log`; ROM-open blocker localized.** Baseline HEAD `ee7363bbef48daa2f758277b754bff62ac837a4e`, clean tree; pins unchanged; reviewed corrected artifact `out/native/build-m04a-symfix` re-hashed byte-identical to manifest and not rebuilt: NRO `9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD` 12,337,208 B; ELF `58957823...16872` 26,990,936 B; map `32006653...3B5CE` 14,742,249 B; NACP `A319F8C6...B378` 16,384 B; manifest `959F4921...AEE53` 5,163 B. `audit_artifact.py --profile full-native` PASS, `audit_link.py --phase native` PASS, `nm -u`=0; frozen session-11 still fails validator/link audit with five runtime-provider conflicts. Host gates: 15 native suites **892 checks/0 failures**, validator tests 21 OK, HIL offline 71 tests OK, self-check 31/31 PASS. Independent cpp-reviewer reconfirmed compiled pre-fix `argvSetup` corruption (game `strncpy` returns `dst+len`, stride `2*len+1`, argv pointer array overwritten; `nxlinkSetup` did not fault for the planned layout; earliest invalid deref pre-fix `ssvv_diag_parse_run_id` `0x1b358` before boot-log open); corrected ELF calls libc `strncpy` `0x818900`; staged game `strcpy` pointer-loop object verified; renamed helpers GC-discarded, future game RNG remains `sssvnx_game_rand`. Independent security-reviewer verified D-79 no-restart enforcement, `--no-restore` diagnostic capture, lock/cleanup and no restart-capable path in the planned CLI procedure.

Non-restarting preflight: FW 22.5.0, Atmosphère 1.12.2, sys-autopilot 1.6.0, auth-check 401/200, uptime 5403 s, lock absent, port 28771 free, both diagnostic logs HTTP 404 baseline. An advisory non-force screenshot probe received a positive Sphaira reply (consuming the one-shot discovery response); `ready --no-reboot --timeout 180` then saw a silent UDP probe but returned in 1,035 ms with `ok=true`, `canTransfer=true`, `state=sphaira-visible`, `screen=sphaira` (verified screenshot), no input/navigation, `restartAuthorized=false`; previous NRO was not foreground, no close-app. Exactly one run `m04a-symfix-20261214-170952-1` (remote `/switch/sssvnx-game/sssvnx-native-symfix.nro`, effective args `--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-170952-1`, host timeout 90 s, `--no-restore`, no input plan, no ROM/save transfer) ran 16:09:52Z-16:09:57Z: on-card SHA matched local `9B64D9F4...0498BD`, nxlink upload `5676072 sent (46.01%), 484 blocks`, `starting server`/`server active`, application markers, `exiting ...`, exit 0, `timedOut=false`, `processLeaked=false`, 4,592.41 ms. Live output showed `SSSV_NATIVE_BOOT route=native-source build=m04a-symfix-20261214`, `SSSV_NATIVE_PINS`, `SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssv/rom.z64 assets=sdmc:/switch/sssv/data`, `SSSV_NATIVE_LOGGING status=connected ...`, `SSSV_NATIVE_DIAG status=ok ...`, `RUN_ID=...`, `SSSV_NATIVE_ENGINE libultraship=on`, non-fatal SDL controllerdb warning, `SSSV_NATIVE_ENGINE context=ready backend=deko3d`, `SSSV_NATIVE_GAME linked=yes`, `SSSV_NATIVE_ROM_REJECT reason=open path=sdmc:/switch/sssv/rom.z64`, `SSSV_NATIVE_GAME boot=rom-rejected: open`, zero graphics report, `SSSV_NATIVE_GAME_REPORT failures=3 first=rom-open dma=0 rom=1`, `SSSV_NATIVE_PRECHECK FAIL reason=rom-open`, `SSSV_NATIVE_VERDICT FAIL reason=rom-open`, `SSSV_NATIVE_RESULT FAIL`, `RESULT: FAIL`, `SSSV_NATIVE_FIRST_FAILURE rom-open`, `SSSV_NATIVE_APP_EXIT status=clean`. Fresh `native-diag.log` captured: 3,126 B SHA-256 `5DE4F91AE4B39097B095A13217FEB4DFC203EE8CDDAC6BE23847C06B190F0CA2`, exact header BUILD/RUN/PATH, 55 records `#0..#54`, monotonic sequence/ticks (span 12,755,943), trailing newline/no partial: `PREMAIN` -> `MAIN_ENTER` -> platform init return 0 (auto-sleep/socket/nxlink fd 3) -> `APPLET_TYPE=0`/`OP_MODE=0` -> all nine libultraship steps `RETURN value=1` success and `LUS_INIT_RETURN value=0` success -> `GAME_BOOT_ENTER` -> `GAME_ROM_ENTER` -> `GAME_ROM_RETURN value=-1 extra=1` -> `ROM_PROBLEM=open` -> `GAME_BOOT_RETURN value=1` -> `PRECHECK value=0` -> `SHUTDOWN_ENTER` -> `LUS_SHUTDOWN_RETURN=0` -> `SHUTDOWN_RETURN=0` -> `VERDICT value=0 FAIL`; `GAME_ENTRY_ENTER` and all graphics/frame checkpoints absent. `native-boot.log` remained HTTP 404 pre-run/capture/re-read; early observer ran (`PREMAIN` from `userAppInit` present) but boot sink did not persist; failure events RAM-buffered when no sink attaches, exact open Result unobserved (separate diagnostic-channel gap). No new crash/fatal (newest 2026-12-11T07:16:32Z); post-run screenshots failed (`ConnectionResetError`, then HTTP 500 `0xe0ce`); final foreground unverified; final UDP netloader probe silent; device lock released; port 28771 free; no nxlink process; `inputCleared=true`; uptime continuous 5452 s -> 5794 s (no restart); no close-app; `--no-restore` skipped netloader restoration. Raw evidence `out/hil/runs/m04a-symfix-20261214-170952-1/` (`result.json` 4,327 B SHA `50EF2864...1CB3F`, stdout 1,787 B `49B12317...AEC63`, stderr 26 B `B2CF22C8...607BFC`, native-diag 3,126 B `5DE4F91A...F0CA2`). C0 control remained built (`10E23A47...5490`) and not deployed; frozen session-10/11/title/legacy artifacts unchanged; no restart; independent post-run reviewer verdict recorded in `out/handoffs/session-13-supervisor-handoff.txt`. Records: `../m04a/startup-isolation.md` §11, `../m04a/startup-diagnostics.md` §16, `../m04a/native-source-route.md` §20.

**Next action (one).** Test the leading native ROM path hypothesis and resolve the `ROM_PROBLEM=open` boundary: first verify read-only metadata only (HIL `hash_file` on approved write path, no content read/upload) for `/switch/sssvnx-game/rom.z64`, the established verified ROM destination of `tools/hil/upload_game_data.py`; if absent or hash/size mismatched, stop and report / seek owner-approved placement. If present and expected, run one bounded hardware experiment of the unchanged corrected artifact `out/native/build-m04a-symfix/sssvnx-native.nro` (`9B64D9F4...0498BD`, build `m04a-symfix-20261214`, no rebuild/no ROM upload) with `--args "--seconds=60 --stall-seconds=30 --rom=sdmc:/switch/sssvnx-game/rom.z64"` (runner appends a fresh run ID once), remote `/switch/sssvnx-game/sssvnx-native-symfix.nro`, timeout 90 s, `--no-restore`, no input/ROM/save, after verified non-restarting readiness; expected `SSSV_NATIVE_ROM loaded ...`, `GAME_ROM_RETURN=0`, `GAME_ENTRY_ENTER`; if `open` repeats, diagnose `sdmc:` devoptab mount/ROM presence (errno/`fsdevMountSdmc` Result/known-file mount probe) before any source change; do not rebuild defaults yet; do not repeat frozen artifacts; never restart without fresh explicit owner instruction; preserve evidence. See `../m04a/startup-isolation.md` §11, `../m04a/startup-diagnostics.md` §16, `../m04a/native-source-route.md` §20.

**Session 14 (2026-12-14, hardware + host) - ROM path resolved on hardware; original game entry reached; thread-priority blocker localized and candidate built.** Baseline HEAD `c39de91531722907eaf09fa87034c050eba1e8dd` clean; pins verified. Symfix artifact re-hashed byte-identical; host baseline 15 suites 892/0, validator 21, HIL 71, self-check 31/31. Metadata-only HIL hash (under lock, 17:26:34Z) confirmed `/switch/sssvnx-game/rom.z64` SHA-256 `b125bf0d...ba473`, size 8,388,608, identical to local verified US 1.0 ROM (`B125BF0D...BA473`, XXH3 `912a068aadb0d0c5`); no ROM content read/upload. Pre-run `native-boot.log` now readable with session-13 trace 2,740 B `4EF3F11B...4301` including `SD_MOUNT_RETURN value=0` and `DIAG_FLUSH_RETURN extra=3126` (supersedes session-13 404 as capture timing; saved under `out/hil/evidence/session14-preflight/`). Non-restarting `ready --no-reboot --timeout 180` returned `ok=true`, `canTransfer=true`, `state=netloader-ready`, `restartAuthorized=false`, no input; D-79 honored. Exactly one bounded run `m04a-rompath-20261214-1727-1` of unchanged symfix NRO `9B64D9F4...0498BD` (remote `/switch/sssvnx-game/sssvnx-native-symfix.nro`, on-card SHA matched, args `--seconds=60 --stall-seconds=30 --rom=sdmc:/switch/sssvnx-game/rom.z64` + run ID once, timeout 90 s, `--no-restore`, no input/ROM/save) ran 17:26:57Z-17:28:03Z: nxlink exit 0, 65,109.54 ms, not timed out/leaked, input cleared. **ROM loaded** `SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E crc=BFE23884/EF48EAAF`; diag `GAME_ROM_RETURN value=0`, `ROM_PROBLEM=ok`, `GAME_ENTRY_ENTER`, `GAME_ENTRY_RETURN=0`, `GAME_BOOT_RETURN=0`; live `SSSV_NATIVE_LIBULTRA osInitialize` then `SSSV_NATIVE_FATAL threadCreate id=1 rc=0xe001` (Kernel InvalidPriority) and `threadStart rc=0xe401` (InvalidHandle); no ROM header DMA, scheduler, controllers/EEPROM, overlay 1, graphics tasks (`accepted=0..frames=0`), verdict FAIL `no-game-frame` frames_run=5986 game_frames=0, `SSSV_NATIVE_APP_EXIT status=clean`. Fresh `native-diag.log` 3,491 B SHA `89D86560...69031` 61 valid records; delayed `native-boot.log` 2,737 B SHA `97FDD5D7...2EA79` (RUN matching, `SD_MOUNT_RETURN value=0`, `DIAG_FLUSH_RETURN extra=3491`) preserved. Post-run HOME screenshot 156,536 B SHA `FEC8B46D...C71D7` (Sphaira selected); no new crash/fatal; uptime 10,026 -> 10,908 s continuous; no restart/close-app. Root cause confirmed: old `map_priority(10)` produced 0x3E outside nx-hbloader NPDM priority mask 0x1C..0x3B (Atmosphere `CheckThreadPriority` => `InvalidPriority`; LUS uses 0x3B; `hbl.json` main 0x2C/highest numeric 59/lowest 28). Implemented and tested (TDD `7596bb3` RED 281/12 -> `797e2d5` GREEN 537/0): single authoritative ROM default `sdmc:/switch/sssvnx-game/rom.z64` shared by entrypoint/loader, bounded non-truncating path copy, invalid override fails closed `rom-path-invalid`, priority mapper in 0x1C..0x3B (idle 0->0x3B, 8->0x3A, 9/10->0x39, 20->0x38, 255->0x1C), sticky thread-create/start failure cleanup. `options.asset_dir` confirmed informational only; no asset correction. New candidate `out/native/build-m04a-rompath` build `m04a-rompath-20261214`: NRO `F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF` 12,337,208 B; ELF `4CA4875A781EC02C8725D2DD06EF6AB1AAA7274BA3570D2D47C6E58A9A66D338` 26,992,264 B; map `3B932E04EA73C872A4DBB5E198C996E63FEA63060EA9CEAA3E3E5ED76416BFED` 14,744,597 B; NACP `A319F8C6...B378` 16,384 B; manifest `84E5FF64...B3A0` 5,171 B; `audit_artifact.py --profile full-native --expect-build-id m04a-rompath-20261214` PASS errors=0; `audit_link.py --phase native` PASS; `nm -u`=0; **NOT DEPLOYED**. Host after change: 16 suites **1,429 checks/0 failures**, validator 21, HIL 71, self-check 31/31. Frozen session-10/11/title/legacy/C0 artifacts unchanged; symfix not overwritten. Records: `../m04a/native-source-route.md` §21, `../m04a/startup-diagnostics.md` §17, `../m04a/startup-isolation.md` §12, `../docs/HIL.md` §11.7; independent review in `out/handoffs/session-14-supervisor-handoff.txt`.

**Next action (one).** Run exactly one bounded hardware experiment of the new reviewed candidate `out/native/build-m04a-rompath/sssvnx-native.nro` (`F83568B8...F41DF`, build `m04a-rompath-20261214`, unchanged, no rebuild) after non-restarting readiness (`ready --no-reboot --timeout 180`; never restart without fresh explicit owner instruction), remote `/switch/sssvnx-game/sssvnx-native-rompath.nro`, fresh run ID, `--sha256 F83568B8...F41DF`, args `--seconds=60 --stall-seconds=30` (no `--rom` override; runner appends `--run-id` once), `--log-path /switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input/ROM/save, no retry. Expect ROM load + original game entry and successful thread1/6/7/9 creation, ROM header DMA, scheduler, controllers/EEPROM, overlay 1, then first graphics task/frame or next exact blocker; preserve all raw evidence including delayed `native-boot.log`; claim no frame/title until hardware shows it. See `../m04a/startup-isolation.md` §12, `../m04a/startup-diagnostics.md` §17, `../m04a/native-source-route.md` §21.

**Session 15 (2026-12-14, hardware + host) - priority/default-ROM fixes validated through overlay 1; main-loop hang localized; main-thread ControlDeck fix candidate built.** Baseline HEAD `0d6a9e2cf27f2cc5ad57853c45f39fa348e480eb`, clean; pins and frozen artifacts unchanged; reviewed `out/native/build-m04a-rompath` hashes matched manifest, full-native artifact/link audits PASS, `nm -u` 0; pre-change host 16 suites 1,429/0, `rom_identity_test` 11/0, validator 21, HIL 71, self-check 31/31. Preflight auth 401/200, FW 22.5.0/AMS 1.12.2, lock absent, port 28771 free; metadata-only ROM hash under lock matched local verified ROM (`B125BF0D...BA473`, size 8,388,608); `ready --no-reboot --timeout 180` returned `ok=true`, `canTransfer=true`, `state=netloader-ready`, `restartAuthorized=false`, no input. One bounded run `m04a-rompath-20261214-1836-1` of the unchanged candidate with **no `--rom=`** (`--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, no input/ROM/save, on-card SHA matched) loaded and validated the ROM via the compiled default (`SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E crc=BFE23884/EF48EAAF`), **eliminated the threadCreate/threadStart fatal**, and reached `osInitialize`, `SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32 ... region=US`, `osCreateScheduler cmdq=8 retrace=16.666ms`, `audio=disabled reason=n07-deferred`, `SSSV_NATIVE_SCHED client=0 clients=1`, EEPROM `reset all data - 3..0`, `SSSV_NATIVE_OVERLAY load=1 state=linked entry=1`, and `SSSV_NATIVE overlay=1 linked=native`. Then output stopped: no 10 s `SSSV_NATIVE_PROGRESS`, no graphics task/frame, no RESULT/APP_EXIT; LUS logged `Could not open "./sssv-native.json.tmp" to save config` from guest-thread `ControlDeck::Init`. Host timed out at 90,193.94 ms (`timedOut=true`, nxlink exit 1, `processLeaked=false`, `inputCleared=true`). `native-diag.log` (3,021 B `537238BC...769D84`) and `native-boot.log` (2,624 B `34FD7F5D...240E`) were HTTP 404 at immediate/early capture and recovered on a later delayed read; diag ends at `FIRST_GAME_FRAME_RETURN=0` after `FIRST_GFX_PUMP_RETURN=0` (52 records), boot shows `SD_MOUNT_RETURN=0`/`CWD_INIT_RETURN=0` (42 records). No new crash/fatal; screenshot `0xe0ce`; one non-restarting `close-app` attempt (`recovery-20261214-183835-d1s2`) failed closed `screen-unverified` after one HOME escape/input clear; no restart; uptime continuous 13,430 -> 15,703 s; console left untouched with foreground unverified. Confirmed source defect on the executed path (leading explanation for the hang; exclusive causality not hardware-proven): guest thread6 `osContInit` called LUS `ControlDeck::Init`/mapping and unsynchronized `ConsoleVariables` mutation while main pump read them in `WriteToPad`/`ReadToOSContPad`. Fixed on host TDD `012a6c2` RED (link failure) -> `d40e7d3` GREEN + hardening `8393c2c` (`controller_bridge_test` 25/0; 17 suites 1,454/0): main-thread `sssv_native_input_preinit` before game boot with fail-closed `input-preinit`, guest init cached-mask-only, scheduler `threadStart` checks/partial cleanup, missing `appletExit`/token-table returns/sticky failures, fail-closed boot-entry return, live markers (`INPUT preinit`, `THREAD create/start/setprio`, `SCHED threads/retrace/worker`, `OVERLAY_FRAME enter/return`, `PUMP first_rc`). New candidate `out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`): NRO `9345B401...222046` 12,341,304 B; ELF `1BAFEB7A...1E16F4` 27,001,168 B; map `BE8AA554...1CD373` 14,746,238 B; NACP `A319F8C6...B378`; manifest `7DFAA3AA...A6C42C`; full-native artifact/link audits PASS, `nm -u` 0; **NOT DEPLOYED**. N08 remains open; no first native frame/title. Records: `../m04a/native-source-route.md` §22, `../m04a/startup-diagnostics.md` §18, `../m04a/startup-isolation.md` §13, `docs/HIL.md` §11.8; handoff `out/handoffs/session-15-supervisor-handoff.txt`.

**Next action (one).** Verify the console foreground/readiness non-restartingly (it was `screen-unverified` after one HOME escape; never restart under D-79; stop/report if safe readiness cannot be established). If safely ready, run one bounded hardware experiment of `out/native/build-m04a-inputfix2/sssvnx-native.nro` (`9345B401...222046`, build `m04a-inputfix2-20261214`, unchanged, no rebuild, no `--rom=`, `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`) and follow the new live markers to first graphics task/frame or the next exact blocker. Preserve delayed-log evidence; claim no frame/title without hardware content evidence.

**Session 16 (2026-12-14, hardware + host) - inputfix2 validated through overlay-1 frame entry; little-endian language-text defect fixed; next candidate built.** Baseline HEAD `0f85fdbaf2df0601f5ce3eef7c017f57c615359f`, clean; candidate `out/native/build-m04a-inputfix2` re-hashed byte-identical to manifest (NRO `9345B401...222046`, ELF `1BAFEB7A...1E16F4`, map `BE8AA554...1CD373`, manifest `7DFAA3AA...A6C42C`); pins/frozen artifacts unchanged. Preflight auth 401/200, FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0, lock absent/port free; read-only `--force-sphaira` screenshot classified `sphaira`; metadata-only ROM hash under lock matched local `B125BF0D...BA473`/8,388,608; baseline logs matched session 15; newest crash/fatal 2026-12-11T07:16:32Z. `ready --no-reboot --timeout 180` returned `ok=true`, `canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`, `restartAuthorized=false`, no input. One bounded run `m04a-inputfix2-20261214-1934-1` of the unchanged candidate (remote `/switch/sssvnx-game/sssvnx-native-inputfix2.nro`, args `--seconds=60 --stall-seconds=30` + run ID once, timeout 90 s, `--no-restore`, no input/ROM/save, on-card SHA matched) validated `SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F` (no config-save error), THREAD create/start id=1/6/7/9, `setprio=0x3b`, SCHED retrace/worker, `threads=started prio=0x38`, client registration `clients=1`, overlay load 1, `overlay=1 linked=native`, and **`SSSV_NATIVE_OVERLAY_FRAME enter id=1`**, plus `SSSV_NATIVE_PUMP first_rc=0`; `retrace=first clients=0` expected before registration. Then output stopped: no `OVERLAY_FRAME return`, no graphics task/frame, no 10 s progress, no RESULT/exit; timeout 90,170.68 ms (exit 1, processLeaked=false, inputCleared=true). Runner capture + four delayed reads returned HTTP 404 for both logs; verified non-restarting `close-app` succeeded (`recovery-20261214-194245-xk91`, two unavailable frames then HOME/X/A with verified HOME frame, `state=closed`, `ok=true`, input cleared, no restart) and a lock-protected post-close read recovered `native-diag.log` 3,029 B `1D40D87A...AB4C` (52 records ends `FIRST_GAME_FRAME_RETURN value=0`) and `native-boot.log` 2,628 B `E07AB92E...5CA9` (42 records ends `MAIN_ENTER`). Final snapshot uptime 18,445 s continuous (ready 17,637 -> status-before 17,643 -> post-run 17,789 -> close-app 18,205 -> final 18,445), battery 47 %, lock absent/port free/nxlink gone, no new crash/fatal, no restart/ROM/save transfer. Confirmed source defect reachable from the entered overlay-1 frame path (title_init/font_init/language-load execution not directly observed in inputfix2): pinned `load_level_text_data` reads the RNC-decompressed big-endian lang header with native s32 (`00 00 04 28` -> `0x28040000` instead of `1064` on LE AArch64) and native s16 message fields; `font_init` DMA (18,992 B) overwrites `messages[]`/`data[]` inside `LanguageData`, so failed load leaves stale offsets for `COPY_MESSAGE` (leading explanation for thread7 stall/missing main heartbeat; exact causality not hardware-proven). TDD `5b98086` (RED host `text_compat_test` unresolved symbol) -> `bab8d86` (GREEN 61/0): portable `text_compat.c` + `sssvnx_text.h` BE32/BE16 decode, bounds/EOM validation and EOM-only fallback; staged `main_78F0.c` calls it and reports sticky `text-*`; targeted markers around overlay1/title_init/font_init/lang and main pump calls/idle stages. Host final: 18 suites **1,515/0**, `rom_identity_test` 11/0, validator 21, HIL offline 71, self-check 31/31; actual-data host probe 20 messages offset14=666/offset16=712 PASS. New candidate `out/native/build-m04a-textfix` (`m04a-textfix-20261214`, source `5b98086`+`bab8d86` on base `0f85fdb`): NRO `04F3E6B3...18BFD` 12,345,400 B; ELF `EC17CFDB...E884D` 27,020,872 B; map `400EFC19...9A583` 14,749,854 B; NACP `A319F8C6...B378`; manifest `57A4BDA2...AAA50` 8,074 B; full-native artifact audit PASS errors=0 (mapped 0xF7B000, rela 74, relr_entries 805, relr_targets 30,902); link audit PASS bytes=14,585,013; `nm -u` 0; **NOT DEPLOYED** (no second hardware launch). Records: `../m04a/native-source-route.md` §23, `../m04a/startup-diagnostics.md` §19, `../m04a/startup-isolation.md` §14, `../HIL.md` §11.9; handoff `out/handoffs/session-16-supervisor-handoff.txt`. N08 remains OPEN; no first native frame/title.

**Next action (one).** Establish non-restarting readiness (console on HOME after verified close-app; `ready --no-reboot --timeout 180`, never restart under D-79; stop/report if safe readiness cannot be established). If positive (`canTransfer=true`; do not re-probe), run exactly one bounded hardware experiment of the fresh-context-reviewed (NON-BLOCKING; R47/R48/R49 recorded) `out/native/build-m04a-textfix/sssvnx-native.nro` (`04F3E6B3...18BFD`, build `m04a-textfix-20261214`, unchanged, no `--rom=`, `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`) and follow the new `TEXT`/`TRACE`/`PUMP`/`GFX` markers to the first graphics task/frame or next exact blocker; preserve raw/ delayed logs and claim no frame/title without hardware evidence.

**Session 18 (2026-12-14, hardware + host) - first-draw diagnostic run narrows the stall to `Interpreter::Run`; UAM COMDAT symbol-isolation defect found and corrected in staged trace candidate.** Starting HEAD `f721e8cc9eb1468e5695e1b5342bf72592897de8` clean; reviewed unchanged `out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`) re-hashed byte-identical to manifest (NRO `591F161A...8072`, ELF `A3E540CE...E36D3`, map `D56CB0E0...BEB5D`, NACP `A319F8C6...B378`, manifest `BD8B27D9...BCEB`); pins/frozen artifacts unchanged; preflight host 19 suites 1,520/0, rom_identity 11/0, validator 21, HIL 71, self-check 31/31; UAM global isolation preflight initially PASS (3,578 renamed, 3 public `uam::` definitions). Save-isolation decision: because `./default.sav` is cwd-relative and existing `/switch/sssvnx-game/default.sav` was not explicitly disposable, the unchanged NRO was deployed for the one run to approved isolated `/switch/sssvnx-hil/sssvnx-native-drawtrace.nro` (live ARGV0 and LUS archive path confirmed cwd `/switch/sssvnx-hil/`; diagnostic logs stayed fixed absolute `/switch/sssvnx-game/native-{diag,boot}.log`). Preflight auth 401/200, FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0, battery 67%, uptime 24,773 s, lock absent/port free; metadata-only ROM hash under lock matched `B125BF0D...BA473`/8,388,608; baseline logs matched session 17; newest crash/fatal mtime 1796973392. `ready --no-reboot --timeout 180` returned `ok=true`, `canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`, `restartAuthorized=false`, input cleared, uptime 24,807 s. Exactly one run `m04a-drawtrace-20261214-2133-1` (on-card SHA matched local `591F161A...8072`, args `--seconds=60 --stall-seconds=30` + run ID once, timeout 90 s, `--no-restore`, no input/ROM/save) started 21:33:04Z and timed out 21:34:35Z at 90,195.09 ms (`timedOut=true`, exit 1, inputCleared=true, no RESULT/APP_EXIT). Live output confirmed `SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`, `deko3d: renderer initialized`, **`deko3d: uam ready`** (22:33:12.637), swapchain 1280x720, title/language markers (`SSSV_NATIVE_TEXT language=2 messages=20`), `OVERLAY_FRAME return id=1`, first F3DEX task `GFX_TASK seq=1 bytes=208 packets=28 used_words=98 sprite_draws=0`, `PUMP call=2 enter`, stage markers through `interp_run_enter`, then ImportTexture null-tile and default-template warnings (22:33:16.221) and no further output (no `deko3d: compiled ... shader`, no `interp_run_return`, no present/progress). No new crash/fatal. Immediate/pre-close logs 404; verified non-restarting `close-app` succeeded (`recovery-20261214-213454-k4k6`, verified HOME frame 156,973 B `C8882329...B3BB`, state=closed, inputCleared=true, uptime 24,934 s); post-close locked read recovered `native-diag.log` 3,568 B `F058BFE4...CB57` (61 records, ends `FIRST_GRAPHICS_STAGE value=6 extra=0` = `interp_run_enter`) and `native-boot.log` 2,628 B `77934F90...AE43` (42 records, ends `MAIN_ENTER`); non-restarting `netloader --restore` (`recovery-20261214-213526-r3fu`) restored `state=netloader-ready`, `canTransfer=true`, uptime 24,966 s; final uptime chain 24,773 -> 24,807 -> 24,934 -> 24,954 -> 24,966 s continuous, no restart, console left verified netloader-ready/Sphaira; no ROM/save transfer; no frame/title claim; R47/R48/R49/R50 open. **Confirmed UAM isolation defect:** deep audit found pinned `switch.cmake` rename pipeline used `nm --defined-only -g`, omitting 52 local COMDAT group signatures (`_ZN...D5Ev`): 39 collide with loaded `libEGL.a` members, 123 UAM destructor symbols dropped, 34 UAM vtables have zero virtual-destructor slots (concrete zero-call in `nv50_ir::Function::~Function` deleting `DominatorTree` on `nv50_ir_generate_code` cleanup path). Corrected in project-owned staged libultraship patch (`cmake/dependencies/switch.cmake`: `nm --defined-only` + uppercase/`n` filter; 3,578 -> 3,630 renamed; all 696 group signatures prefixed `uamp_`; public `uam::init/compile/shutdown` preserved). Also added bounded compile-time-gated shader/prism/cache/UAM/DKSH/first-draw/GPU stderr trace markers to `gfx_deko3d.cpp` under `SSSVNX_NATIVE_SHADER_TRACE=1` (diagnostic only). TDD RED `9f92533` -> GREEN `fb046d0` (trace, 5 tests) and RED `86aec9a` -> GREEN `2477401` (COMDAT rename, 6 tests; plus stage-path guard/exact-hash tests -> 8 tests). New candidate `out/native/build-m04a-shadertrace` (`m04a-shadertrace-20261214`) built/audited: NRO `7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D` 12,357,688 B; ELF `254A9A45F37B007A9D9DC1A16459D615B2E05BED3E260A2FF30F319BB192A152` 27,575,248 B; map `A239B44B21DA765C24380F7A71A4B42671D243A995CF45685589C057BBC65210` 14,770,913 B; NACP `A319F8C6...B378`; manifest `1B8D9223903F5A056E340D02B2D0A28B082C32AFCF3F3F3076C9635124576A18` 5,931 B; build log SHA `8357934504EF9C93980BC2C5AABE76CE45023CFCA1172728B091CD79E245A7D5` 190,593,126 B; full-native artifact audit PASS errors=0 (`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805 relr_targets=30978`); link audit PASS bytes=14605873; `nm -u` 0; 42 `SSSV_NATIVE_SHADER_TRACE` format strings in NRO; UAM rename list 3,630 lines (52 `D5Ev`), 696/696 `.group` signatures prefixed `uamp_`, 3 public `uam::` symbols, new ELF 2 remaining zero vtable slots are pre-existing inline empty abstract base slots (`Value`/`CodeEmitter` in original `uam_all.o`), DominatorTree D1/D2/D0 and vtable slots restored, **NOT DEPLOYED**; no second hardware launch. Next action: non-restarting readiness then one bounded run of shadertrace candidate from isolated `/switch/sssvnx-hil/`; use last `SSSV_NATIVE_SHADER_TRACE` line to identify exact inner blocker. Records `../m04a/startup-diagnostics.md` section 21, `../m04a/native-source-route.md` section 25, `../m04a/startup-isolation.md` section 16, `../docs/HIL.md` section 11.11.

---

**Session 20 (2026-12-15, hardware + host) - Sprite2D BASE callers fixed; 238 title-sprite frames expanded/presented; clean overlay-2 failure.** Starting HEAD `89ee11f8` clean; pins clean. Confirmed production `main_10DC0.c:127,185` passed `OS_K0_TO_PHYSICAL(&sprites[...])` (u32 token) into production header's `sssvnx_sprite_stage(s)` -> `gu_compat.c` memcpy dereference; preprocessed expansion, shadertrace/prod object/ELF and focused `-Werror=int-conversion` probe rc=1/4 errors documented. Staged `main_10DC0.c` removes only the two outer wrappers with brace-depth per-function exact-match guards; manifest/CMake mandatory staged list updated; global conversions unchanged; unlinked same-pattern `overlay2_7A0DA0.c:2385`/`ui_main_menu.c:1340` audited and left unchanged. TDD RED `5c0c7ef` -> GREEN `45c22ae` + hardening `0119d6d`; `sprite2d_path_test` 220/0 with actual staged callers/production header/real registry+snapshot; all host 19 suites 1,540/0, rom_identity 11/0, Python 36, HIL 71, self-check 31/31. Fresh prod `build-m04a-sprite-prod` (`m04a-sprite-prod-20261215`, NRO `3EEC125E...603C4`, ELF `660992...C593`, map `69C392...EA9`, manifest `743886...D28`, isolation-only UAM PASS, link 14,577,444, artifact PASS relr 804/30,893, `nm -u` 0) and diag `build-m04a-sprite-diag` (`m04a-sprite-diag-20261215`, separate fresh game stage `sssv-diag`, NRO `B4507FF4...C4DE`, ELF `8DDC10...7766`, map `72A8A5...B4C`, manifest `91C999...70C0`, trace present UAM PASS, link 14,606,046, artifact PASS relr 805/30,978, `nm -u` 0); both main_10DC0 compiled once from respective stage; frozen shadertrace unchanged. One bounded production run `nxlink-20261215-113348-ci5k` from isolated `/switch/sssvnx-hil/` completed 9,827.52 ms, nxlink exit 0, inputCleared=true, 262 accepted/translated/executed/presented frames, 238 `GFX_SPRITE_LIST`/`GFX_SPRITE_PRESENTED` title-sprite frames (seq 11..248/job seq 10..247, 38 rects each, sprite_rects=9044, rects_max=38, arena_peak=784), 0 translate failures, then clean FAIL `overlay2-not-linked` (N04), no timeout/crash/fatal; visible content NOT OBSERVED (no in-run capture); fresh diag `BC341F...5601`, stale boot `688A9D...4828` (prod early-boot OFF); final Sphaira-visible `F95BDB...CB76`, uptime 75,262->75,382 s continuous, lock absent/port free/nxlink gone, no restart; R48 isolation kept. N08/R47/R48/R49/R50 remain open (sprite translation/presentation verified; visible/pixel proof and overlay-2/UI linkage next).

**Next action (one).** After non-restarting readiness (`ready --no-reboot --timeout 180`), obtain independent visible-content evidence for the presented title sprite in exactly one bounded hardware experiment of unchanged `out/native/build-m04a-sprite-prod/sssvnx-native.nro` (`3EEC125E...603C4`) from isolated `/switch/sssvnx-hil/`, with a named-owner panel observation of the title-sprite window (no input plan/ROM/save/cache change); prediction: visibly non-uniform 320x240 title sprite during the 238 sprite frames (seq 11..248); falsified by valid observation/capture showing uniform black or absent title sprite despite presented frames; visible content remains NOT OBSERVED until proven; never restart under D-79. Next engineering blocker: N04 overlay-2 linkage.

---

**Session 22 (2026-12-15, host-only; no console access/deployment) - Overlay-2 link closure: Dan clips, standalone animal table, binary mipmap asset.** Starting HEAD `eadaa384dab2449e51cea2846e940acdcba21d23` clean (equals requested baseline); pins clean (`mkst/sssv 1ed404c...`, `libultraship-nx 90af8e5...`, Shipwright `ac8b23a...`, pcport `7a4a7d0...`); frozen artifacts re-hashed unchanged. Fresh ON baseline reproduced exactly session 21 post-fix **211 unique/589 refs** (log `58AE1155...929C`, effective `SSSVNX_NATIVE_OVERLAY2_LINKED=1`, direct `bl func_80294E50_6A6500`); session-21 evidence hashes verified and 211/589 split from archive object U (2,951/6,492; 2,740 resolved before link). Dan join validated all 33 clip identities/offsets and ROM/VRAM equality (clips 13/21 distinct `D_803FE52C_7D6DDC`/`_7D9ECC`); first two rigs are C providers 7D1AD0.c/7D2F50.c, other 31 raw; 66 RAM +31 rig missing. TDD RED `f9f9138` (`test_overlay2_data.py`, 34 tests; failures=39, skipped=3) -> GREEN; new `gen_dan_data.py` emits 31 typed native `RigAnimation` + owned keyframe arrays (validation bounds/alignment/null/sharing, C controls, leading==count sum all 33) and one asm unit with two BSS banks (0x1480/0x840) +66 section-relative RAM aliases; `dan.h` staged scalar declarations + address-of ClipData refs; devkitA64 ABI probe`offsetof=8 sizeof(BoneTrack)=16 10 tracks=0xA8` plus ABI asserts; target object check 742/0 incl. 165 table relocs; host harness (real staged `dan.c`, test-only doubles) 4,697/0 covering `func_80397734_7A8DE4(10,0)`, slots 0/23/10, both banks, clips 13/21, repeated/long-short loads, signed extremes, null tracks, canaries (host-only, not hardware). `gen_standalone_data.py` extended for `D_803B58E0_7C6F90` (0x440 extent, `struct107[68]` stride 0xE = 0x3B8 + explicit 0x88 remainder; YAML/ld boundaries; rows match behaviours.c; target object verified). ON-only binary asset `D_010084A0_41D70_bin` [0x41D70,0x43DA0) 0x2030 VMA 0x010084A0 via whitelisted aligned blob/manifest/registration; object bytes equal verified ROM slice (`A09D068D...B550`); `overlay2_6AE5A0.c:1175` frame*0xAB8, 3 frames 0x2028 +8-byte zero tail. CMake generation after current `gen_rom_segments` success, deps wired, clean ON restage deterministic. Incremental ON relinks exact predictions: **211/589 -> 114/459 -> 113/457 -> 112/453**, removed sets exactly 97/1/1, added 0, refcounts unchanged; map object diff 3 new objects, 0 discarded; ON still fails with 112 = 15 owning asm groups (gorilla 20, kangaroo 16, polar_bear 15, ...), no ON ELF/NRO. Tests: Python 79 OK, 19 existing native suites 1,559/0 + Dan harness 4,697/0, offline HIL 80, self-check 31/31. Fresh isolated OFF regression `build-m04a-ov2-off-reg-s22` exit 0: NRO `9E667A0A...BC54`, ELF `6FF98AB2...D995`, map `3A6579CE...3FDD`, link audit PASS bytes 14,578,148, UAM isolation PASS 13/0, artifact audit full-native PASS errors=0 `mapped=0xf79000 rela=74 relr=804/30,893`, `nm -u` 0; no ON-only data/bin in OFF stage. N08/human acceptance/R47-R50 remain open; next action: whole `asm/data/sssv/animals/gorilla.data.s` group (20 symbols), predict 112->92 unique and 453->307 refs, falsified by differing removed set/new names/ownership.

---

**Session 23 (2026-12-15, host-only; no console access/deployment/restart) - Overlay-2 ON link closure and first ON ELF/NRO.** Starting HEAD `7dd69f59a51e7c0cb7671bec360d0f42ef4f29cf` clean (equals requested baseline); pins clean (`mkst/sssv 1ed404c...`, `libultraship-nx 90af8e5...`, Shipwright `ac8b23a...`, pcport `7a4a7d0...`); frozen artifacts re-hashed unchanged. Fresh isolated ON baseline reproduced exactly **112 unique/453 refs** (log `0B07D871...C9B8D`; effective define=1, `bl func_80294E50_6A6500` at `sssv_native_overlay_frame+0x40`). Added strict multi-label `parse_asm_region` in `gen_standalone_data.py` and new ON-only `gen_overlay2_data.py` validating pinned YAML/ld/asm, verified ROM and current-build `rom_assets.json`; emits 21 deterministic C units / manifest for all residual data: gorilla 20, pose 56, independent 32 (incl verified D_803A5590 table), particles 4; the independent group also carries the separate contiguous `D_803A5330_7B69E0` counter next to the 18-word `D_803A52E8_7B6998` table (no overlapping objects; staged `overlay2_707310.c` helper preserves the original N64 BE over-read of elements 18/19); staged ON-only declaration fixes (`overlay2_7312E0.c`, `rabbit.c`, `scorpion.c`) and `overlay2_6DCA10.c` interior `D_803A231C_7B39CC` -> `D_803A20C0_7B3770[25].unk4` (no generated symbol). D52E8[18], separate contiguous D5330 and padding (staged helper preserves the original N64 BE over-read of elements 18/19), and D20C0/D2C00 overlapping views are explicitly preserved by typed emission; review hardening adds complete struct asserts, alignment guards, group normalization/per-group CMake checks and aborting host doubles; default ON build and `--overlay2-groups` incremental relink gate wired in CMake/build script; all inputs in configure deps. Exact incremental ON relinks: **112/453 -> 92/307** (removed 20 Gorilla, added 0) -> **36/115** (removed 56 pose, added 0) -> **5/16** (removed 31 independent, added 0) -> **0 unresolved** (removed 5 particle/alias names, added 0; logs recorded before final review-hardening rebuild, sets unchanged). Target objects verified 296 checks/0 failures across 21 files, 112 symbols, 0 aliases, 73 pads; final ELF contiguous symbol relation `0xcbfb80 = 0xcbfb38 + 0x48`; `-Werror=incompatible-pointer-types` probe shows pinned rabbit/scorpion errors fixed (staged rabbit only retains unrelated pre-existing lines 118/280). First ON build `out/native/build-m04a-ov2-s23a` (`m04a-ov2-20261215-s23`) exit 0: NRO `DA835166...D73A` 13,516,856 B, ELF `27FF177B...1035` 33,787,984 B, map `4E171032...1831` 16,458,540 B, NACP `2E7FD5E0...C950`; `audit_link` PASS bytes 16,268,811; UAM isolation PASS 13/0; `audit_artifact --profile full-native` PASS errors=0 `nro_bytes=13516856 mapped=0x1162000 rela=638 relr_entries=984 relr_targets=32735`; `nm -u` 0. Tests: Python **95 OK** (new generator tests 10 + staging tests 6), existing 19 host suites **1,559/0**, new overlay-2 consumer host harness `overlay2_consumer_host_test` **473/0** (all 13 pose triples, steps 0/1/16/17/30/31/32; real staged `overlay2_6DCA10.c` and `pose_interpolation.c`; test-only doubles), Dan harness **4,697/0**, offline HIL **80 OK**, self-check **31/31**. Fresh isolated OFF regression `build-m04a-ov2-off-reg-s23` (`m04a-off-reg-20261215-s23`) exit 0: NRO `3D5B46B6...ADB1A1` 12,341,304 B, ELF `020D7365...0500` 26,961,256 B, map `25491185...17E4` 14,742,881 B; link PASS 14,578,148; UAM PASS 13/0; artifact full-native PASS errors=0 `nro_bytes=12341304 mapped=0xf79000 rela=74 relr=804/30,893`; `nm -u` 0; OFF stage has no ON data/transforms/bin asset and no overlay2 define. Evidence `out/native/evidence/session23/final-evidence.txt`; no deployment/hardware claim; N08/human acceptance/R47-R50 remain open. Next action: one bounded hardware validation of the new ON artifact after non-restarting readiness/isolated save path, no restart.

---

**Session 24 (2026-12-15, host-only; hardware run withheld; no deployment/restart) - first Overlay-2 load has a proven img_water DMA overflow; separate fix and diagnostics-only builds; hardware withheld.** Starting HEAD `3ecdd0f8f0ddc4e5d118021d1faaf62767a49803` clean; pins verified clean (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport `7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`); frozen s23a artifacts re-hashed unchanged (NRO `DA835166C03C9ED9696C222BC6668F2320A9580021A43C8D5A84CD01F606D73A` 13,516,856 B; ELF `27FF177B11A6FC1A22325C504D52FB0F152000D09A4B716D0BB5E8ED07AC1035` 33,787,984 B; map `4E171032F1948C1FE29D0474E2DF50D4718E7E042F4B493D46278962B72F1831` 16,458,540 B) and proven unsafe: real staged `sssv/init.c` `load_water_texture()` DMAs `0x2200` (8704) `img_water` bytes into `gWaterTextureBuffer[2000]` (`0x7d0`), overflowing `0x1a30` (6704) bytes into native-adjacent `D_800BA760[0..0x1a30)` (ELF `gWaterTextureBuffer` `0xfbc570` size `0x7d0`, `D_800BA760` `0xfbcd40` size `0x224c0`; `D_800DD3F0`/`D_800DE390` precede the buffer in native layout; N64 layout `0x7d0+0xfa0+0xa90=0x2200`); causal link to prior hardware hang not proven. TDD RED `29710cd` canary checks=7 failures=1 delta=2000 dma_bytes=8704, MSVC ASan `global-buffer-overflow WRITE of size 8704 0 bytes after global variable 'gWaterTextureBuffer' defined in images.c size 2000` -> GREEN `7c896d1` stages `buffers/images.c`/`include/variables.us.h` `gWaterTextureBuffer[0x2200]` and `sizeof(gWaterTextureBuffer)` assert + CMake mandatory/guards; GREEN canary 7/0 delta=8704, ASan 6/0; UBSan NOT PERFORMED (MSVC ignores `/fsanitize=undefined`; no host clang/gcc). Diagnostic-only `18cb847` guarded one-shot `callee_enter`/`init_return`/`callee_return` + sequence-correlated `OVERLAY2_GFX_SUBMIT/DEQUEUED/DRAW/PRESENT` (production OFF verified). Corrected marker semantics: ID 0 is Overlay 2/entry 2, expect `SSSV_NATIVE_OVERLAY load=0 state=linked entry=2` / optional `SSSV_NATIVE overlay=0 linked=native`; impossible session-23 expectations `overlay=2 linked=native`/`OVERLAY_FRAME enter id=2` removed; first menu id=1 consumes process-wide enter/return one-shots (host sequence `1,1,0,0` calls `menu=2 game=2`, production emits only id=1 markers; diagnostic adds `callee_return` once). Additional later-path `.dat` BE-vs-LE hazard confirmed but not fixed and not claimed before the water overflow: `textureBank` BE 6/LE low byte 0 -> `level--` 255 -> LUT[510] OOB read `0xc87030` -> invalid DMA `dev=0x01380138` `bytes=0xF8C8F8C8`/memset; DataSection counts `.cmd` 4252/39952, `.cob/.can` 7/1792, `.rng/.paf` 1/256, `.cam` 3/768, type15 1/256. Separate builds (not deployed): production-fix `out/native/build-m04a-ov2-waterfix-s24` (`m04a-ov2-waterfix-20261215-s24`, diagnostic OFF, NRO `371B144A4D3EE21B3072CF4277E2356B21B33227337ACEBC0C3EB84220074353` 13,516,856 B, ELF `7CD00B2E981CA6E818C61DE8EAEB4340ABCD40A7388DA682B43FBDCD92A7D1CF` 33,792,912 B, map `A8F8EC2C22C728505F87FE35F7A82609C15370E4F349D1DEBA9AA5FE01AB2F84` 16,458,916 B, `gWaterTextureBuffer` size `0x2200` @`0xfbc570`, `D_800BA760` @`0xfbe770`, zero diagnostic markers; audit_link PASS bytes=16,269,187; UAM isolation PASS 13/0 trace absent; artifact PASS errors=0 `mapped=0x1164000 rela=638 relr_entries=984 relr_targets=32735`; `nm -u` 0) and diagnostic `out/native/build-m04a-ov2-diags24` (`m04a-ov2-diag-20261215-s24`, diagnostic ON, NRO `3DED3FF833DF0BC8492C8C7EAF21C5FD94B0E8DFDCEAC383C6BB49CF19706B30` 13,525,048 B, ELF `4A641D844A41452F91D72F974C9065558D9211D4E8528E55C83262A72D026998` 34,346,272 B, map `6001BA715A80B3E8874D4EE4E7F7567D92834693596FA0F48169C2CD110FEC27` 16,469,232 B, 7 Overlay-2/GFX marker strings; audit_link PASS bytes=16,279,459; UAM PASS 13/0 trace present; artifact PASS errors=0 `mapped=0x1166000 rela=638 relr_entries=984 relr_targets=32735`; `nm -u` 0; first fresh attempt hit a transient devkitA64 `cc1plus` ICE on `ControlDeck.cpp`, no-source-change incremental rebuild succeeded, both logs preserved). Tests: Python 97 OK; `first_load_host_test` canary 7/0 + ASan 6/0 PASS; `test_dispatch_logging_gap.py` PASS; existing 19 native suites 1,559/0; `rom_identity_test` 11/0; overlay2 consumer 473/0; Dan host 4,697/0; HIL offline 80 OK; self-check 31/31. Hardware run NOT PERFORMED/WITHHELD (no `ready`/nxlink/run-id/console/restart); docs corrected; N08/R47-R50 open; no push/release/dependency/renderer/UAM/overlay architecture/asset change.

---

**Session 25 (2026-12-15, host-only; no console access/deployment/restart) - serialized level-data boundary and DMA rejection defects fixed and host-verified; fresh prod/diag candidates built, not deployed.** Starting HEAD `6ebf2719bdafe117dd9b7146af04e8408f4db820` clean; pins verified clean (`mkst/sssv` `1ed404c3...`, `libultraship-nx` `90af8e5d...`, Shipwright `ac8b23a3...`, pcport `7a4a7d07...`); verified ROM SHA-256 `B125BF0D...BA473`; frozen session-24/s23a/sprite/shadertrace artifacts re-hashed unchanged. RED `bcf1487` reproduced rejected DMA memset 4096 over a 16-byte destination (canary guard byte 0 + ASan global-buffer-overflow WRITE at `dma_contract.c:24`), GREEN `e61a03b` removes destination writes on rejection while preserving one completion/failure increment/return -1. RED `8d7f006` reproduced INTRO `.dat` native-endian reads (`segment=0`, `textureBank=0`, `sourceFovY=19200`, `nearClip=1280`, `farClip=22555`, `animalId=15616`, `primDepth=11008`), LUT index 510 OOB (ASan read at `overlay2_72C680.c:354`), and `gfxspecific[16000]` below INTRO object span `0x70B0` (also max `levelObjects` span `0x9990`). GREEN `b090e6f` (+ hardening `889e01a`) (+ hardening `889e01a`): `switch/native/compat/sssvnx_level.h` and `switch/native/src/level_compat.c` implement bounded chunk framing, `.dat` 24 defined BE16 fields over 160 bytes with opaque/runtime preservation, command union endianness, counted section validators, `.paf` capacity/pad, `.geo` 24-cell/4-byte tail, `.cam`, type14/15, texture bank/level LUT planning (including 21-slot jungle biome mipmap within enclosing `D_800BA760`), and unsigned pointer-span checks. Staged `overlay2_72C680.c` uses the bounded boundary and fail-closed reasons with no legacy `UnpackRNC`/`copy_or_extract` calls; staged `core/rnc.c` appends a local-state bounded Method-1 `sssv_native_unpack_rnc_bounded`; staged `buffers/gfxspecific.c` is `[0x9C40]`; `functions.h`/`functions.us.h`, `animinit.c`, `game_glue.cpp`, `abi_game_contract.c`, CMake mandatory staged list and `level_compat.c` wiring updated. `.cmd` exact `(byte_count-2)` copy/16660-byte table bound fixed; collection `.paf` 64/1100, `.cam` 128, `.rng` 64, type15 64 capacities bounded. Host verification: `build_level_compat_test.py` canary/ASan 1254/0; `build_level_loader_host_test.py` canary 163/0, ASan 161/0 (INTRO segment=0 textureBank=6 sourceFovY=75 fovY=75.0 nearClip=5 farClip=7000 animalId=61 primDepth=43; 8/8 DMA; 425 commands; 122 faces; texture hash `0x41F3D46A6CA3B62F`; grid hash `0x3420907746402BC4`; malformed raw cases fail closed with exact reasons and no invalid DMA); `build_level_rnc_all_test.py` 508 unique verified-ROM RNC blobs (36 outer, 504 inner, 98 texture streams + model collision; 2,644,315 B) canary and ASan 2045/0; `test_level_all.py` 3 tests and `test_level_staging.py` 5 tests OK; Python discovery 105 tests OK; existing 19 native suites 1,559/0; rom_identity 11/0; first_load canary 7/0 + ASan 6/0; dma_reject canary 4/0 + ASan 19/0; dispatch gap PASS; overlay2 consumer 473/0; Dan host 4,697/0; HIL offline 80; self-check 31/31; UBSan NOT PERFORMED (MSVC ignores `/fsanitize=undefined`; no host clang/gcc). Fresh builds NOT DEPLOYED: production `out/native/build-m04a-ov2-levelfix-s25` (`m04a-ov2-levelfix-20261215-s25`, fresh stage `out/native/staged/sssv-ov2-levelfix-s25`, Diagnostic OFF/Overlay2Linked ON): NRO `BB1D4B2310FE9ABB6A86CC7F7A6575DED4D0B8037CDBB73306B8654AC522BD28` 13,533,240 B; ELF `71F99D0BAE6CBA29AC092D5B3DA523B854E0C74E48B607F5DF7D1019F9BB1CD4` 33,876,368 B; map `DF0EDD6576EA139E3511A3310B09C020CFA6A2347EB2A4BEA5CDA1F1E468DBA1` 16,472,297 B; NACP `2E7FD5E0...C950`; ELF gfxspecific `0x9c40`, D_800BA760 `0x224c0`, D_80100000 `0x40000`, D_803E4D40 `0x4114`, D_803F2D50 `0x148`, gWaterTextureBuffer `0x2200`, new decode symbols present, `nm -u` 0, zero diagnostic Overlay2/GFX markers; audit_link PASS bytes=16,282,381; UAM isolation 13/0 trace absent; audit_artifact full-native PASS errors=0 `nro_bytes=13533240 mapped=0x116e000 rela=638 relr_entries=984 relr_targets=32735`. Diagnostic `out/native/build-m04a-ov2-leveldiag-s25` (`m04a-ov2-leveldiag-20261215-s25`, Diagnostic ON): NRO `88DF06A70FB8E8E3CB8F23C838C5A680A3B81B9CC114D55563EA034DF6E23445` 13,541,432 B; ELF `369552C1A80602E67EA95CA80BEAC1FC063349DC3C9DC780F6D3C700513EAA6A` 34,432,808 B; map `E4CF6C4183EA2A030E5264D923466A4C9D95360F46AEE35BC4F8AF625580FDA6` 16,482,944 B; NACP `A35F1E24...0242`; diagnostic markers present; audit_link PASS bytes=16,292,982; UAM isolation 13/0 trace present; audit_artifact full-native PASS errors=0 `nro_bytes=13541432 mapped=0x1170000 rela=638 relr_entries=984 relr_targets=32735`. No console/hardware interaction, deployment, nxlink, restart, push or release; N08/R47-R53 remain open; evidence in `out/native/evidence/session25/final-evidence.txt`.

---

**Session 28 (2026-12-15, hardware baseline validation + diagnostics-only candidate; no restart, no deployment) - unchanged Session-27 production candidate reproduces the Session-25 boundary; bounded overlay-2 reload and graphics-pipeline diagnostic candidate built/audited, not deployed.** Starting HEAD `6486493e9d8ef6478d45ecf940d9005f031a0442` clean; pins verified clean (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport `7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream `a4dbfe40e205bd804c76db62227e94f6d5858a9b`); frozen S25/S26/S27 NRO/ELF/map/NACP re-hashed unchanged. Hardware readiness `ready --no-reboot --timeout 180` (`recovery-20261215-202205-oxxh`) at 20:22:05Z returned `ok=true canTransfer=true state=netloader-ready` (UDP reply `626f6f746e78`, uptime 106,963 s, battery 77%, auth 401/200 enforced, restartAuthorized=false). One unchanged run of `out/native/build-m04a-ov2-gfxfix-s27/sssvnx-native.nro` (`8876113763D6AA0CAB7439F1717E0AE52A2C70A38374F1A7358DCDC793990292`, on-card SHA matched) as `nxlink-20261215-202219-3iut` (remote `/switch/sssvnx-hil/sssvnx-native-s27.nro`, args `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, no input/ROM/save) timed out at 90,911.38 ms: verdict FAIL timeout, nxlink exit 1, timedOut=true, processLeaked=false, run_marker_seen=true, inputCleared=false (`/input/clear` HTTP 500 rc `0x1c24ca`); stdout 44,701 B (594 lines, SHA `214A29C0...9C38`) reproduced the Session-25 timeline exactly (overlay-1 238 sprite frames, overlay load=0, TEXT messages=215, LEVEL enter/return level=36, six-DMA sequence, `Path thingies: 22 (1100).`, token_low_pointer `host=0xeeff9d0 token=0x20180000`, second Bank/six-DMA sequence, last line token_low_pointer `host=0xeec30a0 token=0x20220000`), with no PROGRESS/PRECHECK/RESULT/APP_EXIT/fatal/level frame. Immediate and delayed logs: `native-diag.log` HTTP 404, `native-boot.log` stale session-19 `688A9D78...4828`; crash/fatal listings succeeded and contained only old entries (newest mtime 1796973392). Non-restarting `close-app` (`recovery-20261215-202400-xoq2`) failed closed `screen-unverified` (black frames, one HOME) and input clear failed; status uptime continuous 106,963 -> 107,098 s, no restart. Source research mapped the second reload to pinned `overlay2_6A6500.c:297` (`load_level_texture_data`), `load_water_texture()` at :298 has no log, production `SSSV_NATIVE_GFX_TASK` cap 8 and title one-shots are consumed, and absence of PROGRESS/RESULT proves the main thread is blocked inside a single `sssv_native_game_run_frame()`/pump call (watchdog checks run only after return); no production defect newly confirmed. TDD diagnostics: RED `f8957a5` + test fix `817eb24` -> GREEN `b5c7ef6` (guarded reload-branch entry/return/frame-exit markers, re-armable sequence-correlated overlay-2 task markers through idle wait/translation/submit/dequeue/render enter/draw/stages/draw-return/present/worker-return/scheduler-done), then hardening RED `9fc6498`/`2467b17`/`0aeacc3` -> GREEN `253a71e` (bounded 8-task budget with diagnostic-only `SssvNativeGfxJob.diag_overlay2_tracked`, weak/null-checked diagnostic scheduler-done hook for LINK_GAME=OFF platform builds, posted-status clearing to prevent stale SCHED_DONE, bounded terminal frame_exit marker, per-marker guard/gating tests). Final targeted tests 24/24, dispatch production/diagnostic PASS, full Python discovery 124 OK, 19 host suites 1,664/0, matrix 295/0 canary+ASan, Pos 71/0, level compat 1254/0 both, loader 163/0+161/0, RNC all 2045/0 both, first_load 7/0+6/0, dma_reject 4/0+19/0, rom_identity 11/0, Dan 4697/0, overlay2 consumer 473/0, HIL offline 80 OK, self-check 31/31; target prod+diag `-fsyntax-only` rc=0. Fresh diagnostic candidate `out/native/build-m04a-ov2-diags28` (`m04a-ov2-diag-20261215-s28`, fresh stages `sssv-ov2-diags28`/`lus-staged-diags28`/`imgui-staged-diags28`, `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`, `DIAGNOSTIC=ON`, `EARLY_BOOT_DIAGNOSTIC=OFF`) built/audited PASS (NRO `7C12FF8B5847F6D1C22DB0464290E13F101EF5EDAB4CF16537A54D5835CA8C4C` 13,545,528 B; ELF `A492F426C3461F1623AC72A12908083F8AAE41CAFEDED23BA98B231226C0A25A` 34,444,592 B; map `A1640824EA9C5FA0435DE16E6A5313CFFC8208EF8387389A49A6636474E7D193` 16,482,859 B; NACP `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242`; link PASS bytes=16,292,894; UAM isolation 13/0 trace present; full-native artifact PASS errors=0 `mapped=0x1171000 rela=638 relr=984/32736`; `nm -u` 0; diagnostic markers present in diag ELF and absent from production S27 ELF), **NOT DEPLOYED**. Independent cpp-reviewer/code-reviewer findings (High diagnostic LINK_GAME=OFF link dependency, Medium unbounded terminal marker, stale SCHED_DONE, test gaps, docs) resolved; separate non-candidate offcheck build `out/native/build-m04a-diag-offcheck-s28` (`m04a-diag-offcheck-20261215-s28`, LINK_GAME=OFF, diagnostic ON) linked ELF `A32DE47B...DDB4`/map `695A4EEA...71DB` with platform link audit PASS and UAM `--expect-trace any` 12/0 (existing post-build `--expect-trace on` requires game-only gfx_stage, so no offcheck NRO; not deployed). N08/R47-R53 remain open; no push/release/milestone closure.


**Session 29 (2026-12-15, hardware-first debugging; two bounded runs, no restart) - HIL autonomous recovery fixed; overlay-2 stall localized to N64 KSEG pointer mask in `hilites.c`, fixed in staging and fresh candidate built/audited (NOT DEPLOYED).** Starting HEAD `12fd6d654d595661acbd7cdb5446aad7eb9c4a3f` clean; pins verified clean (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`); frozen S28 candidate re-hashed unchanged (`7C12FF8B5847F6D1C22DB0464290E13F101EF5EDAB4CF16537A54D5835CA8C4C`, 13,545,528 B). HIL recovery defect fixed (`5e2afc4` HDLS detach on cleanup, `c4aef50` neutral zero-duration left-stick warm + 1.0 s settle before first recovery tap, `input_warm` reset, transient cleanup retries; TDD `test_recovery.py`; HIL offline **91 tests OK**); verified autonomously with fresh CLI processes (running MCP adapter stale): `close-app` `recovery-20261215-220202-99jm` ok=true state=closed screen=home inputCleared=true 3.66 s; `ready` `recovery-20261215-220254-n41l` ok=true canTransfer=true state=netloader-ready screen=home uptime 113,012 s; post-run `close-app` `recovery-20261215-221026-0gxt` ok=true state=closed screen=home inputCleared=true 4.71 s (black -> warm neutral HOME -> active -> X -> dialog -> A -> home); no restart. Both authorized hardware runs used: run 1 `nxlink-20261215-213936-a9fu` of unchanged S28 diags28 NRO (on-card SHA matched) timed out 90,183.23 ms (stdout 61,032 B/805 lines SHA `54AA5AB3...9176`, last line 805 `shader_program_valid id0=0000000080000801 id1=ffffffffffff0020`; masked warnings `0x11529e0`/`0x11160b0` delta `0x3c930`; no RESULT/APP_EXIT/PROGRESS/FATAL; diag HTTP 404, boot stale `688A9D...4828`; pre-fix close-app failed closed screen-unverified). Fresh step-trace candidate `out/native/build-m04a-ov2-step29` (`m04a-ov2-step29-20261215`, NRO `33B6162E...BBEF` 13,566,008 B, ELF `8897FFCB...76AE`, map `DB1D47F6...86D`, link 16295384, UAM 13/0 trace on, artifact PASS mapped=0x1176000 relr 984/32737, nm -u 0) ran unchanged `nxlink-20261215-220303-sdz9` (timeout 90,184.19 ms; stdout 96,794 B/1,349 lines SHA `7A006F6D...180E`; 524 interp + 20 DK markers; 153 step/153 call/152 done; reload/frames/stages through `interp_run_enter`; two shader valid; VBO draw ok=1; I8 32x32 upload ok=1; 8 triangles; final line 1349 `SSSV_NATIVE_INTERP_TRACE step n=76488 ptr=0x7f5ba6f00 op=0x03 depth=2 w0=03840010 w1=15faba00` no `run_step_done`; diag HTTP 404, boot stale, no new fatal/crash; post-run status uptime 113,117 s continuous battery 100%; close-app ok). Root cause confirmed: pinned `src.us/sssv/hilites.c:24-25` passes `(s32)&gDisplayListContext->lookAts[usedHilites] & 0x1FFFFFFF` to `gSPLookAtX/Y`; active frame context `&lookAts[0]` = `0x7f5faba00` low32 `0xf5faba00` masked to unmapped low `0x15faba00` (equals warning 715 `token_low_pointer host=0x15faba00 token=0x20180000`; other context `0x15f6f0d0`, delta `0x3c930` = native `sizeof(FrameContext)`) and `GfxSpMovememF3d` reads 12 bytes there synchronously at `G_MOVEMEM` LOOKATX index 0x84 (no `run_step_done`; hung foreground, no new fatal/crash report). Same mask class at `teleporters.c:452` and `animals/tortoise.c:379`. Fixed by TDD RED `347ff2a` (4 failing tests) -> GREEN `7a6d5ab`: `stage_game_sources.py` exact-one-match transforms stage `sssv/hilites.c` (live `.l[0]`/`.l[1]` host pointers), `sssv/teleporters.c` (direct vertex pointer) and `sssv/animals/tortoise.c` (direct CI image pointer), fail-closed drift and no-mask guards; CMake mandatory staged list and manifest updated; `test_kseg_pointer_staging.py` 4 tests; native Python discovery **129 tests OK**, HIL **91 OK**; first candidate build exposed the quoted sibling `tortoise.h` include and follow-up TDD `7be8de3` -> `70d01c9` stages the unchanged header next to `tortoise.c` (staging CLI assertion), after which the resumed build completed. Fresh fix candidate `out/native/build-m04a-ov2-ksegfix` (`m04a-ov2-ksegfix-20261215`, fresh stage `sssv-ov2-ksegfix`, LUS `lus-staged-diags29`, ImGui `imgui-staged-step29`; `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`, `DIAGNOSTIC=ON`, `EARLY_BOOT_DIAGNOSTIC=OFF`): NRO `897393E5DC5BC1DEC1E7BB3A1C1C3A66B01DDBED2D5F26552A80274454ECD2C7` `13566008` B; ELF `A3630A4B560A1B10A372ED76761E83E2843571E1F2235F4418C914C21DFE6257` `34466632` B; map `C5B0DD3B6E164BD2BF3103282FF5EFF27F29DA196B89064657F6BC18A30493FE` `16485528` B; NACP `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242` 16,384 B; `audit_link` PASS bytes=16295525; UAM isolation PASS 13/0 trace present; `audit_artifact --profile full-native --expect-build-id m04a-ov2-ksegfix-20261215` PASS errors=0 `mapped=0x1176000 rela=638 relr_entries=984 relr_targets=32737`; `aarch64-none-elf-nm -u` 0; staged files contain no `0x1FFFFFFF`; `add_hilite` disassembly calls `sssvnx_gfx_token_from_ptr` without `and #0x1fffffff`; **NOT DEPLOYED**. N08/R47-R54 remain open; no push/release/milestone closure; evidence `out/native/evidence/session29/final-evidence.txt`.

---

**Session 30 (2026-12-16, hardware validation + pointer audit + semantic regression; one bounded run, no restart) - KSEG LookAt fix hardware-validated; sustained overlay-2 level rendering confirmed; post-30 s main-thread stall open; console cleanup failed closed screen=unknown.** Starting HEAD `c7bb20a63ad792a17df5ce9da97cb5bf69bc402c` clean; pins verified clean (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`, pcport `7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9`, upstream `a4dbfe40e205bd804c76db62227e94f6d5858a9b`; pre-existing upstream submodule/tool dirt untouched); frozen S25-S29 NRO/ELF/map/NACP re-hashed unchanged; ksegfix candidate hashes match expected. Fresh CLI `ready --no-reboot --timeout 180` `recovery-20261216-051531-x9et` ok=true canTransfer=true state=netloader-ready screen=home uptime=138,969 s restartAuthorized=false. One unchanged run `nxlink-20261216-051542-d0cy` (remote `/switch/sssvnx-hil/sssvnx-native-s29-ksegfix.nro`, args `--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input/ROM/save, local/on-card SHA matched): elapsed 90,141.45 ms, nxlink exit 1, timedOut=true, processLeaked=false, inputCleared=true, verdict FAIL timeout; stdout 426,376 B/5,842 lines SHA `B4562F159A9F5020A541042F31A847355D05F230782AA18E1A7905387AD780EB`; stderr 0 B; no RESULT/APP_EXIT/FATAL/token_low_pointer. LOOKATX/LOOKATY boundary passed: lines 1348-1352 `step n=76488 ... op=0x03 depth=2 w0=03840010 w1=df4c3a00` + `run_step_done`; `step n=76489 ... w0=03820010 w1=df4c3a10` + `run_step_done`; resolved full-width >4 GiB host pointers (+0x10 = LookAt.l[1]), old masked 0x15faba00 absent; target preprocessing confirms staged `hilites.c` expands through `sssvnx_gfx_token_from_ptr(&...lookAts[usedHilites].l[0]/.l[1])` (`preprocess-hilites.i:9594-9595`); staged teleporters/tortoise transforms verified similarly (`preprocess-teleporters.i:9929`, `preprocess-tortoise.i:10098/10101`). Overlay-2 level 36 transition/reload completed; 8 tracked tasks accepted=262..269 seq=261..268 each translate ok=1 packets=188 used_words=7668, DRAW_RETURN ok=1, PRESENT game_frames=262..269, WORKER_RETURN status=0, SCHED_DONE; interp trace hit 4096-line cap (759 step/760 call/759 done), DK trace 118; delayed `native-diag.log` 5,335 B SHA `8DEBB073BDF6B62ACAC62E0D8D3567F465F093F94278B130C5840E2A256AF542` `#0..#90` includes `FIRST_GRAPHICS_PRESENT value=1` and overlay2 seq 261..268 (immediate HTTP 404; `native-boot.log` stale Session-19/18 `688A9D78...4828` build m04a-shadertrace). `PROGRESS elapsed=10/20/30 frames=333/1158/2050 game_frames=284/541/813` => 552 overlay-2-era presented frames (game_frames increments only after RenderJob/EndFrame success); outcome **A. SUSTAINED_LEVEL_RENDERING_CONFIRMED**. Last line 5842 PROGRESS elapsed=30 immediately after `shader_program_valid id0=d0003d32818a818a id1=ffffffffffff0211`; no PROGRESS elapsed=40/50/60 and no 60 s deadline/RESULT/APP_EXIT/PRECHECK/GFX_REPORT despite 90 s host timeout; watchdog/deadline check only between game-frame calls (`native_main.cpp:185-235`), so main thread blocked inside one `sssv_native_game_run_frame()` after elapsed=30 (R55, exact sub-boundary unresolved; no sticky failure/crash/fatal). Post-run fresh CLI `close-app` `recovery-20261216-051814-835j` failed closed ok=false state=unknown screen=unknown restartAuthorized=false with no input (rendered non-black frozen frame classifies unknown, not NO_FRAME; R57); two identical 28,153 B captures SHA `A7AC8D8F5830B553CBAAF662D345B357A4733A410DBDDD6F3120D360897E7161` show frozen white polygon + three marks on black (2.352% nonblack); final status uptime 139,618 s continuous, battery 100%, no restart; lock absent, nxlink gone, port 28771 free; console NOT ready for next authorized run; visual correctness NOT VERIFIED; actual gameplay NOT VERIFIED. Pointer audit (`pointer-audit.txt`): staged R4300.h `K0_TO_PHYS`, os.h `OS_K0_TO_PHYSICAL`/`OS_PHYSICAL_TO_K0`, mbi.h `SEGMENT_OFFSET`, `osVirtualToPhysical` and compat macro expansions classified with target preprocessing; zero compiled uses of K1_TO_PHYS/KDM_TO_PHYS/PHYS_TO_K*/K*_TO_K*/OS_K1_TO_PHYSICAL/OS_PHYSICAL_TO_K1; tortoise.c:415 preserved K0_TO_PHYS idempotent nested token; new linked source narrowing `sssv/animals/scorpion.c:203/205/208/255/260/265/270` confirmed (u32 cast of host Vtx array before SEGMENT_OFFSET write and gSPVertex; linked `perform_behavior_scorpion`, not reached level 36, NOT fixed, R56); `objects.c:19` collision top-nibble check ambiguous/LP64-risky; `guLookAtHilite` zero stub known gap. New semantic regression commit `c89420d` + review-hardening `61cad2f` (`build_lookat_pointer_host_test.py`, `lookat_pointer_producer.c/.h`, `lookat_pointer_path_test.cpp`, README): staged 2.0I GBI macros + production `sssvnx_gbi_compat.h` + real `gfx_token.c` + production `gfx_translate.cpp`, deterministic real >4 GiB host allocations, full-width l[0]/l[1] (index 0 and 3), opcode/index/len, 16-byte Light read back unchanged, two contexts, token idempotence, low-address round-trip + translation, legacy masked producer detected/truncated never dereferenced; `RESULT: PASS checks=45 failures=0`; controlled RED `--legacy-producer` `RESULT: FAIL checks=45 failures=15` (exit 1, `LEGACY_PRODUCER_CONTROL detected`). Verification: 19 existing host suites 1,664/0; targeted staging 21 OK; native Python 129 OK; HIL offline 91 OK; self-check 31/31; no target/production source changed so no new artifact/ABI audit; ASan/UBSan not run for test-only harness. ECC code-explorer x3 + parallel pointer/Fast3D/frame-scheduler investigations + tdd-workflow/tdd-guide + cpp-reviewer/code-reviewer + verification-loop applied; review findings (vacuous bytes check, wrong list_bytes, layout determinism, duplicate assertion, legacy Y/word checks, null guard, builder pin/timeout/exact assertions, README counts, RED control) resolved and re-reviewed. N08/R47-R57 remain open except R54 hardware-validated/closed for observed LookAt path; no push/release/milestone closure; evidence `out/native/evidence/session30/`.

**Session 40 (2026-12-16, host + one bounded non-restarting hardware run) - libultraship-nx SDK fork migration; SSSV-NX clean SDK consumer; parity validated.** Starting HEAD `21bf676d843b0fd183c9f7bae32498c8e7da15a0` clean; baseline artifacts re-verified unchanged (NRO `17B8D8B6...8508CB0` 13,548,811 B, ELF `47C3ABF7...5AEDAA6`, map `9848EAA9...4FA3D`, NACP `DDAD6FCA...5ED88`); upstream pin `mkst/sssv 1ed404c...`, base `libultraship-nx 90af8e5...`. Created separate local fork checkout `..\sssv-native\libultraship-nx-fork` (branch `switch`, origin `Hellsing/libultraship-nx`, upstream `MintCarasique/libultraship-nx`; local commits not pushed): `386cb9e3` UAM private symbol/COMDAT rename via portable `tools/uam_symbol_rename.py` (byte-identical 3,630-line rename list), `1b737a56` OpenGL template LF normalization, `95273da2` Fast3D prim-depth/alpha repairs (16 files match S39 production patched SHA map), `e48720dd` generic optional render diagnostics (`LUS_ENABLE_RENDER_DIAGNOSTICS` default OFF, thread-safe callbacks, 4,096-per-channel bound, generic stages, no game identifiers), `c8c7cd7b` SDK-owned Switch compatibility (`.gitattributes`, non-destructive normalized `git-patch.cmake`, Annex K shim, clonefile overrides, portlibs/libnx roots, macros, SDL2/GLAD/nx link, prism PIC, dlfcn guard, standalone toolchain), `fdf072d6` standalone SDK test suite/docs/minimal consumer fixture, `ad84bf64` SDL2 parent include + devkitPro link-root propagation (`lus_switch_minimal.elf` links). SSSV-NX pins `ad84bf648740424c1d9a254ad49aaee419015ea1`, consumes SDK by direct `add_subdirectory`, removed SDK patches/staging and redundant consumer workarounds, added diagnostic-only `lus_diag_bridge.{h,cpp}` mapping all 28 generic stages to snapshot slots/owners and three trace prefixes, tests `test_sdk_consumer.py` + updated `test_snapshot_contract.py`, moved generic tests to SDK. Verification: 172 native Python OK, 148 HIL OK, self-check 37/37, hygiene PASS; SDK tests (UAM rename/audit/git-patch/diagnostics/e real-Prism semantics 253/0 + legacy 7/0) PASS; standalone SDK Switch build 473 steps PASS; fresh candidate `out/native/build-m04a-sdkfork-s40` (`sssv-nx-20261216-s40-sdkfork`, DIAGNOSTIC=OFF, 1325 steps) NRO `2160BB651218D36BE5E8FE585C1323E755F40E8E33EDEB783E183FA067512148` 13,544,715 B, ELF `664131B2A7FD012BF444F851BAF017E35DA27E114BE4B2F5ABEADA4CB40716DA` 33,896,640 B, map `E3FF7EC04EA0684CBB84BA5874187D51CFAF30EBF711316C796B08BD13435D91` 16,479,150 B; `audit_link` PASS bytes=16289140; UAM isolation PASS 13/0 (3,630 renames, 696/696 groups, slots 0x771910/0x771930, dtor 0x6f7e40, trace absent); `audit_artifact` PASS errors=0 mapped=0x116d000 rela=638 relr=984/32737; `nm -u` 0; fork clean at pin after build. Hardware parity (D-79, no restart): ready `recovery-20261216-211241-h6x6` ok=true canTransfer=true state=sphaira-visible uptime 196,397 s; bounded run `nxlink-20261216-s40-sdkfork` canonical NRO local/on-card SHA match, elapsed 126,735.03 ms, nxlink exit 0, PASS, RESULT PASS, APP_EXIT clean, 6,383 presented/0 failed, PRECHECK PASS frames_run=8215 game_frames=6383, observerComplete=true, six sceneVerified captures (trademark `9EF35451...018D`, post_intro `01619D3D...FCCD`, newscaster `6814914C...7FAB`, press_start `76F44243...258F` byte-identical to S39; overlay2_intro `2EE476FC...77EB` and title_screen `B6ECF29E...E58F` timing phase); native-diag 3,708 B `2A923787...D9EF`; non-restarting restore `recovery-20261216-211513-w0nx` netloader-ready/home/inputCleared uptime 196,549 s continuous. Remaining RDP findings A-D tracked for separate SDK commits; no push/release/milestone closure; evidence `out/native/evidence/session40/`.
**Session 40 final addendum (2026-12-16) - follow-up RDP alpha/coverage fixes, diagnostics hardening and final SDK fork pin `ebc73baf`.** SDK fork `Hellsing/libultraship-nx` `switch` now has 19 local commits above `90af8e5` (not pushed): extraction refactor `f62622cb`; independent RED/GREEN pairs A `03bb19bb` (265 checks/4 fail) -> `a18373b4` (265/0), B `d47afe45` (309/89) -> `d401a5b8` (309/0), C `a3e0f4bb` (341/16) -> `31a98782` (341/0), D `f760ea11` (370/16) -> `d4198518` (370/0); diagnostics API hardening `2b11a199` RED -> `894fb788` GREEN (`17/0` ON + inert/off no-symbol PASS); docs/portability final pin `ebc73baf`. Final SDK host tests tools 21 OK (2 optional skips), render semantics 370/0 + legacy control 7/0; standalone Switch build + minimal consumer link PASS. SSSV-NX pins `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec`; `pins.cmake`/`test_sdk_consumer.py` reject staged, unstaged and untracked SDK changes; docs, host tests, README and tests README updated for fork path and final semantics. Final production candidate `out/native/build-m04a-sdkfinal-s42` (`sssv-nx-20261216-s42-sdkfinal`) NRO `0F798824...FD34C0B` 13,544,715 B, ELF `7E540D0E...B7177A` 33,897,144 B, map `8920339D...F641958D` 16,479,441 B, NACP `DDAD6FCA...5ED88`; link audit PASS bytes=16289429, UAM 13/0 (slots `0x771650`/`0x771670`, dtor `0x6f7b80`, trace absent), artifact audit PASS errors=0 mapped=0x116d000 rela=638 relr=984/32737, `nm -u` 0, no production diagnostic strings. Diagnostic candidate `build-m04a-diag-sdkfinal-s42` build/audit PASS (link bytes=16331520; UAM trace markers present; artifact errors=0 mapped=0x1179000 rela=638 relr=984/32743; SDK/consumer diagnostic symbols present). Offline: native Python 172 OK, HIL 148 OK, self-check 37/37, hygiene PASS; GU compat 62/0+178/0+29/0, LookAt 45/0, matrix layout 295/0. Hardware (D-79, no restart): ready `recovery-20261216-223842-8xrs` ok=true canTransfer=true state=sphaira-visible uptime=201,558 s; bounded run `nxlink-20261216-s42-sdkfinal` canonical `/switch/sssv-game/sssv-nx.nro`, on-card/local SHA matched, elapsed 125,378.76 ms, nxlink exit 0, PASS/RESULT PASS/APP_EXIT clean/inputCleared true, no timeout/crash/fatal/restart; `SSSV_NATIVE_GFX_REPORT accepted=6386 translated=6386 executed=6386 presented=6386 dropped=0 rejected=0 failed=0`, PRECHECK PASS frames_run=8218 game_frames=6386; observerComplete=true, finalLogIdentityValid=true, missingStages=[], finalSceneAnomalies=[]; six sceneVerified captures (trademark `9EF35451...BE018D`, overlay2_intro `1CC4A1D0...D6CB5D`, post_intro `490B2C27...CFACFE`, newscaster `3542EB0A...5E0E3E`, title_screen `57D271C2...99994C`, press_start `229AD7DB...62EF85`; output bytes differ from migration parity because RDP alpha fixes change fragments; human visual/N08 NOT VERIFIED); native-diag 3,711 B `1DE6E4AE...7FADF649`; non-restarting restore `recovery-20261216-224055-n175` ok=true state=netloader-ready home inputCleared uptime=201,691 s continuous. Initial independent reviews' findings addressed (strict clean pin, CONFIGURE_DEPENDS, clean RED/GREEN history, stronger runtime/SFINAE tests, OpenGL per-draw uniforms, diagnostics API hardening, docs/host tests, portability); final re-review recorded in `out/native/evidence/session40/reviews-final.md`. No push/release/milestone closure; evidence `out/native/evidence/session40/`.

**Session 41 (2026-12-17, host + one bounded non-restarting hardware run after independent review hardening) - source-backed CPU framebuffer coherency and interactive START transition validated; R65 corrected.** Starting HEAD `32a684beefe8534966ea6dd99f5f267fa6399fad` clean; baseline S42 candidate re-hashed unchanged (`0F798824...FD34C0B`); pins unchanged (`mkst/sssv` `1ed404c...`, SDK fork `ebc73baf...`). Phase B/E evidence under `out/native/evidence/session41/` (contact sheet/bboxes/assumption register/R65 report); `sceneVerified` is JPEG/fresh-log identity not pixel correctness; human visual/N08 acceptance NOT VERIFIED. R65 corrected: `GfxSpVertex` also applies `AdjXForAspectRatio` 0.75, on-screen 2D/3D share uniform 3x mapping; distinct reproduced defect is 3D/fullscreen painting margins 32..1247 while 2D stays 160..1119; no policy change (owner decision open). Framebuffer TDD RED `66d0e85` -> GREEN `5b0a4b5` -> review hardening `1a6b01f`: on-demand main-pump fb0/offscreen readback, 4:3 content rect -> 320x240 big-endian top-down RGBA5551, unchanged/incomplete scratch rejection, bounded geometry, texture-cache clear, shared_ptr lifetime, failure-first `fb_cpu`, consumer owner/generation serialization and thread-safe in-flight abort (ABORTED), matching int prototype, insertion-only hooks for `func_80298F1C_63C5BC`/thread6 fade/overlay2 pause+mission brief (no async/RNC writes); scene read-only `ready/pad/g00c/g020/pending`; `tools/hil/interactive_start.py` single source-backed `PLUS` tap, strict ok, ordered causal events, nonzero FB_SYNC between ready/transition, finalize fresh-log reparse and mandatory local-verified fresh-log-bracketed `post_start` capture; passive input path unchanged. Review dispositions in `out/native/evidence/session41/reviews.md` (cpp-reviewer memcpy-target HIGH rejected via `core/string.c:151` source-first signature; cache ordering assessed/documented). Verification: framebuffer host 131/0, scene host 64/0, staging 8, interactive observer 13, native Python **180 OK**, HIL **161 OK**, self-check 37/37, hygiene PASS; MSVC README suites PASS (gfx_translate 173/0, sprite2d 246/0, native_snapshot 118/0, others), GU compat 62/0+178/0+29/0, LookAt 45/0, matrix 295/0, pos 71/0+71/0, first-load 7/0+6/0, dma-reject 4/0+19/0, level compat 1254/0, loader 163/0+161/0, RNC 2045/0, overlay2 consumer 473/0, Dan 4697/0, collision guard 75/0, cmd77 21391/0, cmd61 15/0. Fresh production `out/native/build-m04a-fbsync-prod-s41-r2` (ID `sssv-nx-20261217-s41-fbsync-prod-r2`, fresh stage `sssv-fbsync-prod-s41-r2`): NRO `54011D79197A0FE67F8929521D078958C3253F2117446EBD9C71183CC8F9A45E` (13,552,907 B), ELF `37323E2160B2CAECB9E2F945A94E03BAA2FC3AD70E3DE3B25AC826B2196EB3AD` (34,484,040 B), map `8680B91A8F395642BE273BBBC5E8A8C59F8705D20155A72F2AE37342507B20D9`, NACP `DDAD6FCA...5ED88`; link PASS bytes=16304117, UAM 13/0 trace absent, artifact PASS errors=0 nro_bytes=13552907 mapped=0x116f000 rela=638 relr=984/32739, `nm -u` 0; diagnostic `build-m04a-fbsync-s41-r2` NRO `53A2820F...AF153` audits PASS (link 16345573, UAM trace present, artifact errors=0 nro_bytes=13597963 mapped=0x117b000 rela=638 relr=984/32745). Hardware (D-79, no restart): ready `recovery-20261217-053115-smho` ok=true alreadyReady=true canTransfer=true state=netloader-ready uptime 226,310 s; bounded run `nxlink-20261217-s41-fbsync-int-r2` canonical NRO on-card/local SHA matched, elapsed 125,498.88 ms, nxlink exit 0, PASS/RESULT PASS/APP_EXIT clean/inputCleared true/inputPlan [], no timeout/crash/fatal/restart; one direct PLUS tap at 36,163.86 ms; events ready frame1102 -> startBit pad4096 frame1119 -> state10 g00c31 frame1120 -> pending1 frame1151 -> overlay2 frame1152; `SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=65913 fnv=8B326B8A` line 775; `SSSV_NATIVE_GFX_REPORT accepted=6382 translated=6382 executed=6382 presented=6382 dropped=0 rejected=0 fb_cpu=coherent failed=0 fb_sync_ok=1 fb_sync_fail=0`; post_start sceneVerified capture 180,641 B `EA1A39423C1841A9CD00A74EA177927B27049C6CD61B99C3317806C007E373E5` (1280x720, anomalies before/after [], BANK SELECT); stdout 919,203 B `657D01EB...18C3D3`, diag 3,727 B `1916BA14...302F6EF`; non-restarting restore `recovery-20261217-053331-c5u1` ok=true state=netloader-ready screen=home inputCleared=true restartAuthorized=false uptime 226,446 s continuous. Human visual/N08 acceptance NOT VERIFIED; other framebuffer consumers source/host-tested only; R65 decision open; evidence `out/native/evidence/session41/`.

**Session 40 publication follow-up (2026-12-17) - owner standing push authorization.** Pushed SDK fork `switch` `90af8e5..ebc73baf` (19 commits) to `Hellsing/libultraship-nx` and SSSV-NX `main` through the publication-doc commit to `Hellsing/sssv-nx`; remotes verified by `ls-remote`; fresh clone of the SDK fork checked out `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` clean and passed SDK tools 21 OK (2 optional skips) and render semantics 370/0 + legacy control 7/0. Next action is named-human visual/N08 acceptance of final captures; no restart/release/milestone closure. Evidence: `out/native/evidence/session40/{push-*,fresh-clone*}.txt`.

---

**Session 42 (2026-12-17, host TDD/audits + hardware matrix A-F, no restart) - standalone normal-mode launch, Minus+ZR exit and source-faithful trademark fade validated.** Starting HEAD `25f4616fe4ca82a9cfe978f3c43606e8b7b2eda8`; pins unchanged; no SDK change. Fixed the owner-reported manual launch (old 5 s deadline) and trademark flicker (OOB `gAsinDegreesQ8Table[counter+233]` -> native atan floats; staged exact `gSineTable[counter-159]` lookup). Added strict normal/bounded launch grammar, normal-mode loop/exit/verdict semantics, 20-poll Minus+ZR chord (polled before frame input pump with N64 R stripped while held), single HID config ownership, 64-bit frame/scene counters, shared strict HIL game-launch validation (255-byte final args, explicit normal_mode opt-in), hardened `normal_launch.py`, path validation/ROM header sanitization, and documented residual risks R66-R69. Independent ECC reviews (`architect`, `cpp-reviewer`, `code-reviewer`, `security-reviewer`, `tdd-guide`) with dispositions in `out/native/evidence/session42/reviews.md`. Host: native Python 191 OK, HIL 178 OK, self-check 37/37, hygiene PASS; MSVC suites PASS (native_args 386/0, native_exit 75/0, run_verdict 82/0, controller_bridge 29/0, startup_diag 93/0 etc.), scene host 64/0, framebuffer 131/0 + negative control. Fresh production candidate `out/native/build-m04a-launch-prod-s42-r2` (`sssv-nx-20261217-s42-launch-prod-r2`, DIAGNOSTIC=OFF, fresh stage `sssv-launch-prod-s42-r2`): NRO `19E6ABB70EC76338B09C392C5C803F68CD2BDCB82793EF1D65047C8748E87530` (13,561,099 B), ELF `CFFC6AE8...D4EE5`, map `306EDD55...C389`, NACP `DDAD6FCA...5ED88`; link/PASS bytes=16309611; UAM 13/0 trace absent; full-native artifact PASS errors=0 nro_bytes=13561099 mapped=0x1171000 rela=638 relr=984/32738; `nm -u` 0; baseline `0F798824...D34C0B` unchanged. Hardware (D-79, no restart; uptime continuous 245,207->246,259 s): manual Sphaira launch reached title/PRESS START and exited cleanly after 94.111 s via Minus+ZR (`RUN=unset`, durable `VERDICT PASS reason=user-exit`); automated NXLink normal observer PASS; bounded production run PASS 125,667 ms with all six sceneVerified captures (title frame1086 122,299 B, press_start frame1086 120,297 B); fade captures full frame24 mean R 45.3 vs dim frame244 58,479 B mean R 8.6 and manual mid-fade mean R 20.0, new overlay_state4 frame245 timer260; interactive START->BANK SELECT PASS 125,536 ms with `FB_SYNC ok fnv=E8FDE225`, `fb_cpu=coherent`, post_start 110,484 B `C01C31A0...FE764`; all restores non-restarting `ok=true state=netloader-ready screen=home inputCleared=true restartAuthorized=false`; final on-card hash matched. Human visual/N08 acceptance NOT VERIFIED; R65 output-aspect policy open; R56/R59 CmdType89/R60/R64/R66-R69 open. Evidence `out/native/evidence/session42/`, raw runs `out/hil/runs/`.

---

**Session 44 (2026-12-17, host TDD/audits + diagnostic hardware run completed FAIL/PARTIAL; no restart) - SDK combiner/TMEM-mip rendering fixes, source-bounded observer timeout/stall classification, SDK pin advance; H1 hardware run FAIL/PARTIAL, frame-8268 stall + black world-cell rendering unresolved; rendering fix NOT verified.** Starting HEAD `605de3b464f01dce6235f77a65869b42e0330ca9` clean. Pins: `mkst/sssv` unchanged `1ed404c386dba09450502b96b631643e343b09e3`; SDK fork `Hellsing/libultraship-nx` `switch` advanced `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` -> `5be0f54ff0262243c18caa8a28a9c7942873549c` (8 commits: T1 combiner RED `c11a2ab2` / GREEN `9e7aba65`; T2 TMEM/mip refactor `b0f86fb5`, RED `0ec5f531`, GREEN `e9852f06`, cpp-review follow-up refactor `b3e00a6d`, RED `acaf6011`, GREEN `5be0f54f`), normal fast-forward pushed to `origin/switch`, fresh clone verified clean with render semantics 479/0 + legacy 7/0, texture import 246/0 + legacy 3/0, diagnostics 17/0, tools 24 OK (2 optional skips). SSSV commits `9c432a6`, `776e448` (T4 observer RED/GREEN), `223b379`, `d5333ae` (T4 review fixes), `b5548af6` (pin/deps.lock update), `6111bac`, `c7e73f9` (final observe evidence-only after input cleanup) plus docs. Evidence-backed findings (`out/native/evidence/session44/{preflight,B1-progression,B2-rendering,B3-audio,architecture-review,implementation-plan}.md`): Session 43 frozen frame is 99.6% black with 2D sprites only (missing world-cell terrain after DL queueing/execution ~frame 7200); main thread stalls at frame 8268 inside `sssv_native_gfx_pump`/`RenderJob`, stopping script and drawing; `pcan=0` was normal pre-unlock intro state (source min control unlock 3441 ticks/114.7 s = 3016 ticks/100.5 s delays + 425 ticks/14.2 s serial NPC sync; realistic 125-140 s), so the 60 s observer timeout fired early; audio does not participate in the intro path. Fixes: T1 combiner `G_CCMUX_SHADE_ALPHA` (11) + slot-aware `G_CCMUX_COMBINED_ALPHA` (7, cycle-1) with VBO packing/backend templates/input guard; T2 bounded 16-entry TMEM loaded-region tracking, interior mip level offsets/layout, fallback preservation, review hardening (tri sizing/div-zero, dimension guards, invalidation keys, 4b span, non-owning views); LOD fraction heuristic unchanged; B2 stride claim corrected as non-bug. T4 observer `DEFAULT_CONTROL_RELEASE_TIMEOUT_S=180.0`, `DEFAULT_GAMEPLAY_STALL_TIMEOUT_S=12.0` (`gameplay-stalled`/`main-thread-stall`, `control-release-timeout`, timeout ordering, fail-closed evidence, evidence-only final observe); `docs/HIL.md` §5.4 updated; no forced `pcan`/control flags/intro/script. Audio remains disabled (`SSSV_NATIVE audio=disabled reason=n07-deferred`, `gAudioInitialized=0`); B3 contract/reuse matrix complete (32000 Hz S16 stereo, 2.0I 16-opcode `aspMain` Acmd dialect not SDK Zelda n_audio ABI, all 20 fatal + 35 runtime AL stubs live if enabled, AI/scheduler gap, MIT `AudioPlayer` 32000 Hz viable, reject GPL/SGI/ROM-derived/`mixer.c` uplift, clean-room AL runtime + Acmd executor proposed); owner gates D-A..D-E open; no PCM/audible claims. Candidates built/audited: prod `out/native/build-m04a-render-prod-s44` NRO `54515042B02F5A3109F6BED5AB2C1DC1F828033479BF7B95DFEC14C0F1D783DC` (13,581,579 B), ELF `55E3AFC13D2354A6D5D4148A91F0A9DF853D300FC769E465F688036A03A6FEC4` (34,593,112 B), map `D8B3083FFD4F398CAB675A60571906C3E66861A2E689C2CA5104B439E8FB1A98` (16,512,288 B); diag `out/native/build-m04a-render-diag-s44` NRO `7F71941F98629AFEAB141594CD81BB8B7906D52CABB2622E8A0D9CCACBAD7997` (13,626,635 B), ELF `0DCD3565B59F80D22189F5EFBA800409CEEBCF837BFCF44C554A99C27BE560AA` (34,826,504 B), map `E0FD7D81F6D7D762D438733C1BB159D367FAB6A96AE9BAB337450B9F5873C4F8` (16,554,944 B); all audits PASS (link prod bytes=16,321,857 / diag bytes=16,364,052; UAM 13/0 trace off/on; full-native artifact errors=0; `nm -u` empty; prod diagnostic markers absent); baseline s43-r2 NRO `B96900A4...15691` unchanged. Host tests: native Python 204 OK, HIL 242 OK, self-check 37/37, hygiene PASS, SDK 479/0 + 246/0 + 17/0 + tools 24 OK, consumer 16 OK; reviews `review-T1-T2-cpp.md` -> `r2` APPROVE, `review-T4-python.md` -> `r2` APPROVE; worker ledger `task-ledger.md`. Hardware (D-79, no restart): H0 preflight `out/native/evidence/session44/hardware-preflight.json` (`recovery-20261217-140404-me4f`, canTransfer=true, uptime 257,092 s continuous, restartAuthorized=false); H1 pre-ready `recovery-20261217-162010-vd0z` netloader-ready uptime 265,244 s; H1 bounded diagnostic run `out/hil/runs/nxlink-20261217-s44-render-diag-r1` launched at session end, summary path `out/native/evidence/session44/hardware/diag-r1-summary.md`; outcome not yet read/verified - hardware fix **PARTIAL/NOT YET VERIFIED**. T3 stall diagnostics/fix and T5 bitfield staging fix not implemented. N08 named-human acceptance NOT VERIFIED. Open risks R56, R59 CmdType89, R60, R64, R65, R66-R72, R48 residual `./default.sav`; no milestone closure/binary release. Evidence `out/native/evidence/session44/`, `out/native/evidence/session43/`, raw runs `out/hil/runs/`.

---

**Session 44 H1 hardware outcome addendum (2026-12-17) - diagnostic run FAIL / PARTIAL; frame-8268 stall and black world-cell rendering unresolved; T3 last-stage diagnostics next.** Diagnostic candidate `out/native/build-m04a-render-diag-s44` NRO `7F71941F98629AFEAB141594CD81BB8B7906D52CABB2622E8A0D9CCACBAD7997` (13,626,635 B), run `nxlink-20261217-s44-render-diag-r1`, isolated save `m04-s44-render-diag-r1`, local/on-card SHA matched. Outcome **FAIL / PARTIAL (rendering fix NOT verified)**: control NEVER released (`pcan=0` throughout 66 progress records, frame 4545→8268, gtick→4500); rendering world still missing/black; frozen frame byte-identical to Session 43 fingerprint `2E988765589B24CE6264AFF730BDD7A24AF1BC1B07F4D782C8BF758BEF87CA01` (pre_exit 27,974 B, 99.67% dark, 2D sprites only); first_gameplay 28,750 B SHA `0838ADB5...4C4E6` (planet opening shot). Menus input confirmed: start 90,905.83 ms, bank_menu 93,592.00 ms, bank_confirm 95,757.28 ms, gameplay started 96,053.51 ms; no gameplay probes sent. Stall classification `main-thread-stall`/`gameplay-stalled` at 233,261.43 ms (12,110.94 ms silent; heartbeat `elapsed=210 frames=17567 game_frames=8091`); failure exit attempted 241,805.11 ms exit-timeout; NXLink timed out 480,285.56 ms; `inputCleared=true`. Diag log ends `#116 OVERLAY2_GFX_PRESENT_SEQ=4551`; no fatal/new crash. Recovery: `close-app --sssv-frame` `recovery-20261217-162828-6ob4` ok (fingerprint matched, HOME); `netloader --restore` `recovery-20261217-162837-2izu` ok netloader-ready canTransfer=true; input cleared, lock free; uptime 265,206→265,814 s monotonic; no restart (D-79). Named-human N08 not claimed. Evidence `out/native/evidence/session44/hardware/diag-r1-summary.md` SHA `6C112FAD...363FF1`, copies under `hardware/diag-r1/`, raw `out/hil/runs/nxlink-20261217-s44-render-diag-r1/`. Interpretation: T1/T2 SDK fixes (pin `5be0f54f`) are independently verified/tested latent fixes but did NOT alter the frozen frame or frame-8268 stall; missing world terrain/rendering and frame-8268 stall remain unresolved; audio remains disabled (no claims). Next action: analyse the deterministic frame-8268 stall and black world-cell rendering using B1/B2 evidence and H1 raw logs (diag ending `OVERLAY2_GFX_PRESENT_SEQ=4551`); implement bounded T3 last-stage RenderJob/deko3d + world-cell queue/visibility/texture-import diagnostics in a diagnostic-only candidate to localize the exact blocking call/state before changing renderer behavior; do not rerun the same candidate without new diagnostics, do not force `pcan`/timeout-only/skip intro, do not restart console (D-79).


---

**Session 45 (2026-12-17, host TDD/reviews/audits + one bounded non-restarting diagnostic hardware run; no restart) - bounded last-stage/world-cell diagnostics; stall localized to interpreter G_SETIMG handler; world-cell queue/visibility/emission healthy; fix NOT implemented.** Starting HEAD `6603ff3dfae5a613abc8b2fadd23b84b0fbc7fd2` clean. Pins: `mkst/sssv` unchanged `1ed404c386dba09450502b96b631643e343b09e3`; libultraship-nx library fork `Hellsing/libultraship-nx` `switch` advanced `5be0f54ff0262243c18caa8a28a9c7942873549c` -> `9e3f42d407e8b87376260bbbe08443dd7e9a7807` (`e055a68b` test RED -> `9e3f42d4` feat GREEN: generic bounded renderer counters, dropped-trace accounting, late-stage hooks), normal fast-forward push to `origin/switch`; fresh clone clean verified render diagnostics 36/0 + OFF variant PASS, render semantics 479/0 + legacy 7/0, texture import 246/0 + legacy 3/0, tools 24 OK (2 optional skips), standalone Switch library build rc=0; pin `switch/native/pins.cmake` and `docs/deps.lock.md` section 10.1/10.3a updated. Commits: `d617a95` (bounded diagnostics: snapshot stages/metrics/last-return, HIL budget 3,300,000, detail window 8200..8400, world-cell/gameplay staging diagnostics, tests), HIL Session 45 frozen-frame fingerprint RED->GREEN test/entry, docs. Reviews: `out/native/evidence/session45/review-cpp.md` (no CRITICAL/HIGH; MEDIUM fixes applied: bounded detail window, no per-command metric publish, 0xFC removed from texture counter, kLineMax 8192, diagnostic OFF fields guarded, reject metric) and `review-python.md` CLEAN. Host: native Python 204 OK, HIL 243 OK, self-check 37/37, snapshot test 135/0, WSL adapter 86/0, gfx_translate 173/0, staging 4 OK, contracts 7/7 and 7/7, SDK consumer 5 OK. Fresh candidates built/audited from final source: diag `out/native/build-m04a-s45-diag` NRO `12303AF99F6957BB318B259D65E183E3673736077876F16409E955169F473977` (13,630,731 B), ELF `81670FF1CAB91A75ADB741100F01C729EF3821BF07ABDD3708DFDCE673CCE625`, map `DEE989415E32833176A5FF3E78100A39C4A1987C4A494073C5B9B016D54B30FC`, link PASS bytes=16,367,583, artifact PASS errors=0 mapped=0x1183000 rela=638 relr=984/32742, UAM 13/0 trace present, `nm -u` empty; prod `out/native/build-m04a-s45-prod` NRO `22EDD036C74FDF1F427C83DC85AC30C0C9872B1547C8A61DC61BCF927609C34C` (13,581,579 B), ELF `81BA11D34D9ACC9A305109A917257930E3EF1A4D063519FE94BB079962E9AB38`, map `EB305173C6D4DA674F735FA1E2C28A1DA8CBC840068211A338E261B6D836E765`, link PASS bytes=16,321,575, artifact PASS errors=0 mapped=0x1176000 rela=638 relr=984/32736, UAM 13/0 trace absent, `nm -u` empty, diagnostic markers absent. Hardware (D-79, no restart; uptime 268,182 -> 270,025 s monotonic): one bounded run `nxlink-20261217-s45-render-diag-r1` of diag NRO `12303AF9...3977`, isolated save `m04-s45-render-diag-r1`, local/on-card SHA matched; observer exit 1, NXLink timeout 480,087.5 ms, stall `main-thread-stall`/`gameplay-stalled` at 231,385.32 ms (12,017.83 ms silent; last progress frame 8274 / gtick 4500; heartbeat elapsed=210 frames=17488 game_frames=8129), `pcan=0`; frozen frame 28,063 B SHA `1C07DF9D6D04CD935D73C7464E188BA1A91700DAB9DC9B925F3EA58A889A32CB` (99.67% dark, 2D sprites only; first_gameplay 28,750 B `0838ADB5...4C4E6`), no fatal/new crash/translate failure. Snapshot retrieved post-close: 823,650 B SHA `DD83090C50C933CE97A07BCE9821661D546F7EC5A12F9B1C891970087944D1B8`, 538 records, max line 1,602 B, caps not hit; last records `stalled=1`: main `lus.interp_command/enter` job=8295 `v0=0xFD88001F` (opcode 0xFD G_SETTIMG, fmt I8/siz 8b/width 32) `v1=0x0B6A4FED80`, no Return/nested texture/deko stage for 1,886 ms; worker `bridge.job_wait_result job=8295`, `shaderw` idle 217 s, `retrace`/`guestc` advancing, `guestf` frozen; metrics acc=8296 tr=8296 ex=8295 rj=0 dr=0, spg=48 sw=0 sc=0, dd=548945 dt=3770943 dtx=738 ddf=288 derr=0, trace drops tdi=5544. World metrics `wo=3538/6000 wx=598/2000 wq=12 we=12 wxe=5 wm=4095 wcam=256 wex=2320 wez=2096 wey=2247`: all six camera masks set and 12 opaque + 5 translucent cells emitted within caps, so missing terrain is downstream of queue/emission. Blocking call localized to `gfx_set_timg_handler_rdp`; only nontrivial dereference is `gfx_check_image_signature`/`OtrSignatureCheck` strncmp on image pointer; origin of bad Sprite2D-expanded pointer/descriptor NOT CONCLUSIVELY PROVEN, so no speculative fix applied. Initial `close-app --sssv-frame` failed closed on new frozen frame fingerprint; after two fresh identical captures added Session 45 fingerprint regression test/entry (RED->GREEN), then `close-app --sssv-frame` `recovery-20261217-172846-oqev` ok state=closed/home/inputCleared (HOME->X->A), `netloader --restore` `recovery-20261217-173945-uc2g` ok netloader-ready canTransfer=true, input cleared; final status uptime 270,025 s, no restart. Named-human N08 NOT claimed; R72 UNRESOLVED; audio disabled. Evidence `out/native/evidence/session45/` (`T3-tdd.md`, `hardware/T3-hardware-summary.md`, `hardware/diag-r1/`, `build-logs/`, streams A-D, reviews) and raw `out/hil/runs/nxlink-20261217-s45-render-diag-r1/`.

---

**Session 46 (2026-12-17, host TDD/reviews/audits + non-restarting diagnostic and production hardware runs; no restart) - dynamic billboard texture pointer KSEG bias fixed; R72 renderer stall + world terrain RESOLVED/hardware-validated; in-level mission brief observer handling added; sheep visual regression unresolved.** Starting HEAD `156af533a6b348880305d5f146e9618ab92e9737` clean. Pins unchanged: `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `Hellsing/libultraship-nx` `9e3f42d407e8b87376260bbbe08443dd7e9a7807` (no SDK pin change; `docs/deps.lock.md` unchanged). Mandatory read-only research streams A-D (`out/native/evidence/session46/research-consolidated.md`) proved Session 45 job 8295 `G_SETIMG` `w0=0xFD88001F` (I8/8b/width 32) `w1=0x0B6A4FED80` = runtime module base `0x0AE9B65000` + ELF offset `0x998D80` (`img_D_0103ECB0_78580_i8__png`, size `0x2000`) + `0x80000000` + `0x1000` (category 48, `D_803D2E00=8`). Exact producer: pinned `src.us/overlay2_6AE5A0.c:258` (`render_dynamic_texture_billboards`) hard-codes `+0x80000000` on an LP64 host pointer instead of staged `OS_PHYSICAL_TO_K0` identity used at lines 237/248; the command is a normal F3DEX `G_SETIMG` in a runtime-built 3D nested list, not Sprite2D-expanded (corrects Session 45 wording). The bogus 36-bit pointer passed Fast3D numerical filters and faulted in `ResourceManager::OtrSignatureCheck` `strncmp`; no `[crash]` log because SSSV skips `Switch::Init` (`sNetLog` NotStarted). SDK fix rejected (token registry behaved correctly; no SDK change justified). Fix: `switch/native/tools/stage_game_sources.py` `transform_overlay2_6ae5a0_kseg_pointers` rewrites line 258 to `OS_PHYSICAL_TO_K0(img_... + (...) - 0xC000)` fail-closed on drift; stage manifest/CMake mandatory staged file; diagnostic-only bounded `SSSV_NATIVE_TEX_ORIGIN` provenance (first 4 G_SETIMG per list, jobs 8200..8400; absent in production). TDD commits `e36d4f6` RED -> `d01465f` GREEN -> `b84b08f` diagnostics -> `72fa1e6` review hardening; independent review dispositions in `out/native/evidence/session46/reviews.md` (Python REQUEST CHANGES resolved in `72fa1e6`; C++ APPROVE with fixture dangling-pointer MEDIUM fixed in `72fa1e6`). Host final: staging 5 OK; billboard producer/registry/translator positive `PASS checks=21 failures=0`, legacy control `FAIL checks=22 failures=5` (delta `0x80000000`); LookAt positive 45/0, legacy 45/15; native Python **205 OK**; HIL **246 OK** (after observer fixes); self-check **37/37**; hygiene PASS; MSVC suites PASS (gfx_translate 173/0, sprite2d 246/0, native_snapshot 135/0, etc.; `rom_identity_test` 11/0 with verified ROM). Candidates built/audited from final source: diag `out/native/build-m04a-s46-diag` NRO `83F0A102A3825764CED90CE10D3197A56F1DE6779F03E91289BEEDA643EF8B45` (13,630,731 B), ELF `0C17AAAB...5969B`, map `B9A1065E...CB11`, NACP `EC8C18BA...6BE6`; artifact PASS mapped `0x1183000`, link PASS bytes=16,367,489; UAM 13/0 trace present; `nm -u` empty. prod `out/native/build-m04a-s46-prod` NRO `5D8A3F98C298B90C5FB2CDC36C9FBAAF31E5060B00A6EFCD4C6C066659BC9D66` (13,581,579 B), ELF `7CFF5A08...27189`, map `EB6B65ED...BE8D4`, NACP `DDAD6FCA...5ED88`; artifact PASS mapped `0x1176000`, link PASS bytes=16,321,575; UAM 13/0 trace absent; `nm -u` empty; diagnostic marker strings absent; corrected staged `overlay2_6AE5A0.c` SHA `CB3F8C3C...2105` identical across both stages. Hardware (D-79 no restart; uptime monotonic 274,718 -> 277,254 s): diagnostic run `nxlink-20261217-s46-render-diag-r1` (isolated save `m04-s46-render-diag-r1`) app PASS, NXLink exit 0, 466,107.47 ms, 15,860 presented frames, 0 dropped/rejected/failed, `fb_cpu=coherent`; reached level 1 Smashing Start, `pcan=1` at frame 8749, all actions confirmed (start/bank_menu/bank_confirm/stick_probe/action_a/soak_move_1/soak_action_1/soak_move_2/exit), clean user exit; job 8295 stall did not recur; provenance window emitted 804 records and job 8295 completed. Old observer exited 1 with false stall/missing evidence after the 1024-line progress cap (stall after 368 s gameplay) and treating the legitimate in-level Mission Brief screen (`mscreen=40`, `LEVEL_PROGRESS_FLAG_64`) as `unexpectedMenu`; fixed in host tooling TDD `88e094f`/`99eab3e`/`172a25a`/`09e6700`. Production runs of unchanged NRO `5D8A3F98...9D66`: `prod-r1` app PASS 24,351 frames/497,928.13 ms clean exit but old observer false stall/missing actions on Mission Brief; `prod-r2` app PASS 9,084 frames/245,216.46 ms clean exit but Mission Brief returned to gameplay during guarded pre-capture (`state-changed-during-capture`), then handled as failure; `prod-r3` (isolated save `m04-s46-prod-r3`) **PASS with `observerComplete=true`, `missingEvidence=[]`**, 397,287.06 ms, on-card SHA matched, 13,672 accepted/13,671 presented, 0 dropped/rejected/failed, `fb_cpu=coherent`, 183 progress records, baseline inputFree 71 samples, all actions confirmed (`inlevel_brief` guarded A tap at 238,495 ms, `action_a`, `soak_move_1`, `soak_action_1`, `soak_move_2`, exit at 397,197 ms), 11/11 captures verified (incl. `pre_inlevel_brief` 112,064 B showing Mission Brief text and world captures `pre_action_a`/`pre_exit`), clean user exit. World terrain and player rendered (no Session 45 frozen 2D-only frame); first-level controllability confirmed. Retrieved `native-snapshot.log` remained the stale diag file (not prod evidence). Sheep visual regression: host analysis found no defect in sheep data/geometry/BE copy/combiner/winding/nested path; captures show Evo/world but no sheep; remains UNRESOLVED/independent pending exact scene capture + legacy-oracle comparison (no speculative patch). Named-human N08 acceptance NOT VERIFIED. Latent un-fixed items recorded R73 (scorpion/thread9 pointer truncation, SDK SegAddr/signature hardening, stale FIXME comment, progress cap). Recovery non-restarting after each run (`netloader --restore`; final `recovery-20261217-194021-vl50` `ok=true state=netloader-ready canTransfer=true inputCleared=true screen=home`); no restart. Evidence `out/native/evidence/session46/` (`TDD.md`, `research-consolidated.md`, `reviews.md`, `observer-brief/`, `hardware/{diag-r1,prod-r1,prod-r2,prod-r3}-summary.md`, raw runs under `out/hil/runs/`).

---

**Session 47 (2026-12-17, host TDD/audits + bounded intro-only hardware runs; no restart) - intro news-image texture-cache coherence fixed and hardware-validated (S47-V01); intro-only observer profile/hardening added; S47-V02/V03/V04 diagnosed/localized, not fixed.** Starting HEAD `f5b3bf28414a4daa4ca665508636cd579f6519e3` clean. Pins: `mkst/sssv` unchanged `1ed404c386dba09450502b96b631643e343b09e3`; libultraship-nx fork `Hellsing/libultraship-nx` `switch` advanced `9e3f42d407e8b87376260bbbe08443dd7e9a7807` -> `fabbab44c59175cb0a6aa9c754c2fdacd960dee7` (4 commits: `ba546bc8` host-testable texture-cache extraction, `18f49237` RED stale mutable reuse, `58657074` GREEN byte-range invalidation through existing `OTR_G_INVALTEXCACHE` `0x34` low-24-bit length + `w1` base and `gsSPInvalidateTexCacheRange`, `fabbab44` docs), pushed fast-forward to existing `origin/switch`; `switch/native/pins.cmake`, `docs/deps.lock.md` and `test_sdk_consumer.py` updated (5 OK). SDK host verified: texture cache 76/0, texture import 246/0 + legacy 3/0, render diagnostics 36/0 + OFF variant, render semantics 479/0 + legacy 7/0, tools 24 OK (2 optional skips), standalone Switch library build rc=0 and minimal consumer link rc=0. Root cause V01: pinned `overlay1_6384F0.c` decompresses newsflash + four broadcast images into mutable `D_80302E88+0x3A000` and draws them via chunked `TEXRECT`/`Sprite2D`; Fast3D cached source memory by address/metadata only, so later images reused stale entries; the title logo later overwrites `+0x50000` inside the same `[0x3A000,0x62000)` range. Fix: generic SDK range cache invalidation (evicts keys whose start address lies in `[base,base+len)`, preserves legacy exact-delete/full-clear, adjacent entries and repeated A->B->A) plus fail-closed SSSV staging `transform_intro_news_image_cache_invalidation` inserting `sssvnx_gfx_invalidate_tex_cache_range(gMainDL++, (const void *)(D_80302E88 + 0x3A000), 0x28000u);` after six exact `UnpackRNC` anchors (five broadcast images plus `img_sssv_logo` at `+0x50000`; static/translator accept `OTR_G_INVALTEXCACHE` before Sprite2D gates and fail closed on invalid ranges). TDD commits `2664e3f`/`3b33854` (newscaster marker), `94ffafd`/`f8ff07b` (bounded guard probe), `14b1bca`, `4fad01c`, `a6917f5` (news cache staging/range), `eae1a6c` (pin/docs), `8c2b83d` (intro observer/DMA counters), `80ba1c9`/`e3f9358` (logo anchor + observer fail-closed re-review hardening), `e478e69` (dotted save-id report regex). Intro observer profile: `SSSV_NATIVE_INTRO_PRESENTED` level-36 marker (30-frame heartbeat + field changes; read-only `objects_used`, `particles_active` nonzero-lifetime-slot approximation), `IntroObserver` 20 stages (trademark, 7 DMA, 9 news/heroes/logo, title/press_start), validated `0.12 s` guard probe, `production_run.py --profile intro` requiring `--seconds=106..112`, fresh `--save-id=m04-*`, no input plan, matching fresh `SSSV_NATIVE_SAVE_REPORT` and unused local save id; DMA validation rejects stale past-phase captures (phase window next offset/776-frame end; trigger must be first post-start level-36 record for its offset); final scene/intro anomalies/malformed/input/gameplay/title-end checks fail closed. Research reports: `out/native/evidence/session47/research-news-cache.md`, `research-dma-intro.md`. Independent ECC reviews (`cpp-reviewer`, `python-reviewer`, `security-reviewer`, `code-reviewer`) findings and re-review dispositions in `out/native/evidence/session47/reviews.md`: logo invalidation gap, stale DMA capture, vacuous test, window/save checks and guard bounds fixed; SDK length-mask/key-start semantics, observer particle-slot approximation, local save-history freshness and fps-dependent wall window recorded as residual/non-blocking. Host final: native Python 209 OK, HIL 261 OK, self-check 37/37, hygiene PASS, staging 4 OK, producer-to-cache positive `PASS checks=16 failures=0` / legacy control `FAIL checks=16 failures=6`, `gfx_translate_test` 182/0, `f3dex_accept_test` 23/0, `scene_observe_host_test` 131/0 (WSL ASan/UBSan), SDK suites above, MSVC all-suite refresh PASS. Candidates: baseline `out/native/build-m04a-s47-base` NRO `DE9DEEFE0E1AE58D1DF7114F63C1F261A1889DBD9FED0E6CD76C360782466606` (13,585,675 B), ELF `AB00B721...C4BF6D4`, map `C4B57C56...09522E71`; fixed r1 `out/native/build-m04a-s47-fixed` NRO `B33AEB971E5F92B439B5F18C3A0CC33B29220C0E82D292C09CB06FB4855582A7` (13,585,675 B), ELF `881CF44A...22C373`, map `FB2F0242...650BD6`; final fixed r2 `out/native/build-m04a-s47-fixed-r2` (`sssv-nx-20261217-s47-fixed-r2`) NRO `76FD0616E89A4A6B03BF321531F355ECC017687ADDF7F7082C2728D8E3CAF638` (13,585,675 B), ELF `8F0A67EF896A2124BDAF6111D798C91A966E8A020D5BE76D344364A2DF457340` (34,626,232 B), map `D0304D606B0E3D048645D6CD906F81B7014269CB5537F5F5B7C644FEA82BB6EA` (16,516,470 B), NACP `DDAD6FCA...5ED88`; all audits PASS (artifact errors=0 mapped=0x1178000 rela=638 relr=984/32737; fixed-r2 link bytes=16,326,000; UAM 13/0 trace absent; `nm -u` 0). Hardware (D-79 no restart; uptime continuous): base-r1 113 s app PASS but `finalTitleState=false` at frame 5949/tcnt 1800 (auto-advance boundary); base-r2 (`nxlink-20261217-s47-intro-base-r2`, save `m04-s47-base-r2`, 110 s) PASS observerComplete 20/20 final title frame 4149; fixed-r1 (`...-fixed-r1`, `m04-s47-fixed-r1`, 110 s) PASS 20/20; final fixed-r2 (`nxlink-20261217-s47-intro-fixed-r2`, save `m04-s47-fixed-r2`, 110 s) **PASS observerComplete=true 20/20**, `introChecks` all true, final title frame 4149 `tcnt=0 pwin=1 pdrawn=1`, final scene/intro anomalies `[]`, on-card SHA matched `76FD...F638`, nxlink exit 0, elapsed 115,772.64 ms; preflight `recovery-20261217-212415-wczu` sphaira-visible canTransfer=true uptime 283,489 s; restore `recovery-20261217-212622-bpbv` `ok=true state=netloader-ready canTransfer=true screen=home inputCleared=true restartAuthorized=false` uptime 283,616 s (+127 s, no restart). V01 visual proof (`hardware/README.md`, `v01-image-metrics-r2.txt`): baseline r2 professor/president full/thumbnail images are stale space-station ring (center MAD vs space station 0.00), heroes_for_hire is stale NEWSFLASH card; fixed r2 shows distinct professor/soldiers, President Mrs Frank Bloke, correct thumbnails and HEROES FOR HIRE art (center MAD 68.06/73.71/72.76), space-station and trademark byte-identical, logo_pop_in/title/PRESS START intact. V02/V03/V04 (R74) remain diagnosed/localized only: V02 black fog fill source-correct, missing white translucent cells 12..23 unproven (camera A1/B1 timing/mask vs translucent-pass GPU state; captures show black + partial white rectangle); V03 source predicts no dog-bite particles, three object-64 id35 RGB emitters show 52 nonzero lifetime slots at frame 727 yet no visible particles, pinned SDK TMEM resolver 1x1 zero sample at `img+0xC00` high-confidence candidate; V04 sheep wool corruption source-proven double-endian `sheep.c:487-534` read/write of raw BE `gfxanim` vertices followed by translator BE swap. Not fixed this session; recorded as next actions. Evidence `out/native/evidence/session47/` (`TDD.md`, `reviews.md`, `hardware/README.md`, research reports, audits, raw runs `out/hil/runs/nxlink-20261217-s47-intro-*`). Named-human N08 visual acceptance NOT VERIFIED; no milestone closure/binary release; audio disabled.
