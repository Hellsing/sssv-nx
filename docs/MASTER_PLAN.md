# Master plan — roadmap M00→M11

- **Status:** living document
- **Current state:** M02 `DONE` (accepted 2026-12-10). M03 `ACTIVE` — link graph recorded. See [PROGRESS.md](PROGRESS.md) for the authoritative pointer.

---

## State machine

Every milestone has exactly one state:

| State | Meaning | May transition to |
|---|---|---|
| `PENDING` | Not started | `ACTIVE` |
| `ACTIVE` | Work in progress | `BLOCKED`, `AWAITING_HARDWARE`, `REVIEW`, `DONE` |
| `BLOCKED` | Waiting on an external input | `ACTIVE` |
| `AWAITING_HARDWARE` | Code done, needs a human on a Switch | `ACTIVE`, `DONE` |
| `REVIEW` | Work complete, awaiting acceptance | `ACTIVE`, `DONE` |
| `DONE` | Acceptance criteria met **with evidence** | — |

**A milestone does not reach `DONE` on compilation.** Hardware milestones require a human-executed test with logs.

---

## Roadmap

| ID | Milestone | Gate type | State |
|---|---|---|---|
| M00 | Bootstrap & governance | Documents + verification records | `DONE` |
| M01 | Toolchain smoke test | Cross-compile a `sssvnx-smoke.nro` | `DONE` |
| M02 | Desktop baseline | Reproduce upstream build with ROM | `DONE` |
| M03 | ARM64 compile, stub entrypoint | ELF links against real runtime | `ACTIVE` |
| M04 | Runtime bring-up | Boots on hardware, 60 s stable | `PENDING` |
| M05 | **Renderer PoC** | F3DEX + S2DEX correct on device | `PENDING` — **project gate** |
| M06 | First playable | One level completed by a human | `PENDING` |
| M07 | Persistence & lifecycle | Save survives power cycle | `PENDING` |
| M08 | Full gameplay | Complete playthrough | `PENDING` |
| M09 | Performance | Documented frame times, percentiles | `PENDING` |
| M10 | Release readiness | Reproducible build, docs, audit | `PENDING` |
| M11 | Publication | **Blocked on license** | `BLOCKED` |

---

## Dependency graph

```
M00 ──► M01 ──► M03 ──► M04 ──► M05 ──► M06 ──► M07 ──► M08 ──► M09 ──► M10 ──► M11
 │       │        ▲                                                              ▲
 │       └──► M02 ┘   (M02 needs desktop deps; M03 can proceed with a stub)       │
 │                                                                               │
 └──► M00-T04 shader inventory ──► validates M05, may reopen ADR 0001      license ─┘
```

**Parallelizable:** M00-T04 ∥ M01 · M02 ∥ M01 · M03 ∥ M02.

---

## Critical path

`M00 → M01 → M03 → M04 → M05 → M06 → M08 → M09 → M10`

**M05 is the schedule-defining gate.** If the renderer cannot be made correct and fast enough on deko3d, no amount of work elsewhere saves the project. Everything before M05 exists to make M05 cheap to fail.

---

## Milestone acceptance summary

| ID | Definition of done |
|---|---|
| M00 | State files exist; pins re-verified; shader variant count measured; ADR accepted; desktop procedure documented |
| M01 | `sssvnx-smoke.nro` builds reproducibly and launches on hardware; build ID and artifact scheme in place |
| M02 | Clean-clone desktop build with ROM, first run captured, every `VERIFY` marker resolved, opcode histogram taken |
| M03 | `switch/` CMake root links `ultramodern` + `rt64` + `plume_deko3d` + `deko3d` for aarch64 with a stub entrypoint; `RECOMP_FUNC_WEAK` override resolved or documented |
| M04 | Game boots past `recomp_entrypoint` on hardware; threads/VI/timers stable ≥60 s; clean `nxlink` log |
| M05 | On device: F3DEX geometry, S2DEX sprite + background, correct vs desktop reference. **Frame-time floor met or explicitly accepted** |
| M06 | A human reaches and completes one level: input, audio, HUD, possession mechanic |
| M07 | Save survives power cycle; suspend/resume; sleep/wake; dock/undock; controller reconnect; clean exit |
| M08 | Full playthrough, all levels, abilities, cutscenes |
| M09 | CPU/GPU frame times and percentiles documented on retail clocks; resolution modes work |
| M10 | Reproducible release build, install and troubleshooting docs, artifact audit, attribution |
| M11 | Written license permission on file; nothing ROM-derived in the artifact |

---

## Milestone file policy

Detailed task breakdowns are written **just-in-time** at each milestone's planning gate — not speculatively.

| Milestone | File |
|---|---|
| M00 | [milestones/M00-bootstrap.md](milestones/M00-bootstrap.md) |
| M01 | [milestones/M01-toolchain-smoke.md](milestones/M01-toolchain-smoke.md) |
| M02 | [milestones/M02-desktop-baseline.md](milestones/M02-desktop-baseline.md) |
| M03…M11 | Written when the milestone becomes `ACTIVE` |

This is deliberate: a task list for work two months out is fiction that has to be rewritten.

---

## Reopening triggers

Any of these reopens a decision rather than patching around it:

1. Uber-only raster performance on GM20B is unacceptable → ADR 0001.
2. SPIRV-Cross GLSL output is unusable for a shader that cannot be avoided → ADR 0001.
3. `plume_deko3d` cannot cover RT64's RHI surface → ADR 0001.
   **Evaluated 2026-12-10 at the T05 gate: trigger *not* fired as worded.** The backend implements the
   interface and compiles clean against it. What was measured instead is a *capacity* mismatch —
   RT64's raster descriptor set needs 23 storage ranges where 16 slots exist — recorded as G3 in
   [`m03/t05/integration-gate.md`](m03/t05/integration-gate.md). Whether that warrants reopening
   ADR 0001 is an owner decision.
4. `RECOMP_FUNC_WEAK` cannot be solved without forking the runtime → new ADR.
5. License reply forbids distribution → M10/M11 scope changes.
