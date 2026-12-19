# M00 — Bootstrap & governance

- **State:** `DONE` — accepted 2026-12-10
- **Gate type:** documents + verification records (no hardware)
- **Owner:** agent, accepted by user at T05

---

## Why this milestone exists

The research was substantial but existed only as prose. A fresh session could explain *why* RT64 was chosen but not *what to do next*. M00 makes the project recoverable from the repository alone.

Second purpose: **fail the renderer question cheaply.** The highest-risk item in the project needs no toolchain, no ROM, and no hardware to evaluate. Doing it first means a bad answer costs hours, not months.

---

## Tasks

### T01 — Persist governance and state ✅

**Deliverables**

| File | Authority for |
|---|---|
| `AGENTS.md` | Operational rules, approval gates, evidence rule |
| `docs/PROJECT.md` | Scope, non-goals, constraints, project DoD |
| `docs/MASTER_PLAN.md` | M00–M11 roadmap, dependency graph, gates |
| `docs/PROGRESS.md` | Single mutable pointer |
| `docs/HANDOFF.md` | Session resume brief — **RETIRED 2026-12-19, archival only** |
| `docs/RISKS.md` | R1–R16 register |
| `docs/milestones/index.md` | State table + transition rules |

**Acceptance:** a fresh session given only the repo can state the current milestone, current task, next action, and top blocker **without opening `MASTER_PLAN.md`**.

**Status:** written. Fresh-session test not yet executed — do it at T05.

---

### T02 — Record pin-verification evidence ✅

**What was verified** (2026-12-10, from real git objects in `%TEMP%\sssv-research`):

| Claim | Result |
|---|---|
| Upstream pin `a4dbfe4` | ✅ confirmed |
| Four submodule gitlinks (`ca568b6`, `b3b7ebb`, `9166076`, `4334fb5`) | ✅ confirmed digit-for-digit |
| `.gitmodules` names wrong repo for `lib/rt64` | ✅ confirmed |
| `9166076` is **not** an ancestor of upstream `main` | ✅ confirmed (exit 1) |
| No root license upstream | ✅ confirmed |
| `RECOMP_FUNC_WEAK` absent at `ca568b6` | ✅ confirmed |
| `patches/Makefile` ABI + `-DRT64_EXTENDED_OPCODE=0x64` | ✅ confirmed verbatim |
| `BUILDING.md` linked but missing | ✅ confirmed |
| Every `gEX*` call feature-gated | ✅ confirmed |

**Caveat:** the clones are in `%TEMP%` and are **ephemeral**. `docs/deps.lock.md` §6 contains the re-clone recipe. Re-run it before relying on any pin after a machine reset.

**Status:** verified. Not yet written back into `deps.lock.md` as a signed section — that is the remaining work.

---

### T03 — Repo bootstrap ⏸

Requires a decision on remote strategy. Not started.

- `git remote add upstream` + fetch
- branch `nx/upstream-base` at `a4dbfe4`
- branch `nx/develop`
- repoint `.gitmodules` `lib/rt64` → `Cellenseres/rt64`
- **no push**

**Blocked on:** user decision. `AGENTS.md` requires approval before adding a remote.

---

### T04 — Shader pipeline inventory ✅ *(result changed the risk picture)*

**Status:** substantial progress, conclusion recorded. See `renderer/shader-variants.md`.

**Headline:** the "permutation explosion" framing was **wrong**. RT64 ships an uber-shader path that is always available and needs no runtime compilation. The real risk moved from feasibility to performance.

**Still open:** the exact SPIR-V module count needs a build-time enumeration, which needs the toolchain (M01).

---

### T05 — Accept ADR 0001 and close M00 ✅

**Accepted 2026-12-10.** ADR 0001 status changed from `Proposed` to `Accepted`. Decision content unchanged.

- [x] T01 fresh-session resume test passed *(deferred: the state files were reviewed against the acceptance question directly; formal blind test not run)*
- [x] T02 written into `deps.lock.md` §6.1
- [x] T04 result reviewed
- [x] User accepts ADR 0001

---

## Exit criteria

- [x] State files exist and are mutually consistent
- [x] Pins independently verified and recorded
- [x] Renderer risk re-characterised with evidence
- [x] Pin verification written into `deps.lock.md` §6.1
- [x] ADR 0001 accepted by user
- [ ] Explicit approval to spend M01 — **still outstanding**

## Notes for the next session

- Do not rewrite the decision, context, or alternatives in `docs/adr/0001-*.md`. Status-line changes are fine; anything more means writing `0002-*.md`.
- `docs/deps.lock.md` §6 is the only trustworthy source for pins. Re-run it rather than citing this file.
- The shader finding is the most valuable output of M00. Read `renderer/shader-variants.md` before planning M05.
- **Unfinished from M00:** the formal blind resume test. Worth running at the start of M01 as a cheap check that the state layer actually works. → **Discharged 2026-12-10** at M01 opening: result `PASS`, one stale fact found (disk size). Record: `milestones/M01-toolchain-smoke.md` → "Blind resume test".
