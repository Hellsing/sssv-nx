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
| M03 | ARM64 compile + native game integration | `DONE` | — | Owner accepted 2026-12-12. Stub NRO ok; runtime libs ok; ADR 0002; RT64 matrix; V01-V06 hardware PASS; T05 CLOSED; **T06 COMPLETE 2026-12-12**: real link, memory 78/78, real entrypoint, real F3DEX tasks, VI presents, owner panel observation, clean shutdowns; **save persistence FIXED 2026-12-12** (patch 0004, artifact `7D754719...`). M04 opened |
| M04 | Runtime bring-up | `ACTIVE` | M03 + M02 | Official: boots past `recomp_entrypoint`, threads/VI/timers stable >=60 s, clean `nxlink` log. T01 native input: detection/digital/analog **PASS** on 10 clean runs; genuine title gate/exit, overlay0, owner-selected first level and a few seconds of owner-controlled movement reached; **post-input guest freeze** open. T02 bounded clean evidence strong but not accepted. **Performance recovery (owner-priority integration fix, not M09):** single-pass verified and faster (title 19.05 -> 28.55 DL/s; level 6.57 -> 11.94 DL/s); the title-exit wrap is root-caused to the guest drain `func_8012A400` zeroing `D_80152EBC` with a frame in flight; patch `0007` rejected; the local accounting correction prevents the wrap and reaches level 1 but is game code and is not committed. **Legacy route since ADR 0004; frozen as the N06 regression oracle.** See [M04](M04-runtime-bringup.md) and [transition-trace](../m04/transition-trace.md) |
| M04A | **Native source route (production)** | `ACTIVE` | M03 + owner directive D-73 | Regular build compiles `mkst/sssv` `1ed404c` C for ARM64 Horizon OS and hosts it on `libultraship-nx` `90af8e5`. N03 host completion; N04 asset/address closure (overlay-2 open); N05 Sprite2D host proof 200/200; **N08:** frozen NRO `300EDE65...5EBE` launched (owner-observed) to a black screen with no markers/frame; reviewed diagnostic NRO `1CA4790D...FC2BF` ran once as `m04a-diag-20261214-143846-l2wk` (transfer/on-card match, no live output, **no durable startup file/header** (HTTP 404 pre/post), screenshots `0xe0ce` (capture unavailable; not proof of app identity/black display) through 300 s timeout, no new crash/fatal, auto recovery restored Sphaira); boundary before successful durable file creation (`fsOpenSdCardFileSystem`/`fsFsCreateFile`) in `userAppInit()` (pre-hook libnx including `__nx_win_init`/applet focus wait, or FS failure/block). H2–H6 not testable; no frame/title. The 5.65 MB transfer-limit reading is retired. See [M04A](M04A-native-source-route.md) and [record](../m04a/startup-diagnostics.md) §13 / [route record](../m04a/native-source-route.md) §17. **Session 13 (2026-12-14, hardware):** reviewed symbol-corrected artifact `out/native/build-m04a-symfix` (NRO `9B64D9F4...0498BD`, unchanged/re-hashed) was deployed once as `m04a-symfix-20261214-170952-1` after non-restarting readiness; on-card SHA matched, nxlink exit 0 in 4,592.41 ms, live `SSSV_NATIVE_BOOT`/`RUN_ID`/`RESULT`/`SSSV_NATIVE_APP_EXIT status=clean`; fresh `native-diag.log` 3,126 B (55 valid records) shows platform init and all 9 libultraship `Init*` steps success (`LUS_INIT_RETURN=0`) and game boot entered, then `GAME_ROM_RETURN=-1`/`ROM_PROBLEM=open` on `fopen("sdmc:/switch/sssv/rom.z64")`; verdict FAIL `rom-open`; no `GAME_ENTRY_ENTER`, graphics, frame or title. `native-boot.log` HTTP 404 (diagnostic gap); no new crash/fatal; post-run screenshots `0xe0ce`; uptime continuous, no restart. Host 15 suites 892/0, validator 21, HIL 71, self-check 31/31; C0 built not deployed; independent cpp/security reviews PASS, fresh-context post-run code-reviewer NON-BLOCKING (explore/architect/general contributions recorded in handoff). Record [`../m04a/startup-isolation.md`](../m04a/startup-isolation.md) §11, [`../m04a/startup-diagnostics.md`](../m04a/startup-diagnostics.md) §16, [`../m04a/native-source-route.md`](../m04a/native-source-route.md) §20. **Session 14 (2026-12-14, hardware + host):** ROM path blocker resolved on hardware with unchanged symfix NRO `9B64D9F4...0498BD` and `--rom=sdmc:/switch/sssvnx-game/rom.z64` (run `m04a-rompath-20261214-1727-1`): verified ROM loaded (`ROM loaded bytes=8388608 name=Silicon Valley country=E crc=BFE23884/EF48EAAF`), `GAME_ROM_RETURN=0`, `ROM_PROBLEM=ok`, `GAME_ENTRY_ENTER`/`GAME_ENTRY_RETURN=0`/`GAME_BOOT_RETURN=0`; then `SSSV_NATIVE_FATAL threadCreate id=1 rc=0xe001` (InvalidPriority) / `threadStart rc=0xe401` (InvalidHandle), no game thread/DMA/scheduler/graphics, FAIL `no-game-frame`, clean exit. Metadata-only hash verified `/switch/sssvnx-game/rom.z64` size 8,388,608 SHA `b125bf0d...ba473`; delayed `native-boot.log` recovered with `SD_MOUNT_RETURN value=0`; post-run HOME frame verified; no restart. Root cause fixed in host TDD `7596bb3`->`797e2d5`: shared default `sdmc:/switch/sssvnx-game/rom.z64` + bounded path validation, priority mapper 0x1C..0x3B, sticky thread-create/start failure. Candidate `out/native/build-m04a-rompath` (`m04a-rompath-20261214`, NRO `F83568B8...F41DF`, ELF `4CA4875A...66D338`, map `3B932E04...16BFED`, manifest `84E5FF64...B3A0`) built/audited PASS (16 suites 1,429/0). **Session 15 (2026-12-14, hardware + host):** that candidate was deployed once unchanged without `--rom` (`m04a-rompath-20261214-1836-1`): default ROM loaded/validated, no threadCreate/threadStart fatal, original thread1/6 ran through ROM header DMA (`region=US`), scheduler creation, controllers/EEPROM `reset all data - 3..0`, overlay 1 load (`SSSV_NATIVE overlay=1 linked=native`), then output stopped; main completed first pump (`FIRST_GFX_PUMP_RETURN=0`, `FIRST_GAME_FRAME_RETURN=0`) but no 10 s progress/graphics task; host timeout 90.19 s, app did not exit, no new crash/fatal, screenshot `0xe0ce`, one close-app attempt failed closed `screen-unverified` after one HOME, no restart; delayed `native-diag.log` (3,021 B `537238BC...769D84`) and `native-boot.log` (2,624 B `34FD7F5D...240E`) recovered. Confirmed source defect on the executed path (leading explanation; exclusive causality not hardware-proven): guest-thread LUS ControlDeck/CVar init vs main pump race; fixed TDD `012a6c2`->`d40e7d3` + hardening `8393c2c` (main preinit/fail-closed input-preinit, cached guest mask, lifecycle returns, scheduler start checks/partial cleanup, token-table returns, live markers); 17 suites 1,454/0. New candidate `out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`, NRO `9345B401...222046`, ELF `1BAFEB7A...1E16F4`, map `BE8AA554...1CD373`, manifest `7DFAA3AA...A6C42C`) built/audited PASS, **NOT DEPLOYED**; N08 open. |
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
| **M04A N08** - ROM path blocker resolved on hardware 2026-12-14 (session 14); next blocker is original thread creation: unchanged `m04a-symfix-20261214` with `--rom=sdmc:/switch/sssvnx-game/rom.z64` loaded the verified 8 MiB ROM, reached `GAME_ENTRY_ENTER`/`GAME_BOOT_RETURN=0`, then failed `threadCreate id=1 rc=0xe001` (InvalidPriority; old map produced 0x3E outside nx-hbloader 0x1C..0x3B mask) and `threadStart rc=0xe401` (InvalidHandle); no ROM header DMA/scheduler/graphics/frame/title; clean exit, no restart. Metadata-only ROM hash matched local; delayed boot log showed `SD_MOUNT_RETURN value=0`. Candidate `out/native/build-m04a-rompath` (`m04a-rompath-20261214`, NRO `F83568B8...F41DF`) fixes shared ROM default path + non-truncating validation and priority mapping inside 0x1C..0x3B; host 16 suites 1,429/0, artifact/link audits PASS; **NOT DEPLOYED**. Next: one bounded hardware run of the candidate. |
| **M04A N04** - overlay-2 data closure remains (gameplay entry); host asset/address closure done | M04A | agent |
| **M04A N07** - source-backed audio synthesis (pinned decomp ships only `csplayer.c`; synth is a MIPS blob) | M04A | agent |
| **None for T05** — C7 closed by owner observation 2026-12-11; C4 production driver decision deferred by owner for the experimental integration | — | — |
| **M04 T01** - title gate/exit, overlay0, first menu action and a few seconds of owner-controlled player movement proven on `4AE6948D...`/`F0D463FD...`; **post-input guest freeze** open; owner stopped console testing; next: host-only freeze localization from the frozen log/screenshot | M04 | agent/user |
| **M04 performance** - single-pass verified/faster; title-exit wrap root-caused to `func_8012A400`'s unconditional `D_80152EBC = 0` with a frame in flight; patch `0007` rejected; local accounting correction verified but not landable (game code). Single-pass remains PARTIAL; full renderer is the baseline | M04 | user decides on a game-code patch / agent otherwise |
| **M04 T02** - official 60 s stability and clean `nxlink` log on the new artifact | M04 | agent |
| **C4 production driver** — Option P is experimental; production provenance/source build remains open. Deferred to a later gate, does not block M04 | M03 → release | user |
| **Option A prerequisites** — MSYS2 clang64/LLVM, meson/ninja/flex/bison, Rust `aarch64-unknown-linux-gnu`, Switch zlib/expat/zstd; exact request recorded | M03 production candidate | **user** |

## M00 retrospective

Two things went wrong and are worth carrying forward:

1. **The shader risk was mis-framed at first.** It described a Windows-only code path the port never reaches. Reading the source corrected it. Rule: characterise a subsystem from its call sites, not from its most complex file.
2. **Two counts were wrong** (56 HLSL files, ~47 spec constants). Both were inherited from a research pass rather than measured. Rule: any number that appears in a plan gets a command that produces it.

Both errors were caught inside one session at zero engineering cost — which is the argument for doing risk analysis before toolchain spend.
