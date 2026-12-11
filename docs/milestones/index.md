# Milestones — state table

Authoritative pointer: [../PROGRESS.md](../PROGRESS.md). This file is the index; `PROGRESS.md` says who is doing what right now.

## States

`PENDING` → `ACTIVE` → { `BLOCKED` | `AWAITING_HARDWARE` | `REVIEW` } → `DONE`

A milestone reaches `DONE` only with the evidence its definition of done requires. Compilation is not evidence.

## Table

| ID | Milestone | State | Blocking input | Evidence required |
|---|---|---|---|---|
| M00 | Bootstrap & governance | `DONE` | — | State files ✅ · pin verification ✅ · variant count ✅ · ADR accepted ✅ |
| M01 | Toolchain smoke test | `DONE` | — | T01–T07 ✅ · 8/8 hardware PASS (image waiver) · NRO `dc28e399…` · reproducible builds |
| M02 | Desktop baseline | `DONE` | — | Desktop build + title screen ✅ · reproducible codegen ✅ · histogram measured (artifact withdrawn, D-15) · accepted 2026-12-10 with two waivers |
| M03 | ARM64 compile (stub) | `ACTIVE` | **C7 physical panel observation** (owner) + C4 driver decision/deferral for T05 closure | Stub NRO ok · runtime libs ok · interface decision ok (ADR 0002) · full RT64 matrix ok · V01–V06 hardware PASS · C3 cache measured · C5 order-B soak PASS · C6 scoped PASS · C8 62/62 · **C7 PARTIAL — all code-path links measured, physical panel NOT PERFORMED** (Runtime `RendererContext` adapter 27/0 + dispatch 20/0 + fail-closed 3/0; 100/100 direct presents; 8/8 uber pipelines; 100 readbacks) |
| M04 | Runtime bring-up | `PENDING` | M03 + M02 | `nxlink` log, 60 s stability |
| M05 | **Renderer PoC (gate)** | `PENDING` | M04 | On-device frames vs desktop reference + frame times |
| M06 | First playable | `PENDING` | M05 | Human level-completion record |
| M07 | Persistence & lifecycle | `PENDING` | M06 | Power-cycle test record |
| M08 | Full gameplay | `PENDING` | M07 | Full playthrough record |
| M09 | Performance | `PENDING` | M08 | Frame-time percentiles |
| M10 | Release readiness | `PENDING` | M09 | Reproducible build audit |
| M11 | Publication | `BLOCKED` | **License reply** | Written permission on file |

## Transition rules

- **`ACTIVE` requires a milestone file.** No milestone starts without a task breakdown in this directory.
- **`DONE` requires the evidence cell to be filled** with a real path or a pasted command output.
- **`BLOCKED` must name the blocker and its owner.** "Waiting" alone is not a state.
- **`AWAITING_HARDWARE` is the only state an agent may declare alone.** Everything else needs the user's acceptance.
- **`PENDING` milestones do not get task lists.** Write them when they activate.

## Current blockers

| Blocker | Affects | Owner |
|---|---|---|
| No license reply | M11 | user (deferred by decision) |
| **C7 physical panel observation** — direct presents/readbacks and the Runtime `RendererContext` chain are measured; only visible panel output is NOT PERFORMED (`0xe0ce` capture limitation) | M03 → M04/M05 | **user** |
| **C4 driver decision/deferral** — Option P is experimental; production provenance/source build remains open. Needed for T05 closure or an explicit waiver | M03 | **user** |
| **Option A prerequisites** — MSYS2 clang64/LLVM, meson/ninja/flex/bison, Rust `aarch64-unknown-linux-gnu`, Switch zlib/expat/zstd; exact request recorded | M03 production candidate | **user** |

## M00 retrospective

Two things went wrong and are worth carrying forward:

1. **The shader risk was mis-framed at first.** It described a Windows-only code path the port never reaches. Reading the source corrected it. Rule: characterise a subsystem from its call sites, not from its most complex file.
2. **Two counts were wrong** (56 HLSL files, ~47 spec constants). Both were inherited from a research pass rather than measured. Rule: any number that appears in a plan gets a command that produces it.

Both errors were caught inside one session at zero engineering cost — which is the argument for doing risk analysis before toolchain spend.
