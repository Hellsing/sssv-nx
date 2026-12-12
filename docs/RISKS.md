# RISKS — register

Scored `L` (likelihood) × `I` (impact): H / M / L. Critical = blocks the project outright.

| ID | Risk | L | I | Mitigation | Evidence needed to close |
|---|---|---|---|---|---|
| R1 | **`SSSV_Recomp` has no license** → no distribution rights at all | H | **Critical** | **Source** may be public under D-14's bounded scope (docs/tooling/stub/GPL-3.0 patches only). No `SSSV_Recomp` code, no binaries. Draft request in `licensing/position.md` §5 | Written permission on file |
| R2 | **GLideN64 is GPL-2.0-only** → poisons any combined binary | H | **Critical** | MIT renderer chosen; GLideN64 forbidden in artifacts | Artifact audit at M10 |
| R3 | **RT64 shader translation to DKSH** — was framed as an explosion | **L** | M | Revised 2026-12-10: uber-only mode reduces the raster path to a **fixed, small** set of SPIR-V blobs. See `renderer/shader-variants.md` | Count confirmed at M05 |
| R3b | **Uber-only raster is slower than optimized shaders** — replaced R3 as the real renderer risk | M | **H** | Measure frame time at M05; acceptable floor decided before M06 | M05 frame-time data |
| R4 | `plume_deko3d` RHI coverage incomplete | M | H | Third-party MIT, unknown maturity; M03 links early to fail fast. **T04:** compiles against the sa2-nx interface with exit 0; 94/115 virtuals reached, 21 unreachable and not Switch requirements | M03 link + M05 render |
| R5 | RT64 fork drift — pin not on upstream `main` | M | M | Never track upstream; `.gitmodules` repoint planned | Clean-clone test |
| R6 | **`RECOMP_FUNC_WEAK` absent at `ca568b6`** → patch override fails at link | **H** | M | Minimal documented runtime patch; isolate behind a patch queue | Link map shows patched symbol wins |
| R7 | ~~Disk ≈26 GB < 30 GB target~~ → **downgraded 2026-12-10:** measured **125.74 GB free** on C:. Only one local volume; `L:` is a network backup share and cannot host build trees | **L** | L | Re-measure before each install; keep ≥ 20 GB free. M01 installs dependencies only (D-5) | Free-space figure recorded at M01-T01; guardrail maintained |
| R8 | **Build tree inside OneDrive** — accepted risk (D-1) | M | M | Exclude ROM-derived dirs from sync; use short paths; never let generated code upload. Mitigations are procedural, not enforced | Verify no ROM-derived file is synced |
| R9 | Context loss across long sessions | M | M | `PROGRESS.md` + `HANDOFF.md` protocol; progressive doc loading | Fresh-session resume test |
| R10 | **No mechanical state-machine enforcement** — OpenCode cannot gate states | M | M | Procedural via `AGENTS.md` + review | Do **not** claim enforcement exists |
| R11 | `BUILDING.md` missing upstream → desktop procedure is reconstructed | M | M | Resolved at M02: procedure reproduced and corrected; every `VERIFY` resolved | M02 `DONE` 2026-12-10 |
| R12 | ECC commands reference `~/.claude/...` and are inert here | L | L | Use project `HANDOFF.md`; do not modify global ECC | — |
| R13 | Applet vs title mode memory for the `.nro` | M | M | RDRAM is only 8 MB; RT64 caches are the real cost | M04 memory log |
| R14 | `SSSVRecompSyms` / `RecompFrontend` license unknown | M | L | Frontend unused for MVP; syms terms to confirm | License reply |
| R15 | Upstream desktop regression while porting | M | M | Desktop build stays green; never patch upstream silently | CI-equivalent run |
| R16 | **Credential exposure** — credentials live in the environment; transcripts live in OneDrive | M | **H** | Rotate if any log/transcript is shared or exported. Do not paste env dumps; do not name a credential and its status in a public doc (redacted 2026-12-10) | Key rotated or transcripts confirmed local-only |
| R17 | **RT64 has no Switch platform layer** — SDL2 window include, thread `static_assert`, `char8_t`, `zstd` | **H** | **H** | 36 of 86 units fail under correct defines. T05 records a patch set against the MIT pin; full matrix measured before any patch is frozen | T05 matrix: every residual classified and resolved |
| R18 | **Vendored `plume_deko3d` drifts from its origin** — carries another project's inline workarounds (`port 166`, `sasrt-nx`, `banjo-nx`, `checkGuards`, `collectRetired`) | M | M | Accepted by necessity: no alternative backend. Re-vendor deliberately, never cherry-pick silently; record the pin in `deps.lock.md` | A re-vendor is executed and diffed |
| R19 | ~~Patch files and `core.autocrlf=true`~~ — **closed 2026-12-10:** `*.patch` was not pinned to LF, so a Windows checkout rewrote patches to CRLF (`git diff` warned on both). `*.patch eol=lf` added to `.gitattributes` | — | — | **Resolved by pinning**, not by procedure | `git check-attr eol -- docs/m03/patches/*.patch` → `eol: lf` |
| R20 | **uam is not reentrant** — parallel shader compiles corrupt state | M | **H** | Serialise every uam invocation; never raise the shader build to `--parallel` | Build log showing single-threaded uam |
| R21 | **Debug readback exhausts console memory** - a 1280x720x4 readback buffer (3.52 MiB) against ~4 MiB free hangs `Application::end()`; the mapped bytes were zero. T06 rendering evidence uses the owner panel observation and present counters instead | M | **H** | Do not put readback in the production path; keep `--no-readback` as the default for game runs; a smaller/scaled capture needs its own budget, lifetime and synchronization design | No readback buffer in accepted T06 runs; readback attempts frozen as invalid |

---

## Notes on the ones that matter

**R1 + R2 are the only risks that cannot be mitigated by engineering.** Every other row has a technical answer. These two need a human decision from someone else. R1 is now partially accepted: D-14 permits public **source** under a bounded scope, but binaries and any `SSSV_Recomp` code remain blocked.

**R3 was downgraded on 2026-12-10.** The earlier "permutation explosion" framing was based on the optimized per-description shader path. RT64 also ships an *uber-shader* path (`RasterShaderUber`) which is always compiled and always available. Forcing `ubershadersOnly` removes runtime shader compilation entirely. The cost moves from feasibility to performance — which is why R3b now exists and is scored higher.

**R8 is accepted, not solved.** The owner chose to build inside OneDrive. The mitigations listed are procedural habits, not safeguards. The concrete failure mode: OneDrive uploading `RecompiledFuncs/` or `patches.bin` to cloud storage, which is a licensing breach, not just a nuisance.

**R10 is a warning to future agents.** This repo has no hook or CI enforcing transitions. If a future session claims a milestone is enforced or gated mechanically, that claim is false.

---

## Post-T06 persistence addendum (2026-12-12)

| ID | Risk | L | I | Mitigation | Evidence needed to close |
|---|---|---|---|---|---|
| R22 | **Horizon save/config finalization uses `std::filesystem::copy_file`** - libnx leaves `st_dev`/`st_ino` zero, so libstdc++ `equiv_files` returns `EEXIST` before copying; `fchmod` is also ENOSYS | H (before fix) | H | Patch `0004` rotates by rename, validates temp/primary size, preserves the last valid backup, adds short-read fallback and write/close propagation. Final artifact `7D754719...` passes Runtime first/verify and two game runs | Closed for the tested artifact 2026-12-12; re-verify if libnx/libstdc++ or the save path changes |
| R23 | **Desktop save regression not run** for patch `0004` | M | M | The desktop `#else` branch is source-unchanged and the `expected_size` default preserves callers; no desktop binary was rebuilt/run | A desktop save/config/mods smoke test before M04/M05 closure |
| R24 | **Game-progress persistence not demonstrated** - only game-generated save creation and disposable Runtime reload are proven | M | M | M04 input/gameplay work; do not claim game progress until a real save is created and restored | A controller-driven save/reload record |
| R25 | **SSSV caches controller presence once** - `init_controllers()` calls `osContInit` once and gates all later `osContStartReadData` on `gControllerConnected`; a pad absent at that instant leaves "CONTROLLER NOT CONNECTED" with no hotplug recovery | M | **H** | Initialize libnx HID before `recomp::start`; refresh the snapshot in `get_connected_device_info`; document the one-shot limit; do not fabricate presence | **Mitigated on `EC066951...` 2026-12-12:** pattern 1/errno 0, guest `gControllerConnected=1`; hotplug remains untested/not claimed |
| R26 | **HIL virtual controller is lazy** - sys-autopilot attaches its `hiddbg` FullKey virtual pad on the first `/input/*` call, not at sysmodule boot; a HIL-only run could boot with no pad | M | M | Pre-attach with a neutral stick injection before launching the game; verify source/style in the live log; distinguish HIL virtual from physical in evidence | **Mitigated 2026-12-12:** `EC066951...` runs logged `source=handheld+npad1` style `0x3` at init and guest acceptance |
| R27 | **HIL virtual input is not physical-controller validation** | M | M | Record the source/style for every run; use owner observation for physical-controller claims; never transfer an old artifact's observation | A named owner observation on the exact artifact if a physical claim is made |
| R28 | **Title-to-menu progression blocked** - Start/A reach the guest pad, but the game does not enter `gOverlayState=4`; guest polling stops after some transitions | H | **H** | Read-only `gIntroSceneState`/`gIntroTransitionPending` instrumentation and a longer bounded run; inspect the title state machine. Do not patch game state | A confirmed `overlay=4` menu action and a player-controlled level, or the exact localized gate |
