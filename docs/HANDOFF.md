# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 40 final (2026-12-16 UTC): completed the SDK fork migration, implemented the four
follow-up RDP alpha/coverage fixes and diagnostics hardening through independent RED/GREEN SDK
commits, raised the SSSV-NX pin to the final fork commit, and validated the final candidate on
host and hardware without restarting the console. Starting HEAD was
`21bf676d843b0fd183c9f7bae32498c8e7da15a0`; Session-39 baseline artifacts were re-verified
unchanged at the end (NRO
`17B8D8B6CDABB785A9C7B83D3E82E55411382B48C189BF3925565F8FF8508CB0`, 13,548,811 B; ELF
`47C3ABF7...5AEDAA6`; map `9848EAA9...4FA3D`; NACP `DDAD6FCA...5ED88`).

### SDK fork (`Hellsing/libultraship-nx`, branch `switch`)

Separate local checkout: `..\sssv-native\libultraship-nx-fork`; remotes `origin =
https://github.com/Hellsing/libultraship-nx.git`, `upstream =
https://github.com/MintCarasique/libultraship-nx.git`; upstream base
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`. 19 commits above the upstream base are pushed to
`origin/switch` at `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec`; a fresh clone was verified at the
pinned revision (SDK tools 21 OK, render semantics 370/0).

- Migration commits 1-7: `386cb9e3` portable UAM private-symbol/COMDAT rename generator;
  `1b737a56` OpenGL template LF normalization; `95273da2` Fast3D prim-depth/alpha-cutoff
  corrections; `e48720dd` generic optional `LUS_ENABLE_RENDER_DIAGNOSTICS` hooks (default OFF,
  bounded 4,096/channel); `c8c7cd7b` SDK-owned Switch build/dependency compatibility;
  `fdf072d6` standalone SDK tests/docs/minimal consumer; `ad84bf64` SDL2/devkitPro link-root
  propagation.
- RDP follow-up: `f62622cb` extract pure combiner generation (`include/fast/combiner_generation.h`,
  `src/fast/combiner_generation.cpp`, `CONFIGURE_DEPENDS`, preserved `union Gfx` forward
  declaration) for real host tests; four independent RED/GREEN pairs:
  - A first-cycle alpha: `03bb19bb` RED (`FIRST-CYCLE alpha` tests fail 4/265) ->
    `a18373b4` GREEN (`265/0`) preserves cycle-0 alpha when 2-cycle `AC_THRESHOLD`/`AC_DITHER`
    is active.
  - B cycle-0 compare reference: `d47afe45` RED (`309` checks, `89` failures) ->
    `d401a5b8` GREEN (`309/0`) captures wrapped/clamped cycle-0 alpha into `alpha_compare` in all
    four templates and compares against it while preserving final-cycle output.
  - C dither + OpenGL uniforms: `a3e0f4bb` RED (`341` checks, `16` failures) ->
    `31a98782` GREEN (`341/0`) replaces dither alpha multiply with random-threshold fragment
    discard and refreshes OpenGL `frame_count`/`noise_scale` per draw.
  - D coverage separation: `f760ea11` RED (`370` checks, `16` failures) ->
    `d4198518` GREEN (`370/0`) adds `N64AlphaCompare` (None=0, Threshold=1, Dither=3) and
    separate `coverage_modulation` (`CVG_X_ALPHA`), `alpha_coverage_select` (`ALPHA_CVG_SEL`),
    `aa_coverage` (`AA_EN`); stops forcing `alpha_threshold` for `CVG_X_ALPHA` + XLU with
    `G_AC_NONE`.
- Diagnostics hardening: `2b11a199` RED (disabled API link failure; PUBLIC-definition contract
  fail) -> `894fb788` GREEN (inline inert OFF API, PUBLIC compile definition when ON, documented
  callback-lifetime caveat, disabled trace bookkeeping compiled out).
- Docs/portability: `ebc73baf` (final pin) documents RDP/coverage semantics and limitations,
  makes the host test runner POSIX-capable, selects the devkitA64 executable suffix per host,
  fixes the `cmake/Platform/NintendoSwitch.cmake` path case and refreshes DX11 comments.
- Final-pin SDK tests: `python -m unittest discover -s tests/tools` -> **21 tests OK**
  (2 optional real-object skips); `run_render_diagnostics_test.py` -> enabled **17/0**, OFF
  variant no-symbol/inert-API PASS; `run_render_semantics_host_test.py` -> **370 checks, 0
  failures**, legacy negative control **7/0**; standalone Switch library build and minimal
  consumer link `build/switch-minimal/lus_switch_minimal.elf` PASS.
- Pin verification (`switch/native/pins.cmake`) now rejects staged or unstaged changes against
  `HEAD` (`git diff --ignore-cr-at-eol HEAD --quiet`) and any untracked non-ignored file
  (`git status --porcelain --untracked-files=all`); `test_sdk_consumer.py` mirrors this and no
  longer skips when the fork checkout is absent.

### SSSV-NX consumer state

`switch/native/pins.cmake` pins
`ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` (`SSSVNX_LUS_PIN`; upstream base `90af8e5...`).
SSSV-NX consumes the SDK directly by `add_subdirectory(..., EXCLUDE_FROM_ALL)`, applies no SDK
patches and performs no SDK/ImGui staging. Retired consumer files (`stage_lus.py`,
`stage_imgui.py`, `patches/*`, `compat/annex_k.h`, old patch tests) are absent. The
diagnostic-only consumer bridge (`switch/native/src/lus_diag_bridge.{h,cpp}`) maps all 28 generic
SDK stages to existing SSSV snapshot slots/owners and the three trace prefixes; production
compiles it out. `test_sdk_consumer.py` and `test_snapshot_contract.py` cover pin/no-staging,
bridge mapping and strict clean checks. Host-side scripts that consume the SDK now point at the
fork pin read from `pins.cmake` (`build_gu_compat_host_test.py`,
`build_lookat_pointer_host_test.py`, `build_mtx_layout_host_test.py`,
`test_crash_log_gate_contract.py`). `README.md`, `docs/README.md`, `docs/deps.lock.md`,
`docs/licensing/position.md` and `switch/native/tests/README.md` were updated for the fork and
retired ImGui workaround.

### Final build, audit and hardware evidence

- Production candidate `out/native/build-m04a-sdkfinal-s42` (build ID
  `sssv-nx-20261216-s42-sdkfinal`, `DIAGNOSTIC=OFF`, `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`,
  fresh stage `out/native/staged/sssv-sdkfinal-s42`): NRO
  `0F798824D2C53E32B6DD0684F9FB3763D479BE50318738F8689E64E9FFD34C0B` (13,544,715 B), ELF
  `7E540D0ED22CD3EBAB2CC429FDF0C7E4472AB419014A298E3DC68817FAB7177A` (33,897,144 B), map
  `8920339D4450FC740962186E40AEE503F2CE317835787985D937E5F0F641958D` (16,479,441 B), NACP
  `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88`.
  Build's `audit_link` PASS `bytes=16289429`; UAM isolation PASS `checks=13 failures=0`
  (3,630 renames, 696/696 groups, DominatorTree slots `0x771650`/`0x771670`, Function destructor
  `0x6f7b80`, trace markers absent); `audit_artifact.py --profile full-native` PASS `errors=0
  nro_bytes=13544715 mapped=0x116d000 rela=638 relr_entries=984 relr_targets=32737`; `nm -u`
  empty; production ELF contains none of `SSSV_NATIVE_SHADER_TRACE`, `INTERP_TRACE`, `DK_TRACE`,
  `SNAP_STAGE`, `sssv_native_diag_lus_stage`, `LUS_ENABLE_RENDER_DIAGNOSTICS`,
  `RenderDiagTraceMessage`.
- Diagnostic candidate `out/native/build-m04a-diag-sdkfinal-s42` (`...-s42-sdkfinal-diag`):
  build PASS with `audit_link bytes=16331520`; UAM isolation PASS 13/0 and diagnostic markers
  present; `audit_artifact` PASS `errors=0 nro_bytes=13589771 mapped=0x1179000 rela=638
  relr=984/32743`; linked SDK symbols `Fast::SetRenderDiagnostics`,
  `Fast::SetRenderDiagChannelEnabled` and consumer `sssv_native_diag_lus_stage` present.
- Hardware (bounded, non-restarting, D-79): preflight `ready --no-reboot --timeout 180`
  `recovery-20261216-223842-8xrs` (`ok=true`, `canTransfer=true`, `state=sphaira-visible`,
  `screen=sphaira`, uptime 201,558 s). One `production_run.py` run
  `nxlink-20261216-s42-sdkfinal`, canonical `/switch/sssv-game/sssv-nx.nro`, on-card/local SHA
  matched `0F798824...34C0B`, args `--seconds=120 --stall-seconds=30`, elapsed **125,378.76
  ms**, nxlink exit 0, `timedOut=false`, `processLeaked=false`, **PASS**, `RESULT: PASS`,
  `APP_EXIT=clean`, `inputCleared=true`, no crash/fatal/restart. `SSSV_NATIVE_GFX_REPORT
  accepted=6386 translated=6386 executed=6386 presented=6386 dropped=0 rejected=0 failed=0`;
  `PRECHECK PASS frames_run=8218 game_frames=6386 dma=0 rom=0`; observer
  `observerComplete=true`, `finalLogIdentityValid=true`, `missingStages=[]`,
  `finalSceneAnomalies=[]`; six sceneVerified captures:
  trademark frame 1, 173,290 B `9EF35451...BE018D`; overlay2_intro frame 263, 76,760 B
  `1CC4A1D0...D6CB5D`; post_intro frame 2987, 493,853 B `490B2C27...CFACFE`; newscaster
  frame 3423, 99,619 B `3542EB0A...5E0E3E`; title_screen frame 1102, 121,974 B
  `57D271C2...99994C`; press_start frame 1102, 119,663 B `229AD7DB...62EF85`. These capture
  bytes/hashes differ from the migration-pin parity run because the RDP alpha fixes change
  fragment output; observer scene verification and frame/exit checks passed, while human
  visual/N08 acceptance remains NOT VERIFIED. `native-diag.log` 3,711 B SHA
  `1DE6E4AE39E44A58867461A35A24F8193F9C72E85033331A157003D27FADF649`, verdict PASS.
  Non-restarting restore `recovery-20261216-224055-n175`: `ok=true`, `state=netloader-ready`,
  `screen=home`, `inputCleared=true`, `restartAuthorized=false`, uptime 201,691 s continuous.
- Offline SSSV checks: native Python discovery **172 tests OK**; HIL offline **148 tests OK**;
  `switch_hil.py self-check` **37/37**; hygiene **PASS references=0 broken_links=0**; host GU
  compat **62/0 + 178/0 + 29/0 (MSVC/UBSan)**, LookAt **45/0**, matrix layout **295/0**.
- Evidence: `out/native/evidence/session40/` (including `sdk-rdp-{A,B,C,D}-{red,green}.txt`,
  `sdk-diag-api-*`, `sdk-*-final.txt`, `sdkfinal-artifact-identities.json`, final logs) and raw
  runs `out/hil/runs/nxlink-20261216-s42-sdkfinal/`, `out/hil/runs/nxlink-20261216-s40-sdkfork/`.

### Independent review status

Initial read-only ECC agents: `cpp-reviewer` APPROVE with medium findings; `architect`,
`code-reviewer`, `tdd-guide`, `security-reviewer` REQUEST CHANGES on docs/pin strictness,
portability, TDD history/assertions and stale references. Their findings were addressed in the
clean history above (strict clean pin, `CONFIGURE_DEPENDS`, independent RED/GREEN commits,
stronger runtime/SFINAE checks, OpenGL per-draw uniforms, diagnostics API hardening, accurate
docs, fork-pin host tests, POSIX runner/toolchain suffix), then re-reviewed before this handoff.
Final verdicts and remaining residual findings are recorded in
`out/native/evidence/session40/reviews-final.md`.

### Remaining limits / open items

- **Publication complete:** under owner standing push authorization (2026-12-17), all 19 SDK
  fork commits were pushed to `origin/switch` at `ebc73bafaa2d0db882be5a9da3d30d8d76f079ec` and
  SSSV-NX `main` was pushed to `origin/main`; fresh-clone verification passed. No release or
  milestone closure was performed.
- **Residual integration coupling:** SSSV-NX still applies 11 `os*` -> `lus_os*` compile
  definitions to the `libultraship` target (`switch/native/CMakeLists.txt`) to keep libultra
  service names from colliding with the game compat layer. This is a documented consumer build
  contract, not an SDK source edit; moving it into an SDK option remains future cleanup.
- **POSIX SDK build/test NOT PERFORMED:** the final tree makes the test runner and devkitA64
  toolchain suffix host-aware, but only Windows/WSL execution was verified in session 40.
- GPU shader execution/readback was not performed; host tests process templates structurally
  with real Prism and test real combiner-generation matrices. Fast3D still has no per-pixel
  coverage buffer, non-blended `CVG_X_ALPHA` keeps the legacy 0.19 approximation, and the
  two-cycle compare clamp range (`[-0.51, 1.51]`) differs from cycle-1 `SHADER_COMBINED` wrap
  (`[-1.01, 1.01]`) as documented in the SDK docs.
- Human visual/N08 acceptance is **NOT VERIFIED**; N08 remains open. R56/R59/R60 remain open;
  R64 is reduced to residual GPU/compile/coverage approximations rather than the fixed
  compare/dither/coverage state defects; R65 2D/3D aspect needs an owner policy decision.
- `docs/progress` next action is named-human visual/N08 review of the final captures; do not
  restart the console under D-79.

## Next action (one)

Obtain named-human visual/N08 acceptance of the six final-pin captures from
`out/hil/runs/nxlink-20261216-s42-sdkfinal/`, with attention to the changed `post_intro` and
`overlay2_intro` output produced by the RDP alpha fixes. Do not restart the console (D-79).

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
- Pushing to existing remotes is pre-authorized by owner standing instruction (2026-12-17); no
  release. Public source only (D-14). Raw logs, captures, binaries, ROMs, assets, saves and
  credentials stay local.
