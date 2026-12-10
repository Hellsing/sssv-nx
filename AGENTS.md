# AGENTS.md

Operational contract for any agent session working in this repository.

## What this project is

**SSSVRecomp-NX** — a native Nintendo Switch port of *Silicon Valley* (N64, US 1.0), built by recompiling game code to ARM64 and reusing `SSSV_Recomp`'s output. Not an emulator. Not a Linux/Android port. Not a recompilation rewrite.

**Current state: M03 BLOCKED at the T05 renderer gate (2026-12-10). M02 DONE.** The devkitPro toolchain is installed at `C:\devkitPro`; `switch/smoke/` builds and passed the hardware test. The US 1.0 ROM is verified locally at `rom/SpaceStation Silicon Valley (USA).z64` (XXH3-64 `912a068aadb0d0c5`) and is gitignored — never commit it. Upstream is a sibling checkout at `..\SSSV-upstream`; its desktop binary `build-m02\SSSVRecompiled.exe` reaches the title screen. M03-T01 recorded the link graph in `docs/m03/link-graph.md`; T02 added `switch/CMakeLists.txt` (stub AArch64 NRO); T03 built the runtime static libraries; T04's interface decision is **ADR 0002, accepted** (D-16); T05's **full RT64 compile matrix is recorded** but T05 **stopped at a renderer gate** that needs an owner decision — see `docs/m03/t05/integration-gate.md` before touching `switch/` or the RT64 patch set. No game code is in this tree.

## Read order when starting a session

1. `docs/PROGRESS.md` — current milestone, current task, next action. **Start here.**
2. `docs/HANDOFF.md` — what the last session did and what it left unfinished.
3. `docs/milestones/index.md` — the state table.
4. The current milestone file in `docs/milestones/`.
5. Only then load deeper docs (`MASTER_PLAN.md`, `RISKS.md`, ADRs) as the task requires.

Do not read the whole `docs/` tree by default. It is written to be loaded on demand.

## Hard rules

| Rule | Reason |
|---|---|
| **Never commit ROM data or ROM-derived files.** `*.z64`, `RecompiledFuncs/`, `RecompiledPatches/`, `patches.bin`, `patches.elf` | `docs/licensing/position.md` §3. Gitignored — do not override |
| **Public source, no shipping** — `Hellsing/sssv-nx` is public by owner decision D-14. Allowed: original docs, tooling, the Switch stub, patches against GPL-3.0 runtime code. Forbidden: binaries/`.nro` releases, ROM or ROM-derived files, `SSSV_Recomp` code, GLideN64 | `docs/licensing/position.md` §4. Binary distribution still needs the §5 permission |
| **No GLideN64 in any artifact** | GPL-2.0-only, incompatible with the GPL-3.0 runtime |
| **No model or provider overrides** in any configuration | Project constraint |
| **Do not modify global user config** (`~/.config/opencode`, `~/.claude`, ECC) | Out of scope for this repo |
| **No invented commands, versions, or file paths** | Every claim in `docs/` names its evidence |
| **Never mark a hardware test passed without a human running it** | Evidence rule below |

## Search and working-directory discipline

A login shell does not preserve the caller's directory. On this host `bash --login` starts in `/home/laris`, while a non-login `bash -c` keeps the caller's CWD. Every login-shell command must `cd` explicitly or use absolute paths.

- Establish and verify the working directory before recursive searches or builds (`pwd`).
- Restrict repository searches to the repository root or explicitly named source directories.
- Never recurse into the Windows user profile, `AppData`, a filesystem root, or unrelated directories.
- Search external dependency directories only when required, with a narrowly scoped path.
- Always pass an explicit path operand to `grep -r` / `find`. A missing operand means `.`, which in a login shell is the home directory.
- Prefer tracked-file searches (`git grep`) inside this repository.
- Bound diagnostic output and execution time where supported (`head`, `--include`, `timeout`).

## Evidence rule

A milestone is **not** passed because it compiles or because an agent says so.

- Host-side checks: paste the actual command and its actual output.
- Hardware checks: require a named human test with logs or screenshots attached.
- If a check could not run, record it as `NOT PERFORMED` with the blocking dependency. Never as "should work".

## Approval gates

Ask before:

- running system-wide installers (`winget`, `pacman`, `dkp-pacman`)
- adding or changing a git remote, or pushing anywhere (including `origin`)
- deleting or rewriting files outside `docs/`
- accepting an ADR or closing a milestone
- sending anything off-machine (email, issue, upload)

## Definition of done for a task

1. The deliverable exists at the path the milestone file names.
2. Its verification command has been run, and the output recorded in the milestone file or `PROGRESS.md`.
3. `git status --short` is clean after committing.
4. `docs/PROGRESS.md` points at exactly **one** next action.

## Do not touch

| Path | Why |
|---|---|
| `docs/adr/0001-*.md` | Decision record. Do not rewrite the decision, context, or alternatives. **Status-line changes on acceptance are permitted and expected** (M00-T05). Superseding a decision means writing `0002-*.md`, not editing the old one |
| `.gitignore` / `.gitattributes` | Protect the ROM and line endings. Changes need a stated reason |
| `docs/deps.lock.md` pins | Changing a pin requires re-running its §6 verification |

## Repository facts

- Branch `main`; `origin` = `https://github.com/Hellsing/sssv-nx.git` (public, D-14). Distribution scope is bounded by the hard rule above.
- Upstream reference: `Cellenseres/SSSV_Recomp` @ `a4dbfe4` — read-only, never committed here.
- Build tree is expected **inside OneDrive** by owner decision. See `docs/RISKS.md` R8 for the accepted mitigations.
