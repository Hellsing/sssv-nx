# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 39 (2026-12-16 UTC): evidence-driven transparency/rendering correctness; host TDD,
fresh production candidate, and one bounded hardware run; no restart. Starting HEAD
`f33f05bfa8dde01f6535e141a658bf84773d7ede` clean; pins clean and unchanged
(`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`); baseline NRO
`6118FA91C62E0C4574CA2C02A4A7D2891AE69FB09DEEA50BE2D684EF99F88911` and Session-38 evidence
re-verified unchanged.

- **Research (read-only, investigations A–E under `out/native/evidence/session39/research/`):**
  A verified exact N64 RDP title/post-intro state, alpha compare `>= blend_color.a` and prim-depth
  semantics; B traced the complete Fast3D alpha path and source-confirmed alpha/threshold/blend
  coupling; C audited translator/texture/asset integrity and the zero glyph-width stub; D verified
  upstream solutions/licensing (parallel-rdp and RT64 MIT; no upstream LUS fix; no unlicensed code
  copied); E verified Session-38 raw artifacts and identified the visual defects (missing title
  starfield, collapsed PRESS START, post-intro opaque black cutout boxes; confirmed 2D/3D aspect
  mix as a separate unresolved issue; trademark/newscaster faithful).
- **Confirmed root causes fixed:**
  1. **Title background / prim depth:** `space_background` prim depth `0xFFFF` masked to `0x7FFF`
     was normalized by `32767.0f` to `1.0`, equal to the deko3d depth clear; strict-less depth
     rejected every background fragment (logo `0xFDE8` passed). Fix: normalizes 15-bit depth by
     `32768.0f` and flushes queued triangles before changing prim depth/blend-alpha state (guarded
     on actual change).
  2. **Alpha-cutout coupling (`G_AC_THRESHOLD`):** under `G_RM_OPA_SURF` `use_alpha=false` compiled
     out the threshold branch so transparent RGBA16 texels wrote opaque black boxes; threshold was
     hardcoded `8/256`/`0.19` instead of the actual `blend_color.a`, and alpha computation was tied
     to GPU blending. Fix: independent alpha computation vs `BLEND_ENABLE`/`SetUseAlpha`; dynamic
     `blend_color.a/255` per-draw uniform across deko3d/OpenGL/DX11/Metal; threshold evaluated
     before TEX_EDGE clamp; non-blended `CVG_X_ALPHA` TEX_EDGE keeps its cutout (including
     threshold 0), while blended XLU keeps alpha for blending; shader key bit layout updated
     (`BLEND_ENABLE` bit 17, `SHADER_ID_SHIFT=18`, `uint64_t ShaderIdUnmask`), `key.shader_id=0`,
     cache tag bumped.
  3. **PRESS START glyph widths:** `libultra_native_extra.c` zero-filled `D_80154370[0x100]` was
     replaced by a staged 400-byte `D_80154370` generated from pinned `asm/data/2FA70.data.s`
     (strict validated, optional ROM-slice verified) via `switch/native/tools/gen_glyph_widths.py`
     and wired into staging/CMake; no ROM-derived data is committed.
- **Implementation/staging:** new checked-in LF
  `switch/native/patches/lus-native-render-fix.patch` (SHA-256
  `48bd62f2d84bf7387abb2f18ae0ec3b3152c5c87d464618a50028a9165089ef9`, 16 targets including
  `include/fast/n64_rdp.h`); diagnostic `lus-native-shader-trace.patch` regenerated stacked on
  the render-patched files (SHA `63f0e639...7b3`). `stage_lus.py` applies isolation+render
  production or stacked trace diagnostic, verifies exact per-profile 17/18-file SHA-256 maps and
  markers, fails closed on dirty trees, and normalizes CRLF bytes only for pinned patch targets
  (OpenGL template) in the disposable clone. No pinned checkout modifications.
- **TDD/verification:** RED `634aec5` (28 tests: failures=19 errors=2; host missing render patch
  rc=1; verified in detached worktree) → GREEN `1d2b06c`; host regression compiles real patched
  `n64_rdp.h` and runs real Prism on all four real templates: `RESULT: PASS checks=253
  failures=0`, negative control on pinned templates `NEGATIVE_CONTROL: PASS checks=7 failures=0`.
  Full native Python discovery **189 tests OK**; 21 existing host executables all PASS
  (failures=0); HIL offline **148 tests OK**; `switch_hil.py self-check` **37/37 PASS**. TDD
  evidence `out/native/evidence/session39/tdd-evidence.md`; raw outputs under
  `out/native/evidence/session39/`.
- **Review verdicts:** `code-reviewer` APPROVE on code with docs/commit gates addressed;
  `cpp-reviewer` initial REQUEST CHANGES (HIGH TEX_EDGE/threshold-0 plus ShaderIdUnmask/flush/
  init/OGL/ROM-literal items) resolved, final re-review APPROVE; `tdd-guide` initial REQUEST
  CHANGES (assertion/ordering/gap items) resolved, final re-review APPROVE. Substantiated
  findings were fixed; remaining approximations are recorded in R64/R65.
- **Fresh production candidate** `out/native/build-m04a-renderfix2-s39` (build ID
  `sssv-nx-20261216-s39-renderfix2`, DIAGNOSTIC=OFF, LINK_GAME=ON, OVERLAY2_LINKED=ON, fresh
  isolated stages `sssv-renderfix2-s39` / `lus-staged-renderfix2-s39` /
  `imgui-staged-renderfix2-s39`):
  - NRO `17B8D8B6CDABB785A9C7B83D3E82E55411382B48C189BF3925565F8FF8508CB0` (13,548,811 B)
  - ELF `47C3ABF7866E4F0CA63159CABD25E975C456432DC2C5D671BAE47151B5AEDAA6` (33,902,720 B)
  - map `9848EAA931F48265430A1C230241853EC39F42B30BE703F555A880CA64A4FA3D` (16,478,831 B)
  - NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88`
  - build log `out/native/evidence/session39/build2.log` 191,148,590 B SHA
    `0ED495DF0DB3A7D15B6F0D5FAEF08571EA7A07962A3B43BB6813739B1785956D`
  - audits: `audit_link` PASS bytes=16,288,827; UAM isolation 13/0 (trace markers absent);
    `audit_artifact --profile full-native` PASS errors=0 `nro_bytes=13548811 mapped=0x116e000
    rela=638 relr_entries=984 relr_targets=32737`; `nm -u` 0; ELF `D_80154370` size `0x190`;
    built-in deko3d template contains dynamic threshold before 0.19 edge clamp.
- **Hardware validation (non-restarting, D-79):** preflight `ready`
  `recovery-20261216-195236-kr8c` ok=true canTransfer=true state=netloader-ready FW 22.5.0 /
  AMS 1.12.2 / sys-autopilot 1.6.0, uptime 191,592 s continuous. One bounded
  `production_run.py` run `nxlink-20261216-s39-renderfix` deployed the candidate to canonical
  `/switch/sssv-game/sssv-nx.nro` (on-card SHA matched local), args `--seconds=120
  --stall-seconds=30`, timeout 150 s: elapsed 126,616.57 ms, nxlink exit 0, **PASS**,
  `RESULT: PASS`, `APP_EXIT=clean`, inputCleared=true, no timeout/crash/fatal/restart; 6,290
  presented frames, 0 failed; PRECHECK PASS `frames_run=8083 game_frames=6290 dma=0 rom=0`;
  `observerComplete=true`, `finalLogIdentityValid=true`, `missingStages=[]`; all six
  sceneVerified captures: trademark 173,290 B `9EF35451...018D` (byte-identical S38),
  overlay2_intro 70,360 B `F0004C97...D845` (colored timing phase), post_intro 40,556 B
  `01619D3D...FCCD`, newscaster 99,502 B `6814914C...7FAB`, title_screen 122,631 B
  `22C6E289...3018`, press_start 120,656 B `76F44243...258F`.
  - **Pixel evidence:** post_intro CH0 region black 80.1%→0.1%, gray 0→80.9%, green 13.9%
    unchanged; lower volume bar black 99.7%→0.0%, green column runs 1→29 (all earlier
    bars/dots preserved); title non-black 15.62%→60.91%, top starfield strip 0→25.6%;
    PRESS START lower yellow text bbox x640..666 single blob→x490..789 (1831 px, readable
    separate runs); trademark byte-identical; newscaster bounds/mean/art stats preserved.
  - Non-restarting `netloader --restore` `recovery-20261216-195452-3v7i` returned ok=true
    state=netloader-ready screen=home inputCleared=true, uptime 191,728 s continuous (no restart).
  - Human visual/N08 acceptance **NOT VERIFIED** (no named human observer). `overlay2_intro`
    timing/phase reference remains unresolved; 2D/3D aspect mismatch (R65) remains separate;
    R64 lists remaining 2-cycle/dither/coverage/DX11-Metal-compile approximations.
  - Evidence: `out/native/evidence/session39/` (hardware/ captures/logs, `final-evidence.txt`,
    `pixel-analysis.txt`, `tdd-evidence.md`, research A–E, build/audit outputs) and raw run
    `out/hil/runs/nxlink-20261216-s39-renderfix/`. No push/release/milestone closure.

## Next action (one)

After this session, implement the remaining 2-cycle RDP alpha semantics in Fast3D: capture the
alpha-compare reference after cycle 0 (with `CVG_X_ALPHA`/`ALPHA_CVG_SEL` coverage modulation) and
replace `G_AC_DITHER`'s noise multiply with the hardware random-threshold compare, using
parallel-rdp `shaders/combiner.h`/`shading.h`, RT64 `RasterPS.hlsl`/`rt64_color_combiner.h`, and
SSSV call sites `overlay2_7558F0.c` / `dynamic_tail.c` / `ui_main_menu.c` as references; add
deterministic host fixtures (cycle-0 vs final-cycle alpha, dither threshold) with a negative
control, pass all existing suites/audits, then validate in one bounded hardware run. This is the
highest-priority remaining transparency correctness gap (R64); the 2D/3D aspect transform (R65)
requires an owner output-aspect policy decision first. Do not restart the console (D-79).

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh, explicit owner
instruction for that restart (D-79). Unreadable/unknown screens are not authorization. Automatic
readiness/recovery/restore paths fail closed; manual restart requires BOTH confirmation and
explicit `owner_authorized`. Owner follow-up permits closing a hung foreground NRO via the
verified non-restarting `close-app` path. Never bypass close-app gates with blind input.

## Control-plane rules (binding)

- Never restart the console without fresh explicit owner instruction; no automatic reboot path.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native nxlink, bounded
  watchdog, isolated save, input cleanup. No firmware, bootloader, NAND, sysmodule, clock or
  HIL-permission change. Never transfer ROMs/saves/ROM-derived data through HIL; metadata-only
  `hash_file` under lock is permitted.
- Game builds deploy only to `/switch/sssv-game/sssv-nx.nro`; do not use per-run game NRO names
  or the retired `sssvnx-game` folder. Probe fixtures stay under `/switch/sssvnx-*`.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not re-probe: run
  `nxlink-run` without `--ensure`.
- Diagnostics may be HTTP 404 immediately and become readable later; preserve initial
  404/stale distinctions and re-read approved paths under `hil.device_lock` after closure.
- `--no-restore` skips netloader restoration/post-exit capture but still cleans input; clean FAIL
  teardown prints `SSSV_NATIVE_APP_EXIT status=clean`; exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce`/transport errors are not foreground/sleep proof and never authorize restart. If the
  screen is `unknown`, stop device actions.
- The running MCP adapter may lag behind source commits; use fresh CLI processes for
  state-changing recovery until its operator restarts it.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries, ROMs, assets,
  saves and credentials stay local.
- Evidence from session 39 is under `out/native/evidence/session39/`; raw hardware run is
  `out/hil/runs/nxlink-20261216-s39-renderfix/`. The final candidate build tree is
  `out/native/build-m04a-renderfix2-s39/`; baseline build tree remains `out/native/build-sssv-nx/`.
