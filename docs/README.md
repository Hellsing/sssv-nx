# sssv-nx — documentation index

`sssv-nx` is a native Nintendo Switch port of *Space Station Silicon Valley* (N64, US 1.0).
The production path (ADR 0004) compiles original game C from the pinned `mkst/sssv` checkout for
ARM64 Horizon OS and hosts it on the `Hellsing/libultraship-nx` SDK fork (descended from `MintCarasique/libultraship-nx`). The earlier Recompile artifact
is retained as a frozen legacy target and regression oracle.

**For current state, start with [PROGRESS.md](PROGRESS.md).** This index is a map, not a second
status report. Dated records and the archived `docs/HANDOFF.md` are history, not active
instructions.

---

## Start here (active)

| File | Purpose |
|---|---|
| **[PROGRESS.md](PROGRESS.md)** | **Authoritative pointer.** Current milestone, last task, exactly one next action and blockers |
| [milestones/index.md](milestones/index.md) | Milestone state table for M00–M11 |
| [PROJECT.md](PROJECT.md) | Goal, scope, non-goals, hard constraints and architecture |
| [HIL.md](HIL.md) | Console harness, safety model, canonical `/switch/sssv-game/` contract and migration runbook |
| [BUILDING.md](BUILDING.md) | Current developer build, private asset preparation, verification and release-metadata instructions |
| [deps.lock.md](deps.lock.md) | Pinned commits, patch identities and §6 re-verification recipe |
| [licensing/position.md](licensing/position.md) | Licensing findings, distribution policy, native release assessment and owner-confirmed clearances for v1.0.0 (§11, 2026-12-20), v1.0.1 (§12, 2026-12-21) and v1.1.0 (§13, 2026-12-22) |
| [../README.md](../README.md) | Player overview, v1.1.0 downloads, setup, controls, credits and legal links |
| [../THIRD_PARTY_NOTICES.txt](../THIRD_PARTY_NOTICES.txt) | Current native NRO third-party notices and rights status (embedded in the binary) |
| [../THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) | Historical third-party material and modification notices (plus native addendum) |

`AGENTS.md` at the repository root carries the operational rules. Read it before changing
anything.

---

## Active reference documents

| Document | Establishes |
|---|---|
| [milestones/M04A-native-source-route.md](milestones/M04A-native-source-route.md) | Active native source route tasks (N03–N08) and evidence pointers |
| [m04a/native-source-route.md](m04a/native-source-route.md) | Native source route design, build pipeline and closure records |
| [m04a/hd-textures.md](m04a/hd-textures.md) | Optional HD texture pack format, install/conversion procedure, runtime design and limits |
| [m04a/rendering-investigation.md](m04a/rendering-investigation.md) | Session 64 dark-metal root cause/asset-bank fix, LookAt/light analysis and open blue-ground investigation |
| [m04a/pcport-build-7.2-audit.md](m04a/pcport-build-7.2-audit.md) | Feature audit of native sssv-nx against the ThreeToucans PC port Build 7.2 |
| [m04a/startup-diagnostics.md](m04a/startup-diagnostics.md), [m04a/startup-isolation.md](m04a/startup-isolation.md) | Diagnostic channels, boot isolation and hardware-run records |
| [env-setup.md](env-setup.md) | Windows host/toolchain setup (historical recommendations marked superseded) |

## Historical and frozen records

These are point-in-time evidence and design records. They are **not** current naming or
deployment instructions; logs quote the then-current project name, game folder, ROM path and NRO
name as recorded at the time. Active files use `sssv-nx`, `/switch/sssv-game/`,
`/switch/sssv-game/sssv-nx.nro` and `sdmc:/switch/sssv-game/rom.z64`.
`tools/hygiene/check_references.py` enforces the active set while allowing these documented
exceptions.

| Record | Contents |
|---|---|
| [HANDOFF.md](HANDOFF.md) | **ARCHIVED HISTORY (2026-12-19).** Former session resume brief; not maintained and not part of the active workflow |
| [adr/0001-target-architecture.md](adr/0001-target-architecture.md), [adr/0002-plume-interface-strategy.md](adr/0002-plume-interface-strategy.md), [adr/0003a-rt64-vulkan-route.md](adr/0003a-rt64-vulkan-route.md), [adr/0003b-nvk-driver-production.md](adr/0003b-nvk-driver-production.md), [adr/0004-native-source-port.md](adr/0004-native-source-port.md) | Architecture decisions (legacy RT64 route and the accepted native source route) |
| [MASTER_PLAN.md](MASTER_PLAN.md), [RISKS.md](RISKS.md) | M00–M11 roadmap and risk register |
| [milestones/M00-bootstrap.md](milestones/M00-bootstrap.md), [M01-toolchain-smoke.md](milestones/M01-toolchain-smoke.md), [M02-desktop-baseline.md](milestones/M02-desktop-baseline.md), [M03-arm64-stub.md](milestones/M03-arm64-stub.md), [M04-runtime-bringup.md](milestones/M04-runtime-bringup.md) | Earlier milestone records |
| [m02/](m02/), [m03/](m03/), [m04/](m04/) | Baseline, legacy port and runtime bring-up evidence, patches and reports |
| [m04a/](m04a/) | Native source route session records and diagnostics |
| [renderer/audit.md](renderer/audit.md), [renderer/shader-variants.md](renderer/shader-variants.md), [baseline-desktop.md](baseline-desktop.md) | Early renderer/desktop research |
| [HIL.md](HIL.md) (§11 sessions) | Dated hardware-run logs (active policy is at the top of the same file) |
| `switch/game/`, `switch/experiments/`, `docs/m03/patches/`, `docs/m02/*.patch`, `tools/m02-m04/` | Frozen legacy target, probes, legal patch bytes and historical helper records |

---

## Facts quick reference

| Fact | Value |
|---|---|
| ROM hash (XXH3-64) | `912a068aadb0d0c5` |
| Internal name | `SILICON VALLEY` |
| RDRAM | 8 MB |
| VI rate | 60 Hz, fixed |
| Graphics path | Native: F3DEX/Sprite2D translation to Fast3D/deko3d. Legacy: RT64 HLE (frozen) |
| Native game pin | `mkst/sssv` `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` (PR #170; see `switch/native/pins.cmake`) |
| Native host pin | `Hellsing/libultraship-nx` fork (`switch`) at exact pin in `switch/native/pins.cmake`; upstream base `90af8e5` |
| Legacy upstream pin | `a4dbfe4` |
| Legacy RT64 pin | `9166076` (fork, not upstream; frozen) |
| Canonical game folder | `/switch/sssv-game/` |
| Canonical game NRO | `/switch/sssv-game/sssv-nx.nro` |
| ROM path | `sdmc:/switch/sssv-game/rom.z64` |
| Visible NACP identity | name `sssv-nx`, author `Hellsing`, embedded 256×256 icon (`assets/logo/sssv-nx-icon.jpg`) |
