# SSSVRecomp-NX — documentation index

A native Nintendo Switch port of *Silicon Valley* (N64, US 1.0). Since ADR 0004
the production path compiles the original game C from the pinned `mkst/sssv`
checkout for ARM64 Horizon OS and hosts it on `MintCarasique/libultraship-nx`.
The earlier Recompile artifact is retained as a frozen legacy target and
regression oracle.

**Current state: M04A ACTIVE (production native source route, opened 2026-12-13); M03 DONE; M04 ACTIVE for the legacy Recompile artifact.** The devkitPro toolchain is installed. The US 1.0 ROM is verified locally under `rom/` (XXH3-64 `912a068aadb0d0c5`) and is gitignored. The native route has host-complete N03 and N04 asset/address closure (overlay-2 still open) and a 200-check Sprite2D translator proof; the frozen NRO `300EDE65...5EBE` is audited and linked. One bounded title-only run on 2026-12-14 launched the NRO (owner-observed) but produced no `SSSV_NATIVE_BOOT`/`RUN_ID` and stayed on a black screen; no frame or title is claimed. The old 5.65 MB transfer-limit reading is retired. No game code is committed in this tree.

---

## Start here

| File | Purpose |
|---|---|
| **[PROGRESS.md](PROGRESS.md)** | **The authoritative pointer.** Current milestone, current task, next action, blockers |
| [HANDOFF.md](HANDOFF.md) | Session resume brief — what the last session did |
| [milestones/index.md](milestones/index.md) | State table for M00–M11 |
| [PROJECT.md](PROJECT.md) | Scope, non-goals, hard constraints |

`AGENTS.md` at the repository root carries the operational rules. Read it before changing anything.

---

## Reference documents

| Document | Task | Establishes |
|---|---|---|
| [adr/0001-target-architecture.md](adr/0001-target-architecture.md) | M0-1 | Renderer decision: RT64 `9166076` on `plume`/`plume_deko3d`. Alternatives and revisit triggers |
| [deps.lock.md](deps.lock.md) | M0-2 | Every pinned commit, the `.gitmodules` correction, and §6 re-verification recipe |
| [licensing/position.md](licensing/position.md) | M0-3 | The "no license" finding, GPL-2/GPL-3 conflict, distribution policy, permission-request draft |
| [baseline-desktop.md](baseline-desktop.md) | M0-4 | Reproducible desktop build procedure — requires a ROM |
| [renderer/audit.md](renderer/audit.md) | M0-5 | What SSSV needs from a renderer; S2DEX capability matrix; opcode measurement plan |
| [renderer/shader-variants.md](renderer/shader-variants.md) | M0-6 | **Revised.** RT64 shader pipeline on deko3d — now a performance risk, not a feasibility risk |
| [env-setup.md](env-setup.md) | M0-7/8 | Windows host install plan |
| [MASTER_PLAN.md](MASTER_PLAN.md) | — | M00–M11 roadmap, dependency graph, gates |
| [RISKS.md](RISKS.md) | — | R1–R16 register |

Load these on demand. `PROGRESS.md` is enough to start a session.

---

## The four findings that shape the project

1. **`SSSV_Recomp` has no license.** No rights granted. Nothing may be published until the maintainer replies. Blocks M11 only.
2. **GLideN64 is GPL-2.0-only** and cannot share a binary with the GPL-3.0 runtime. The DK64 and Mega Man 64 Switch ports are themselves undistributable.
3. **`RaceWave46-Switch` contains no source.** The reusable deko3d work is the MIT `plume_deko3d` from `sa2-nx`.
4. **The pinned RT64 is a fork** (`Cellenseres/rt64` @ `9166076`), not upstream `main`. Upstream carries a *different* S2DEX implementation. `.gitmodules` names the wrong repository.

### And one that removes a blocker

RT64's raster path has an **uber-shader mode** that needs no runtime shader compilation and uses a fixed, small pipeline set. The "shader permutation explosion" risk was based on a Windows-only path the port never reaches. The remaining risk is *performance*, not feasibility. See [renderer/shader-variants.md](renderer/shader-variants.md).

---

## Facts quick reference

| Fact | Value |
|---|---|
| ROM hash | `0x912A068AADB0D0C5` |
| Internal name | `SILICON VALLEY` |
| RDRAM | 8 MB |
| VI rate | 60 Hz, fixed |
| Graphics path | Native: F3DEX/Sprite2D translation to Fast3D/deko3d. Legacy: RT64 HLE |
| Native game pin | `mkst/sssv` `1ed404c` |
| Native host pin | `libultraship-nx` `90af8e5` |
| Legacy upstream pin | `a4dbfe4` |
| Legacy RT64 pin | `9166076` (fork, not upstream; frozen) |
