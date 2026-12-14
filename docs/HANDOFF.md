# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - the production path since ADR 0004 /
D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**console restart prohibited without fresh explicit owner instruction**).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete with
overlay 2 open, N05 Sprite2D host proof 200/200, N06 host oracle, N07 deferred
by owner, **N08 blocked by the missing first native hardware frame and no
durable startup diagnostic file**.

**Session 11 (2026-12-14)** committed the Horizon append-mode fix, the
tested direct FS diagnostic store, a dedicated bounded early boot trace
(`/switch/sssvnx-game/native-boot.log`) and the diagnostic-only strong
`__appInit`/`userAppExit` observer (commit
`d7093ed865dde5a0b5d1c214513b76c73dee4c2b`). It then ran one bounded hardware
experiment after the owner explicitly ordered testing; the app timed out with
no live marker and **no accessible boot or native diagnostic log**. No frame or
title is claimed; N08 remains open.

## Owner no-restart directive (binding)

On 2026-12-14, after `ready --timeout 180` returned `screen=unknown`/
`screen-unverified` and the agent wrongly escalated to `reboot --confirm`
(`recovery-20261214-143840-5uqe`, 58.1 s, netloader-ready), the owner
explicitly forbade any further console restart. **Never restart the Switch
without a fresh, explicit owner instruction for that restart.** Do not use
`switch_reboot`, `reboot --confirm`, `ready`/`recover` restart fallbacks, or
post-run recovery that can restart. `screen-unverified`/`unknown` is not
restart authorization. This directive is recorded in `AGENTS.md` and
`docs/HIL.md` §5.1/§11.2 (D-79).

## Session 11 result

- **Code commit:** `d7093ed865dde5a0b5d1c214513b76c73dee4c2b`; clean before docs.
  Pins clean (`mkst/sssv` `1ed404c`, `libultraship-nx` `90af8e5`, Shipwright-NX
  `ac8b23a`, libnx inspected v4.12.0 `7644c9b`). Frozen session-10/title
  artifacts verified unchanged before work.
- **Root defect fixed:** Horizon `FsOpenMode_Write` alone cannot extend a
  zero-length file; `platform_diag_store.c/.h` now opens with
  `Write|Append` (`0x6`, asserted in `platform_diag_store_switch.c` and shown
  in final ELF). Host TDD RED was `platform_diag_store_test` `66/14` (13 append
  defects after the local-validation assertion was corrected), GREEN `66/0`.
- **Early observer:** `boot_diag.c/.h`, `early_boot_sequence.c/.h`,
  `early_boot_diag.c` implement `SSSV-BOOT-DIAG v1` at fixed
  `/switch/sssvnx-game/native-boot.log` (256 records / 65,536 bytes / 32
  pending, bounded two open attempts, sticky failures) and a diagnostic-only
  strong `__appInit`/`userAppExit` preserving libnx v4.12.0 order and failure
  results. `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC` defaults OFF and requires
  `SSSVNX_NATIVE_DIAGNOSTIC=ON`; production links libnx's weak `__appInit`.
  No early devoptab fallback was added (documented source rationale in
  startup-diagnostics §14.3).
- **Host verification:** 14 native suites, **850 checks, 0 failures**
  (`gfx_translate 68, sprite2d_path 200, sched_core 38, run_verdict 35,
  dma_contract 32, overlay_dispatch 4, f3dex_accept 22, startup_diag 91,
  platform_logging 61, platform_diag_store 66, boot_diag 104,
  early_boot_sequence 76, native_args 17, boot_store_integration 36`); HIL
  **56 tests OK**; `switch_hil.py self-check` **31/31 PASS**. Security, C/C++
  and code reviews completed with no blocking findings; nonblocking findings
  (HIL FAT/save aliases, observer bookkeeping/status, ISC notice, capture error
  handling) were fixed and retested.
- **Final artifact:** `out/native/build-m04a-bootdiag` (build
  `m04a-bootdiag-20261214`; options `-LinkGame -Diagnostic
  -EarlyBootDiagnostic`, `SSSVNX_BUILD_GAME=OFF`,
  `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`). NRO
  `59108D5F9722068C36DD4F9DC2C36E46675F6D8814A7ACFAA571762BB775E987`
  12,337,208 B; ELF
  `44232F1B7AFFE69FB5BC60BFAD42CB7840FA5F66C9DBA243EF9733E7326FE704`
  26,990,576 B; map
  `273EA2FC673B571ACA1834B09A438A1DFE7CFCAB8CDB25B70DAE2A749C12169F`
  14,735,764 B; NACP
  `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378`
  16,384 B. `AUDIT phase=native result=PASS`, `nm -u`=0, strong `__appInit`
  `0x20720`, `userAppExit` `0x20830`, weak `__libnx_init` calls project
  `__appInit`, `__appExit` calls project `userAppExit`, store open mode `#0x6`.
  `DIAGNOSTIC_MANIFEST.txt` 4,320 B SHA-256
  `740DBC109223CC584F86701FD633A47F317A3A3405B11E8C1787CB6973BB9FC5`.
  Normal option-OFF control `out/native/build-m04a-bootdiag-offcheck`:
  `AUDIT PASS`, `nm -u`=0, weak `__appInit` `0x2c7f0`, no early symbols or
  `SSSV-BOOT-DIAG v1`/`native-boot.log` strings.
- **Hardware preflight and incident:** 2026-12-14T14:38:33Z `ready --timeout
  180` returned in 1.489 s `ok=false`, `canTransfer=false`, `screen=unknown`,
  `state=screen-unverified`, `probe=silent` (service reachable, battery 73 %,
  charging, uptime 3,231 s). The agent wrongly ran `reboot --confirm`;
  `recovery-20261214-143840-5uqe` restarted (58,127 ms, `http-power-restart`,
  HOME, Sphaira, netloader-ready, `canTransfer=true`, `inputCleared=true`).
  Owner prohibited further restarts; no restart has occurred since.
- **The single bounded launch (owner ordered testing after the incident):**
  native nxlink runner invoked with `restore=False`/`post_capture=False`
  (no recovery/input/reboot), `ensure=False`; run
  `m04a-bootdiag-20261214-1441`, local/on-card NRO `59108D5F...E987` matched,
  remote `/switch/sssvnx-game/sssvnx-native-bootdiag.nro`, args
  `--seconds=240 --stall-seconds=30 --run-id=m04a-bootdiag-20261214-1441`,
  host timeout 300 s, started 14:40:40Z, completed 14:45:41Z. Transfer:
  `5675550 sent (46.00%), 484 blocks`, `starting server`, `server active ...`;
  no live `RUN_ID`/`RESULT`/`APP_EXIT`; timeout 300,046 ms, exit 1, PID 8320
  not leaked; stderr empty. **Both `/switch/sssvnx-game/native-boot.log`
  (baseline and post) and `native-diag.log` (post) returned HTTP 404
  (`no such file or directory`)**: no accessible diagnostic file was
  established. `result.json` 4,209 B SHA-256
  `9AEA049A3908938B7FD15C8850CE9F723E342453CC9B96FA9A46DF2189B817EE`;
  `nxlink.stdout.log` 143 B `FF84192F...ECD1`; `nxlink.stderr.log` 0 B
  `E3B0C442...B855`; `post-run-checks.json` 817 B
  `542C0A36...8168`.
- **Post-run read-only checks (14:46:11Z):** status FW 22.5.0 / AMS 1.12.2,
  battery 74 % charging, controller attached, **uptime 412 s** (consistent
  with the single 14:39 restart; no further restart); crash reports 44 entries
  newest mtime `1796973392`, fatal_reports 1 entry same, fatal_errors 0 (no
  new report); screenshot HTTP 500 `0xe0ce capture failed`. **Post-run
  recovery NOT PERFORMED by design** to obey the no-restart order; no HOME or
  input, no netloader restore.
- **Boundary:** because the early strong `__appInit` observer creates
  `native-boot.log` before `appletInitialize`, absence of any accessible file
  means the early boot sink never achieved a durable attach. Stop/failure is at
  or before successful `fsFsCreateFile` in early `__appInit`: pre-`__appInit`
  launch/loader failure or hang, `smInitialize`/early `fsInitialize` failure or
  block, or early SD delete/create/open failure or block (later
  applet/`__nx_win_init`/`userAppInit` hang remains possible only if early
  attach failed). The append-mode fix was **not exercised end-to-end on
  hardware** because no file was created; proof is host tests + ELF `#0x6`.
  H2-H6 are not testable; no frame/title/graphics/input/gameplay claim; N08
  remains open.

## Next action (one)

**Host-only** (no console restart; fresh explicit owner instruction required
for any restart): investigate why even the earliest strong-`__appInit` observer
leaves no accessible `native-boot.log` - verify the on-card launch/chainload
path with non-restarting evidence and design a reviewed mechanism that can emit
durable evidence before/without `fsFsCreateFile`/`fsp-srv`. Do not repeat the
session-10/11 diagnostic runs, do not rebuild frozen artifacts, do not attempt
gameplay/overlay2/audio, keep the legacy Recompile/RT64 artifact frozen, and
claim no frame/title until hardware evidence establishes it. Full record:
`docs/m04a/startup-diagnostics.md` §14.11; `docs/m04a/native-source-route.md`
§18.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.** See
  D-79 / `AGENTS.md` / `docs/HIL.md` §5.1/§11.2. Unreadable screenshots are not
  authorization.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change.
- After a positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure` (see `docs/HIL.md` §11.2/§11.3).
  For no-restart runs disable post-run restore/recovery explicitly.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not proof of sleep or foreground identity. Always clear input after failures
  when safe/approved; do not use recovery that can restart.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
