# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`**, **M01 `DONE`**, **M03 `ACTIVE`** — T01–T04 done, **ADR 0002 accepted** (D-16).
T05 remains at the renderer/V01/V02 hardware gate. **ADR 0003 is proposed, not accepted.**
Option A is pinned and **blocked on an explicit prerequisite approval**.

New this session: the **HIL console harness is PREPARED — AWAITING_CONSOLE_BOOT** (D-22).
The owner's Switch SD card was mounted at `D:` and provisioned; the console has not been booted.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, `origin` =
`https://github.com/Hellsing/sssv-nx.git` (**public**, D-14). This session started at
`d98e3850b5441299b39eddfff3106e5a28c8eecc`.

## The one thing to know

**No hardware result exists yet.** The SD card is prepared and every file on it is hashed,
including a full backup and a dry-run rollback. Nothing has run on the console. V01/V02,
the memory probe, screenshots, input, nxlink, GDB and streaming are all unverified.

Second: **firmware is unknown.** The card proves Atmosphère 1.12.2 (HATS 2026-11-17), not the
Horizon version. Do not infer one from the other. `.100`/`/status` is the first real evidence.

Third: **SysDVR was deliberately not installed.** v6.3 is verified and staged in
`out/hil/staging/`. Its display-path hooks are firmware-sensitive and the firmware is unknown,
so activating it could cost a second SD extraction. Streaming is optional for HIL-001…004.

## What changed this session

1. **SD card identified** as the Switch card by multiple indicators (USB reader, MBR, FAT32,
   `atmosphere/`, `bootloader/`, `emuMMC/`, `HATS_VERSION.txt`), and by volume serial on every
   write. Nothing outside the card and `out/hil/` was touched.
2. **Backup + manifest + rollback.** Timestamped backup preserves relative paths. Manifest records
   pre/post SHA-256 per file. Rollback dry-run: **8 planned, 0 refused**.
3. **sys-autopilot 1.6.0 installed.** Archive SHA-256 matches GitHub's published digest. Installed
   to title `4200000000004150` (collision-checked), with bearer auth, mDNS name `sssvnx-dev`,
   logging on. **A token-line bug was caught and fixed** (a CRLF split the INI value, which would
   have left auth off); the manifest records the broken and fixed hashes. The provisioning script
   now hard-asserts the token line.
4. **GDB stub enabled.** `enable_standalone_gdbstub = u8!0x1` merged into
   `atmosphere/config/system_settings.ini`, CRLF and no-BOM preserved. The key is absent from the
   1.12.2 template but present in 1.12.2 source (`dmnt2_main.cpp:31-34`) and selects TCP 22225
   (`dmnt2_transport_layer.cpp:29`). `enable_htc` stays off, so the precondition holds.
5. **Frozen probes deployed** to `/switch/sssvnx-{nvk-smoke,mem-probe,smoke}/` and re-hashed on
   the card. Not rebuilt.
6. **Harness built** (project-local, no new dependencies): `tools/hil/` client library, CLI,
   deterministic image oracle, restricted 17-tool MCP adapter (`hil_switch_*`), rollback.
7. **Vision verified on the model**, not assumed: a synthetic red/green/blue PNG was generated,
   delivered through OpenCode and interpreted correctly. Deterministic pixel assertions exist as
   the model-independent oracle.
8. **ECC**: project skill `switch-hardware-testing` and subagent `switch-hardware-tester` created
   under `.opencode/`; both are discovered (the skill appears in the session's skill list).

## What is not done

- **C01–C07** — every post-boot capability check.
- **hbmenu navigation specs** — none recorded; the sysmodule cannot start NROs, so launch is
  screenshot-guided navigation plus log-growth proof.
- **HIL-001…004** — definitions exist under `tools/hil/testdefs/`; none has run.
- **V01/V02** — unchanged, awaiting hardware.
- **Streaming** — staged only.
- **Option A** — blocked on approval.

## Immediate next action

Owner: safely eject the SD card, insert it into the Switch, boot the existing Atmosphère
environment, connect it to the trusted development network, and confirm it is up.

Then: populate the private console address, run `C01` (`switch_status`), and proceed through
`docs/HIL.md` §7.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1); the OneDrive client is not running (D-12).
- Public **source** only (D-14). Never commit binaries/`.nro`/`.nsp`, ROM data, ROM-derived files,
  `SSSV_Recomp` code or GLideN64.
- Never commit console addresses, volume serials, device identifiers, bearer tokens, SD backups,
  private manifests or raw crash dumps. `out/` is gitignored for exactly this reason.
- `L:` is a network backup share; no build tree there.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH.
- Global `make` is Embarcadero; use GNU make by absolute path.
- Atmosphere 1.12.2 is C++17 for RT64: do not measure it at C++20.
- The HIL harness must never become a production dependency.

## If the console does not boot

The prepared configuration is reversible. Restore the single modified file from
`out/hil/sd-backups/<timestamp>/` and delete the seven added files, or run
`tools/hil/Rollback-SwitchSd.ps1 -Manifest <manifest> -Apply`. The GDB key and the
sys-autopilot sysmodule are the only boot-affecting changes; neither touches bootloader,
firmware, emuMMC configuration or save data.
