# RISKS — register

Scored `L` (likelihood) × `I` (impact): H / M / L. Critical = blocks the project outright.

| ID | Risk | L | I | Mitigation | Evidence needed to close |
|---|---|---|---|---|---|
| R1 | **`SSSV_Recomp` has no license** → no distribution rights at all | H | **Critical** | **Source** may be public under D-14's bounded scope (docs/tooling/stub/GPL-3.0 patches only). No `SSSV_Recomp` code, no binaries. Draft request in `licensing/position.md` §5 | Written permission on file |
| R2 | **GLideN64 is GPL-2.0-only** → poisons any combined binary | H | **Critical** | MIT renderer chosen; GLideN64 forbidden in artifacts | Artifact audit at M10 |
| R3 | **RT64 shader translation to DKSH** — was framed as an explosion | **L** | M | Revised 2026-12-10: uber-only mode reduces the raster path to a **fixed, small** set of SPIR-V blobs. See `renderer/shader-variants.md` | Count confirmed at M05 |
| R3b | **Uber-only raster is slower than optimized shaders** — replaced R3 as the real renderer risk | M | **H** | Measure frame time at M05; acceptable floor decided before M06 | M05 frame-time data |
| R4 | `plume_deko3d` RHI coverage incomplete | M | H | Third-party MIT, unknown maturity; M03 links early to fail fast | M03 link + M05 render |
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
| R16 | **Credential exposure** — API key present in environment; transcripts live in OneDrive | M | **H** | Rotate key if any log/transcript is shared or exported. Do not paste env dumps | Key rotated or transcripts confirmed local-only |

---

## Notes on the ones that matter

**R1 + R2 are the only risks that cannot be mitigated by engineering.** Every other row has a technical answer. These two need a human decision from someone else. R1 is now partially accepted: D-14 permits public **source** under a bounded scope, but binaries and any `SSSV_Recomp` code remain blocked.

**R3 was downgraded on 2026-12-10.** The earlier "permutation explosion" framing was based on the optimized per-description shader path. RT64 also ships an *uber-shader* path (`RasterShaderUber`) which is always compiled and always available. Forcing `ubershadersOnly` removes runtime shader compilation entirely. The cost moves from feasibility to performance — which is why R3b now exists and is scored higher.

**R8 is accepted, not solved.** The owner chose to build inside OneDrive. The mitigations listed are procedural habits, not safeguards. The concrete failure mode: OneDrive uploading `RecompiledFuncs/` or `patches.bin` to cloud storage, which is a licensing breach, not just a nuisance.

**R10 is a warning to future agents.** This repo has no hook or CI enforcing transitions. If a future session claims a milestone is enforced or gated mechanically, that claim is false.
