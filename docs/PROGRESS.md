# PROGRESS — current state

**This file is the single mutable pointer.** If it disagrees with any other document, this file wins until corrected.

---

## Now

| Field | Value |
|---|---|
| **Milestone** | `M03` — ARM64 compile (stub entrypoint) |
| **State** | M02 `DONE` · **M03 `ACTIVE`** · **HIL `OPERATIONAL` (with control-plane caveats)** · **V01–V04 `PASS`** · **V05 measured** · **native nxlink cycle proven** · **V06 prepared, not run** |
| **Last task** | 2026-12-11: native nxlink workflow enforced and proven (`-p`, `--args`, live RUN_ID, Application mode, clean exit, on-card hash); autonomous `/power/restart` added and executed; V04-5 dual-source oracle corrected; V06 dynamic-indexing fixture compiled; driver provenance reviewed; **architect review returned REVISE** (`docs/m03/t05/adr-0003-architect-review.md`) |
| **Blocked by** | **Sphaira 1.6.0 NXLink freeze + HOME sleep** block new hardware runs; **ADR 0003 needs revision (C1)** before the owner decides. V06 and the cache measurement have not run |

## Next action

> **One action only:** revise ADR 0003 per the architect's C1 (align the gate
> with V01/V02/V03 + surviving V04 + V06, move the driver to an open decision,
> qualify G1/G3 and the patch/effort count). V06 follows once the netloader is
> stable. Do not accept the ADR or start T06/M04.

## Open blockers

| Blocker | Affects | Owner | Note |
|---|---|---|---|
| ADR 0003 revision (C1) | M03 | agent | Architect verdict **REVISE**: three different gate predicates, untested/source-mismatched driver row, understated integration. See `adr-0003-architect-review.md` |
| Sphaira NXLink freeze + HOME sleep | HIL | agent/owner | Sphaira 1.6.0 stops processing the launch event after "Verbunden"; a sleeping console needs a physical wake. Autonomous `/power/restart` works, but netloader recovery does not. See HIL §11 |
| V06 dynamic indexing not run | M03 | agent | Fixture compiled (`out/rt64-vk-v06/rt64-vk.nro`, `0F8891D8…`); hardware run blocked by the HIL blocker |
| Dual-source oracle | M03 | agent | V04-5j withdrawn; the observed attachment-1 write is a potential NVK defect. V06 one-attachment test is prepared, not run |
| ADR 0003 acceptance | M03 | user | V01–V05 evidence is complete; V06/driver provenance are inputs. The decision is not made |
| Driver provenance review | M03 | user | Reviewed in `driver-provenance.md`: integrity and lineage verified, deterministic rebuild not established. Production selection still requires a decision |
| Pipeline-cache benefit | M03 | agent | Source path exists (NVK shader serialize/deserialize); cold/warm hardware measurement **NOT PERFORMED** |
| Descriptor-array dynamic indexing | M03 | agent | V04-5 never sampled; V06 is the corrected fixture, prepared not run |
| Teardown ordering defect | M03 | agent | Both orders legal; order A hang is a driver-defect candidate. Workaround: resources before pool |
| RDRAM allocation | M04 | agent | 64 MiB hypothesis; host reference passes 78/78; hardware probe built. The gameplay pointer trace is still required per reassessment §9 |
| License reply | M11 | user | **deferred by decision** — do not chase |

## Decisions on record

| ID | Decision | Date |
|---|---|---|
| D-1 | Build tree **stays in OneDrive** (owner choice). Mitigations recorded as R8 | 2026-12-10 |
| D-2 | Governance files + shader inventory first; no toolchain installs yet | 2026-12-10 |
| D-3 | License request **deferred** until later. Draft stays local, unsigned | 2026-12-10 |
| D-4 | **ADR 0001 accepted.** RT64 `9166076` on `plume`/`plume_deko3d` is the target architecture | 2026-12-10 |
| D-5 | **M01 disk decision:** install M01 dependencies only. 125.74 GB free measured on C:; no cleanup, no relocation. 20 GB free-space guardrail replaces the 30 GB target | 2026-12-10 |
| D-6 | **M01 toolchain:** devkitPro 3.0.3 installer + `pacman` inside `C:\devkitPro\msys2`. Installer's machine-PATH prepend removed (global `make`/`link` shadowing); PATH restored from backup. T03 criteria amended to `elf2nro`, `pacman`, absolute GCC path | 2026-12-10 |
| D-7 | **Smoke build convention:** artifacts under `out/smoke`; identity = 12-char HEAD + `-dirty`; `SOURCE_DATE_EPOCH` fixes the UTC stamp; `Makefile`/`*.mk` pinned to LF | 2026-12-10 |
| D-8 | **M01 closed.** T06 accepted with an explicit image/observation waiver; frozen NRO `dc28e399…4cd1` retained as the hardware-tested artifact | 2026-12-10 |
| D-9 | **Upstream bootstrap = sibling pinned checkout** at `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream`; supersedes M00-T03. Governance repo keeps no remote; sibling push URL set to `no_push` | 2026-12-10 |
| D-10 | **ROM verified local-only:** `rom/SpaceStation Silicon Valley (USA).z64`, XXH3-64 `912a068aadb0d0c5`. File ignored by extension; `rom/` folder tracked by a README | 2026-12-10 |
| D-11 | **Dependency package approved:** clang-cl (VS 18 component), libdragon MIPS64 prebuilt, xxhsum 0.8.4 | 2026-12-10 |
| D-12 | **R8 re-scoped:** OneDrive client is not running (0 processes, 0 services) and the owner states it never will be. Re-verify each session; procedural, not enforced | 2026-12-10 |
| D-13 | **M02 accepted `DONE`** with two waivers: second-machine check `NOT PERFORMED` (carried to M10); clean exit not honoured (frontend limitation) | 2026-12-10 |
| D-14 | **Repo stays public:** `origin` = `https://github.com/Hellsing/sssv-nx.git` (public; `origin/main` tracks this branch). Scope: source only — original docs, tooling, Switch stub, GPL-3.0 runtime patches. Binaries/`.nro`, releases, ROM-derived files, `SSSV_Recomp` code and GLideN64 stay prohibited. Commits are authored as `Hellsing <info@hellsing.dev>`; repo-local git identity pinned to match | 2026-12-10 |
| D-15 | **Opcode histogram withdrawn** from the public tree (`docs/m02/opcode-histogram.*`). Aggregate counts are almost certainly not protectable, but they are ROM-derived and §4 forbids ROM-derived data. Generator stays; its output path is now gitignored. Position §3 records the reasoning | 2026-12-10 |
| D-16 | **ADR 0002 accepted.** Strategy B stands; evidence sections corrected after audit. T05 scope: full RT64 matrix first, **no `select()` patch**, three RT64 platform patches recorded, uam licensed and vendored. Owner chose the `__SWITCH__` header guard over installing `switch-sdl2` | 2026-12-10 |
| D-17 | **Public notice obligations closed:** `LICENSES/` (GPL-3.0, MIT, Zlib, MPL-2.0), `THIRD_PARTY_NOTICES.md`, dated modification headers on both patches. Private LAN share path and the credential-name sentence redacted from published docs. No blanket repository licence — original material remains unlicensed until the owner decides | 2026-12-10 |
| D-18 | **Architecture reaffirmed: stay on static recompilation.** The owner reassessed whether the matching decompilation (`mkst/sssv`) should become the production foundation and decided **no** — it still targets MIPS/VR4300, the 32-bit N64 ABI, big-endian data and libultra; its NON_MATCHING mode is not a native ARM64 source port, and switching would add 64-bit, pointer-layout, endianness, asset, overlay and system-integration work without removing the F3DEX/S2DEX rendering problem. `mkst/sssv` is a **technical reference only**, never a production codebase. ADR 0001 and ADR 0002 reaffirmed, not rewritten | 2026-12-10 |
| D-19 | **T05 compile matrix recorded** (81 in-scope RT64 units: 54 clean / 27 failing at C++17; 3 root causes). Corrections: `char8_t` patch **withdrawn** (C++20 artifact — RT64 declares C++17), `-fno-exceptions` was a probe artifact, `sys/mman.h` added to the residual list, two hidden `static_assert`s found in `rt64_application_window.cpp`. **Renderer gate raised:** RT64 has no `DEKO3D` shader format, no HLSL→GLSL stage, and its descriptor layout needs 23 storage slots where 16 exist — none of which compile flags or vendoring can fix. T05 stops pending the owner's decision | 2026-12-10 |
| D-20 | **T05 recovery: NVK-first investigation.** Owner direction: reassess RT64 → Vulkan → Mesa NVK against the WaveRace RT64/NVK evidence; retain deko3d as fallback; no source-port migration; no M00–M02 reopening; no master-plan rewrite. Investigation recorded in [`renderer-reassessment.md`](m03/t05/renderer-reassessment.md); ADR 0003 is **proposed, not accepted**. G3 corrected to a deko3d-only limit; **no hardware test run**; driver dependency approval is the next gate | 2026-12-10 |
| D-21 | **T05 execution: Option P acquired as a probe only.** Both published SHA-256 values verified (tarball `4AB244F9…`, `libvulkan.a` `FF65A74B…`). The archive is an ICD, not a loader; an original loaderless dispatch was written. V01/V02 NRO `936C3CFB…` and memory-probe NRO `1BD75530…` are built and hashed. **No hardware run; no production integration; ADR 0003 still proposed.** Option A is pinned but blocked on an explicit prerequisite approval | 2026-12-11 |
| D-22 | **HIL console harness prepared on the owner's SD card** (authorized). sys-autopilot 1.6.0 installed (archive digest matches GitHub's published value) with bearer auth; Atmosphère standalone GDB stub enabled on TCP 22225 after verifying the key in the 1.12.2 source (the shipped template no longer documents it); frozen probes deployed under `/switch/sssvnx-*` with hashes re-verified on the card. SysDVR v6.3 verified and **staged, not installed**: firmware is unknown offline and a display-path mismatch risks the boot. Restricted 17-tool MCP adapter + rollback script are project-local. No firmware, bootloader, clock or save data changed. **Nothing is hardware-verified yet** | 2026-12-11 |
| D-23 | **Boot incident `2001-0132 (0x10801)` in `am` on FW 22.5.0.** No test NRO ran. Evidence preserved under `out/hil/incidents/boot-2001-0132/`. `0x10801` verified as kernel **LimitReached**. Leading hypothesis: **System Memory Pool 2 starvation from sys-autopilot 1.6.0** (4 MiB inner heap + 1 MiB installer chunk + BSS; NPDM `pool_partition: 2`), matching upstream issues #30/#28. The GDB stub is a weak candidate (Atmosphère #2834 blames `enable_htc`, which stayed disabled). **B00** restores the pre-install baseline: boot2 flag quarantined, `system_settings.ini` byte-identical to its pre-install hash. New policy: boot-affecting changes are serialized one at a time with a physical boot check. No CFW, firmware, bootloader or sysmodule removed | 2026-12-11 |
| D-24 | **B00 PASS, hardware-verified by the owner.** The console boots with the restored baseline, so the failure is tied to the changed configuration; individual attribution still requires B01/B02. **B01 candidate selected: B** — sys-autopilot 1.6.0 with `INNER_HEAP_SIZE` 1 MiB and `INSTALL_CHUNK` 64 KiB, `.bss` **2,399,592** vs stock **6,528,360** (−63 %), NPDM byte-identical, rebuild byte-identical. Candidate A (upstream PR #30 head) is **1.5.0**-based and lacks the 1.6.0 keep-alive fix; B2 (512 KiB) is the fallback; candidate C (strip install/saves/titles/oauth) is deferred. **Not deployed.** Netloader is off and the probes lack `nxlinkStdio`, so hardware tests wait on the owner | 2026-12-11 |
| D-25 | **B01 BOOT PASS and HIL is operational.** Candidate B was installed over Sphaira's FTP (no card removal) with the token rotated on card+host and `tokens.txt` absent; every write was verified by read-back. Port 4150 returns **401 unauthenticated / 200 authenticated**; screenshots, controller input, file read/write and scoped-path denials all work. **V01/V02 PASS** on both runs: V01 caps (API 1.3.305, descriptor indexing, 2.3 GiB heap) and V02 presentation (swapchain 3×1280×720 FIFO, acquire/submit/present all `VK_SUCCESS`, captured uniform clear frame RGB 12/89/229, clean exit via `+`). **HIL-002/003/004 PASS.** This is Option P only; ADR 0003 is **not** accepted, Option A is unchanged, and V03/V04 is not started | 2026-12-11 |
| D-26 | **V03/V04 PASS and V05 measured on hardware (Option P).** Two consecutive runs of `rt64-vk.nro` (`0C95B58A…`, `D97F9838…`) completed **90 checks / 0 failures** each. V03: 23/23 limits and features; 66-range common set with 18 immutable samplers, 21-range RSP set, 3-range framebuffer set and 8192-entry variable/partial/update-after-bind texture set all create; 8192 descriptors update in **0.29 ms**; an 8192-slot pool allocates an 8192-count set. V04: `HistogramClearCS` byte-exact, `FbWriteColorCS` byte-exact through a storage texel buffer, `RSPProcessCS` exact against an analytic CPU reference, `VideoInterfacePSRegular` exact, and the full raster pipeline (sets 0–3, 2×8192 arrays) draws `(0,0,0,7)` colour and `(255,255,255,255)` coverage on all 1024 pixels. V05: pipeline creation dominates (**569.68 ms** for the raster pipeline) against a **0.060 ms** submit+fence and **5.6 µs** dispatch; 64 MiB host write 5177 MiB/s; 16 MiB device copy 3597 MiB/s; descriptor updates 0.1 µs each. Three probe defects were found and fixed (immutable-sampler indexing, a one-element image-info array for 8192 descriptors, and an SPIR-V opcode decode). **New driver finding:** destroying a descriptor pool before the buffers it referenced, then freeing them, hangs NVK; resources must be destroyed before the pool. ADR 0003 remains **proposed, not accepted**; deko3d G1/G2/G3 remain unresolved; no production integration | 2026-12-11 |
| D-27 | **Native Switch tooling policy (owner-mandated).** nxlink is the primary NRO deploy/launch path, Sphaira's NXLink receiver the primary netloader, `nxlink -s` the primary live log, and the restricted HIL adapter the console observation/control path. File-browser deployment is last-resort only. Persisted in `AGENTS.md` and the `switch-hardware-testing` skill; harness records `deployment_method` | 2026-12-11 |
| D-28 | **Autonomous recovery authorized.** Owner permits the agent to restart broken services and reboot the console on its own. Implemented as authenticated `POST /power/restart` (`reboot --confirm`), tested on hardware, plus an nxlink `spsmShutdown(true)` recovery NRO fallback. A sleeping OS still needs a physical wake. Sleep plans read back `Never` for handheld and console, but HOME idle sleep remains | 2026-12-11 |
| D-29 | **V04-5j dual-source oracle withdrawn.** SPIR-V declares `Location 0 Index 0/1`; Vulkan says Index is the second blend input for Location 0, not attachment 1. The observed attachment-1 write is **unclassified** until V06, which is prepared. Driver provenance reviewed: published hashes match, lineage `nxvk switch-mesa-25.0.7` (branch head `96e6e7b`), deterministic rebuild not established; MIT/permissive for this lineage | 2026-12-11 |
| D-30 | **ADR 0003 architect verdict: REVISE.** The route is supported but the ADR has three inconsistent gate predicates and a driver row that names an untested lineage. Recommended split: 0003A route (accept after C1) and 0003B driver/production (withhold until V06, cache measurement, provenance choice and lifetime/churn work). No acceptance recorded | 2026-12-11 |

## Session log

| Date | Milestone | What changed |
|---|---|---|
| 2026-12-10 | M00 | 8-document M0 set committed (`c5ae2f2`); pins independently re-verified; shader pipeline characterised |
| 2026-12-10 | M01 | M01 opened; blind resume test PASS; disk measured; dependency inventory recorded; doc corrections C1–C7 |
| 2026-12-10 | M01 | T03 verified: devkitPro 3.0.3 + `switch-dev` (GCC 16.1.0, libnx 4.12.0, 173 packages); installer PATH prepend reverted; criteria amended |
| 2026-12-10 | M01 | T04 verified: smoke app builds AArch64 ELF + NRO, 0 warnings; reviews applied; `.gitattributes` pins Makefile to LF |
| 2026-12-10 | M01 | Incident: unbounded grep (lost path operand + login-shell CWD) scanned the profile; process tree killed; AGENTS.md search-scope rule added |
| 2026-12-10 | M01 | T05 verified: two clean builds byte-identical; NRO header/segments/assets validated; artifact frozen for T06 |
| 2026-12-10 | M01 | T06 verified: 8/8 PASS on `d35a8ee2152e`; image/observation requirement waived by owner; M01 open for T07 |
| 2026-12-10 | M01 | M01 closed: T07 re-verified packages, PATH and frozen artifact; retrospective recorded; M02 blocked on ROM |
| 2026-12-10 | M02 | Opened: ROM `912a068aadb0d0c5`; upstream `a4dbfe4` + submodules; N64Recomp built; `patches.elf` 158,032 B; 1812 functions; RSP identical |
| 2026-12-10 | M02 | Desktop build `SSSVRecompiled.exe` 18,162,176 B; title screen reached; codegen/patch regeneration byte-identical; docs corrected |
| 2026-12-10 | M02 | **M02 accepted `DONE`** with two waivers; state pointer moved to M03 |
| 2026-12-10 | M03 | Opened; T01 link graph recorded; plume interface divergence and `RECOMP_FUNC_WEAK` absence confirmed |
| 2026-12-10 | M03 | T02 verified: `switch/` CMake root builds an AArch64 ELF + valid NRO (`sssvnx-stub.nro`, 208,952 B) |
| 2026-12-10 | M03 | T03 verified: `libsssvnx_ultramodern.a` + `libsssvnx_librecomp.a`; runtime patch recorded; mods/LiveRecomp excluded |
| 2026-12-10 | M03 | T04 spike measured: interfaces are a strict superset relation (+5/−0 virtuals, 0 signature changes); RT64's own interface cannot compile for `__SWITCH__`; sa2-nx interface yields **0** interface diagnostics across 9 RT64 TUs; deko3d fails RT64's interface with 18 missing entities |
| 2026-12-10 | M03 | T04 also found: `plume_deko3d` needs uam as a **library** (`uam_api.h` absent from devkitPro) and — as later disproved — RT64 was reported to need a `select()` patch in `rt64_hlsl.h`. ECC subagent delegation **blocked** by `experimental.subagent_depth = 1` |
| 2026-12-10 | gov | **D-14:** public repo kept with a bounded source-only scope. T04 commit re-authored from `SSSV agent <agent@local>` to `Hellsing <info@hellsing.dev>` (now `16d3cd6`); repo-local git identity pinned. Licensing §4, AGENTS.md, HANDOFF, RISKS updated to match |
| 2026-12-10 | M03 | **T04 audit:** probe omitted `HLSL_CPU`/`FFX_GCC`; same 9 units re-run **886 → 2**. 86-of-221 unit sweep with correct defines: **50 clean / 36 failing** (SDL2 30, thread 1, `char8_t` 2, `zstd` 1, hasher 1). `select()` patch not required |
| 2026-12-10 | gov | **D-15 / D-16 / D-17:** histogram withdrawn; ADR 0002 revised and accepted; `LICENSES/` + `THIRD_PARTY_NOTICES.md` + dated patch notices added; two personal-infrastructure disclosures redacted. Compliance findings and T05 scope recorded in M03 |
| 2026-12-10 | M03 | **T05 gate:** full RT64 matrix recorded (`docs/m03/t05/compile-matrix.md`) — 81 in-scope units, 54 clean / 27 failing at C++17 under the real defines; include-path precedence proved worth 31 units; warnings deduplicated 674→17 (2 in RT64's own code). Three corrections to the accepted patch list. Renderer gate raised: shader-format, HLSL→GLSL and descriptor-capacity blockers verified against source; T05 stopped for owner decision |
| 2026-12-10 | M03 | **T05 recovery:** six ECC specialist investigations plus one adversarial `code-reviewer` pass; WaveRace RT64/NVK mechanism reconstructed; 56 SPIR-V blobs and NVK feature/limit matrix verified; deko3d G2 corrected (`deko3d_glsl.py` exists) and G3 corrected to a deko3d-only limit; runtime memory recommendation 64 MiB (supported hypothesis); V01/V02 probe source compile-checked; **no hardware run, no dependency installed**. ADR 0003 proposed, not accepted |
| 2026-12-11 | M03 | **T05 execution:** Option P tarball + archive hashes verified; packaging gap (`vk_video`) fixed with a version-matched overlay; loaderless ICD dispatch written; V01/V02 NRO built (11,993,144 B). Option A source pinned, prerequisites audited and blocked on approval |
| 2026-12-11 | M03 | **Memory probe:** portable core + Switch NRO (241,720 B); host reference 78/78 PASS; measured 48 MiB arena and o1heap power-of-two payload halving; KSEG1/KSEG2 outside 64 MiB; raw `MEM_*` unchecked |
| 2026-12-11 | M03 | **V03/V04 fixtures:** 62 SPIR-V blobs and 28 declared descriptor sets parsed; 23 raster / 21 RSP storage-class ranges reproduced; 8,192-image array confirmed. Static only; hardware gated on V01/V02 |
| 2026-12-11 | M03 | **ECC review:** `architect`, `cpp-reviewer`, `code-reviewer`; fixed a hardware-fatal `padUpdate(0)` call, a latent device-load null path, instance teardown, swapchain guards and memory-probe assertion quality |
| 2026-12-11 | HIL | **Console harness prepared:** SD card identified (`D:`, FAT32) and provisioned after backup; sys-autopilot 1.6.0 installed (auth on); standalone GDB stub enabled on 22225 from 1.12.2 source evidence; three frozen probes deployed and hashed on-card; SysDVR v6.3 staged but deferred. Added restricted MCP adapter (`hil_switch_*`, 17 tools), CLI, deterministic image oracle, rollback dry-run 8/0, project skill + hardware-tester agent. **No hardware result** |
| 2026-12-11 | HIL | **Boot incident:** first boot fataled `2001-0132 (0x10801)` in `am` on FW 22.5.0 before any test NRO. Fatal + crash reports recovered; `0x10801` verified LimitReached; leading cause sys-autopilot Pool 2 demand (upstream #30). **B00** applied: boot2 flag quarantined, settings restored byte-identical (`DC87C2CC…`), all other sysmodules unchanged, NRO hashes unchanged. Awaiting physical boot |
| 2026-12-11 | HIL | **B00 PASS** (owner). Netloader off; probes use `consoleInit` only (no `nxlinkStdio`). Built candidates from pinned 1.6.0: B (1 MiB heap/64 KiB chunk) `.bss` **2,399,592**; B2 (512 KiB) **1,875,304**; A (PR #30 head, 1.5.0 base) **1,839,672**; stock **6,528,360**. NPDM identical, rebuild deterministic. `Provision-B01.ps1` + rollback prepared; **not deployed** |
| 2026-12-11 | HIL | **HIL-002 PASS on hardware:** memory probe via Sphaira NXlink, `checks=78 failures=0`, arena 50,331,488 B, 383/23 block counts — identical to the host reference. Evidence: owner photo; `sdmc:/mem_probe.log` pending. NVK V01/V02 not run |
| 2026-12-11 | HIL | **B01 installed over Sphaira FTP and booted:** candidate B `1A25D243…`, token rotated card+host, `tokens.txt` absent, flag created last; every write read back. Port 4150 **401/200**, status Atmosphère 1.12.2 / FW 22.5.0. Screenshots, input, file hash/read/write and path denials verified |
| 2026-12-11 | HIL | **V01/V02 PASS:** NVK probe launched autonomously via injected input; V01 caps complete (API 1.3.305, descriptor indexing, 2.3 GiB heap); V02 swapchain 3×1280×720 FIFO, acquire/submit/present `VK_SUCCESS`, uniform clear frame RGB 12/89/229, clean `+` exit recorded. HIL-003/004 PASS. Option P only |
| 2026-12-11 | M03 | **V03/V04 PASS, V05 measured (hardware, Option P):** `rt64-vk` probe, 90 checks / 0 failures twice. 66-range common set, 21-range RSP set, 8192-entry texture set all accepted and executed; 5 genuine shader fixtures byte/value-exact; raster pipeline 569.68 ms to create, submit 0.060 ms, dispatch 5.6 µs. Three probe defects fixed; one driver teardown-ordering defect recorded. ADR 0003 still proposed |
| 2026-12-11 | HIL | **NXLink launch path established:** Sphaira's receiver starts NROs over `nxlink -s` without controller navigation; `sssvnx-rt64-vk` added to the writable prefixes and `/rt64-vk.log` to the readable files. Console recovered twice from hung probes via HOME → close, no reboot |
| 2026-12-11 | gov | **D-27/D-28/D-29:** native tooling policy persisted in AGENTS.md + skill; autonomous restart implemented and tested; V04-5j withdrawn and driver provenance reviewed. HIL self-check 26/26. V06 fixture compiled (`0F8891D8…`), hardware run blocked by Sphaira NXLink freeze/HOME sleep |

---

## How to update this file

- Overwrite `Now` and `Next action` every session. Do not append history here.
- Keep exactly **one** next action. If there are two, the second belongs in the milestone file.
- Move finished work into the milestone file, not into this list.
- Append one row to the session log per session that changes tree state.
