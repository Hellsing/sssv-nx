# AGENTS.md

Operational contract for any agent session working in this repository.

## What this project is

**sssv-nx** — a native Nintendo Switch port of *Space Station Silicon Valley* (N64, US 1.0). Since ADR 0004 the production path compiles the original game C from the pinned `mkst/sssv` checkout for ARM64 Horizon OS and hosts it on the `Hellsing/libultraship-nx` SDK fork (descended from `MintCarasique/libultraship-nx`, consumed at an exact clean commit); the earlier Recompile artifact is retained as a frozen legacy target and regression oracle. Not an emulator. Not a Linux/Android port. Not a recompilation rewrite.

**Current milestone, state, last task and the current status live in
[`docs/PROGRESS.md`](docs/PROGRESS.md).** Do not duplicate or infer state from this file. In short:
M02 `DONE`, M03 `DONE` (owner accepted 2026-12-12), M04 `ACTIVE` for the frozen legacy Recompile
oracle, M04A `ACTIVE` for the native source route (production path per ADR 0004 / D-73), HIL
`OPERATIONAL` with D-79 restart prohibition. The devkitPro toolchain is installed at `C:\devkitPro`;
the US 1.0 ROM is verified locally at `rom/SpaceStation Silicon Valley (USA).z64` (XXH3-64
`912a068aadb0d0c5`) and is gitignored — never commit it. No game code is committed in this tree; the
native route compiles the pinned out-of-tree decomp checkout at build time. The public `sssv-nx`
native releases (v1.0.0, 2026-12-20; v1.0.1, 2026-12-21; v1.1.0, 2026-12-22) were authorized by
owner-confirmed clearance recorded in `docs/licensing/position.md` §11, §12 and §13 (v1.1.0 also
records owner hardware acceptance); that scoped release does not include ROMs, extracted assets,
HD artwork or converted texture packs, SDK sources, personal files or the legacy target. Read
`docs/m03/t06/persistence.md` and `docs/m03/t06/final-report.md` §22 before touching legacy saving;
read `docs/m03/t05/integration-gate.md` and `docs/m03/t05/v03-v04-hardware-results.md` before
touching the frozen legacy `switch/` target or its RT64 patch set.

## Read order when starting a session

1. `docs/PROGRESS.md` — current status and dated evidence. **Start here.**
2. `docs/milestones/index.md` — the state table.
3. The current milestone file in `docs/milestones/`.
4. Only then load deeper docs (`MASTER_PLAN.md`, `RISKS.md`, ADRs) as the task requires.

Do not read the whole `docs/` tree by default. It is written to be loaded on demand. Dated records
and the archived `docs/HANDOFF.md` are history, not active instructions.

## Hard rules

| Rule | Reason |
|---|---|
| **Never commit ROM data or ROM-derived files.** `*.z64`, `RecompiledFuncs/`, `RecompiledPatches/`, `patches.bin`, `patches.elf`, the out-of-tree `mkst/sssv` checkout, generated data segments and extracted assets | `docs/licensing/position.md` §3. Gitignored — do not override |
| **Public repository, scoped native binary releases** - `Hellsing/sssv-nx` is public by owner decision D-14. The only authorized binary distributions are the owner-confirmed v1.0.0 GitHub release (`sssv-nx.nro`, `sssv-nx-1.0.0.zip`, `THIRD_PARTY_NOTICES.txt`, `SHA256SUMS`; `docs/licensing/position.md` §11, 2026-12-20), the v1.0.1 release with the same scope and asset set (`docs/licensing/position.md` §12, 2026-12-21) and the v1.1.0 release with the same scope and asset set (`sssv-nx-1.1.0.zip`; `docs/licensing/position.md` §13, 2026-12-22). Forbidden in Git and in any release or distribution: ROM or ROM-derived files, HD artwork or converted texture packs, binaries/ELF/map/logs/archives (except the four approved release assets of each authorized release), SDK sources, personal files, `SSSV_Recomp` code, GLideN64, the legacy target and the unpublished preview candidate | `docs/licensing/position.md` §4, §11, §12, §13 |
| **No GLideN64 in any artifact** | GPL-2.0-only, incompatible with the GPL-3.0 runtime |
| **No model or provider overrides** in any configuration | Project constraint |
| **Do not modify global user config** (`~/.config/opencode`, `~/.claude`, ECC) | Out of scope for this repo |
| **No invented commands, versions, or file paths** | Every claim in `docs/` names its evidence |
| **Never mark a hardware test passed without a human running it** | Evidence rule below |

## Verification selection

Use the change-to-check table in [`docs/BUILDING.md`](docs/BUILDING.md#change-to-check-selection) by default: run the smallest relevant test module and matching behavior test for a focused change, expand only along real dependencies, and keep the full release verification path for releases and relevant integration changes. Assign each check to one runner; reviewers read the recorded results instead of repeating passed checks. A skipped case, zero-test run or exit code 77 is not a pass. Reuse one stable development build/stage pair per compatible configuration (omit `-Fresh` for matching incremental rebuilds, never `-NoConfigure` to bypass staging) and remove only task-owned scratch outputs under `out/` with exact paths when the task ends; no tooling sweeps `out/`, scratch deletion is explicit.

## Native Switch tooling policy (owner-mandated, 2026-12-11)

Use established Switch-development tools for their intended purpose. A custom
equivalent, a file-browser navigation or an ad-hoc upload is not an acceptable
default. This policy is binding for every agent session and is mirrored in the
project `switch-hardware-testing` skill.

### Build and packaging

Use the existing CMake build, the pinned devkitA64 GCC, the installed libnx and
devkitPro packaging tools, `nacptool`/`elf2nro` for NRO packaging (with the
checked-in icon), and SHA-256 for artifact identity. Every hardware-tested
artifact keeps a matching ELF and linker map. Do not replace native build tools
with custom equivalents. The native build emits `sssv-nx.nro`. The repository
never commits binaries, NRO releases or ROM-derived data.

### NRO deployment and launch

**Mandatory primary tool: devkitPro `nxlink`.** The installed executable is
`C:\devkitPro\tools\bin\nxlink.exe`. Inspect its help before changing usage.
Routine deployment uses explicit target addressing and an approved
project-specific destination, with an argument array rather than shell string
concatenation:

```
nxlink -a <configured-switch-address> -s -p /switch/sssv-game/sssv-nx.nro <local.nro> --args "--seconds=<n> --run-id=<id>"
```

**Single canonical NRO:** every test and production game build deploys to the same
console path, `/switch/sssv-game/sssv-nx.nro`, overwriting the previous file.
Per-run or versioned game NRO paths under `/switch/sssv-game/` are rejected by
`tools/hil/nxlink_runner.py` and `tools/hil/production_run.py`; the former
`sssvnx-game` folder is denied. Harmless HIL probe fixtures keep their
own `/switch/sssvnx-*` folders. The game folder is `/switch/sssv-game/`:
ROM `rom.z64`, logs `native-{diag,boot,snapshot}.log`, native save `default.sav`
and legacy/isolation saves under `saves/`.

Verified semantics (switch-tools `nxlink.c`, Sphaira `source/nxlink.cpp`):
`-p` is the **console-side upload path**, not a host path; it may be an absolute
`/switch/...` path, and Sphaira creates parent directories recursively. `--args`
is parsed into NRO arguments. Do not assume semantics beyond the installed
source. Never put credentials or sensitive data in launch arguments. `nxlink`
writes the NRO to the card and Sphaira launches it, so the on-card artifact can
and must be re-hashed after launch. The build embeds the approved 256×256 icon
(`assets/logo/sssv-nx-icon.jpg`) and NACP identity name `sssv-nx`, author `Hellsing`; keep them in
every native package.

**Netloader:** Sphaira's native NXLink network option is the primary netloader;
the hbmenu netloader is the fallback. Sphaira is a netloader provider and
recovery interface, not a file browser for routine deployment. After a
successful test exit, restore a verified netloader-ready state before the next
build, using only non-restarting recovery. The `switch_nxlink_run` harness can
restore Sphaira and input cleanup under the run lock and persist the restoration
evidence, but any recovery that could restart is prohibited by the owner
directive below; do not ask the owner to confirm a non-restarting restore.

**Default workflow:** build → verify local artifact → acquire exclusive device
lock → `switch_ready`/`ensure=true` (one call: auth check, bounded service wait,
receiver evidence, unlock if needed; **restart only under the owner directive
below**; if `canTransfer`, go straight to the transfer without re-probing) →
nxlink transfer and launch → verify on-card identity → collect live logs →
evaluate → capture evidence → clean exit → non-restarting netloader restore
(never restart; see owner directive below). Every run result records
`deployment_method = nxlink`. A fallback must diagnose the actual nxlink
failure, make at most two justified recovery attempts, record the failure
category and the exact fallback reason, and must not be silently normalized.
File-browser navigation is a last-resort recovery procedure only.

### Live logging

**Mandatory primary tool: `nxlink -s` server mode.** New test applications
integrate libnx nxlink logging (`nxlinkStdio()` / `nxlinkConnectToHost()`), close
the socket during cleanup, and emit a unique run-ID marker. Capture stdout and
stderr into per-run local logs, use bounded host timeouts, and terminate only the
nxlink process owned by the current run. nxlink process exit is not proof of
application success: require the run marker and the application's own result
marker. Durable SD-card logs remain the secondary evidence channel. A frozen
artifact without nxlink instrumentation is preserved and a separately
identified instrumented build is made when needed.

### Console observation and control

**Mandatory primary tool: the repaired sys-autopilot through the restricted
`hil` MCP adapter** (or its operator CLI). Use it for status, screenshots,
buttons, sticks, input cleanup, SD-card hash verification, scoped log retrieval,
crash retrieval, netloader navigation, ordinary-exit recovery and unlock
(`switch_ready`, `switch_unlock`, `switch_close_app`).

**Owner no-restart directive (2026-12-14, binding; D-79):** never restart the
Switch without a fresh, explicit owner instruction for that restart. Automatic
readiness, recovery, restoration and `nxlink-run` defaults fail closed in
`tools/hil/recovery.py`, `tools/hil/nxlink_runner.py`, `tools/hil/switch_hil.py`
and `tools/hil/mcp_switch_server.py`; do not restore restart-capable defaults.
An unreadable screenshot, `screen=unknown` or `state=screen-unverified` is
**not** authorization to restart; stop and report instead. Manual restart is a
separate exceptional operation and requires a fresh explicit owner instruction
plus BOTH confirmation and an explicit owner-authorized flag (`reboot --confirm
--owner-authorized`; MCP `switch_reboot` with `confirm=true` and
`owner_authorized=true`); a general confirmation flag alone is not
authorization. When authorized to test without restarting, use a non-restarting
bounded launch (`--no-restore`/`restore=False`/no recovery) and do not inject
restart-capable recovery afterward. For unlock, close-app or non-restarting
receiver restore, agents do not ask the owner to confirm what these bounded
non-restarting tools can perform. **Owner follow-up (2026-12-14): a hung NRO
running on the console may and should be closed via the verified non-restarting
close-app path (`switch_close_app` / `close-app`) to continue autonomous testing
and development; this is not restart authorization.** `switch_ready` prefers authenticated service
and UDP/native evidence, waits for a booting console or reconnecting Wi-Fi
(bounded by `timeout_s`, default 180 s), unlocks the verified Entrance Screen
and restores Sphaira. Research note: the Entrance Screen is stock Horizon
behaviour with no Atmosphère/HATS disable setting; the separate 3-press Screen
Lock is a stock System Settings toggle (currently disabled). Do not use
sys-autopilot's file upload as the default NRO deployment mechanism; use it only
for scoped non-NRO files, verification, diagnostics or a documented nxlink
fallback. Preserve authentication and every HIL access restriction. Never bypass
the restricted adapter through unrestricted sysmodule APIs.

### FTP and recovery

Sphaira's FTP service is only for authorized bulk non-NRO data transfer or an
explicitly justified recovery. It is not part of the routine
build-deploy-launch cycle. Verify destination paths and hashes. Never transfer
ROMs or prohibited game-derived data outside the established local workflow.

### Crash debugging

Use the installed devkitA64 GNU Binutils (`aarch64-none-elf-addr2line`,
`readelf`, `objdump`, `nm`) with matching ELF symbols and module-relative
addresses; do not guess from absolute addresses. The approved interactive
debugger is devkitA64 GDB against Atmosphère's standalone stub, but GDB remains
disabled in the current boot configuration and needs a separate B02
authorization. For ordinary work use nxlink logs, durable SD traces, crash
reports, symbolization and targeted instrumentation. Do not install another
debugging sysmodule.

### Shader toolchain

Use the pinned DXC, Khronos `spirv-val` and `spirv-dis` where installed, the
official SPIR-V grammar, and existing resource-reflection tools/manifests.
Validate for the correct Vulkan target environment and investigate every
validation failure. Do not introduce a GLSL/DKSH conversion pipeline into the
Vulkan route, and do not rewrite a general-purpose validator because a tool is
missing; request a consolidated portable-dependency approval instead.

### GPU correctness, performance and capture

Require Vulkan API result checks, deterministic synthetic resources, GPU
readback, independently justified CPU/mathematical references, and
exact-or-tolerance comparisons. Screenshots are observation evidence; GPU
readback is the primary correctness evidence where practical. Never replace
exact shader verification with a subjective visual assessment.

Use Vulkan timestamp queries with `timestampValidBits` / `timestampPeriod` and
synchronization verified, libnx system ticks for CPU timing, read-only libnx
clock/memory queries and Vulkan memory-budget queries where supported. Refer to
`nxvk-bench` for Switch-specific benchmarking. Do not install monitoring
sysmodules for clocks, and do not change CPU/GPU/memory clocks. Separate GPU
execution, CPU submission, fence-wait and pipeline-creation time.

SysDVR remains the approved capture candidate but is **deferred**; do not
activate it or install another capture sysmodule during ordinary work.

## Search and working-directory discipline

A login shell does not preserve the caller's directory. On this host `bash --login` starts in the user's home directory, while a non-login `bash -c` keeps the caller's CWD. Every login-shell command must `cd` explicitly or use absolute paths.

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

## Owner standing permission for local HD texture installation and gameplay testing (2026-12-21)

The owner authorizes installing the optional converted HD texture pack on the
local Switch through the approved non-NRO bulk transfer route (Sphaira FTP via
the standalone helper using the project device lock and verified HIL
configuration; NXLink remains the NRO route). The owner also authorizes
selecting slots, loading isolated `--save-id=m04-*` test saves and playing as
far as useful in any level for development/testing; the former intro-only
boundary is lifted. This permission does not relax D-79 (never restart the
console without a fresh explicit owner instruction for that restart), existing
recovery safeguards, isolated `--save-id` behavior, or protection of
production saves, ROM, archive and settings. It does not authorize public
pushes, releases, artwork uploads or new handoff files.

## Approval gates

Ask before:

- running system-wide installers (`winget`, `pacman`, `dkp-pacman`)
- adding or changing a git remote (pushing to existing remotes is pre-authorized by owner
  standing instruction, 2026-12-17)
- deleting or rewriting files outside `docs/`
- accepting an ADR or closing a milestone
- sending anything off-machine (email, issue, upload), except the explicitly owner-authorized
  `sssv-nx` release assets on `Hellsing/sssv-nx` (v1.0.0, v1.0.1 and v1.1.0)

## Definition of done for a task

1. The deliverable exists at the path the milestone file names.
2. Its verification command has been run, and the output recorded in the milestone file or `PROGRESS.md`.
3. `git status --short` is clean after committing.
4. `docs/PROGRESS.md` carries the current `**As of:**` status and, if work remains, exactly **one** next action.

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
