# AGENTS.md

Operational contract for any agent session working in this repository.

## What this project is

**SSSV-NX** — a native Nintendo Switch port of *Silicon Valley* (N64, US 1.0). Since ADR 0004 the production path compiles the original game C from the pinned mkst/sssv checkout for ARM64 Horizon OS and hosts it on MintCarasique/libultraship-nx; the earlier Recompile artifact is retained as a frozen legacy target and regression oracle. Not an emulator. Not a Linux/Android port. Not a recompilation rewrite.

**Current state: M03 DONE (owner accepted 2026-12-12); M04A ACTIVE (native source route is the production path per ADR 0004 / D-73; N03 host completion and N04 asset/address closure (overlay-2 still open); N05 Sprite2D host proof 200/200; N08: session-12 host-only audit confirmed the game `string.c` IDO helpers overrode libc `strncpy`/etc., corrupting libnx argv before `__appInit`/`main`, corrected in `switch/native/CMakeLists.txt`; session-13 hardware run of the unchanged corrected artifact `m04a-symfix-20261214` (NRO `9B64D9F4...0498BD`) produced live markers and a complete fresh `native-diag.log` through platform init, all libultraship `Init*` steps and game boot entered, then failed at ROM open `sdmc:/switch/sssv/rom.z64` (`GAME_ROM_RETURN=-1`, `ROM_PROBLEM=open`, verdict FAIL `rom-open`), no `GAME_ENTRY_ENTER`/graphics/frame/title; `native-boot.log` remained HTTP 404 (boot sink not persisted); C0 built not deployed; no restart; the old 5.65 MB transfer-limit reading is retired; session-14 hardware run of the same unchanged artifact with `--rom=sdmc:/switch/sssvnx-game/rom.z64` loaded the verified 8 MiB US 1.0 ROM, recorded `GAME_ROM_RETURN=0`/`ROM_PROBLEM=ok` and reached `GAME_ENTRY_ENTER`/`GAME_ENTRY_RETURN=0`/`GAME_BOOT_RETURN=0`, then stopped at `osInitialize`/`init2` with `threadCreate id=1 rc=0xe001` (Kernel InvalidPriority; old priority map produced 0x3E outside nx-hbloader's 0x1C..0x3B mask) and `threadStart rc=0xe401` (InvalidHandle), no game thread/ROM header DMA/scheduler/graphics task/frame/title, clean exit FAIL `no-game-frame`, no restart; delayed `native-boot.log` recovered with `SD_MOUNT_RETURN value=0`; session-14 host TDD `7596bb3`->`797e2d5` built reviewed candidate `out/native/build-m04a-rompath` (build `m04a-rompath-20261214`, NRO `F83568B8...F41DF`) with one shared ROM default `sdmc:/switch/sssvnx-game/rom.z64`, bounded non-truncating path validation and priority mapping in 0x1C..0x3B; 16 suites 1,429/0, validator/link/artifact audits PASS, NOT DEPLOYED; session-15 hardware validation of that unchanged candidate with no `--rom=` loaded the verified ROM via the default, eliminated the threadCreate/threadStart fatal, and reached original thread6 ROM header DMA (`region=US`), scheduler creation, controllers/EEPROM `reset all data - 3..0`, overlay 1 load (`SSSV_NATIVE overlay=1 linked=native`), then the main loop stopped after the first pump returned (`FIRST_GFX_PUMP_RETURN=0`, `FIRST_GAME_FRAME_RETURN=0`; no 10 s progress, no graphics task; host timeout 90.19 s, no new crash/fatal, screenshot `0xe0ce`; one non-restarting close-app attempt failed closed `screen-unverified` after one HOME, console foreground unverified, no restart); delayed native-diag/native-boot logs recovered; confirmed source defect on executed path: guest-thread LUS ControlDeck/ConsoleVariables init vs main pump race (leading explanation for the hang; exclusive causality not hardware-proven); fixed TDD 012a6c2->d40e7d3 + hardening 8393c2c (main preinit/fail-closed input-preinit, cached guest mask, scheduler threadStart checks/partial cleanup, missing appletExit/token-table returns/sticky failures, boot-entry fail-closed return, targeted live markers), 17 suites 1,454/0, new candidate `out/native/build-m04a-inputfix2` (build `m04a-inputfix2-20261214`, NRO `9345B401...222046`) built/audited PASS, NOT DEPLOYED; session-16 hardware validation of that unchanged candidate as `m04a-inputfix2-20261214-1934-1` proved `INPUT preinit=ok owner=main connected=0x0F`, THREAD create/start id=1/6/7/9, scheduler retrace/worker, client registration, overlay load 1, `OVERLAY_FRAME enter id=1`, and `PUMP first_rc=0`, then stopped before `OVERLAY_FRAME return`/graphics task/10 s progress (timeout 90.17 s, no crash/fatal; logs HTTP 404 until verified non-restarting `close-app` succeeded, then delayed reads recovered `native-diag.log` 3,029 B `1D40D87A...AB4C` ending `FIRST_GAME_FRAME_RETURN value=0` and `native-boot.log` 2,628 B `E07AB92E...5CA9` ending `MAIN_ENTER`; no restart, final uptime 18,445 s continuous); confirmed source defect reachable from the entered overlay-1 frame path is native-endian reads in `load_level_text_data` of big-endian RNC lang header/message data on little-endian AArch64 (`0x28040000` instead of `1064` for language 2; title_init/font_init/language-load execution not directly observed in inputfix2), fixed TDD 5b98086->bab8d86 (new `text_compat_test` 61/0, 18 suites 1,515/0) with bounds/EOM fail-closed fallback and targeted TEXT/TRACE/PUMP markers; new candidate `out/native/build-m04a-textfix` (build `m04a-textfix-20261214`, NRO `04F3E6B3...18BFD`) built/audited PASS, NOT DEPLOYED; session-17 hardware validation of that unchanged textfix candidate as `m04a-textfix-20261214-2023-1` completed overlay1/title_init/font_init/language markers (`SSSV_NATIVE_TEXT language=2 messages=20`), `OVERLAY_FRAME return id=1`, and accepted/translated the first F3DEX task (`GFX_TASK seq=1 packets=28`), then entered `DrawAndRunGraphicsCommands` (warnings from Interpreter ImportTexture and deko3d default shader template) and stopped before presentation (`FIRST_GRAPHICS_DRAW_ENTER` last diag record; no `PUMP call=2 rc`/`FIRST_GRAPHICS_PRESENT`/PROGRESS/RESULT; timeout 90.17 s, no crash/fatal; both logs HTTP 404 until verified non-restarting `close-app` succeeded, then delayed reads recovered `native-diag.log` 3,148 B `048C8ADB...AC77` ending `FIRST_GRAPHICS_DRAW_ENTER` and `native-boot.log` 2,624 B `BE623269...2E89` ending `MAIN_ENTER`; final uptime 20,721 s continuous, no restart); post-run TDD `563a55c`->`92de3ef` added diagnostic-only first-draw stage mirror markers `SSSV_NATIVE_GFX_STAGE`/`FIRST_GRAPHICS_STAGE` and diagnostic LUS info logging (uam ready/shader compile timings), 19 suites 1,520/0, and built/audited candidate `out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`, NRO `591F161A...8072`), NOT DEPLOYED; session-18 hardware run of that unchanged NRO from isolated `/switch/sssvnx-hil/` (save isolation) confirmed INFO `deko3d: renderer initialized`/`deko3d: uam ready`, title/language markers (`language=2 messages=20`), overlay1 return, first F3DEX task (208 B/28 packets/98 words/0 sprite draws), and stage markers through `interp_run_enter`, then stalled between the default-template fallback warning and first shader compile-result log (timeout 90.20 s; non-restarting close-app recovered delayed diag 3,568 B ending `FIRST_GRAPHICS_STAGE value=6` and boot 2,628 B; netloader restored non-restartingly; uptime continuous 24,773->24,966 s; no restart/frame/title); deep UAM audit found 52 omitted local COMDAT `D5Ev` signatures, 39 libEGL collisions, 123 dropped destructors and zeroed UAM vtable destructor slots incl. `nv50_ir::Function::~Function` zero-call path; fixed in checked-in staged patch `C563EC38...547D` (3,630 renames; 696/696 `.group` signatures `uamp_`) plus bounded diagnostic shader trace markers (`SSSV_NATIVE_SHADER_TRACE=1`), TDD `9f92533`->`fb046d0`, `86aec9a`->`2477401`, `4b4821f`, `2a276c5`, `test_lus_stage.py` 8 tests OK; new candidate `out/native/build-m04a-shadertrace` (`m04a-shadertrace-20261214`, NRO `7A500461...0C9D`) built/audited PASS (`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805 relr_targets=30978`, link audit bytes=14605873, `nm -u` 0), NOT DEPLOYED; N08 OPEN; R47/R48/R49/R50 open; console verified netloader-ready); M04 ACTIVE for the legacy Recompile artifact, frozen as the N06 regression oracle (post-input guest freeze open; T02 not accepted). M02 DONE. T06 COMPLETE for the official A-H matrix; the separate save-persistence blocker is fixed (2026-12-12).** The devkitPro toolchain is installed at `C:\devkitPro`; `switch/smoke/` builds and passed the hardware test. The US 1.0 ROM is verified locally at `rom/SpaceStation Silicon Valley (USA).z64` (XXH3-64 `912a068aadb0d0c5`) and is gitignored — never commit it. Upstream is a sibling checkout at `..\SSSV-upstream`; its desktop binary `build-m02\SSSVRecompiled.exe` reaches the title screen. M03-T01 recorded the link graph in `docs/m03/link-graph.md`; T02 added `switch/CMakeLists.txt` (stub AArch64 NRO); T03 built the runtime static libraries; T04's interface decision is **ADR 0002, accepted** (D-16). T05's RT64 compile matrix and V01–V05 hardware probes are recorded; **ADR 0003A is accepted route-only, ADR 0003B remains proposed**, and the production renderer has not migrated. T06 executed the real SSSV entrypoint and presented native game output; the continuation correction is the empty dummy workload. The save-write failure was the libstdc++ `copy_file`/libnx incompatibility; patch `0004` provides the Switch rename rotation, write/close propagation and read fallback. Final artifact `7D754719...` passed the disposable Runtime persistence and two 120 s native game runs with `RESULT: PASS`, `failures=0`, clean shutdown and HIL PASS. Read `docs/m03/t06/persistence.md` and `docs/m03/t06/final-report.md` §22 before touching saving; read `docs/m03/t05/integration-gate.md` and `docs/m03/t05/v03-v04-hardware-results.md` before touching `switch/` or the RT64 patch set. No game code is committed in this tree; the native route compiles the pinned out-of-tree decomp checkout at build time.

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
| **Never commit ROM data or ROM-derived files.** `*.z64`, `RecompiledFuncs/`, `RecompiledPatches/`, `patches.bin`, `patches.elf`, the out-of-tree `mkst/sssv` checkout, generated data segments and extracted assets | `docs/licensing/position.md` §3. Gitignored — do not override |
| **Public source, no shipping** — `Hellsing/sssv-nx` is public by owner decision D-14. Allowed: original docs, tooling, the Switch stub, patches against GPL-3.0 runtime code. Forbidden: binaries/`.nro` releases, ROM or ROM-derived files, `SSSV_Recomp` code, GLideN64 | `docs/licensing/position.md` §4. Binary distribution still needs the §5 permission |
| **No GLideN64 in any artifact** | GPL-2.0-only, incompatible with the GPL-3.0 runtime |
| **No model or provider overrides** in any configuration | Project constraint |
| **Do not modify global user config** (`~/.config/opencode`, `~/.claude`, ECC) | Out of scope for this repo |
| **No invented commands, versions, or file paths** | Every claim in `docs/` names its evidence |
| **Never mark a hardware test passed without a human running it** | Evidence rule below |

## Native Switch tooling policy (owner-mandated, 2026-12-11)

Use established Switch-development tools for their intended purpose. A custom
equivalent, a file-browser navigation or an ad-hoc upload is not an acceptable
default. This policy is binding for every agent session and is mirrored in the
project `switch-hardware-testing` skill.

### Build and packaging

Use the existing CMake build, the pinned devkitA64 GCC, the installed libnx and
devkitPro packaging tools, `elf2nro` for NRO packaging, and SHA-256 for artifact
identity. Every hardware-tested artifact keeps a matching ELF and linker map.
Do not replace native build tools with custom equivalents.

### NRO deployment and launch

**Mandatory primary tool: devkitPro `nxlink`.** The installed executable is
`C:\devkitPro\tools\bin\nxlink.exe`. Inspect its help before changing usage.
Routine deployment uses explicit target addressing and an approved
project-specific destination, with an argument array rather than shell string
concatenation:

```
nxlink -a <configured-switch-address> -s -p /switch/sssvnx-<area>/<name>.nro <local.nro> --args "--test=<id> --run-id=<id>"
```

Verified semantics (switch-tools `nxlink.c`, Sphaira `source/nxlink.cpp`):
`-p` is the **console-side upload path**, not a host path; it may be an absolute
`/switch/...` path, and Sphaira creates parent directories recursively. `--args`
is parsed into NRO arguments. Do not assume semantics beyond the installed
source. Verify the destination root exists and is an approved
`/switch/sssvnx-*` path. Never put credentials or sensitive data in launch
arguments. `nxlink` writes the NRO to the card and Sphaira launches it, so the
on-card artifact can and must be re-hashed after launch.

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
