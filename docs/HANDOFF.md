# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 40 (2026-12-16 UTC): SDK fork migration, architectural separation, and evidence-driven
parity validation; host TDD/build/audits and one bounded hardware run; no restart. Starting HEAD
`21bf676d843b0fd183c9f7bae32498c8e7da15a0` clean; baseline artifacts re-verified unchanged
(NRO `17B8D8B6CDABB785A9C7B83D3E82E55411382B48C189BF3925565F8FF8508CB0` 13,548,811 B, ELF
`47C3ABF7...5AEDAA6`, map `9848EAA9...4FA3D`, NACP `DDAD6FCA...5ED88`).

- **SDK fork:** separate local checkout `..\sssv-native\libultraship-nx-fork` of
  `Hellsing/libultraship-nx` branch `switch` (origin Hellsing, upstream MintCarasique). Local
  commits only, **not pushed**; fresh remote clones cannot reproduce the local pin until
  publication is authorized. Seven migration commits:
  `386cb9e3` portable UAM private-symbol/COMDAT rename script and build wiring;
  `1b737a56` OpenGL shader template LF normalization;
  `95273da2` Fast3D prim-depth/alpha-cutoff corrections (16 files byte-identical to the previous
  production patched hash map);
  `e48720dd` generic optional render diagnostics (`LUS_ENABLE_RENDER_DIAGNOSTICS` default OFF,
  thread-safe callbacks, 4096-event per-channel bound, generic stage enums, no game identifiers);
  `c8c7cd7b` SDK-owned Switch compatibility (`.gitattributes`, non-destructive LF-normalized
  git-patch helper, Annex K shim, clonefile/FICLONERANGE overrides, portlibs/libnx roots,
  POSIX/GNU macros, SDL2/GLAD/nx linkage, prism PIC, dlfcn guard, standalone toolchain);
  `fdf072d6` standalone SDK regression suite (`tests/README.md`, real-Prism render semantics +
  legacy fixture negative control, UAM rename/isolation audits, git-patch safety, diagnostics
  enabled/disabled, source contracts) and docs;
  `ad84bf64` SDL2 parent include + devkitPro link-root propagation for SDK consumers
  (minimal `tests/switch_minimal/lus_switch_minimal.elf` links).
- **SSSV-NX migration:** pin `ad84bf648740424c1d9a254ad49aaee419015ea1` in
  `switch/native/pins.cmake`; direct `add_subdirectory` of the clean pinned checkout; removed all
  active SDK patch application/staging (`stage_lus.py`, `stage_imgui.py`, `patches/`, Annex K
  header), removed MSYS2 sh/awk/grep guard and consumer SDK build workarounds; added diagnostic
  bridge `switch/native/src/lus_diag_bridge.{h,cpp}` compiled only in diagnostic builds mapping
  all 28 generic SDK stages to existing SSSV snapshot slots/owners and three trace prefixes;
  `lus_platform.cpp` registers/unregisters callbacks under diagnostic guard; `gfx_submit.cpp`
  toggles first-overlay-2-job trace through the bridge. Consumer tests `test_sdk_consumer.py`
  and updated `test_snapshot_contract.py`; generic SDK tests moved to the SDK fork;
  `build_native.ps1` drops SDK/ImGui stage and MSYS2 options.
- **Verification:** native Python discovery **172 tests OK**; HIL offline **148 tests OK**;
  `switch_hil.py self-check` **37/37 PASS**; hygiene `HYGIENE PASS references=0 broken_links=0`.
  SDK fork host tests: `python -m unittest discover -s tests/tools` OK (real-object UAM rename
  matches baseline rename list SHA-256 `59881670...`; UAM audit real build PASS; git-patch safety),
  `python tests/run_render_diagnostics_test.py` PASS (17 checks + disabled no-string variant),
  `python tests/run_render_semantics_host_test.py` PASS (253/0) + legacy fixture negative control
  7/0. Standalone SDK Switch build PASS (473 steps) and minimal consumer link PASS.
- **Fresh production candidate** `out/native/build-m04a-sdkfork-s40` (build ID
  `sssv-nx-20261216-s40-sdkfork`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, fresh game stage
  `out/native/staged/sssv-sdkfork-s40`, build log `out/native/evidence/session40/build-prod.log`,
  rc=0, 1325 steps): NRO
  `2160BB651218D36BE5E8FE585C1323E755F40E8E33EDEB783E183FA067512148` (13,544,715 B), ELF
  `664131B2A7FD012BF444F851BAF017E35DA27E114BE4B2F5ABEADA4CB40716DA` (33,896,640 B), map
  `E3FF7EC04EA0684CBB84BA5874187D51CFAF30EBF711316C796B08BD13435D91` (16,479,150 B), NACP
  `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88`.
  Audits: `audit_link` PASS bytes=16289140; UAM isolation PASS 13/0 (3,630 renames, 696/696 groups,
  DominatorTree slots 0x771910/0x771930, Function dtor 0x6f7e40, trace markers absent);
  `audit_artifact --profile full-native` PASS errors=0 `nro_bytes=13544715 mapped=0x116d000
  rela=638 relr_entries=984 relr_targets=32737`; `nm -u` 0; no diagnostic marker strings in ELF;
  SDK checkout clean at pin after build.
- **Hardware parity (non-restarting, D-79):** preflight `ready`
  `recovery-20261216-211241-h6x6` ok=true canTransfer=true state=sphaira-visible uptime=196,397 s
  battery 99%. One bounded `production_run.py` run `nxlink-20261216-s40-sdkfork` deployed candidate
  to canonical `/switch/sssv-game/sssv-nx.nro` (on-card/local SHA matched; args `--seconds=120
  --stall-seconds=30`; elapsed 126,735.03 ms; nxlink exit 0): **PASS**, `RESULT: PASS`,
  `APP_EXIT=clean`, inputCleared=true, no timeout/crash/fatal/restart; 6,383 presented frames,
  0 failed; PRECHECK PASS `frames_run=8215 game_frames=6383 dma=0 rom=0`; `observerComplete=true`,
  `finalLogIdentityValid=true`, `missingStages=[]`. Six sceneVerified captures: trademark 173,290 B
  `9EF35451...018D` byte-identical S39; overlay2_intro 41,024 B `2EE476FC...77EB` timing phase;
  post_intro 40,556 B `01619D3D...FCCD` byte-identical; newscaster 99,502 B `6814914C...7FAB`
  byte-identical; title_screen 122,738 B `B6ECF29E...E58F` timing phase; press_start 120,656 B
  `76F44243...258F` byte-identical. `native-diag.log` 3,708 B SHA
  `2A9237870AC4980FBDAE613106109BE650FEB6F5E69254D8EB8036FEC283D9EF`. Non-restarting restore
  `recovery-20261216-211513-w0nx` ok=true ready=true canTransfer=true state=netloader-ready
  screen=home inputCleared=true uptime=196,549 s continuous (no restart). Evidence:
  `out/native/evidence/session40/` and raw run `out/hil/runs/nxlink-20261216-s40-sdkfork/`.
- **Remaining RDP findings (separate future SDK commits, after parity):** (A) first-cycle alpha
  elimination in `GenerateCC` when cycle 2 does not consume combined alpha but alpha compare does;
  (B) two-cycle alpha compare must use first-cycle alpha reference while preserving cycle-2
  color/alpha output; (C) alpha dither must be random-threshold rejection, not multiply; (D)
  distinguish actual alpha compare mode from `CVG_X_ALPHA`, `ALPHA_CVG_SEL`, coverage rejection and
  GPU blending (do not force threshold when `G_AC_NONE`). References: parallel-rdp
  `combiner.h`/`shading.h` @ `1cecd042...`; RT64 `rt64_color_combiner.h`/`RasterPS.hlsl` @
  `d9817c68...`; SSSV call sites `overlay2_7558F0.c`, `dynamic_tail.c`, `ui_main_menu.c`.
  Add real combiner-generation RED regression tests before fixes; preserve migration parity commit
  separation. Also remaining: SDK diagnostic build verification on target bridge; publication of SDK
  commits not authorized; human visual/N08 acceptance NOT VERIFIED; R64/R65 remain open.
- **Open:** no push/release/milestone closure; console left verified netloader-ready. Next action
  below.

## Next action (one)

Implement the four independently verified RDP correctness findings A-D in the
`Hellsing/libultraship-nx` SDK fork as separate commits with real combiner-generation RED tests
and GREEN fixes: preserve first-cycle alpha in `Interpreter::GenerateCC` when `G_AC_THRESHOLD`/
`G_AC_DITHER` is active in 2-cycle mode; capture first-cycle alpha reference in the four shader
templates for two-cycle alpha compare; change `G_AC_DITHER` to random-threshold fragment rejection
using the existing `random()` noise facility; split `n64_derive_rdp_state` flags for actual
alpha-compare mode vs `CVG_X_ALPHA`/`ALPHA_CVG_SEL`/coverage rejection/GPU blending without forcing
threshold under `G_AC_NONE`. Verify host SDK tests (including real Prism generation),
standalone SDK builds, then update the SSSV-NX pin if appropriate. Do not restart the console
(D-79).

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh, explicit owner
instruction for that restart (D-79). Unreadable/unknown screens are not authorization. Automatic
readiness/recovery/restore paths fail closed; manual restart requires BOTH confirmation and
explicit `owner_authorized`. Owner follow-up permits closing a hung foreground NRO via the
verified non-restarting `close-app` path.

## Control-plane rules (binding)

- Never restart the console without fresh explicit owner instruction; no automatic reboot path.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native nxlink, bounded
  watchdog, input cleanup. No firmware, bootloader, NAND, sysmodule, clock or HIL-permission change.
- Game builds deploy only to `/switch/sssv-game/sssv-nx.nro`; probe fixtures stay under
  `/switch/sssvnx-*`.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not re-probe.
- Preserve initial 404/stale distinctions and read approved paths under lock after closure.
- Diagnostics may be read-only under lock; no ROM/save transfer.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries, ROMs, assets,
  saves and credentials stay local.
