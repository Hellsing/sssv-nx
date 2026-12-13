# Master plan — roadmap M00→M11

- **Status:** living document
- **Current state:** M01/M02/M03 `DONE` (M03 accepted 2026-12-12). M04 `ACTIVE` - runtime bring-up and native controller input. See [PROGRESS.md](PROGRESS.md) for the authoritative pointer.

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
| M03 | ARM64 compile, stub entrypoint | ELF links against real runtime | `DONE` (accepted 2026-12-12; exit criterion amended in T05 closure) |
| M04 | Runtime bring-up | Boots on hardware, 60 s stable | `ACTIVE` (legacy Recompile artifact; frozen as the N06 oracle) |
| M04A | Native source route | `mkst/sssv` C compiled for ARM64 + libultraship-nx; title -> Game Select -> Level 1 | `ACTIVE` (ADR 0004 / D-73) |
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
| M03 | [milestones/M03-arm64-stub.md](milestones/M03-arm64-stub.md) |
| M04 | [milestones/M04-runtime-bringup.md](milestones/M04-runtime-bringup.md) |
| M04A | [milestones/M04A-native-source-route.md](milestones/M04A-native-source-route.md) |
| M05…M11 | Written when the milestone becomes `ACTIVE` |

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

---

## Deferred technology evaluation - libultraship (recorded 2026-12-12)

> **Superseded 2026-12-13 by ADR 0004 / D-73.** libultraship-nx is now the
> production host for the native source route (Fast3D/deko3d, ControlDeck,
> audio, config, ImGui). The RT64/plume/NVK route below describes the **legacy**
> Recompile target, which is frozen as the M06/N06 regression reference. The
> "not authorized" list is retained as history; the owner directive authorized
> the migration explicitly.

This is **not** a milestone and does **not** change the accepted renderer. It
records the owner/Technical Lead disposition so a future session does not
re-discover it or mistake it for authorization.

- **Active renderer:** RT64 → plume Vulkan → volk → NVK → Maxwell. ADR 0003A is
  accepted route-only; ADR 0003B (production driver) is still proposed.
- **Deferred fallback:** libultraship / Fast3D / Switch OpenGL.
- **Deferred fallback:** libultraship-nx / Fast3D / deko3d.
- **Deferred host components:** ControlDeck, configuration services, audio
  output and ImGui interfaces. None is validated for SSSV.
- **Reference integration:** BM64Switch pairs N64ModernRuntime with a
  libultraship `RendererContext`, a guest display-list translator, Fast3D and
  Switch host glue (`src/lus/lus_render_context.cpp`, `src/lus/dl_translator.cpp`,
  `src/lus/lus_controldeck.cpp`, `src/lus/lus_menu.cpp`, `src/game/input.cpp`,
  `lib-patches/libultraship-switch.patch`). It is a reference only.
- **Constraints for any future evaluation:** exact dependency pins; renderer
  independence of host components; N64ModernRuntime ABI compatibility; guest
  display-list translation; SSSV microcode and framebuffer semantics;
  header/type collisions; resource lifetime; memory budget; licensing; and
  measured SSSV performance.
- **Not authorized by this note:** replacing RT64 or N64ModernRuntime, adding a
  libultraship dependency, building a second renderer, duplicating libultra
  services, or importing optional SSSV gameplay/visual modifications. The only
  identified source for future SSSV enhancements remains
  `ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort`, and that work is
  deferred until the original game is playable and stable.
