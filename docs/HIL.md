# HIL — hardware-in-the-loop console harness

Status: **OPERATIONAL - B01 boot PASS; V01-V04 PASS, V05 measured; native nxlink cycle proven; unified recovery hardware-verified; console restart prohibited without fresh explicit owner instruction (D-79, 2026-12-14)**.

The resource-reduced B01 build is installed and boots the console. Screenshots, controller input,
file access and authenticated status all work from the host, and the frozen NVK probe was launched
end-to-end without owner interaction. See §8–§10.

This document is the durable record of the physical-console test setup. It holds
no credentials, addresses or device identifiers; the bearer token lives in
`%LOCALAPPDATA%\sssvnx-hil` (outside the OneDrive sync root, ACL-restricted to
the owner) and raw evidence lives in the gitignored `out/hil/` tree.

---

## 1. What exists

| Layer | Location | Tracked |
|---|---|---|
| SD provisioning (one-time) | `out/hil/install-sd.ps1` | no (output tree) |
| Rollback | `tools/hil/Rollback-SwitchSd.ps1` | yes |
| Client library | `tools/hil/hil_switch.py` | yes |
| Operator CLI | `tools/hil/switch_hil.py` | yes |
| MCP adapter (restricted) | `tools/hil/mcp_switch_server.py` | yes |
| Deterministic image oracle | `tools/hil/image_stats.ps1` | yes |
| Declarative tests | `tools/hil/testdefs/` | yes |
| hbmenu navigation specs | `out/hil/apps/` | no (local) |
| Run evidence | `out/hil/runs/` | no (local) |
| Backups + manifests | `out/hil/sd-backups/`, `out/hil/manifests/` | no (local) |

The MCP adapter is registered in the project `opencode.jsonc` as server `hil`,
so its tool names are `switch_*` (e.g. `switch_ready`, `switch_nxlink_run`). It
exposes **25** tools and no other console route. `switch_ready` (aliases
`switch_recover`, `switch_netloader_restore`) is the preferred first call for
an unknown state and is **always non-restarting** under D-79; `switch_unlock`
and `switch_close_app` are non-restarting too (a hung foreground NRO may and
should be closed with `switch_close_app` to continue autonomous testing).
`switch_reboot` is a separate manual exception requiring BOTH `confirm=true`
and `owner_authorized=true` only after a fresh explicit owner instruction;
a general confirmation flag alone is not authorization. The sysmodule's
wider surface (title install/uninstall, saves, power-off, settings, DNS,
arbitrary delete) is not exposed by the adapter and no tool can construct a
request to it. The operator CLI additionally offers `auth-check` and
`nxlink-run`; `nxlink-run` is repo-contained, `.nro`-only, hash-printed and
documented, and it is not reachable through the MCP surface.

## 2. Console software state (as prepared)

| Item | Value | Evidence |
|---|---|---|
| CFW pack | HATS 2026-11-17 (`HATS_VERSION.txt`) | card file |
| Atmosphère | **1.12.2** | HATS pack metadata |
| Hekatos | 6.5.5 | HATS pack metadata |
| Firmware | **22.5.0** | fatal report `2001-0132`, 2026-12-11 |
| Boot mode | emuMMC present (`emuMMC/emummc.ini`) | card layout |

Firmware was unknown during the offline preparation; the boot incident established
it as **22.5.0** from the console's own fatal report.

## 3. Installed for HIL

### 3.1 sys-autopilot 1.6.0

> **Disabled after a boot failure.** `boot2.flag` was removed on 2026-12-11 and the
> file is quarantined host-side. The sysmodule and its authenticated config remain
> installed but inert. See §8 for the evidence and the upstream resource issue that
> makes a boot-time start unsafe on firmware 22.x.

- Source: `TooTallNate/sys-autopilot`, release `1.6.0`.
- Archive SHA-256 `F14CECB9E596557ADF15E981FE61BC86CFB61F1AFCEFC4F918F8903BCFDF9BCD`
  matches the digest GitHub publishes for that release asset.
- Installed files:
  - `atmosphere/contents/4200000000004150/exefs.nsp` (258,110 B,
    SHA-256 `4AD31368B74E6CA3858DD515CD9A72FEC5599D58476730A396EDB2469080A789`)
  - `atmosphere/contents/4200000000004150/flags/boot2.flag` — **removed** after the
    boot incident and quarantined host-side; the sysmodule is now inert
- Config `config/sys-autopilot/config.ini` (SHA-256
  `283DF1DEA324DE9B1042743ECE0DD0E90FA335C7268C4E06815CBF8615B057D9`):
  port 4150, bearer-token auth, mDNS hostname `sssvnx-dev`, file logging on.
- Title ID `0x4200000000004150` does not collide with any installed sysmodule.

### 3.2 GDB stub

Atmosphère 1.12.2 moved the stub into `dmnt.gen2`. The 1.12.2 source
(`stratosphere/dmnt.gen2/source/dmnt2_main.cpp:31-34`, `dmnt2_transport_layer.cpp:29`)
reads `atmosphere!enable_standalone_gdbstub` to choose the TCP transport and
listens on **22225**. The shipped `config_templates/system_settings.ini` no
longer documents the key, so this was verified from source rather than from the
template.

Added to `atmosphere/config/system_settings.ini`, merging one key and preserving
the file's encoding (no BOM) and CRLF endings:

```ini
; Standalone GDB stub: select TCP transport (port 22225) instead of HTC.
; Added by the sssv-nx HIL setup. Requires enable_htc to remain disabled.
enable_standalone_gdbstub = u8!0x1
```

`enable_htc` remains commented out, so the standalone stub's precondition holds
and no HTC-dependent workflow is displaced. No other setting was changed.
GDB is **NOT TESTED** until a real attach/backtrace/detach succeeds.

**Port 22225 is unauthenticated.** Anyone on the same LAN who can reach it gets
debug registers and process memory, which is a much stronger capability than the
token-protected HTTP surface. Keep the console on the trusted/isolated dev
network, do not port-forward, and treat the stub as a development-only exposure.

### 3.3 Deferred: streaming

`SysDVR` v6.3 was downloaded and verified
(`D86B0D5C88B8882D52D477B6A0892BB406B5999D0BB61E2888EC5BEB2428DB6F`) and is
staged locally, **not installed**. Reason: the console firmware is unknown
offline, and SysDVR's display-path hooks are the component most sensitive to a
firmware mismatch. An incompatible display hook risks the boot, which would cost
the owner a second SD extraction. Streaming is optional for HIL-001…004, so it
is deferred until `/status` reports the real firmware.

Note: an older SysDVR sysmodule is *not* installed either — `config/sysdvr/` and
`switch/SysDVR-conf.nro` are leftovers, and the real title ID
(`00FF0000A53BB665`) is absent from `atmosphere/contents/`.

SysDVR captures system-wide, so no probe or project NRO needs capture support
added to it. Its own cost is documented by upstream as roughly 1 MB of sysmodule
RAM (about 500 KB for the USB-only build); screenshots through `caps:sc` are
momentary and add no resident module. Record both when performance numbers are
taken, and never compare a capture-active run with a capture-free one.

Unrelated pre-existing sysmodules (`sys-clk`, `sys-patch`, `ldn_mitm`,
`SaltyNX`, `nx-ovlloader`, MissionControl, `emuiibo`) were left untouched. No clock,
voltage or bootloader setting was changed.

## 4. SD-card paths

Fixture paths added by the one-time provisioning:

```text
atmosphere/contents/4200000000004150/exefs.nsp
atmosphere/contents/4200000000004150/flags/boot2.flag
config/sys-autopilot/config.ini
switch/sssvnx-nvk-smoke/nvk-smoke.nro      936C3CFB…CAA4BAD
switch/sssvnx-rt64-vk/rt64-vk.nro           0C95B58A…18C57C9E
switch/sssvnx-mem-probe/mem-probe.nro      1BD75530…21C4BD2
switch/sssvnx-smoke/sssvnx-smoke.nro       DC28E399…F711F4CD1
switch/sssvnx-hil/README.TXT
```

Modified: `atmosphere/config/system_settings.ini` (one key; original backed up).

Nothing else on the card was written. The frozen artifacts were copied, never
rebuilt; their hashes match the recorded values byte-for-byte.

**Canonical gameplay layout (active):**

```text
switch/sssv-game/sssv-nx.nro               one game NRO, overwritten per deployment
switch/sssv-game/rom.z64                   verified US 1.0 ROM (XXH3-64 912a068aadb0d0c5)
switch/sssv-game/native-diag.log           durable startup/run diagnostics
switch/sssv-game/native-boot.log           early boot diagnostics (diagnostic builds)
switch/sssv-game/native-snapshot.log       snapshot observer (diagnostic builds)
switch/sssv-game/default.sav               native runtime save (cwd-relative)
switch/sssv-game/saves/                    legacy/isolation saves (owner data; never auto-migrated)
```

The former `switch/sssvnx-game/` game folder is retired for active code, tools and
HIL policy; its historical logs and owner data are left untouched until the
owner performs the migration runbook in §5.2.

## 5. Safety model

- Writes are restricted in code to `/switch/sssv-game/` (only the canonical
  NRO `/switch/sssv-game/sssv-nx.nro`, the ROM, and isolated
  `saves/m04-*` / `saves/save-diag-*` folders) plus the approved
  `/switch/sssvnx-{hil,nvk-smoke,mem-probe,smoke,...}/` fixture prefixes. The
  former `/switch/sssvnx-game/` root is denied. Exact write denial applies to
  `/switch/sssv-game/native-diag.log`, `/switch/sssv-game/native-boot.log`,
  `/switch/sssv-game/native-snapshot.log`, `/switch/sssv-game/default.sav` and
  `/switch/sssv-game/saves/sssv.n64.us.1.0.bin`. Any other `.nro` name under
  `/switch/sssv-game/` is rejected (single-NRO rule).
- Reads are restricted to those paths plus named diagnostics; the sysmodule's
  own config (which contains the bearer token) is explicitly denied, including
  directory listings of its folder. `/switch/sssv-game/` is not listable; the
  three native diagnostic logs and the canonical NRO identity are exact
  read-only entries; ROM (`*.z64`) and saves (including `default.sav`) remain
  write-only.
- Path traversal, backslashes and absolute escapes are rejected; test ids and
  navigation-spec names must match `[A-Za-z0-9._-]`, and local artifact paths
  must resolve inside the repository and end in `.nro`.
- FAT/exFAT aliases are canonicalized per path component (case-fold plus
  stripping trailing dots/spaces) for deny checks: ROM `.z64` reads and
  production-save writes are rejected through trailing-dot/space aliases, and
  only isolated `saves/m04-*` / `saves/save-diag-*` folders may be written.
- One physical operation at a time via `out/hil/state/device.lock`; the lock
  records owner and PID, is only broken when that process is provably gone, and
  is only released by its owner. Read-only calls (status, screenshot, log reads)
  do not take it; input, deploy, launch, GDB and test runs do.
- **Screenshot before input is enforced in code**: input tools refuse unless a
  capture happened in the last 120 s.
- Input durations ≤ 2 s, sequences ≤ 16 taps, step waits ≤ 10 s, uploads ≤ 64 MiB.
- Uploads hash the bytes once, upload those bytes, and require the console to
  report the same hash; a missing remote hash is an error, not a pass.
- HTTP redirects are refused, because following one would forward the bearer
  token to another origin.
- The service is LAN-only, plain HTTP with bearer auth: no TLS, no port
  forwarding, no UPnP. Treat the LAN as trusted and never expose port 4150.
- `switch_hil.py auth-check` performs the mandatory negative test: an
  unauthenticated `GET /status` must return **401**, and the authenticated call
  must return 200. Run it first after boot.

### 5.1 Hardware authorization (owner clarification, 2026-12-13)

**Ordinary bounded hardware testing is authorized.** The owner clarified that
the earlier "stop console testing" instruction was an **anti-loop guard**
against unbounded, repetitive sessions, **not** a permanent revocation of
hardware access. Within the current approved scope the agent therefore does not
request fresh authorization for each bounded run.

Still binding:

- one bounded run at a time, with the exclusive `device.lock`, native `nxlink`
  deployment and an application watchdog (`--seconds` strictly unsigned decimal
  in 60..600; `0`, `00`, `+0`, `-0`, signs, trailing junk and out-of-range
  values are rejected by the HIL validator and the native parser is strict
  unsigned decimal 0..3600, so no representation bypasses the host policy);
- no unbounded loops, no unattended indefinite gameplay, no `--seconds=0`
  without an explicit owner-supervised session;
- no firmware, bootloader, NAND/emuMMC, sysmodule, clock, voltage,
  thermal-policy or sleep-configuration change;
- no access to unrelated owner save data; isolated disposable saves only; the
  production save path stays rejected by the runner;
- no broadening of the HIL filesystem allowlist (`/switch/sssvnx-perf/` is the
  approved performance destination); the 2026-12-16 owner-accepted
  `/switch/sssv-game/` canonical-folder contract (D1–D6 defaults) is the
  documented exception;
- a new, explicit owner stop instruction is obeyed immediately. **Owner
  directive 2026-12-14 (D-79):** the console must not be restarted without a
  fresh, explicit owner instruction for that restart; ambiguous
  `screen-unverified` / `unknown` frames do not authorize a restart (see
  §11.2). Automatic readiness/recovery/restore paths fail closed and never
  restart. Manual restart additionally requires explicit `owner_authorized`
  in addition to confirmation. **Owner follow-up 2026-12-14:** a hung NRO
  running on the console may and should be closed via the verified
  non-restarting `close-app` path to continue autonomous testing; closing is
  not restart authorization.

A physical action that the harness cannot perform (dock insertion, panel
observation) is requested from the owner at the point it is needed, without
blocking host-side work.

### 5.2 Canonical `/switch/sssv-game/` migration and single-NRO rule (2026-12-16)

The native/playable game folder is `/switch/sssv-game/`. Every test and production
deployment overwrites the same NRO, `/switch/sssv-game/sssv-nx.nro`:

```powershell
C:\devkitPro\tools\bin\nxlink.exe -a <console-address> -s `
  -p /switch/sssv-game/sssv-nx.nro out/native/build-sssv-nx/sssv-nx.nro `
  --args "--seconds=120 --stall-seconds=30 --run-id=<run-id>"
```

`tools/hil/production_run.py` accepts only this remote and log path; the nxlink
runner and HIL policy reject alternate `.nro` names under `/switch/sssv-game/`,
reject the former `/switch/sssvnx-game/` root, and verify the on-card SHA-256
after every transfer. Probe fixtures (NVK, smoke, recovery) remain in their own
`/switch/sssvnx-*` folders and are not game builds.

**Owner-assisted one-time migration (never restart under D-79):**

1. **Preserve owner data.** Do not delete, move or auto-migrate
   `/switch/sssvnx-game/saves/` or the old `/switch/sssvnx-game/default.sav`.
   Owner saves are never transferred automatically by HIL or the build. The
   native runtime now uses cwd-relative `./default.sav`, which for the canonical
   launch is `/switch/sssv-game/default.sav`; HIL treats it as read-only.
2. **Deploy the canonical NRO first.** Sphaira creates the parent folder
   recursively during the canonical nxlink upload (or the owner creates
   `/switch/sssv-game/` on the card). Record the local and on-card SHA-256.
3. **Upload the verified US 1.0 ROM** to `/switch/sssv-game/rom.z64`:

   ```powershell
   python tools/hil/upload_game_data.py "rom/SpaceStation Silicon Valley (USA).z64"
   ```

   The tool verifies XXH3-64 `912a068aadb0d0c5` locally and the console-side
   SHA-256 after the upload.
4. **Owner-assisted cleanup of stale game NRO copies.** Using a host card reader
   or the owner's approved file workflow, remove old game NRO copies from
   `/switch/sssvnx-game/*.nro` and any per-run game copies such as
   `/switch/sssvnx-hil/sssvnx-native-*.nro`. HIL intentionally exposes no
   delete/list bypass for this; never use the sysmodule directly. Keep probe
   fixture NROs only if probe tests still need them.
5. **Verify the end state:** the only game NRO is
   `/switch/sssv-game/sssv-nx.nro`; the ROM is `/switch/sssv-game/rom.z64`;
   logs are `/switch/sssv-game/native-{diag,boot,snapshot}.log`; old saves are
   intact; each new deployment re-overwrites the canonical NRO and verifies its
   SHA-256.

The native runtime change is D4 (accepted default): `/switch/sssv-game/default.sav`
is the native save path; legacy saves stay untouched. No hardware migration run is
claimed here - executing it requires the owner's console session.

### 5.3 Native launch modes and standalone normal mode (session 42, 2026-12-17)

- **Normal mode (no test args):** absence of `--seconds` selects normal
  interactive execution with no native deadline or bounded stall window. It
  passes only on an explicit user exit (Minus+ZR held for 20 consecutive
  main-loop polls) or platform/window exit; missing/early/malformed exits fail
  closed. The exit poll runs before each frame input pump, and the input bridge
  strips N64 `R` while the chord is held (Plus remains N64 Start; `R` returns on
  release). Pad configuration is owned once by platform init before LUS/SDL
  (`padConfigureInput(8, HidNpadStyleSet_NpadStandard)`).
- **Bounded test mode (`--seconds=1..3600` native; HIL production strictly
  `60..600`):** explicit bounded test window with optional
  `--stall-seconds=2..3600` (native default 20); only a deadline exit passes.
  Unknown, malformed, duplicate, conflicting, overlong or path-override
  arguments fail closed as `SSSV_LAUNCH_INVALID`; the shared
  `nxlink_runner.validate_game_launch_args` applies the same strict grammar to
  every direct nxlink caller for the canonical game NRO, with a 255-byte final
  serialized limit (Sphaira `args_buf[256]`) and an explicit `normal_mode=True`
  opt-in reserved for `tools/hil/normal_launch.py`.
- **`normal_launch.py` (NXLink normal-mode observer; not a physical manual
  launch):** runs with only the runner `--run-id`, verifies the exact normal
  mode line, passively observes trademark/title/PRESS START, takes a fresh
  guarded screenshot before a single 1800 ms Minus+ZR tap, and requires unique
  exact `user-exit`/`PASS`/`SSSV_NATIVE_RESULT PASS`/`RESULT: PASS`/
  `APP_EXIT=clean` lines from the final fresh log. It never restores or closes
  the console itself: the summary records `restoreRequired=true`,
  `restorePerformed=false` and `failureRecoveryRequired`; the operator runs the
  non-restarting restore (and `close-app` on failure) afterwards. The host
  timeout is an external bound (default 150 s); D-79 still forbids any restart.
- **Physical manual launch:** launching the canonical NRO from Sphaira's own
  UI (file manager / Homebrew) passes only `argv[0]`, leaves `RUN=unset` in the
  durable log, has no host-attached nxlink stdout, and exits through the same
  normal-mode user-exit/platform-exit path. It is distinct from an NXLink
  no-test-args run, which still carries the host `_NXLINK_` token/run-id and
  active nxlink stdout. The session-42 task explicitly authorizes normal-mode
  validation within this documented host-timeout/restore workflow; all other
  §5.1 restrictions remain binding and no restart is authorized.

### 5.4 Isolated gameplay save and autonomous gameplay observer (session 43, 2026-12-17)

- **Isolated save selector (`--save-id=m04-...`):** the native strict parser
  accepts at most one optional `--save-id` in normal or bounded game launches.
  Grammar is the shared `m04-[A-Za-z0-9][A-Za-z0-9._-]{0,31}` (max 36 chars,
  no trailing dot, no `..`). The game maps it only to
  `/switch/sssv-game/saves/<id>/default.sav` (fopen
  `sdmc:/switch/sssv-game/saves/<id>/default.sav`); default no-selector
  behavior remains `./default.sav`. Project-owned `sssvnx_eeprom.c` exports
  `osEeprom*` (SDK copies renamed `lus_osEeprom*`), preserves the exact
  512-byte read-modify-write contract (short/missing file reads copy nothing),
  gates the host test path hook out of production, creates only the `saves`
  parent plus validated `<id>` directory, and fails closed before boot if
  selection/preparation fails. Markers: `SSSV_NATIVE_SAVE mode=isolated id=...
  path=/switch/sssv-game/saves/<id>/default.sav ok=1`,
  `SSSV_NATIVE_SAVE_IO ...`, `SSSV_NATIVE_SAVE_REPORT ...`. Owner
  `/switch/sssv-game/default.sav` and legacy saves are never targeted by the
  selector and remain protected read-only by HIL policy.
- **HIL launch grammar:** `validate_game_launch_args` accepts `--save-id` only
  for the canonical game NRO grammar; the generic fixture validator
  `validate_nxlink_args` rejects it unless explicitly enabled by the game
  grammar. Final serialized args remain capped at 255 bytes.
- **Observer markers:** unchanged `SSSV_NATIVE_SCENE_PRESENTED` plus
  edge-triggered `SSSV_NATIVE_SCENE_DETAIL_PRESENTED` (src2 menu/bank/loading/
  player fields) and bounded `SSSV_NATIVE_GAMEPLAY_PROGRESS` (presented-frame
  gameplay/input cadence, input-change/active/heartbeat, hard 1024-line cap).
  Both new formats are emitted only after successful presentation and use
  read-only staged values.
- **`interactive_gameplay.py`:** normal-mode canonical NXLink observer with
  `--save-id`, exclusive device lock, `ensure=False`/`restore=False`. Before
  every input it takes a fresh screenshot with `force=False`, locally verifies
  path/SHA/JPEG dimensions inside `run_dir`, calls `require_recent_capture()`,
  and re-derives the expected state from a fresh log read; stale/duplicate/
  malformed markers, failed captures/guards, policy violations, or unexpected
  transitions block input and any retry. It walks title/PRESS START -> BANK
  SELECT -> bank submenu SELECT -> (zone/brief if non-fresh) -> level 1,
  requires an input-free baseline, confirms stick/A responses in processed
  gameplay progress, runs bounded soak input probes for at least 300 s,
  exits with one 1800 ms Minus+ZR chord only when due, and re-derives final
  action/capture/terminal evidence from the fresh final log (including exit
  confirmation without another live callback but deduplicating every terminal
  token). It never reads/writes owner saves and never restarts the console;
  non-restarting `switch_hil.py netloader --restore` remains a separate
  operator step after every run.
  Control release is source-bounded: the fresh-save Smashing Start intro
  has a strict minimum of 3441 ticks (114.7 s at 30 Hz = 3016 ticks / 100.5 s
  scripted delays/transitions to first unlock + 425 ticks / 14.2 s serial
  NPC slot7 sync; script stop 3046 ticks / 101.5 s; realistic 125-140 s with
  movement/camera waits), so the observer waits up to 180 s of advancing
  gameplay (`SSSV_NATIVE_GAMEPLAY_PROGRESS` frame/gtick advance) before
  recording `inputFailure=player-not-controllable` /
  `failureClassification=control-release-timeout` with `controlRelease`
  evidence. If progress/frames stop for 12 s (~6x the 60-frame progress
  cadence), it fails promptly with `inputFailure=gameplay-stalled` /
  `failureClassification=main-thread-stall` and `stall` evidence (last
  progress frame/tick, log silence, last `SSSV_NATIVE_PROGRESS` heartbeat).
  `main-thread-stall` is the generic 12 s no-gameplay-progress bucket; its
  `stall` evidence distinguishes silent output (`outputStalled`/
  `logSilentMs`/heartbeat age) from a live log with frozen game frames.
  The final observe runs before an NXLink timeout is classified, is
  evidence-only (no input injection after the runner already cleaned input and
  recorded `inputCleared=True`), and `failureClassification=timeout` is
  recorded only when no prior failure or stall classification exists. No new
  gameplay input is sent after any
  failure; malformed/stale/missing markers remain fail-closed, and the
  single guarded failure exit still requires a fresh screenshot + fresh-log
  precondition.

## 6. Capability status (offline)

| Capability | Status |
|---|---|
| Boot with HIL additions | **FAIL** — 2001-0132 (0x10801) in `am`; see §8 |
| **B00 boot (hardware)** | **PASS** — console booted normally, 2026-12-11 |
| **Memory probe HIL-002** | **PASS (hardware, 78/78)** — see §10 |
| Console reachability / status | NOT PERFORMED — console offline |
| Screenshot acquisition | NOT PERFORMED — console offline |
| Model vision | **PASS** (offline: synthetic target interpreted correctly) |
| Deterministic image oracle | **PASS** (host, 16/16 self-check) |
| Controller input | NOT PERFORMED — console offline |
| File read/write via harness | NOT PERFORMED — console offline |
| nxlink deployment | NOT PERFORMED — console offline |
| GDB stub | NOT TESTED — requires live attach |
| Streaming / audio | DEFERRED — see §3.3 |
| Crash collection | **PASS offline** (fatal + crash reports recovered and preserved) |

## 7. Post-boot continuation

**Current gate: B00 boot test.** Do not commission capabilities until the console
boots with the restored configuration.

1. Owner safely ejects the SD card, inserts it, boots normally, and confirms the
   result (booted / same fatal / different fatal).
2. If B00 passes: prepare **B01** (sys-autopilot auto-start only, GDB off), but
   see the Pool 2 warning in §8 first — stock 1.6.0 is the likely trigger.
3. Fill `%LOCALAPPDATA%\sssvnx-hil\hil-config.json` with the console address (or
   use `sssvnx-dev.local` if mDNS resolves).
4. Run `python tools/hil/switch_hil.py auth-check`. **401 unauthenticated + 200
   authenticated is mandatory**; if the service answers 200 without a token,
   stop and fix auth before any test.
5. Read `/config/sys-autopilot/log.txt` and confirm it does not contain the
   bearer token. If it does, remove that path from `READ_FILES` before
   continuing and report it.
6. Run C01–C07 in order; record each verdict separately.
7. Record an hbmenu navigation spec in `out/hil/apps/` using screenshots.
8. Run HIL-001 → HIL-002 → HIL-003, then repeat one test for HIL-004.
9. Update this document and `docs/PROGRESS.md` with real results.

Do not mark any capability operational before its own check passes.

## 8. Incident — boot fatal 2001-0132 (2026-12-11)

### Observed

| Field | Value |
|---|---|
| Displayed error | `2001-0132` |
| Raw result | `0x10801` — kernel **LimitReached** (verified on switchbrew) |
| Process | `am` (`0100000000000023`), exception type **User Break** |
| Firmware / CFW | 22.5.0 / Atmosphère 1.12.2-master-4e3f37038 |
| Crash offsets | PC `+0x390b4`, LR `+0x34034` from module start |
| Timing | Before either project test NRO ran |

Evidence copied to `out/hil/incidents/boot-2001-0132/` (fatal report, `am`
crash report, sys-autopilot log, dns.mitm startup log, redacted config,
upstream issue snapshots). Originals were left on the card.

**The sysmodule did not crash.** Its own log records a successful start
(config load, listener on 4150, mDNS advertisement). The process that died was
`am`, the applet manager.

### Result-code interpretation

`0x10801` is module 1 (Kernel), description 132, `LimitReached`. It is a
generic resource-limit result: memory-budget exhaustion is a **primary candidate**
(the kernel returns it when a `PhysicalMemoryMax` reservation fails), but it is
not a synonym for physical RAM exhaustion. Process slots, threads, handles and
pool memory are all candidates. The crash being in `am` does not mean `am` caused
it; `am` is one of the first processes that must create other processes, so it is
a common victim of an exhausted limit.

### Leading hypothesis (evidence-supported, not yet proven by isolation)

**Shared System resource-limit exhaustion (most plausibly `PhysicalMemoryMax`) on
Pool 2, dominated by sys-autopilot 1.6.0's static BSS; `am` is the victim.**

- Its NPDM (`sys-autopilot.json`) sets `pool_partition: 2`, i.e. the shared System
  resource group.
- The inner heap is a `static u8 inner_heap[0x400000]` in `.bss`
  (`source/main.c:19,37`), not a separate kernel heap; the kernel reserves `bss_size`
  against `PhysicalMemoryMax` at process creation. `static u8 g_chunk[0x100000]`
  (`source/common/install.c:191,216`) is also BSS.
- **Correct arithmetic**: 4 MiB heap + 1 MiB chunk = 5.0 MiB, but the *total* BSS is
  ~6.5 MiB source-visible (~6.64 MiB measured): the JPEG buffer is 512 KiB
  (`screen.c:8`), `titles.c:56` 144 KiB, the `JsonDoc` statics ~176 KiB, and the
  install parser buffers ~167 KiB. Those are why the figure is ~6.5–6.7 MB, not 5 MB.
  Adding 4+1 MiB *on top of* the BSS total would double-count.
- Threads/handles are **not** plausible: the sysmodule creates exactly **one**
  thread (single-threaded server; no `threadCreate`/`pthread_create` anywhere) and
  uses a 256-handle table.
- Upstream issue/PR **#30** reports the **same class** of boot crash
  (`2001-0131`, `0x10801`, `am`) and attributes it to Pool 2 exhaustion on
  firmware 22.x with other sysmodules present. It is a similar report, not an
  identical environment: #30 is FW 22.1.0 / AMS 1.11.1, this console is FW 22.5.0 /
  AMS 1.12.2. **#28** (same code from the screenshot path) is weak evidence for
  `caps:sc`: the same upstream maintainer later noted the `am` crash had occurred
  before the screenshot call. **#27** reports a boot crash on another program id.
- This console already runs **seven** boot-time sysmodules — sys-clk, sys-patch,
  ldn_mitm, SaltyNX, nx-ovlloader, MissionControl (`010000000000bd00`) and
  emuiibo (`0100000000000352`) — so Pool 2 was already partly committed. Earlier
  drafts of this section said "five" and omitted emuiibo/MissionControl because
  their title IDs share the `0100` prefix with game mods; the B00 manifest now
  records all seven with their flags.

`0x10801` in a different process is a known pattern: ldn_mitm issue #249 reports
the same code on 22.5.0 with `hid` instead of `am`.

### GDB stub assessment

Atmosphère issue #2834 documents an `am` crash at the **same module offsets**
(`+0x390b4` / `+0x34034`), but with a **different result** (`0x25A0B` vs
`0x10801`), `enable_htc = 1`, and a deeper stack that differs — same abort path,
not established as the same cause. Atmosphère maintainers state htc is the
non-functional part and that the standalone gdbstub itself is supported. Here
`enable_htc` stayed disabled.

`dmnt.gen2` is itself a Pool 2 process with a ~176 KiB socket pool plus threads,
so it is a plausible **co-factor** if the System margin was already thin, but it
is far smaller than the sysmodule's BSS and there is no evidence it attached to or
blocked `am`. It is a weak candidate, not the leading one. It was removed anyway
so the boot baseline matches the last known-good state exactly.

### Alternative hypotheses

1. A pre-existing latent limit (e.g. ldn_mitm on 22.5.0) surfaced by any
   additional module — consistent with sys-botbase #103's "random program"
   symptom. Discriminated by B00.
2. A dmnt.gen2/GDB-stub interaction that only appears at boot. Discriminated by
   B01 (autopilot only) versus B02 (GDB only).
3. A sys-autopilot service-initialization fault (e.g. `audctl`, `ns:ro`) rather
   than memory. Its log shows init completed, so this is not supported for the
   HTTP path.

### B00 recovery (performed)

| Change | Before | After |
|---|---|---|
| `atmosphere/contents/4200000000004150/flags/boot2.flag` | present | **removed** (quarantined host-side) |
| `atmosphere/config/system_settings.ini` | `D9FDE7AA…` | `DC87C2CC…` = **byte-identical to pre-install** |

The sysmodule `exefs.nsp` and its authenticated config stay in place but are
inert without the startup flag. The three frozen NROs, the HIL directory and
every pre-existing sysmodule are unchanged. `enable_htc` remains commented out.
Incident backup: `out/hil/sd-backups/20261211-081644-incident/`.
Manifest: `out/hil/manifests/20261211-081644-b00-recovery.json`.

### Re-enabling later

Copy the quarantined `boot2.flag` back to
`atmosphere/contents/4200000000004150/flags/` — and only after the B01 decision,
because stock 1.6.0 is the leading suspect. A slimmer build (upstream PR #30
reduces the heap to 512 KiB and the chunk to 64 KiB) would need its own review
and a new artifact identity; it is not installed.

### Lesson applied

Boot-affecting sysmodules and system configuration must be introduced **one at a
time**, each followed by a physical boot check, with a known-good baseline and a
recorded rollback. Enabling a new sysmodule and a debug stub in the same
transition destroyed the ability to attribute the failure without a second boot
cycle.

### Post-recovery security follow-up

The security review found that the install-era bearer token was briefly written to
`out/hil/secrets` (inside the OneDrive sync root) before being moved to
`%LOCALAPPDATA%\sssvnx-hil` at 08:05. The OneDrive client is not running on this
host (D-12), so no sync is known to have occurred, but the token should still be
rotated before the sysmodule is re-enabled.

**Rotation is DEFERRED — REQUIRES_CARD.** The SD card was physically removed
during the rotation step and the operation aborted before writing anything, so
the host token and the card's `config.ini` still match. Rotate both together when
the card is next mounted, then confirm with `switch_hil.py auth-check`.

The stale installer that wrote the token to the synced path was retired to
`out/hil/incidents/boot-2001-0132/retired-install-sd.ps1`; the tracked
`tools/hil/Provision-SwitchSd.ps1` writes to `%LOCALAPPDATA%` only.

**Inventory correction.** Earlier verification excluded every `0100…` content
directory as a "game mod". Two of those are system modules — MissionControl
(`010000000000bd00`) and emuiibo (`0100000000000352`) — so the pre-existing
boot2 set is **seven**, not five. All seven flags were present and untouched;
the B00 manifest records the full list.

### Next experiments (only after the B00 result)

| Gate | Configuration | If it boots | If it crashes |
|---|---|---|---|
| **B01** | sys-autopilot auto-start only; GDB off; HTC off; SysDVR off; everything else byte-identical to B00 | the GDB stub or an interaction is implicated → B02 | autopilot alone is sufficient; the next single change is a reduced-BSS build |
| **B02** | GDB stub only; autopilot auto-start off | the two are individually tolerable; the combination is the problem | the GDB stub/dmnt.gen2 is implicated |

If B01 fails, the smallest evidence-driven next build is the **same source with reduced static
BSS**: `INNER_HEAP_SIZE` 0x80000 (512 KiB) and `INSTALL_CHUNK` 0x10000 (64 KiB), services
unchanged. That directly tests the Pool 2 mechanism: a clean boot implicates static demand; a
crash implicates service/session behaviour or the pre-existing baseline. It is a **new artifact
identity** and needs the owner's approval to build and install; it is not prepared here.

A boot-time probe that reads the System group's free `PhysicalMemoryMax` would be more direct
than either boot test, but it is a larger change and should not precede B01.

Records note: the upstream PR that slims the sysmodule also reports that, on a similar
FW 22.5.0 / AMS 1.12.2 / emuMMC setup, the System group had only ~3.6 MB free before the change —
which is consistent with, but not proof of, this hypothesis on this console.

## 9. B01 — lightweight sys-autopilot

### B00 hardware acceptance

**PASS**, confirmed by the owner on 2026-12-11: the console booted into Horizon OS without a
crash with the B00 baseline. This proves the failure is associated with the changed
configuration, **not** that sys-autopilot alone or the GDB stub alone is the cause. Isolation is
still B01/B02.

### nxlink status on the running console

The console is reachable on the LAN (same /24 as the host), and TCP 4150 is closed — confirming
the sysmodule is disabled. **Netloader is not running** (`nxlink` reports that the connection to
the console failed). The frozen probes call `consoleInit()` only; they do **not** call
`nxlinkStdio()`, so `nxlink -s` cannot capture their output even when netloader is up. Their
results are written to `sdmc:/mem_probe.log`, `sdmc:/SmokeTest-trace.log` and
`sdmc:/nvk-v01-caps.log`.

Consequence: the probes can be deployed and launched over nxlink once netloader is started, but
retrieving the logs needs either SD access or an on-console file service. Netloader activation in
**title-override** mode (hold R on a title, then start netloader in hbmenu) is a physical action
and is the only outstanding step for the hardware tests.

### Candidate builds (measured, not estimated)

All builds use devkitA64 GCC 16.1.0 + libnx 4.12.0 from the installed devkitPro, in
`out/hil/build/`. The NPDM (title id, services, `pool_partition: 2`, stack) is **byte-identical**
across baseline and candidates (`648DAA16…`). Same-directory rebuilds are byte-identical.

| Candidate | Base | Change | `.bss` | vs stock | NSP |
|---|---|---|---:|---:|---:|
| stock | 1.6.0 | — | 6,528,360 | — | 258,766 |
| **B (recommended)** | 1.6.0 | heap 1 MiB, chunk 64 KiB, +2 guards | **2,399,592** | **−63.2 %** | 259,136 |
| B2 | 1.6.0 | heap 512 KiB, chunk 64 KiB | 1,875,304 | −71.3 % | 258,829 |
| A (upstream PR #30 head) | **1.5.0** | heap 512 KiB, chunk 64 KiB, titles stub | 1,839,672 | −71.8 % | 236,130 |

**NSP size is not memory.** The candidate NSPs are nearly the same size as stock because the
compressed NSO changes little; the reduction is in `.bss`, which the kernel reserves against
System Pool 2 at process creation. The `.bss` column uses `aarch64-none-elf-size` totals, which
include the TLS sections; compare candidates with that same command, not with `readelf` section
sizes, which are 2,128 B lower for every build that has TLS.

Candidate A is based on **1.5.0**, not 1.6.0. It therefore predates the 1.6.0 HTTP keep-alive fix
that OpenCode's Streamable-HTTP MCP client needs. It is the smallest but functionally the
weakest for this harness.

### Candidate C (analysis only, not built)

Removing `install.o` (236 KiB at 64 KiB chunk, 1.22 MB at stock), `titles.o` (147 KiB),
`saves.o` (41 KiB) and `oauth.o` (52 KiB), plus their routes and MCP tools, would bring the
1.6.0 BSS to roughly **1.8–1.9 MB with a 1 MiB heap** (~1.4 MB with 512 KiB), and would let the
NPDM drop `ncm`, `ns:am2` and `es`. That is the best long-term footprint. It requires real route
and generated-tool surgery, not just unused endpoints: a compiled-in static buffer is charged
whether or not its endpoint is called. It is **not** the B01 candidate because it is a larger,
less-reviewed change.

### Recommendation

**B01 = candidate B**: 1.6.0 with two constants changed (`INNER_HEAP_SIZE` 0x400000 → 0x100000;
`INSTALL_CHUNK` 0x100000 → 0x10000) plus two defensive `json_escape` return checks (see below).
Rationale: −63 % BSS, 1.6.0 feature parity, a small reviewable diff, stock title/audctl behaviour,
and **741 KiB** of heap headroom after the 303,104 B BSD transfer memory. Candidate B2 (512 KiB) is
**not viable**: fixed transfer memory plus a legal 32 KiB `read_file` peaks at ~539 KB, which
exceeds 512 KiB. Candidate A is not preferred because of its 1.5.0 base; candidate C is future work.

The heap audit also found two upstream OOB-read defects where `json_escape`'s `(size_t)-1`
overflow return was ignored (`files.c:134`, on the required file-listing path, and
`routes.c:584`, on the non-required install message). The candidate checks both; this is a
4-line guard, not a behaviour change, and `.bss` is unchanged.

The frozen B01 artifact is `out/hil/build/candB/sys-autopilot.nsp`, SHA-256
`1A25D24314E6CD6D71D89D3944C77D4851A002CEDF04F85E78FFC9F91F21EBC1` (259,136 B). The
provisioner requires it as `-ExpectedCandidateSha256`, so a rebuild cannot silently replace the
reviewed bytes. The exact source change is `tools/hil/patches/sys-autopilot-lightweight-1.6.0.patch`
(against tag `1.6.0`, commit `031797c758e113b794840188df83187f5eb30b16`); it applies cleanly to a
fresh checkout and reproduces the candidate source byte-for-byte.

### What B01 must not change

GDB off, HTC off, SysDVR absent, every pre-existing sysmodule untouched, bootloader/NAND/emuMMC
untouched. Authentication is preserved but the **bearer token is rotated**: the provisioner
requires `-RotateToken`, rewrites the `[server]` token on the card and in
`%LOCALAPPDATA%\sssvnx-hil` together, verifies they match, and deletes any `tokens.txt` (which can
hold minted tokens that a static-token rotation would not invalidate). It pins both the candidate
hash and the current image hash, parses credentials only from `[server]`, and refuses if
`system_settings.ini` is not at the B00 baseline hash.

### B01 applied (2026-12-11)

Installed over Sphaira's FTP, without removing the card: the stock `exefs.nsp` was backed up and
replaced with candidate B (`1A25D243…EBC1`), the bearer token was rotated on card and host, the
absent `tokens.txt` was confirmed, and `boot2.flag` was created last. Every write was verified by
reading it back. Backup: `out/hil/sd-backups/20261211-091411-b01-ftp/`; manifest:
`out/hil/manifests/20261211-091411-b01-ftp-install.json`.

**Boot result: PASS.** Port 4150 opened, unauthenticated `GET /status` returned **401**,
authenticated returned 200, and the console reports Atmosphère 1.12.2 / firmware 22.5.0. Stock
1.6.0 (6.53 MB Pool 2) crashed this console at boot; B01 (2.40 MB) boots it.

## 10. Hardware results

Kept separate from the HIL commissioning status above. A result is only listed
here with an artifact hash, a date and named evidence.

### HIL-002 — frozen runtime memory probe: **PASS** (2026-12-11)

| Field | Value |
|---|---|
| Artifact | `out/mem-probe/mem-probe.nro`, 241,720 B, `1BD75530…21C4BD2` |
| Launch | Sphaira NXlink receiver; the 64 MiB backing allocation succeeded, so the application memory profile was available |
| Observed | `[mem-probe] SUMMARY: checks=78 failures=0` · `RESULT: PASS` · `exit failures=0` |
| Arena | 50,331,488 bytes (48.00 MiB), matching the host reference |
| 64 KiB request | 383 blocks, payload 23.94 MiB, arena 47.88 MiB |
| 1 MiB request | 23 blocks, payload 23.00 MiB, arena 46.00 MiB |
| Block counts | `0x17f` (64 KiB), `0x17` (1 MiB) — identical to the host reference |
| Evidence | owner photograph of the final screen (2026-12-11); raw `sdmc:/mem_probe.log` still to be pulled |

The hardware output agrees line-for-line with `out/mem-probe-host/host-reference.log`
on every published capacity value. This confirms the probe's portable core and the
64 MiB / 48 MiB arena hypothesis on real hardware. It **does not** complete M04:
the gameplay pointer trace is still required, and this result says nothing about
the renderer.

### HIL-003 — NVK V01/V02: NOT RUN

Pending the next NXlink deployment. It requires application memory mode and the
12 MB probe; classification will follow `switch/experiments/nvk-smoke/README.md`.

### B01 — console control: **PASS** (2026-12-11)

| Capability | Result | Evidence |
|---|---|---|
| C01 remote status | **PASS** | port 4150, `/status` reports Atmosphère 1.12.2, firmware 22.5.0, uptime, battery, SD free |
| Auth | **PASS** | unauthenticated 401, authenticated 200; token rotated at install |
| C02 screenshots | **PASS** | 1280×720 JPEG; HOME menu read correctly (Mario Kart, Sphaira, HATS Tools) |
| C03 controller input | **PASS** | `RIGHT` moved the HOME selection to Sphaira; input cleared afterwards |
| C04 file access | **PASS** | on-card `mem-probe.nro` and `nvk-smoke.nro` hashes match exactly; `/mem_probe.log` read; scoped write + read-back verified; denied paths rejected |
| C05 nxlink | **NOT TESTED** | netloader was never used; deployment is via `/files`, which works |
| C06 GDB | **NOT TESTED** | disabled by design in B01; not re-enabled |
| C07 streaming | **DEFERRED** | SysDVR inactive |

### HIL-003 — NVK V01/V02: **PASS** (2026-12-11)

Artifact `out/nvk-smoke/nvk-smoke.nro`, 11,993,144 B, `936C3CFB…CAA4BAD`. Launched twice: once by
the owner through Sphaira's NXlink receiver, once **autonomously** by the agent (Sphaira → file
manager → `nvk-smoke.nro` → Start), entirely through injected input.

**V01 — driver initialization: PASS.** `nvk-v01-caps.log` (1,858 B, `3EC2F8FE…`): API 1.3.305,
vendor `0x10de`, `maxBoundDescriptorSets=32`, per-stage/descriptor-set storage buffers and sampled
images `1048576`, push constants 256, 2304 MiB heap, one queue family with graphics/compute/
transfer and 64-bit timestamps; `VK_KHR_swapchain`, `VK_EXT_descriptor_indexing`,
`timeline_semaphore`, `present_id`, `present_wait`, `robustness2`, `buffer_device_address`,
`dynamic_rendering`, `sample_locations` all present.

**V02 — native presentation: PASS.** The console log shows the full sequence with `VK_SUCCESS`:
swapchain 1280×720 FIFO with 3 images, image views, command pool/buffers, acquire `index=0`, clear
submit, `vkQueuePresentKHR`, fence wait, `vkQueueWaitIdle`. A **visible clear colour** was captured
as a uniform frame, mean RGB (12, 89, 229), `distinctColors=1` (`v02-clear-frame.jpg`,
`5E83ACC8…`). Clean exit: the virtual `+` returned to Sphaira and
`SmokeTest-trace-after-exit.log` (`979A097F…`) records `post wait_for_exit` for that run.

**HIL-004 — repeatability: PASS.** Two independent runs produced fresh trace sequences, distinct
observations and separate evidence; inputs were cleared after each; Sphaira remained usable.

### HIL-005 — V03/V04 RT64 feasibility: **PASS** (2026-12-11)

| Field | Value |
|---|---|
| Artifact | `out/rt64-vk/rt64-vk.nro`, 12,337,208 B, `0C95B58A…18C57C9E` |
| Launch | Sphaira NXLink receiver (`nxlink -s`), application mode; no controller navigation needed |
| Runs | two consecutive, **90 checks / 0 failures** each |
| Logs | `out/hil/evidence/20261211-rt64-vk/rt64-vk-pass1.log` (9,211 B, `88C537DD…`) and `…-pass2.log` (9,555 B, `FED17041…`) |
| Screen | `out/hil/runs/shot-20261211-090338-lq4i/` (RESULT line), post-exit `…-090355-b28o/` |
| Recovery | two probe hangs closed via HOME → Software beenden; no reboot, no boot-config change |

Full results: [`m03/t05/v03-v04-hardware-results.md`](m03/t05/v03-v04-hardware-results.md).
**Scope:** Option P only. ADR 0003 remains proposed; deko3d findings are unchanged.

**Scope:** this is **Option P** (NVK 25.0.7) only. It does not verify Option A, it does not accept
ADR 0003, and it does not open V03/V04.

## 11. Native nxlink workflow, recovery, and control-plane hazards (2026-12-11)

### 11.1 Native nxlink cycle — proven

The owner-mandated primary path is devkitPro `nxlink` into Sphaira's NXLink
receiver, with `nxlink -s` live logs. One complete cycle is proven on hardware:

| Check | Result |
|---|---|
| Build/packaging | AArch64 ELF + NRO, SHA-256 recorded |
| Explicit `-p` destination | `/switch/sssvnx-hil/nxlink-accept.nro` |
| `--args` delivery | `--test=NX-002 --mode=accept --run-id=accept-20261211-113824` |
| Unique live marker | `RUN_ID=accept-20261211-113824` received over `nxlink -s` |
| App mode | `APPLET_TYPE=0` (`AppletType_Application`) |
| Result | `RESULT: PASS checks=5 failures=0`, `APP_EXIT=clean` |
| On-card identity | console SHA-256 equals the local NRO |
| Clean exit | app returned to HOME; Sphaira was replaced |

Evidence: `out/hil/evidence/nxlink-accept-accept-20261211-113824.log`.
The newer self-hashing acceptance NRO (`out/nxlink-accept/nxlink-accept.nro`,
`33A3E26C…`) adds `SELF_SHA256` and a short hold; it compiled but the
hardware run is **blocked** by the Sphaira freeze below.

### 11.2 Recovery state machine - D-79 fail-closed defaults (2026-12-14)

> **Owner no-restart directive (2026-12-14, overrides earlier autonomous-restart
> guidance in this section).** After the agent wrongly escalated a `ready
> --timeout 180` result of `ok=false`, `canTransfer=false`, `screen=unknown`,
> `state=screen-unverified` to `switch_hil.py reboot --confirm` (`recovery-20261214-143840-5uqe`,
> 58.1 s, netloader-ready), the owner explicitly forbade any further Switch
> restart. Do not call `switch_reboot`, `switch_hil.py reboot --confirm`,
> `ready`/`recover` with restart fallback enabled, or any post-run recovery that
> can restart, without a fresh explicit owner instruction for that restart.
> `screen-unverified`, `unknown` frames and unreadable captures are **not**
> restart authorization. Use `ready` (always non-restarting) for checks, and
> for bounded launches disable optional post-run restoration (`--no-restore` /
> `restore=False`) or use the non-restarting default. The historical
> autonomous-recovery description below remains as reference only where it
> does not conflict with this directive.

**Implemented fail-closed policy (session 12, 2026-12-14).** The old
autonomous-restart defaults were a real code gap even after D-79 was
documented. `tools/hil/recovery.py`, `nxlink_runner.py`, `switch_hil.py` and
`mcp_switch_server.py` now enforce D-79 in code:

- Automatic modes (`ready`/`recover`, `ensure_netloader`, `restore_netloader`,
  `run_nxlink` restore, CLI `ready`/`netloader --restore`, MCP `switch_ready` /
  `switch_recover` / `switch_netloader_restore` / `switch_nxlink_run`) have no
  path to `_restart_http` or `_restart_nro`. `allow_reboot=True` passed to an
  automatic path is recorded as `restartSuppressed` and ignored.
- Unreadable/black/unavailable/unknown frames after one HOME escape fail closed
  with `state=screen-unverified`; no restart branch exists. Offline service
  readiness fails with the transport error instead of falling back to the
  reboot NRO. Timeout restore is non-restarting and bounded.
- Manual restart is a separate exceptional operation: `restart_http` /
  `reboot_unlock` / `restart_via_nxlink` / `restart_and_launch_sphaira` require
  keyword-only `owner_authorized=True`; `Recovery.run("restart"|...,
  owner_authorized=False)` refuses to start; CLI `reboot`, `reboot-unlock` and
  `relaunch-sphaira` require BOTH `--confirm` and `--owner-authorized`; MCP
  `switch_reboot` requires BOTH `confirm=true` and `owner_authorized=true`.
  A general confirmation flag alone is not fresh authorization.
- Generic nxlink runners reject `--confirm-reboot` arguments (case-insensitive)
  and the pinned reboot NRO path/hash; CLI/MCP deploy and MCP run-test uploads
  apply the same guard. `out/reboot/reboot.nro` is reachable only from the
  explicitly owner-authorized manual restart backend.
- Non-restarting recovery remains available: verified unlock, verified
  close-app (including closing a hung foreground NRO per the owner follow-up),
  service wait, diagnostic capture before cleanup, input cleanup, and
  non-restarting Sphaira/netloader restore.

`sys-autopilot` 1.6.0 exposes authenticated `POST /power/restart`. The
2026-12-14 unified bounded state machine remains in `tools/hil/recovery.py`,
shared by the MCP adapter and CLI, with the D-79 defaults above:

```
python tools/hil/switch_hil.py ready --timeout 180   # non-restarting first call
python tools/hil/switch_hil.py unlock                # verified start/guard only
python tools/hil/switch_hil.py close-app             # verified active/dialog/crash -> HOME (also closes hung NRO)
python tools/hil/switch_hil.py keep-alive
python tools/hil/switch_hil.py netloader [--restore] # non-restarting restore
python tools/hil/switch_hil.py nxlink-run ... --no-restore  # skip optional restore
# Manual exception only after a fresh explicit owner instruction:
python tools/hil/switch_hil.py reboot --confirm --owner-authorized
python tools/hil/switch_hil.py reboot-unlock --confirm --owner-authorized
```

MCP: `switch_ready` (aliases `switch_recover`, `switch_netloader_restore`) is
always non-restarting; `switch_reboot` requires `confirm=true` AND
`owner_authorized=true`; `switch_unlock` and `switch_close_app` are
non-restarting. `switch_nxlink_run` restores Sphaira and input cleanup
non-restartingly under the same run lock and persists the restoration
(`netloaderRestored`, `postExitScreenshot`) in the run result. **The running
MCP server process must be restarted by its operator to load the new tool
schemas/instructions**; a session holding the old process still receives the
old schema.

Decision rules, in order:

1. **Authenticated service first.** `verified_status()` checks the
   unauthenticated 401 boundary and the authenticated 200 status. If the console
   is on but Wi-Fi/Horizon is still coming up, `ready` waits for the service
   (bounded by `timeout_s` minus `SERVICE_RESERVE_S`; only an explicitly
   owner-authorized manual restart mode reserves the 100 s fallback/NXLink boot
   window) before declaring it unreachable. A genuine auth error is not retried;
   transient 5xx, invalid or empty JSON responses and connection resets are
   retried inside the deadline. If the service answers while the UI is still
   drawing, a young-boot (`uptimeSeconds < 120`) observation window waits for
   the Entrance Screen instead of pressing HOME. Automatic readiness never
   escalates to a restart.
2. **Receiver evidence next.** A positive official UDP reply is terminal:
   no capture, no input, no navigation. `canTransfer` lets the caller go straight
   to the bounded native nxlink transaction without re-probing a one-shot
   receiver; **invoke `nxlink-run` without `--ensure` after a positive `ready`**
   (2026-12-14 session 10: `nxlink-run --ensure` starts a fresh recovery flow
   that re-probes the already-consumed one-shot receiver, gets `silent`, captures
   an unclassified screen and returns `no_netloader`/`screen-unverified` before
   transfer, as observed in `m04a-diag-20261214-143821-j0z1`). A verified
   Sphaira screen (`sphaira-visible`) also permits the
   transaction with one advisory silent probe.
3. **Manual restart/boot detection (owner-authorized exception only).**
   `POST /power/restart` acknowledgement may be lost on shutdown; a transport
   error is never replayed as a second restart. The service uptime is polled
   every 0.25 s (timeout ≤ 1 s per poll); a new boot is proven by an uptime
   reset below the prior uptime or by a strictly gap-bounded young uptime after
   observed transport loss. On the first new-boot response it sends a
   non-confirming **ZR** nudge so the pre-sleep window is not missed, then
   observes the verified screen while retrying capture/HTTP failures (`0xe0ce`,
   timeouts, resets) until the boot window is actionable. This path is
   unreachable from automatic modes under D-79.
4. **Verified screens only.** `start` (Entrance Screen, "A Start") is advanced
   with **A**; `guard` (3-press screen lock) is dismissed with ZR×3; `active` is
   closed with X and only a verified Sphaira close dialog or software-error
   prompt is confirmed with **one** A (a dialog that stays is not confirmed
   twice); `home` launches Sphaira with A; `sphaira` is terminal. Black,
   unavailable and unknown frames never authorize input or restart. At most one
   HOME foreground escape is used after two unreadable frames; if still
   unreadable the operation ends `screen-unverified` (never restarts), and HOME
   is never used as a repeated wake button. `close-app` uses the same verified
   X/A path and may close a hung foreground NRO (owner follow-up 2026-12-14).
5. **Cleanup and evidence.** Every input action dirty-marks the run; cleanup
   clears input (retried only on transient transport loss with a bounded 2 s
   request timeout, failure recorded as `inputCleared: false`, never success),
   restores the original client timeout, writes `out/hil/runs/<runId>/result.json`
   and the latest state to `out/hil/state/last-wake.json` under the exclusive
   `device.lock`. `recover`/`ensure_netloader`/`restore_netloader` default to a
   180 s bound and are non-restarting. During an explicitly owner-authorized
   manual restart, the nxlink reboot-NRO fallback (`out/reboot/reboot.nro`,
   pinned SHA-256 `F38B14D0…F0C49F`, `spsmShutdown(true)`) is used only when
   HTTP is down and the receiver is reachable; generic nxlink/deploy/run-test
   paths reject that artifact and `--confirm-reboot=` arguments.

Hardware evidence (2026-12-14, historical pre-D-79 validation of the state
machine; the later manual surface also requires `--owner-authorized`):

- Run `recovery-20261214-105300-3qd7` on `switch_hil.py reboot --confirm
  --timeout 180`: acknowledged, new boot detected after 132 polls (~79.8 s),
  ZR dispatched, verified `home` frame 0.7 s later, A launched Sphaira, UDP
  `ready` at 83.9 s, `inputCleared: true`, `ok/ready/canTransfer: true`,
  `state: netloader-ready`, exit 0.
- Earlier run `recovery-20261214-104805-i2vt` exposed the exact failure fixed
  here: ZR was sent too early (at uptime 10 s), the Entrance Screen stayed at
  `start`, a capture timed out, and the recovery aborted instead of retrying.
  Repeated hardware check after the fix (`104704-wfqz`) showed the terminal
  `sphaira-visible` path with zero navigation.
- MCP path `tools.hil.switch_ready({timeout_s: 30})` returned
  `state: sphaira-visible`, `canTransfer: true`, `ok: true` in 862 ms with no
  input and no redundant capture beyond one verified screen.

**Session 29 autonomous no-restart recovery fix (2026-12-15).** Every input
cleanup now detaches the HDLS virtual pad (`5e2afc4`); because the first button
report after a cold re-attach can be lost, `Recovery._warm_input` sends a
neutral zero-duration left-stick report and waits 1.0 s before the first
recovery tap (`c4aef50`), resetting `input_warm` on detach. Cleanup retries
transient transport failures without treating them as success. The offline HIL
suite is now **91 tests OK** (new regressions in `test_recovery.py`). Hardware
verification used fresh CLI processes: after a black foreground and the
failed pre-fix `close-app` (`recovery-20261215-215224-yvxc`), CLI `close-app`
`recovery-20261215-220202-99jm` succeeded (`ok=true`, `state=closed`,
`screen=home`, `inputCleared=true`, 3.66 s; active -> neutral warm -> X ->
dialog -> A -> home), and `ready` `recovery-20261215-220254-n41l` returned
`ok=true`, `canTransfer=true`, `state=netloader-ready`, `screen=home`,
`restartAuthorized=false`, uptime 113,012 s. After the session-29 trace run,
CLI `close-app` `recovery-20261215-221026-0gxt` again closed the hung
foreground NRO autonomously (`ok=true`, `state=closed`, `screen=home`,
`inputCleared=true`, 4.71 s; black -> warm neutral HOME -> active -> X ->
dialog -> A -> home). No restart occurred (uptime continuous). The running
MCP adapter process predates these commits and still loads the old recovery
code; use `python tools/hil/switch_hil.py ...` for state-changing HIL calls
until its operator restarts the MCP process. `docs/HIL.md` §11.14 records the
two bounded Session-29 runs.

Offline regression (session 12): `python -m unittest discover -s tools/hil -p
"test_*.py"` runs **71** console-free scenarios. The 56-scenario pre-session-12
set is augmented by 15 D-79 policy cases: automatic offline recovery cannot
call the restart backend; unreadable/black/unavailable/unknown screens cannot
authorize restart; readiness timeout cannot fall back to NXLink restart;
`ensure`/`restore` defaults and explicit `allow_reboot=True` remain
non-restarting; timeout/default restore stay bounded; CLI/MCP `ready` fail
closed; `nxlink-run --ensure` fails closed; manual helpers and CLI/MCP reboot
require separate `owner_authorized`; generic nxlink runner rejects
`--confirm-reboot` and the reboot NRO; deploy/run-test reject the reboot NRO;
and verified non-restarting close/restore still work.
`switch_hil.py self-check` is **31/31 PASS**.

### 11.3 Control-plane hazards (must be respected)

1. **Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira's
   receiver emits its `Connected` callback immediately after `accept()` and then
   blocks in `recvall()`; the installed `recvall()` treats a zero-length read
   (peer closed) as progress and spins forever. That is the root cause of the
   observed "NXLink | Verbunden" freeze, and a TCP connect can still succeed from
   the listen backlog while the thread is wedged. Use the official UDP discovery
   (`nxboot` to 28280, `bootnx` on 28771) only as an **advisory** signal: it is
   answered once per poll cycle, then the thread blocks in `acceptall()`. The
   bounded native nxlink transaction is the authoritative readiness test. The
   `switch_nxlink_run` path does not pre-probe. Older guidance in this document
   that said "probe TCP 28280" is retired.
2. **Screenshots and `0xe0ce`.** `0xe0ce` means the capture service cannot
   capture the current foreground (a console-framebuffer app or a hung Sphaira);
   it is **not** by itself proof that the panel is asleep. At HOME the capture
   works. The guard refuses only when UDP discovery positively answers; silence
   is not treated as "safe" or "absent". Capture after an app exits with a short
   retry loop (and one HOME nudge); the acceptance runner does this.
3. **Sphaira version label.** The sys-autopilot version is 1.6.0; the Sphaira
   build is from the HATS 2026-11-17 pack. Earlier text calling the freeze
   "Sphaira 1.6.0" conflated the two. The freeze is the TCP-probe defect above,
   not a Sphaira release property.
4. **Sleep and boot timing.** `setsysGetSleepSettings` reports handheld and
   console plans **5 (Never)** on this console; the console still sleeps at HOME
   after roughly a minute. Injected input **cannot** wake a sleeping panel.
   `ready`/`reboot` now poll the authenticated `/status` every 0.25 s, wait for
   a booting console/reconnecting Wi-Fi up to 120 s (bounded by `timeout_s`
   minus the fallback boot reserve), send a non-confirming ZR on the first
   new-boot response, then retry captures until the verified Entrance Screen
   appears and unlock it with A (or dismiss the verified 3-press guard with
   ZR×3). This catches the boot/UI readiness window before idle sleep; it
   replaces the old 3 s `restart_http` poll and the blind A-on-first-response
   unlock. `keep-alive` taps B only while a capture proves HOME. A physical
   POWER press is still required only once the panel is already off with no
   network path. The test apps call `appletSetAutoSleepDisabled(true)` while
   they run.
5. **Repeated HOME presses trigger a system guard.** The "Drücke denselben Knopf
   dreimal hintereinander" dialog can appear after repeated HOME wake taps and
   blocks input until dismissed with B. The wake path now uses **B only**; do
   not use HOME as a wake button. `close-app` performs HOME → X → capture the
   close dialog → A, and refuses to confirm if no dialog is captured.
6. **Do not infer application mode from the UI.** Use `appletGetAppletType()`; the
   proved value is `0` (`Application`).
7. **One-shot discovery vs `--ensure` (verified 2026-12-14).** `ready` returning
   a positive UDP reply consumes Sphaira's one-shot discovery response. Passing
   `--ensure` to `nxlink-run` immediately afterwards runs a new `recover()`
   probe, sees `silent`, treats the captured screen as `unknown`, and fails with
   `failureCategory=no_netloader` / `state=screen-unverified` without sending
   the NRO or injecting input. After `ready` reports `canTransfer: true`, run
   `nxlink-run` without `--ensure` and go straight to the transfer; never
   re-probe a receiver that already answered.
8. **Screenshot guard consumption and FAIL-run exit marker (session 13,
   2026-12-14).** `screenshot` without `--force` performs an advisory UDP
   discovery probe; a positive Sphaira reply refuses the capture *and consumes
   the one-shot reply*. A following `ready --no-reboot --timeout 180` then
   reported `probe: silent` but captured a verified Sphaira frame and returned
   `ok=true`, `canTransfer=true`, `state=sphaira-visible` with no input and no
   restart — a silent probe after the guard is not receiver failure. With
   `--no-restore`, `nxlink-run` still captures both approved diagnostic paths
   under the lock before returning. On a FAIL verdict `native_main` prints
   `SSSV_NATIVE_APP_EXIT status=clean` and only prints the exact
   `APP_EXIT=clean` line on the PASS path; the runner's `app_exit_clean` check
   is therefore false on FAIL runs even when nxlink exits 0 with
   `timedOut=false` and the application exited cleanly.

### 11.4 HIL tooling regression

`python tools/hil/switch_hil.py self-check` is **37/37 PASS** after the
canonical `/switch/sssv-game/` policy update (nxlink destination/self-hash/stale
marker/fallback/timeout/input cleanup/device lock/UDP discovery/screenshot
guard/vision oracle/input-plan checks plus canonical NRO, old-root denial,
game-folder read/write/list denial). Console-free recovery and deployment
policy tests live in `tools/hil/test_recovery.py`, `test_observe_production.py`,
`test_observe_trademark.py` and `test_deployment_policy.py`
(`python -m unittest discover -s tools/hil -p "test_*.py"` -> 148 tests OK on
2026-12-16); they mock the client and need no network.
Hardware verification for the pre-D-79 unified flow is recorded in §11.2; the
fail-closed D-79 implementation and the canonical-path migration are host-tested
only (no console interaction for the migration). Restart the MCP process after
changing `mcp_switch_server.py` so the new tool list/schema is loaded. The
three native diagnostic files (`/switch/sssv-game/native-{diag,boot,snapshot}.log`)
are exact `READ_FILES` entries and are write-denied through HIL, including
FAT/exFAT case/trailing-dot/space aliases; `/switch/sssv-game/` remains
non-listable and its ROM/save paths remain denied, as is the former
`/switch/sssvnx-game/` root. After a run (including timeout), `nxlink-run`
captures raw byte-exact copies of the approved diagnostic files in the run
directory under the same device lock before recovery; missing files are
recorded without overwriting prior evidence.

### 11.5 M04 native-input preflight (2026-12-12)

The sys-autopilot `/input/*` routes attach the `hiddbg` virtual FullKey pad
**lazily** on the first input call. The app's libnx `padInitializeDefault()`
reads the No1 + Handheld sources, so a HIL-only game launch must attach the
virtual pad before the NRO reaches its one `osContInit`:

1. Take a screenshot and verify the HOME/hbmenu state.
2. Release any prior input (`clear`).
3. Attach with a neutral left-stick call, e.g.
   `python tools/hil/switch_hil.py stick left 0 0 --ms 100`.
   This must not press a button or move a menu selection.
4. Launch the NRO with native `nxlink` and read the live log for
   `[input] native adapter initialized` / `connected=1` and the source/style.
5. Only then inject the actual test inputs. Always `clear` afterwards.

Do not inject a button before the app is running just to force attachment; a
button at HOME navigates the menu. `status.controllerAttached` reports a
controller state but is not proof that the app saw the intended source. Record
the actual source (`handheld`, `npad1`, `handheld+npad1`) and style set from
the app's own log. The virtual pad is not a physical controller; a physical
claim still needs a named owner observation on that exact artifact.

`nxlink-run --input-plan <file>` applies bounded `{afterMs,tap|stick,durationMs}`
entries only after the app's `RUN_ID` marker, under the same exclusive device
lock and through the same `/input/*` client. Input failures fail the run
verdict; they are never silently skipped. `input_plan_applied` proves the HIL
client accepted and sent the calls, **not** that the guest consumed them; guest
consumption is evidenced separately by the app's `[input] guest controller` and
`[input] guest game` log lines. `image_stats.ps1` explicitly imports
`Microsoft.PowerShell.Utility` because PowerShell 5.1 can fail to auto-load
`Get-FileHash` under an inherited PowerShell 7 `PSModulePath`. Self-check is
**31/31 PASS** after that fix (including pure validation of malformed input
plans and strict `--seconds` validation).

### 11.6 Entrance Screen / Screen Lock research (2026-12-14)

Question: can the "locked" state shown after boot/wake be disabled on custom
firmware, especially when the console is on but Wi-Fi is not yet connected?

Two different screens were conflated:

1. **Entrance Screen** — the screen with the large HOME icon, news/highlights
   panel and `A Start` (`hil_screen.py` classifies it as `start`). Nintendo
   Support ("Nintendo Switch Entrance Screen Overview", answer 22297) documents
   it as the welcome screen always shown after powering on or waking from sleep,
   from which you resume the application or open News. How-To Geek (2017,
   verified against the same behaviour) notes the first screen still appears
   even after the lock screen is disabled, and any normal button can advance it.
   Atmosphère's configuration documentation (`override_config.ini`,
   `system_settings.ini`, `stratosphere.ini`) has **no** option to disable it.
2. **Screen Lock** — the follow-up `Drücke denselben Knopf dreimal
   hintereinander` prompt (`guard`) shown when the console wakes from sleep with
   screen lock enabled. Nintendo Support ("How to Enable/Disable Screen Lock",
   answer 22371) documents the stock setting **System Settings → Screen Lock →
   Lock Console in Sleep Mode**; it can be switched off (not while in TV mode).
   On this console it is already off: after the 2026-12-14 reboots the console
   reached HOME without the 3-press guard.

No mainstream CFW/Atmosphère/HATS switch or sysmodule was found that disables the
Entrance Screen itself. The only ways to change it are replacing the HOME menu
(`qlaunch`, e.g. uLaunch/SwitchU — a large, compatibility-risking system-applet
replacement) or a boot-time custom sysmodule that injects input (not present;
System Memory Pool 2 on FW 22.x is already tight and the B01 sysmodule had to
be shrunk to 2.4 MB BSS to boot). Neither is justified for this harness.

Measured instead: **Wi-Fi and the authenticated sys-autopilot HTTP service are
already reachable before the Entrance Screen is unlocked** on this console —
during run `recovery-20261214-105300-3qd7`, `/status` + the 401 auth boundary
succeeded, ZR was dispatched at 79.8 s, and the verified HOME screen appeared
0.7 s later; in the earlier run `mcp switch_ready` at `10:54:34Z` the service
responded while Sphaira was foreground. If a boot or Wi-Fi reconnect takes
longer, `ready` waits for the authenticated service before failing closed
(bounded by `timeout_s` minus `SERVICE_RESERVE_S`; the 100 s
`FALLBACK_BOOT_RESERVE_S` applies only to an explicitly owner-authorized manual
restart, never to automatic `ready`). If the console is powered off, or the
panel is already asleep with Wi-Fi unreachable, no LAN tool can act and that
remains a physical/network blocker; automatic recovery never restarts the
console under D-79.

### 11.7 Session 14 ROM metadata check and single ROM-path hardware run (2026-12-14)

**Metadata-only ROM hash.** There is no `switch_hil.py` hash subcommand; use
the Python client `SwitchClient.hash_file(path, expected=...)` inside an
explicit `hil.device_lock(...)` (the method does not lock itself). The
deployed sys-autopilot `GET /files/hash?path=...` route ignores the `expected`
query parameter and returns `{"algorithm":"sha256","hash":"<lower>","path":...,
"size":<bytes>}`; compare `hash` case-insensitively locally. `.z64` content
reads stay denied; `hash_file` is allowed on approved write prefixes including
`/switch/sssvnx-game/`. Session 14 verified
`/switch/sssvnx-game/rom.z64` = `b125bf0d...ba473`, `size=8388608`, matching
the local verified ROM SHA-256 `B125BF0D...BA473`.

**Non-restarting readiness and run.** `ready --no-reboot --timeout 180` (D-79
no-restart path) returned `state=netloader-ready`, `canTransfer=true`,
`restartAuthorized=false`, no input; `nxlink-run` was then executed without
`--ensure`/re-probe. The single bounded run `m04a-rompath-20261214-1727-1`
used the unchanged symfix artifact with
`--args "--seconds=60 --stall-seconds=30 --rom=sdmc:/switch/sssvnx-game/rom.z64"`,
fresh `--run-id` (runner appended it once), `--sha256`, `--log-path
/switch/sssvnx-game/native-diag.log`, `--timeout 90`, `--no-restore`, no
input plan. On-card SHA matched; nxlink exit 0 in 65,109.54 ms;
`timedOut=false`, `processLeaked=false`, `inputCleared=true`; device lock
released; port 28771 free; no restart/close-app; uptime continuous.

**Evidence classification lessons.** (1) `native-boot.log` can return HTTP 404
in the runner's immediate post-run capture and become readable later: session
13's 2,740 B trace (`SD_MOUNT_RETURN value=0`) appeared before session 14, and
session 14's 2,737 B trace (`RUN=m04a-rompath-20261214-1727-1`,
`SD_MOUNT_RETURN value=0`, `DIAG_FLUSH_RETURN extra=3491`) appeared after
immediate capture. Re-read the exact approved path before concluding the boot
trace is lost. (2) `--no-restore` skips netloader restoration but does not
prevent a later read-only screenshot; session 14's post-run HOME frame
(1280x720 JPEG, 156,536 B SHA `FEC8B46D...C71D7`, Sphaira tile selected) was
captured successfully, unlike session 13's 0xe0ce failure; do not generalize
either result. (3) The host runner's `app_exit_clean` check requires exact
`APP_EXIT=clean` (PASS-only in native_main); a clean FAIL teardown prints
`SSSV_NATIVE_APP_EXIT status=clean` and its check message "teardown
incomplete, crashed or hung" is misleading when nxlink exit 0,
`timedOut=false` and the explicit clean marker are present. No HIL code or
failure classification was changed; this is a documented interpretation caveat.

### 11.8 Session 15 non-restarting run, delayed logs and unverified foreground (2026-12-14)

**Run.** `ready --no-reboot --timeout 180` returned `ok=true`,
`canTransfer=true`, `state=netloader-ready`, `restartAuthorized=false`, no
input. `nxlink-run` was executed without `--ensure` on the unchanged
`out/native/build-m04a-rompath` NRO with args
`--seconds=60 --stall-seconds=30` (no `--rom=`), fresh run ID
`m04a-rompath-20261214-1836-1`, `--log-path /switch/sssvnx-game/native-diag.log`,
`--timeout 90`, `--no-restore`, no input plan. On-card SHA matched; nxlink
uploaded 5,676,066 compressed bytes (46.01 %, 484 blocks); host timeout fired
at 90,193.94 ms (`timedOut=true`, nxlink exit 1, `processLeaked=false`,
`inputCleared=true`, `failureCategory=timeout`); no RESULT/APP_EXIT arrived.

**Both diagnostic logs can lag visibility, not only `native-boot.log`.** The
runner's immediate capture recorded HTTP 404 for both
`/switch/sssvnx-game/native-diag.log` and `/switch/sssvnx-game/native-boot.log`;
early manual delayed reads under `hil.device_lock` also returned 404. Later
(while the service still answered status and the app had not closed) a
delayed read succeeded: `native-diag.log` 3,021 B SHA `537238BC...769D84`,
`native-boot.log` 2,624 B SHA `34FD7F5D...240E`, both with exact BUILD/RUN.
Preserve the initial 404 in `result.json` and re-read the exact approved paths
under lock before declaring a channel lost; an unclosed app may not emit its
shutdown flush.

**Post-run capture and close-app.** All post-run screenshot attempts returned
HTTP 500 `0xe0ce` or transport errors; `0xe0ce` remains capture unavailable,
not sleep/foreground proof. `close-app` (`recovery-20261214-183835-d1s2`)
observed unavailable frames, sent one bounded HOME escape (per the
non-restarting foreground-escape rule), still received unavailable frames, and
failed closed `state=screen-unverified`, `ok=false`, `restartAuthorized=false`,
`inputCleared=true`, `canTransfer=false`. Per D-79 the console was left
untouched; no restart, GDB, netloader restore or further input was used.
Authenticated `/status` remained reachable; raw snapshots show continuous
uptime 13,430 s (preflight `status.json`) -> 14,174 (ready) -> 14,277
(post-run `status.json`) -> 14,356 (close-app result) -> 15,703 s at
19:01:05Z (`final-status.json`, battery 57 %, controllerAttached true virtual/
HOME observation); `final-observation.json` records device lock absent, port
28771 free, no nxlink process; `final-crash-reports.json`/
`final-fatal-reports.json` newest mtime 1796973392 = `2026-12-11T07:16:32Z`
(no new report). Final foreground remains screen-unverified; safe readiness
must be re-established without restarting before the next bounded run.

### 11.9 Session 16 verified non-restarting close-app cleared the foreground and unlocked delayed logs (2026-12-14)

**Run.** The unchanged reviewed `m04a-inputfix2-20261214` NRO
(`9345B401...222046`) was launched once as
`m04a-inputfix2-20261214-1934-1` after non-restarting readiness
(`ready --no-reboot --timeout 180`: `ok=true`, `canTransfer=true`,
`state=netloader-ready`, reply `626f6f746e78`, `restartAuthorized=false`, no
input). Args were `--seconds=60 --stall-seconds=30` plus the runner's single
run ID, `--no-restore`, no input plan, no ROM/save transfer; on-card SHA
matched. Host timeout 90,170.68 ms (`nxlink` exit 1, `timedOut=true`,
`processLeaked=false`, `inputCleared=true`); no RESULT/`APP_EXIT`. Live output
reached `SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F`,
THREAD/SCHED markers, `SSSV_NATIVE_OVERLAY_FRAME enter id=1`, and
`SSSV_NATIVE_PUMP first_rc=0`, then stopped.

**Foreground escape succeeded non-restartingly.** Post-run screenshot attempts
returned HTTP 500 `0xe0ce`; screenshot-based frames are not proof of
foreground/sleep. The identified hung project NRO was closed via the verified
owner-permitted non-restarting `close-app` path
(`recovery-20261214-194245-xk91`): two capture attempts returned
`unavailable`/`TransientError`, one bounded HOME tap produced an active frame,
X produced the close dialog frame, and A produced a verified `home` frame
(`close-after-194248-778230.jpg`, 156,726 B SHA
`D03B60FBE26568E1A758A6D764731F766D5EF88ED5D86D3E03695B2D4A345BF5`);
`state=closed`, `ok=true`, `restartAuthorized=false`, `inputCleared=true`,
uptime 18,205 s. This is distinct from session 15's failed closed
`screen-unverified` attempt after one HOME escape.

**Delayed logs became readable after closure.** The runner capture and four
bounded delayed-read attempts (19:35:38-19:40:03Z) all returned HTTP 404 for
both `/switch/sssvnx-game/native-diag.log` and
`/switch/sssvnx-game/native-boot.log` while the hung app remained foreground.
A post-close delayed read under `hil.device_lock` at 19:42:56Z succeeded:
`native-diag.log` 3,029 B SHA
`1D40D87ADF95FB339893E5C1911395F449401F5A16477D99A140C90B1A0DAB4C`
(52 records, `BUILD=m04a-inputfix2-20261214`,
`RUN=m04a-inputfix2-20261214-1934-1`, ends `FIRST_GAME_FRAME_RETURN value=0`)
and `native-boot.log` 2,628 B SHA
`E07AB92E652952C80EEEEC6B09A655C9AA6874CC518CD0B702FD76E7D9695CA9`
(42 records, ends `MAIN_ENTER`); both identity checks passed and raw bytes
were saved (including `.post-close-attempt` copies). Preserve the initial 404s
and attempt log. A hung app may hold diagnostic file visibility until it is
closed; closure is non-restarting and does not alter uptime.

**Final state.** Uptime chain continuous: ready 17,637 s (19:33:17Z) ->
`status-before.json` 17,643 s (19:33:23Z) -> post-run status 17,789 s ->
close-app 18,205 s -> final read-only snapshot 18,445 s at 19:46:45Z
(`final-status.json`, battery
47 %, controllerAttached true, charging false; not a physical-pad claim);
`final-observation.json` records device lock absent, port 28771 free, nxlink
process gone, input cleared evidence; `final-crash_reports.json` /
`final-fatal_reports.json` / `final-fatal_errors.json` have no new report
(newest remains mtime 1796973392 = `2026-12-11T07:16:32Z`). No restart,
reboot, power cycle, GDB, netloader restore, or save/ROM transfer occurred;
console left on HOME after verified close-app.

**Save-policy note (gap).** Session 16 printed no `reset all data` lines;
in pinned `core/eeprom.c` that path only runs when reads succeed and magic/
checksums match, consistent with a readable native EEPROM file written by
session 15 (inferred; HIL did not stat or read saves). libultraship
`os_eeprom.cpp` uses cwd-relative `./default.sav` (expected
`/switch/sssvnx-game/default.sav`), which is outside the HIL isolated-save
allowlist/production-save guard (`/switch/sssvnx-game/saves/
sssv.n64.us.1.0.bin` stays untouched). Treat this as an explicit policy gap
to close before M07 persistence work (RISKS R48), not as verified save
persistence.

### 11.10 Session 17 verified non-restarting close-app and delayed logs after first-draw stall (2026-12-14)

**Run.** The unchanged reviewed `m04a-textfix-20261214` NRO
(`04F3E6B3...18BFD`) was launched once as `m04a-textfix-20261214-2023-1` after
non-restarting readiness (`ready --no-reboot --timeout 180`: `ok=true`,
`canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`,
`restartAuthorized=false`, input cleared, uptime 20,483 s). Args were
`--seconds=60 --stall-seconds=30` plus the runner's single run ID,
`--no-restore`, no input plan, no ROM/save transfer; on-card SHA matched.
Host timeout 90,167.58 ms (`nxlink` exit 1, `timedOut=true`,
`processLeaked=false`, `inputCleared=true`); no RESULT/`APP_EXIT`. Live output
reached `SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F`, THREAD/SCHED
markers, `SSSV_NATIVE_TRACE title_init/font_init` stages,
`SSSV_NATIVE_TEXT language=2 messages=20`, `OVERLAY_FRAME return id=1`,
`SSSV_NATIVE_GFX_TASK seq=1 ... packets=28`, then `PUMP call=2 enter` and the
ImportTexture/deko3d default-template warnings, then stopped. No frame/title
rendered is claimed.

**Preflight evidence.** Auth 401/200; status FW 22.5.0 / Atmosphère 1.12.2 /
sys-autopilot 1.6.0, battery 40 %, uptime 20,451 s (`auth-status.json`
20:20:11Z) and 20,458 s (`status-before.json`); read-only screenshot
`session17-preflight-202011-288307.jpg` 156,295 B SHA
`804839F954E84DF92E0B4032B3085A1C02465D80BFF553288B169CF8FF141BE3`
(`out/hil/runs/shot-20261214-202011-9zp0/`); lock absent/port 28771 free;
metadata-only ROM hash under lock matched local `b125bf0d...ba473`/8,388,608;
baseline logs matched session-16 hashes; newest crash/fatal mtime 1796973392
(2026-12-11T07:16:32Z). `ready` at 20:20:43Z returned `ok=true`,
`canTransfer=true`, `state=netloader-ready`, probe `626f6f746e78`,
`restartAuthorized=false`, `inputCleared=true`, uptime 20,483 s, HOME->A
navigation; all saved under `out/hil/evidence/session17-preflight/`. Run
launched without `--ensure` re-probe.

**Non-restarting close-app and delayed logs.** Runner capture and a pre-close
lock-protected delayed read at 20:22:54Z returned HTTP 404 for both
`/switch/sssvnx-game/native-diag.log` and `native-boot.log`
(`delayed-read-attempts.txt` 741 B SHA
`60829168E6657A68A5569D826D1F7D75B98263C45796760B8956FD8BD9D7117D`).
The identified hung project NRO was closed via the verified owner-permitted
non-restarting `close-app` (`recovery-20261214-202257-lftl`): discovery silent
671 ms; two unavailable/`TransientError` frames; tap HOME; active frame
`after-home-202259-325224.jpg` 164,707 B SHA
`E4CED4D5130A7D241CC5FC3A96F4852B4C6A7EDBE2D26414964CD97F877C47E2`;
tap X; dialog frame `close-dialog-202259-999728.jpg` 89,174 B SHA
`9FFC47C0288AD8A016EDCAF93173A44F17592050E8F50E15D44A0BFA263D9656`;
tap A; verified HOME frame `close-after-202300-993250.jpg` 156,921 B
SHA `FA79050C40B854D351A83B5A014AD0559D3F720813C5C98F04A4561DC60F4A4F`;
`state=closed`, `ok=true`, `method=close`, `restartAuthorized=false`,
`inputCleared=true`, `canTransfer=false`, uptime 20,617 s, battery 40 %,
charging true. A post-close delayed read under `hil.device_lock` at 20:23:04Z
recovered both logs with exact BUILD/RUN: `native-diag.log` 3,148 B SHA
`048C8ADBE54A118B76C8E1CA9ECB9BF2A3FDB3A5C1F09C957B0239F71991AC77`
(54 records, ends `FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56`) and
`native-boot.log` 2,624 B SHA
`BE623269ED78DAE935E7FEF62CD8A4C49E6313A1F00BBBE7978B1231BC342E89`
(42 records, ends `MAIN_ENTER`). Preserve initial 404s and attempt log.

**Final state.** Uptime chain continuous: 20,451 -> 20,458 -> 20,483 ->
20,617 -> 20,721 s (`final-status.json`, battery 41 %, charging true,
controllerAttached true virtual/HOME observation; not a physical-pad claim);
lock absent, port 28771 free, nxlink gone; `final-crash_reports.json` /
`final-fatal_reports.json` / `final-fatal_errors.json` no new report (newest
mtime 1796973392 = 2026-12-11T07:16:32Z). Host-side post-run observation (lock absent, port 28771 free, nxlink gone) is saved in out/hil/evidence/session17-postrun/observation.json (481 B SHA BD58EB73A5463FC622CCFDB7CEA2A46F4AFD9A587D17B226F3F271DB6EDEC5E6). No restart, reboot, power cycle,
GDB, netloader restore, or save/ROM transfer occurred; console left on HOME.
No `reset all data` lines appeared (consistent with readable prior native
EEPROM state/magic, inferred; HIL did not stat/read saves); R48 remains open.

**Post-run candidate and next action.** Diagnostic-only TDD `563a55c` ->
`92de3ef` added first-draw stage markers and LUS INFO logging; 19 host suites
1,520/0, validator 21, HIL offline 71, self-check 31/31; new candidate
`out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`, NRO
`591F161A...8072`, manifest `BD8B27D9...BCEB`) built/audited PASS, **NOT
DEPLOYED**. Next: establish non-restarting readiness, then one bounded
experiment of that candidate to localize the first-draw stall; no frame/title
claim without hardware evidence. Full record: `m04a/startup-diagnostics.md`
§20, `m04a/native-source-route.md` §24, `m04a/startup-isolation.md` §15.

### 11.11 Session 18 first-draw diagnostic run, isolated save cwd, delayed logs and netloader restore (2026-12-14)

**Artifact and save-isolation decision.** Reviewed unchanged
`out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`) was re-hashed
byte-identical to its manifest: NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`
(12,345,400 B), ELF
`A3E540CED176C9E30063E29372B60B13AF23FFF417B9FD82758584CB749E36D3`
(27,556,368 B), map
`D56CB0E0636402E7549623988FC520DD149B2139DFE7EF48EE9CB1F419EBEB5D`
(14,750,172 B), NACP `A319F8C6...B378`, manifest
`BD8B27D9B62CA774DC8D60784120FD55C95D9292ACA9F5450CB8D20513B4BCEB`
(8,564 B). The native EEPROM path is cwd-relative (`./default.sav`) and the
existing `/switch/sssvnx-game/default.sav` has no explicit disposable-save
designation. To keep that file untouched without rebuilding the artifact, the
single run deployed the unchanged NRO to the approved isolated directory
`/switch/sssvnx-hil/sssvnx-native-drawtrace.nro` (not the game directory), so
libnx cwd and all relative files resolved under `/switch/sssvnx-hil/`. Live
evidence confirmed the cwd: `NOTE ARGV0=sdmc:/switch/sssvnx-hil/sssvnx-native-drawtrace.nro`
and LUS `Reading archive: sdmc:/switch/sssvnx-hil/.`; `reset all data - 3/2/0`
interleaved lines reflect the new isolated save state. The diagnostic log
paths remained the fixed absolute `/switch/sssvnx-game/native-{diag,boot}.log`.
No save contents were read/transferred via HIL; R48 remains open for normal
game-directory deployment.

**Preflight and readiness.** Starting HEAD
`f721e8cc9eb1468e5695e1b5342bf72592897de8` clean; pins verified
(`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`, Shipwright
reference `ac8b23a...80ac`). Artifact/link audits PASS (`mapped=0xf7b000`,
rela 74, relr entries 805, targets 30,903, `nm -u` 0); Initial UAM global-symbol audit
found 3,578 renamed private symbols, 3 public `uam::` definitions
(`init`/`compile`/`shutdown`), and no undefined Mesa/GLSL symbols in
`uam_local.o`; a deeper post-run audit (below) found 52 local COMDAT group
signatures omitted from the rename list. Host baseline: 19 C++ suites 1,520/0,
`rom_identity_test` 11/0, validator 21 OK, HIL offline 71 OK, self-check 31/31.
HIL auth-check 401/200 OK; status FW 22.5.0 / Atmosphere 1.12.2 /
sys-autopilot 1.6.0, battery 67 %, charging true, uptime 24,773 s
(`out/hil/evidence/session18-preflight/status-before.json`); read-only
screenshot `session18-preflight-213218-359862.jpg` 156,910 B SHA
`3AA0F957E3A4896B04E42C8FB39E314FE70C6DCC4884EE7EC2CF27625B5EBE4B`;
lock absent, port 28771 free, no nxlink process; metadata-only ROM hash under
lock matched `/switch/sssvnx-game/rom.z64` SHA-256
`b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473`
size 8,388,608; baseline logs matched session 17 (`048C...AC77`, `BE62...2E89`);
newest crash/fatal mtime 1796973392 (`2026-12-11T07:16:32Z`).
`ready --no-reboot --timeout 180` at 21:32:47Z returned `ok=true`,
`canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`,
`restartAuthorized=false`, `inputCleared=true`, uptime 24,807 s; run launched
without re-probe.

**Single hardware run.** Exactly one unchanged-artifact launch
`m04a-drawtrace-20261214-2133-1` (remote
`/switch/sssvnx-hil/sssvnx-native-drawtrace.nro`, on-card SHA matched local
`591F161A...8072`, args `--seconds=60 --stall-seconds=30` + run-id once,
timeout 90 s, `--no-restore`, no input plan, no ROM/save transfer) started
21:33:04Z and timed out 21:34:35Z at 90,195.09 ms (`nxlink` exit 1,
`timedOut=true`, `processLeaked=false`, `inputCleared=true`, failure category
`timeout`; no `RESULT`/`APP_EXIT`). Live `nxlink.stdout.log` (6,583 B SHA
`C4C742496409D692CC5218D50B698C304D03A77B4456BDF34513D24E580B7D7B`;
stderr 0 B) confirmed `SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`,
`deko3d: renderer initialized`, `deko3d: uam ready`, `deko3d: swapchain
1280x720`, title/overlay path through `SSSV_NATIVE_TEXT language=2 messages=20`,
`OVERLAY_FRAME return id=1`, first F3DEX task
`SSSV_NATIVE_GFX_TASK seq=1 ... bytes=208 packets=28 used_words=98
sprite_draws=0`, `PUMP call=2 enter`, and one-shot stage markers
`mouse_start_enter/return`, `gui_start_enter/return`,
`interp_start_enter/return`, `interp_run_enter`, followed by the ImportTexture
null-tile warning and `deko3d: shaders/deko3d/default.shader.glsl not in the
archives, using the built-in template`, then no further output (no
`deko3d: compiled ... shader`, no `interp_run_return`, no present/progress).

**Logs and non-restarting closure.** Immediate runner capture and pre-close
delayed read at 21:34:48Z returned HTTP 404 for both fixed logs. Verified
non-restarting `close-app` succeeded (`recovery-20261214-213454-k4k6`):
two unavailable/`TransientError` frames, HOME, active frame
`after-home-213456-026581.jpg` 164,929 B SHA
`7A61C52DBDB8A853BDAE8016887BE31A4910A8498720127A893732888A6234D2`,
X, dialog frame `close-dialog-213456-688266.jpg` 89,500 B SHA
`0058303F60AF8A93A5AF37B266238B204BF16632A6144289D2C8C990B338E2DD`,
A, verified HOME frame `close-after-213458-232480.jpg` 156,973 B SHA
`C8882329D5F9E9E252A263D727523BB301033DAB9C48D13AF12DC3C60BEFB3BB`,
`state=closed`, `ok=true`, `restartAuthorized=false`, `inputCleared=true`,
uptime 24,934 s. A lock-protected post-close read at 21:35:02Z recovered
`native-diag.log` 3,568 B SHA
`F058BFE4A515B36CD50C591441F152F7E9A2C6C21904BE8E4362E7236DD4CB57`
(61 records `#0..#60`, exact BUILD/RUN, ends
`FIRST_GRAPHICS_STAGE value=6 extra=0` = `interp_run_enter`) and
`native-boot.log` 2,628 B SHA
`77934F903E5AE0803022F04D2FC5471C2131B942373ADD8EA9AE0FC7FFD9AE43`
(42 records `#0..#41`, ends `MAIN_ENTER`). Pre-close 404s and attempt record
are preserved (`delayed-read-attempts.txt` 639 B SHA
`AD88369107788A32F546D98D9411156C90DCF8DAA7F7E69F124637CBDFEDB145`).

**Final state and restore.** After closure the bounded non-restarting
`netloader --restore` (`recovery-20261214-213526-r3fu`) verified HOME, tapped A,
and re-established `state=netloader-ready`, `canTransfer=true`,
`restartAuthorized=false`, `inputCleared=true`, uptime 24,966 s (before frame
157,318 B SHA `E3280E773257AEC2AFFC2458B87547AA3E05B3437FA4E30F10006DA2ABB3EF71`).
Final read-only snapshot before restore recorded uptime 24,954 s, battery 68 %,
charging true; lock absent, port 28771 free, nxlink gone; final crash/fatal/
fatal_errors listings no new report (newest mtime 1796973392 =
`2026-12-11T07:16:32Z`). Uptime chain continuous: 24,773 auth ->
24,807 ready -> 24,934 close -> 24,954 final status -> 24,966 restore.
No restart/reboot/power cycle/GDB occurred; console is left in verified
Sphaira/netloader-ready foreground; existing `/switch/sssvnx-game/default.sav`
and legacy save not accessed/transferred; no frame/title claimed.

**Localization and next candidate.** The run establishes that the deko3d
shader worker thread did create, start, enter and complete `uam::init(true)`
(`deko3d: uam ready`), and that the first game combiner reached
`CreateProgram` -> `BuildShader` -> `LoadTemplate` fallback inside
`Interpreter::Run`; the stall is between template load and the first
`deko3d: compiled vertex shader` success line (prism processing, cache/queue,
worker wake/compile, or result publication/receipt remain indistinguishable).
A project-owned staged libultraship integration patch is built into a new
candidate `out/native/build-m04a-shadertrace` (`m04a-shadertrace-20261214`,
**NOT DEPLOYED**): `switch/native/patches/lus-native-shader-trace.patch`
(15,018 B LF, SHA `C563EC38...547D`) both (a) fixes the confirmed UAM rename
pipeline defect by including local COMDAT group signature symbols (`nm
--defined-only`, uppercase globals or `n`) in `uam_rename.txt` (3,578 -> 3,630
renamed symbols; all 696 `.group` signatures prefixed `uamp_`; the tested
drawtrace artifact omitted 52 local `D5Ev` signatures, colliding with libEGL
and dropping 123 destructor symbols / zeroing virtual-destructor slots in 34
UAM vtables, including the `nv50_ir::Function::~Function` `delete domTree`
path), and (b) adds bounded compile-time-gated stderr markers around prism
template/load/process, shader cache lookup/hit/miss/write, job
queue/wait/receive/publish, UAM compile enter/return, DKSH load/program valid,
first draw, and first-frame GPU acquire/submit/present. Production builds
compile the markers out and use the pinned clean checkout. Built artifact:
NRO `7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D` 12,357,688 B; ELF `254A9A45F37B007A9D9DC1A16459D615B2E05BED3E260A2FF30F319BB192A152` 27,575,248 B; map `A239B44B21DA765C24380F7A71A4B42671D243A995CF45685589C057BBC65210` 14,770,913 B; NACP `A319F8C6...B378`; manifest `1B8D9223903F5A056E340D02B2D0A28B082C32AFCF3F3F3076C9635124576A18` 5,931 B; build log SHA `8357934504EF9C93980BC2C5AABE76CE45023CFCA1172728B091CD79E245A7D5` 190,593,126 B; full-native artifact audit PASS errors=0 (`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805 relr_targets=30978`); link audit PASS bytes=14605873; `nm -u` 0; 42 `SSSV_NATIVE_SHADER_TRACE` format strings in NRO; UAM rename list 3,630 lines (52 `D5Ev`), 696/696 `.group` signatures prefixed `uamp_`, 3 public `uam::` symbols, new ELF 2 remaining zero vtable slots are pre-existing inline empty abstract base slots (`Value`/`CodeEmitter` in original `uam_all.o`), DominatorTree D1/D2/D0 and vtable slots restored.

### 11.12 Session 20 Sprite2D caller fix hardware run and final state (2026-12-15)

One bounded production run of `out/native/build-m04a-sprite-prod/sssvnx-native.nro` (build
`m04a-sprite-prod-20261215`, NRO `3EEC125E46D78DCE78C0572D0D39518155AB5F1BBB34F0B278AF227EC8F603C4`,
on-card SHA matched) deployed to isolated `/switch/sssvnx-hil/sssvnx-native-sprite.nro`, run
`nxlink-20261215-113348-ci5k`, args `--seconds=60 --stall-seconds=30`, `--log-path
/switch/sssvnx-game/native-diag.log`, timeout 90 s, `--no-restore`, no input/ROM/save. Readiness
`ready --no-reboot --timeout 180` at 11:33:43Z: ok=true, canTransfer=true, state=sphaira-visible,
restartAuthorized=false, uptime 75,262 s. Run elapsed 9,827.52 ms, nxlink exit 0,
`timedOut=false`, `processLeaked=false`, `inputCleared=true`, failureCategory ok, verdict FAIL
`overlay2-not-linked`, marker `SSSV_NATIVE_APP_EXIT status=clean` (exact `APP_EXIT=clean` is PASS-only, so runner `app_exit_clean` check and post-exit screenshot were not met/performed); fresh `native-diag.log` 3,757 B
`BC341F1D8FDEBDA428B8FBF9C621866522B256665CD3A69C8D87BB783FE95601` ends `VERDICT value=0`;
`native-boot.log` retrieved was stale session-19 `688A9D78...4828` (prod early-boot diagnostic OFF).
Live stdout 44,720 B `448CD74D...CCCAA`, stderr 26 B `B2CF22C8...7BFC`. 262 accepted/translated/
executed/presented frames; 238 `GFX_SPRITE_LIST`/`GFX_SPRITE_PRESENTED` frames seq 11..248/job
seq 10..247 (draws=1 rects=38, sprite_rects=9044, rects_max=38, arena_peak=784); 0
`GFX_TRANSLATE_FAIL`; no visible content capture (NOT OBSERVED); no timeout/crash/fatal. Post-run
status uptime 75,296 s; non-restarting `netloader --restore` (`recovery-20261215-113423-cjgx`) failed
closed screen-unverified with inputCleared=true/restartAuthorized=false; final non-restarting
`ready --no-reboot` (`recovery-20261215-113528-0dhb`) ok=true/canTransfer=true/state=sphaira-visible
screenshot `F95BDB8574C2DA9A51F37672169349A00100799A46F1520971F85212CD0ECB76`, uptime 75,367 s;
final status uptime 75,382 s, battery 78%, lock absent/port 28771 free/nxlink gone; uptime continuous
75,262->75,382 s, no restart; isolated cwd preserved saves (R48 open); crashes/fatals newest mtime
1796973392 unchanged.

### 11.13 Session 21 unchanged-production trademark capture observation (2026-12-15)

One bounded hardware experiment of the unchanged production artifact
`out/native/build-m04a-sprite-prod/sssvnx-native.nro` (`m04a-sprite-prod-20261215`, NRO
`3EEC125E46D78DCE78C0572D0D39518155AB5F1BBB34F0B278AF227EC8F603C4`) from isolated
`/switch/sssvnx-hil/sssvnx-native-sprite.nro` via the approved runner under
`hil.device_lock("nxlink-run")` (no fork, no second operator, NRO unchanged), args
`--seconds=60 --stall-seconds=30`, log `/switch/sssvnx-game/native-diag.log`, timeout 90 s,
`ensure=false`, `restore=false`, no input/ROM/save. First preflight `ready --no-reboot --timeout 180`
at 11:59:19Z (`recovery-20261215-115919-qswj`): ok=true, canTransfer=true,
state=sphaira-visible, restartAuthorized=false, uptime 76,798 s, authEnforced=true; no extra probe.
Observer `tools/hil/observe_trademark.py` (one-shot, eligible predicate replayed on growing prefixes
of session-20 stdout plus partial/stale/late/duplicate/error/exit fake-client cases; 9 tests, full
HIL offline 80 OK, self-check 31/31) was passed as `run_nxlink conditional=observe` with the same
`hil.new_run_id("nxlink")` run ID `nxlink-20261215-115924-r7ga`. Run: nxlink exit 0,
timedOut=false, processLeaked=false, elapsed 9,896.68 ms, verdict FAIL `overlay2-not-linked`,
`SSSV_NATIVE_APP_EXIT status=clean` (exact `APP_EXIT=clean` PASS-only; absent; `--no-restore` skips
post-exit capture so post_exit_screenshot NOT_PERFORMED), on-card SHA matched, inputCleared=true.
Observer triggered at frame 13/seq 12 (elapsed 4,323.08 ms): request 11:59:28Z at 4,325.08 ms,
return 11:59:30Z at 5,960.83 ms; timeout temporarily set to 5.0 s and restored to 15 s;
`force=False`; guard did not refuse (capture `out/hil/runs/nxlink-20261215-115924-r7ga/trademark-115930-382246.jpg`
173,290 B, 1280x720, SHA-256 `9EF35451D619B5401569B1B1AB4CF7693FCB93FC9981CF3F9689C236CDBE018D`);
latest frame before request frame 13, 235 subsequent presented frames 14..248 logged; no exact
frame assigned to the asynchronous JPEG. Capture matches local trademark extraction (320x240
RGBA16 source `sssv.us.yaml:3973`, overlay1_6384F0.c:544,891-922; extraction `menu_trademark.bin`)
under bilinear 3x pillarbox + (8,8)-(312,232) scissor: full-frame MAE 1.537, RMSE 4.459,
correlation 0.99683; shot non-dark bbox (193,24)-(1095,695) equals reference mapped bbox; 99.995%
of pixels outside scissor <=8 dark; 92,293 JPEG colors vs 1,486 source colors. Visible title
trademark evidence obtained; named human panel evidence NOT OBSERVED (formal acceptance pending).
Logs: stdout 44,720 B `9EE2C1F14C5CF115F5DC995478A075190218D38B3EDDEBCD0D1F33F4DEB3C61A`,
stderr 26 B `B2CF22C8B53F1D41222A72A5B608ED0EA0157162E85DFFF9698B5A5865607BFC`; fresh
`native-diag.log` 3,757 B `685B1FB7E9B3F068A38B41366A91EB2F78BB2B2D0B470A158C35F505D0F25087`
(68 lines, ends VERDICT FAIL); `native-boot.log` retrieved was stale session-19
`688A9D785B5904CB2290807A8D78E9619DC8D28415A61A64EAA4E389AF964828` (early-boot diag OFF).
No 10 s PROGRESS (exit before cadence); no crash/fatal. Final status uptime 76,867 s
(battery 73%, FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0), continuous 76,798->76,867 s, no restart;
lock absent, port 28771 free, nxlink gone; final non-forced screenshot attempt returned `0xe0ce`
(foreground unverified; not restart authorization), no close-app performed because app exited
cleanly. Console left untouched; isolated cwd preserved saves (R48 open).

### 11.14 Session 28/29 overlay-2 diagnostics, two bounded runs, and KSEG pointer-mask root cause (2026-12-15)

Session 29 spent both authorized hardware runs (no restart, no ROM/save
transfer, no sysmodule/firmware/clock/config change) and used the fresh CLI
recovery path described in §11.2 because the running MCP adapter still held
the pre-fix modules.

1. **Primary run of frozen Session-28 candidate.** Ready
   `recovery-20261215-213926-eh73` (`ok=true`, `canTransfer=true`,
   `state=netloader-ready`, `screen=home`, uptime 111,604 s, battery 98%,
   `restartAuthorized=false`) followed by unchanged
   `out/native/build-m04a-ov2-diags28/sssvnx-native.nro`
   (`7C12FF8B5847F6D1C22DB0464290E13F101EF5EDAB4CF16537A54D5835CA8C4C`,
   13,545,528 B) as `nxlink-20261215-213936-a9fu` (remote
   `/switch/sssvnx-hil/sssvnx-native-s28diag.nro`, args
   `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, no
   input/ROM/save; on-card SHA matched). Elapsed 90,183.23 ms, nxlink exit 1,
   `timedOut=true`, `processLeaked=false`, `inputCleared=true`, verdict FAIL
   `timeout`; stdout 61,032 B (805 lines, SHA
   `54AA5AB3F30EF85B417416398EB174405736A092822D4A2013E68269248D9176`),
   stderr 0 B; no RESULT/APP_EXIT/PROGRESS/FATAL. It reproduced the same
   overlay-2 boundary: `SSSV_NATIVE_LEVEL enter/return level=36`, reload
   markers, two masked-pointer warnings `token_low_pointer host=0x11529e0
   token=0x20180000` and `host=0x11160b0 token=0x20220000` (difference
   `0x3c930` = native `sizeof(FrameContext)`), 12 overlay-2 stage markers
   through `interp_run_enter`, shader programs valid (last line 805
   `shader_program_valid ... id0=0000000080000801
   id1=ffffffffffff0020`), then no further output. Immediate and delayed
   `native-diag.log` HTTP 404; `native-boot.log` stale session-19
   `688A9D78...4828`; crash/fatal listings old only. The pre-fix close-app
   `recovery-20261215-215224-yvxc` failed closed `screen-unverified` on black
   frames; after the warm-pad fix (§11.2), CLI `close-app`
   `recovery-20261215-220202-99jm` succeeded (`state=closed`, `screen=home`,
   `inputCleared=true`), `ready` `recovery-20261215-220254-n41l` returned
   `netloader-ready`, and the run remained non-restarting (uptime continuous).

2. **Step-trace diagnostic run.** Fresh diagnostics-only candidate
   `out/native/build-m04a-ov2-step29/sssvnx-native.nro` (build
   `m04a-ov2-step29-20261215`, NRO
   `33B6162ED01482384950E1B0CBB7E378599DAC43E744BCE4A936C94F92D8BBEF`,
   13,566,008 B) ran unchanged as `nxlink-20261215-220303-sdz9` (remote
   `/switch/sssvnx-hil/sssvnx-native-s29trace.nro`, on-card SHA matched,
   args `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`, no
   input/ROM/save). Elapsed 90,184.19 ms, nxlink exit 1, `timedOut=true`,
   `processLeaked=false`, `inputCleared=true`, verdict FAIL `timeout`; stdout
   96,794 B (1,349 lines, SHA
   `7A006F6D2C4E794C1F1796C3FF61CFD4D306DD87431786623E589F74C3DC180E`),
   stderr 0 B; no RESULT/APP_EXIT/PROGRESS/FATAL. Logs: `native-diag.log`
   HTTP 404, `native-boot.log` stale `688A9D78...4828`; no new crash/fatal.
   Trace: `run_enter` -> `run_startframe_enter` -> deko3d fence wait/acquire
   returned (`frame=261 slot=1`) -> start-draw/clear returned ->
   `run_loop_enter`; two shader programs valid; VBO flush/draw `ok=1`; I8
   32x32 texture upload `ok=1`; 8 triangle entries; 524
   `SSSV_NATIVE_INTERP_TRACE` + 20 `SSSV_NATIVE_DK_TRACE` lines; 153 step
   records, 153 `run_step_call`, 152 `run_step_done`. The final line 1349 is
   `SSSV_NATIVE_INTERP_TRACE step n=76488 ptr=0x7f5ba6f00 op=0x03 depth=2
   w0=03840010 w1=15faba00` with no `run_step_done`. Opcode `0x03` decodes to
   F3DEX `G_MOVEMEM`, index `0x84` (`G_MV_LOOKATX`), length `0x10`; the
   parameter `0x15faba00` is exactly the token host registered in warning
   715 (`token_low_pointer host=0x15faba00 token=0x20180000`). The second
   warning `host=0x15f6f0d0 token=0x20220000` differs by exactly `0x3c930`,
   the native `FrameContext` size: both are masked `&lookAts[0]` pointers of
   the two frame contexts.

3. **Root cause and fix.** Pinned `src.us/sssv/hilites.c:24-25` passes
   `(s32)&gDisplayListContext->lookAts[gDisplayListContext->usedHilites] &
   0x1FFFFFFF` to `gSPLookAtX/Y`, an N64 KSEG-to-physical mask. On the 64-bit
   native target, `&...lookAts[0]` for the active frame context is
   `0x7f5faba00` (low 32 bits `0xf5faba00`); masking with `0x1FFFFFFF` yields
   the unmapped low value `0x15faba00`, which the compat macro interns as a
   host pointer. The interpreter's `GfxSpMovememF3d` then reads 12 bytes from
   that value inside `gfx_step`; execution stops synchronously before the
   handler returns (`run_step_done` absent), matching the hung foreground and
   absence of a new fatal/crash report. (The same fixed value appears in the
   primary run with the S28 layout at `0x11529e0`, paired with `0x11160b0`.)
   Fix committed as TDD `347ff2a` (4 failing staging/CMake tests) -> `7a6d5ab`:
   `stage_game_sources.py` now stages exact-match transforms for
   `sssv/hilites.c` (passes `.l[0]`/`.l[1]` live host pointers),
   `sssv/teleporters.c` (vertex pointer mask) and
   `sssv/animals/tortoise.c` (CI texture pointer mask); CMake requires all
   three staged files; `test_kseg_pointer_staging.py` covers transforms and
   drift rejection. Full native Python discovery is **129 tests OK**;
   `tools/hil` discovery **91 tests OK**. A fresh candidate
   `out/native/build-m04a-ov2-ksegfix` (`m04a-ov2-ksegfix-20261215`, NRO
   `897393E5DC5BC1DEC1E7BB3A1C1C3A66B01DDBED2D5F26552A80274454ECD2C7`
   13,566,008 B; ELF
   `A3630A4B560A1B10A372ED76761E83E2843571E1F2235F4418C914C21DFE6257`;
   map `C5B0DD3B6E164BD2BF3103282FF5EFF27F29DA196B89064657F6BC18A30493FE`;
   link PASS bytes=16295525; UAM isolation 13/0 trace on; artifact full-native
   PASS errors=0 mapped=0x1176000 rela=638 relr=984/32737; nm -u 0) was built
   and audited, NOT DEPLOYED; the first build exposed the quoted sibling
   `tortoise.h` include and follow-up TDD `7be8de3` -> `70d01c9` stages the
   unchanged header next to `tortoise.c` before the resumed build completed.
   See the Session-29 handoff and candidate evidence under
   `out/native/evidence/session29/`. No hardware run remains in this
   session; the next bounded run is required to verify the hang is removed
   and no later overlay-2 blocker remains. No restart occurred; final status
   uptime 113,117 s continuous, battery 100%, `controllerAttached=false`;
   post-run CLI close-app `recovery-20261215-221026-0gxt` succeeded
   autonomously; fatal listing held only old
   `01796973393_0100000000000023.log`.

### 11.15 Session 33 frozen-frame close-app, evidence recovery and snapshot localization (2026-12-16)

**R57 resolved.** The supplied Session-33 package (`sssv-nx-close.patch`,
extracted outside the tree; zip 18,147 B SHA `94482C76...C49`) was reviewed,
`git apply --check` passed, and the scoped change was integrated in `d448f74`
with hardening (hard monotonic >=0.5 s gap check with deadline fail-closed,
recognized Sphaira path retained, tests). Default `close-app` and `NO_FRAME`
are unchanged; no caller-supplied hash exists. A fresh CLI
`python tools/hil/switch_hil.py close-app --sssv-frame` run
`recovery-20261216-121837-jqd8` (its own `close-app` lock; single silent UDP
probe; auth enforced) captured two live JPEGs 578 ms apart, both 28,153 B SHA
`A7AC8D8F...7161`, then warmed the virtual pad with a neutral stick and sent
exactly HOME, X and A through verified `active`/`dialog` frames; final
`close-after` jet 156,908 B SHA `0A068D42...2986` classified `home`;
`state=closed`, `ok=true`, `inputCleared=true`, `restartAuthorized=false`,
uptime continuous 158,626 -> 164,353 -> 164,392 s, no restart. Offline HIL
tests 108 OK; `self-check` 31/31 (including the Windows PowerShell image
oracle).

**S31 evidence recovered.** First post-close locked retrieval `attempt-1`
under `out/native/evidence/session33/` read snapshot first (62,776 B SHA
`AFF0AA4E...5B68`, exact S31 header, 68 records, 0 partial bytes, 27,222 ms
span, caps 512/262,144 not reached, no `stalled=1`/`stopped=1`) and diag
second (5,337 B SHA `12AE580F...F5DF`, exact S31 identity, 91 records
`#0..90`, ends `OVERLAY2_GFX_PRESENT_SEQ=268`). Session-32's initial reads
were 404-at-stat. Offline reader `--self-test`, `--run-dir` and `--snapshot`
passed.

**Localization.** At lines 68-72 the snapshot shows presentation flat at
`pres=822`/`sched_ok=822`/`sched_fail=0` while main `main.sleep/enter`
advances pgen 161,742 -> 164,913 and loop 2,114 -> 2,274; gfxw
`gfx.task/return` froze at tick 158522598818854 (loop 822/job 821), schedw
wait froze at the same tick, guestf `guest.overlay_frame/point` froze at tick
158522627450885 (frame 562, `v=[1,0,562,36,2,0,0,0,0,0,0,10,8]`) and guestc
`guest.ctrl_loop/point` froze at tick 158522610719322 (loop 2299,
`v=[2,0,2299,-1,2,0,0,0,0,0,0,10,0]`). The file ends after line 72 tick
158524354334687 without a later/stalled/stopped record and without byte/record
caps; observer stop cause is unresolved. Guest values show level 36 DMA_INTRO,
`gOverlayState=2`, `D_80152E90=0`, `D_803C0426=0`, `D_803C042A=0`,
`gInputMode=0` (USER), with no state 3, no 3->5 event and no
`load_overlay(1)`; `overlay2_6A6500.c:314-346` and `thread6.c:267-302` were
checked. The narrowest supported interval is inside `func_80294E50_6A6500`
frame 562 between the entry hook (staged line 46; pinned
`src.us/overlay2_6A6500.c:28`) and the next hook (pinned 329/341/359 event 1 or
frame end). No deko3d wait appears in the final samples; last-shader-valid is
not causal (S30 printed `PROGRESS elapsed=30` after the same program pair).

**Observer status report (host-only).** Diagnostic-only commits `9f998ed` + `e080328` add a coherent
lock-free `SssvSnapStatus` (seqlock over 32-bit atomics), raw
`SssvDiagStore.first_failure_rc/op` preservation, open/header/first-record/
later/final-line/final-flush tracking, successful record count, single-close
count and join timeout/busy refusal; main reports change-only
`SSSV_NATIVE_SNAPSHOT_STATUS at=startup|progress|shutdown ...` after a bounded
500 ms startup observation, at the 10 s progress checkpoint and after stop.
Observer code still writes no stdout/startup_diag and adds no socket, mutex,
heap or per-frame I/O. Tests: `native_snapshot_test` 114/0 (MSVC and WSL GCC
ASan/UBSan), new adapter/status proof `native_snapshot_switch_test` 86/0,
contract 7/7, native Python 139 OK, supplied 13-case probe 13/13 before and
after, target syntax-only diag/OFF rc 0. **NOT deployed or hardware-tested.**
No new target run: no reproducible defect was identified and the status
report does not instrument the overlay2 frame interior.

### 11.16 Session 34 frozen-frame allowlist extension and checkpoint evidence (2026-12-16)

The Session-34 `CmdType61`-corrected diagnostic artifact
(`m04a-frame562-20261216-s34`) reproduced the frame-562 stall with a different
frozen frame: 25,812 B SHA
`CA1AAA94B3ED3B714899659203E1D74776E8E2030F2910DCB8B9FEBA15130D41`.
The first `close-app --sssv-frame` attempt
(`recovery-20261216-134116-d25o`) failed closed `screen-unverified` after the
single initial capture and sent no input. Commit `37f13c6` extended the opt-in
allowlist to the two exact observed frozen-frame fingerprints and requires
both captures to match the same fingerprint; offline HIL tests are 110 OK and
self-check 31/31. Fresh `close-app --sssv-frame`
(`recovery-20261216-134203-yth9`) captured two live JPEGs 588 ms apart both
matching the S34 fingerprint, verified HOME/X/A through active/dialog/home
frames, and finished `ok=true state=closed screen=home inputCleared=true
restartAuthorized=false` (uptime 169,313 -> 169,359 s continuous, no restart).
Non-restarting `netloader --restore` (`recovery-20261216-134450-s2lv`)
restored verified `netloader-ready` (`canTransfer=true`, uptime 169,526 s
continuous). Locked retrieval then recovered the S34 snapshot (64,325 B SHA
`80F625D6...7C98`, exact header, 68 records, 27,222,910,260 ns span, no caps,
no stalled/stopped) and diag (5,337 B SHA `1C7A5EF1...4460`, 91 records,
ends `OVERLAY2_GFX_PRESENT_SEQ=268`); the last guest checkpoint was
`guest.script/return` in frame 562 after a DOG entity script command 0x13.

### 11.17 Session 36 production in-window observer and baseline run (2026-12-16)

The production baseline `m04a-prod-baseline-20261216-s36` (NRO
`8B6F93F54CA518B44B188B8241FB551A7C080839F1B68EE7468A6AE15812EB5C`,
DIAGNOSTIC=OFF) was run once as `nxlink-20261216-163433-puil` via the guarded
multi-stage adapter (`tools/hil/production_run.py` + `observe_production.py`),
which reuses the existing `nxlink_runner.run_nxlink` conditional callback,
exclusive `hil.device_lock`, `SwitchClient.save_screenshot(force=False)`
safeguards, run identity, timeout clamping and input cleanup without changing
the generic runner or accepting post-exit screenshots. The run completed
PASS/`APP_EXIT=clean` in 66.56 s host time (60 s window, 2,791 presented
frames, 0 failed, no crash/fatal, no restart); on-card SHA matched. In-window
captures: trademark 173,290 B `9EF35451...018D` (frame 14), post-562
`CH 0` card 32,311 B `AC94DC72...556E`, post-transition newscaster broadcast
89,933 B `15ED6A84...BA2F`. The `overlay2_intro` stage was NOT triggered
because early title overlay `load=1` preceded the level-36 overlay `load=0`
and the first predicate treated that as the post-intro transition; fixed with
RED/GREEN host tests in `a02cde8` and replay of this run's log, but NOT
redeployed (one bounded deployment only). Visual correctness remains NOT
VERIFIED (partial observations only; overlay-2 DMA intro and PRESS START
title not captured; no human panel observation; counters are not pixel proof).
The console was restored non-restartingly via CLI `netloader --restore`
(`recovery-20261216-163631-8tpq`, state `netloader-ready`, screen `home`,
`inputCleared=true`, uptime 179,827 s continuous from 179,704 s; no restart).
Evidence under `out/native/evidence/session36/`.

### 11.18 Session 41 interactive START mode and framebuffer coherency (2026-12-17)

Separate interactive mode `tools/hil/interactive_start.py` reuses production validation, the
exclusive device lock, `nxlink_runner.run_nxlink` (canonical `/switch/sssv-game/sssv-nx.nro`,
`input_plan=None`, no restore), guarded screenshots and input cleanup. It triggers one direct
`client.tap(["PLUS"], 100)` only after a source-backed start-ready scene marker (src=1 state=3
overlay_state=1 ctrl=1 spin=0 ready=1 guard00c=0 guard020=0 pad=0 pwin=1 pdrawn=1 tcnt<1800
pending=0), requires an explicit `ok is True` response, derives ordered causal events
(`ready < startBitSeen <= state10 <= pending=1 <= overlay2`) live and from the final fresh log,
requires nonzero `SSSV_NATIVE_FB_SYNC ok` between ready and transition (no failures), and
requires a local-verified `post_start` capture with fresh-log bracket before/after and latest
scene still the trigger overlay-2 record. Missing/guard-refused/capture-error/unverified/
transition-during-capture capture blocks `observerComplete`. The passive input path
(`production_run.py`, `input_plan=None`) is unchanged; the scene marker grammar now requires the
appended fields and old-format markers are rejected as malformed.

Hardware run (review-hardened r2 candidate): preflight `ready --no-reboot`
`recovery-20261217-053115-smho` (`ok=true`, `alreadyReady=true`, `canTransfer=true`,
`state=netloader-ready`, uptime 226,310 s, `restartAuthorized=false`). Bounded run
`nxlink-20261217-s41-fbsync-int-r2` of production candidate
`out/native/build-m04a-fbsync-prod-s41-r2` (`54011D79...8F9A45E`) at canonical path: on-card/
local SHA matched, elapsed 125,498.88 ms, nxlink exit 0, PASS, `RESULT: PASS`,
`APP_EXIT=clean`, `inputCleared=true`, `inputPlan=[]`, no timeout/crash/fatal; one direct `PLUS`
tap at 36,163.86 ms; ready frame1102 -> startBitSeen frame1119 pad4096 -> state10 frame1120
g00c31 -> pending1 frame1151 -> overlay2 frame1152; `SSSV_NATIVE_FB_SYNC ok source=fb0
src=1280x720 nonzero=65913 fnv=8B326B8A` line 775; `SSSV_NATIVE_GFX_REPORT accepted=6382 ...
presented=6382 dropped=0 fb_cpu=coherent failed=0 fb_sync_ok=1 fb_sync_fail=0`;
`post_start` capture outcome captured, localVerified/sceneVerified true, anomalies before/after
`[]`, 180,641 B `EA1A39423C1841A9CD00A74EA177927B27049C6CD61B99C3317806C007E373E5`
(1280x720, BANK SELECT; no input after START; source START branch has no `write_eeprom`).
stdout 919,203 B `657D01EB...18C3D3`, diag 3,727 B `1916BA14...302F6EF`, zero diagnostic
markers in stdout. Non-restarting `netloader --restore` `recovery-20261217-053331-c5u1`:
`ok=true`, `state=netloader-ready`, `screen=home`, `inputCleared=true`,
`restartAuthorized=false`, uptime 226,446 s continuous. Evidence:
`out/native/evidence/session41/` and raw run directory. Human visual acceptance remains NOT
VERIFIED.

### 11.19 Session 45 frozen-frame close fingerprint

`close-app --sssv-frame` additionally recognizes the deterministic Session 45 diagnostic frozen
frame `(28063 B, SHA-256 1C07DF9D6D04CD935D73C7464E188BA1A91700DAB9DC9B925F3EA58A889A32CB)`,
confirmed by two fresh identical captures and covered by a RED->GREEN `test_recovery.py` test.
Session 45 close `recovery-20261217-172846-oqev` succeeded (HOME -> X -> dialog -> A -> HOME,
`state=closed`, `inputCleared=true`, `restartAuthorized=false`); restore
`recovery-20261217-173945-uc2g` returned `state=netloader-ready`, `canTransfer=true`; uptime
268,182 -> 270,025 s monotonic, no restart. Initial pre-fingerprint close attempt
`recovery-20261217-172756-kr0n` failed closed `screen=unknown` (new frame hash).


### 11.20 Session 46 in-level Mission Brief observer fix and gameplay validation (2026-12-17)

Session 46 hardware runs exposed a legitimate in-level screen that the gameplay observer misclassified: when `gLevelProgress` carries `LEVEL_PROGRESS_FLAG_64`, pinned `overlay2_6A6500.c` calls `trigger_mission_brief_screen()`; `overlay2_7A0DA0.c` sets `unk18` (`mscreen`)=40, `unk0` (`menu0`)=1, `mflow`=0 and returns to gameplay on START/A (`unk0=0; unk27=1` reload). `SSSV_NATIVE_GAMEPLAY_PROGRESS` stops while `menu0=1`, so the old observer flagged `unexpectedMenu`, sent no further gameplay probes and misclassified a 12 s no-progress window as `main-thread-stall` (`logSilentMs=0`, `outputStalled=false`). Host-tooling TDD (no game/SDK change; NROs unchanged): RED `88e094f` -> GREEN `99eab3e` adds `observe_gameplay.is_inlevel_mission_brief`, excludes the screen from `unexpectedMenu`, sends one guarded `inlevel_brief` A tap with `pre_inlevel_brief` capture and requires the returning gameplay-ready detail; follow-up RED `172a25a` -> GREEN `09e6700` accepts a benign brief-to-gameplay transition during the guarded pre-capture as `already-dismissed` (no input, no `inputFailure`) and verifies the transition in finalize. HIL tests **246 OK**. Hardware (non-restarting, D-79): unchanged production NRO `5D8A3F98C298B90C5FB2CDC36C9FBAAF31E5060B00A6EFCD4C6C066659BC9D66`; `prod-r3` run `nxlink-20261217-s46-prod-r3` isolated save `m04-s46-prod-r3` PASS with `observerComplete=true`, `missingEvidence=[]`, 397,287.06 ms, 13,671 presented/0 failed frames, `inlevel_brief` confirmed (frame 8809 -> 8961; `pre_inlevel_brief` capture shows the actual Mission Brief screen), `action_a`/soak inputs confirmed, clean user exit. Non-restarting restore `recovery-20261217-194021-vl50` returned `state=netloader-ready`, `screen=home`, `inputCleared=true`, `restartAuthorized=false`; uptime 276,827 -> 277,254 s continuous. Diagnostic run `diag-r1` validated the renderer fix (app PASS, 15,860 frames, all actions confirmed, clean exit) while old observer false-stalled after the 1024-line progress cap; that cap remains a residual (R73). Evidence `out/native/evidence/session46/hardware/` and `observer-brief/`.

### 11.21 Session 47 intro-only observer profile and bounded DMA sampling (2026-12-17)

`tools/hil/production_run.py --profile intro` runs a bounded intro-only
observation pass without input or gameplay: it requires one
`--seconds=106..112` window (observed title entry ~87 s; title auto-advance
flips `pwin`/`tcnt=1800` and fails closed), one fresh isolated
`--save-id=m04-*` not recorded in prior local run summaries, an empty input
plan, a matching fresh app `SSSV_NATIVE_SAVE_REPORT mode=isolated id=<id> ...
path=/switch/sssv-game/saves/<id>/default.sav`, and `--log-path` restricted
to approved diagnostic paths. The 20-stage `IntroObserver` in
`tools/hil/observe_production.py` reuses the generic `run_nxlink` conditional
callback, exclusive device lock and guarded `save_screenshot(force=False)`
path with a validated low-latency guard probe (`guard_timeout_s` finite in
`[0.1, 1.5]` s; intro profile uses `0.12` s while the app is foreground).
Stages: trademark; level-36 DMA stages sampled from `SSSV_NATIVE_SCENE_PRESENTED`
(dma_intro_start) and `SSSV_NATIVE_INTRO_PRESENTED` offsets +60/+180/+330/+480/+620/+740
(dog, dog_particles, sheep, sheep_closeup, logo, end; 30-frame heartbeat + field
changes); newsflash; thumbnails/full space station, professor cheese and
president; heroes_for_hire; logo_spin; logo_pop_in; title_screen; press_start.
DMA fresh-log validation requires the trigger to be the first post-start
level-36 record for its offset phase and rejects once the next offset (or the
776-frame DMA end) is reached, so a delayed callback cannot relabel an earlier
phase; final checks reject scene/intro anomalies or malformed records, any
`pad!=0`, gameplay state/level, expired title (`tcnt>=1800`/`pwin=0`/
`pdrawn=0`), and non-matching save/input evidence. Host tests
`test_intro_observer.py` 12 OK; full HIL 261 OK; self-check 37/37.

Hardware (D-79, no restart; uptime monotonic): baseline NRO
`DE9DEEFE...6606` base-r1 with `--seconds=113` showed the title auto-advance
boundary (`frame=5949 tcnt=1800 pwin=0`, `finalTitleState=false`) while base-r2
with `--seconds=110` was **PASS observerComplete 20/20**; fixed-r1 NRO
`B33AEB97...82A7` **PASS** (V01 proof); final fixed-r2 NRO
`76FD0616E89A4A6B03BF321531F355ECC017687ADDF7F7082C2728D8E3CAF638` run
`nxlink-20261217-s47-intro-fixed-r2`/save `m04-s47-fixed-r2` **PASS
observerComplete=true 20/20**, final title frame 4149 `tcnt=0 pwin=1 pdrawn=1`,
`finalSceneAnomalies=[] finalIntroAnomalies=[]`, on-card SHA matched, nxlink
exit 0, elapsed 115,772.64 ms; preflight `recovery-20261217-212415-wczu`
`sphaira-visible canTransfer=true` uptime 283,489 s; non-restarting restore
`recovery-20261217-212622-bpbv` `ok=true state=netloader-ready canTransfer=true
screen=home inputCleared=true restartAuthorized=false` uptime 283,616 s
(+127 s; no restart). Fixed-r2 captures show distinct corrected news images
(professor/president/heroes; baseline stale space-station/NEWSFLASH reuse
proven by center MAD 0.00 vs space station) and intact logo/title/PRESS START;
DMA captures confirm V02 black fog/white-rectangle only, V03 particles_active
nonzero slots with no visible RGB particles, V04 sheep dark-triangle wool
artifacts (diagnosed/localized, not fixed; R74). Evidence:
`out/native/evidence/session47/hardware/README.md` and raw runs
`out/hil/runs/nxlink-20261217-s47-intro-*`.

### 11.22 Session 48 sheep-morph intro-only hardware validation (2026-12-17)

The Session 48 production candidate `out/native/build-m04a-s48-sheep`
(`sssv-nx-20261217-s48-sheep`, NRO SHA-256
`CF687F44B23FA12A52203BD77240560829CB8377BED32A7026A4A3A7B21A0614`,
13,585,675 B; ELF `6458EF4F...CE99855`; map `FB6A30AC...8F9DD30`;
NACP `DDAD6FCA...5ED88`) passed `audit_artifact --profile full-native`
(errors=0 mapped=0x1178000 rela=638 relr=984/32737), `audit_link --phase
native` (bytes=16,325,859), `audit_uam_isolation --expect-trace off` (13/0)
and `nm -u` empty. Non-restarting preflight `ready`
`recovery-20261217-220827-2gjw` was `sphaira-visible canTransfer=true`
uptime 286,141 s. One bounded intro-profile run
`nxlink-20261217-s48-intro-sheep-r1` (fresh isolated save
`m04-s48-sheep-r1`, `--seconds=110 --stall-seconds=30`, empty input plan,
canonical `/switch/sssv-game/sssv-nx.nro`) returned **PASS
observerComplete=true 20/20 stages**, all `introChecks` true, final title
frame 4149 `tcnt=0 pwin=1 pdrawn=1`, `finalSceneAnomalies=[]`,
`finalIntroAnomalies=[]`, on-card SHA matched, nxlink exit 0, elapsed
115,674.07 ms, `RESULT: PASS`, `APP_EXIT=clean`, final GFX report 5,786
presented/0 failed, save report `mode=isolated id=m04-s48-sheep-r1` (fresh
reads 4/read_fail 4, writes 6/write_fail 0). Non-restarting restore
`recovery-20261217-221035-qjvk` was `ok=true state=netloader-ready
canTransfer=true screen=home inputCleared=true restartAuthorized=false`
uptime 286,268 s (+127 s continuous; no restart). Compared with Session 47
fixed-r2, sheep-stage triggers match (`dma_sheep` frame 580 offset 330
tick 334; `dma_sheep_closeup` frame 727 offset 480 tick 481);
`dma_sheep_closeup` changed from `8F21525F...` 55,551 B to `F4F5F1C7...`
58,164 B and shows compact intact wool silhouettes instead of stretched
dark triangular sheets; `dma_sheep` is byte-identical because no sheep is
in frame; static news full images/trademark/title/PRESS START remain intact.
Agent-observed evidence only; named-human N08 visual acceptance remains NOT
VERIFIED. Evidence `out/native/evidence/session48/hardware/README.md` and
raw run `out/hil/runs/nxlink-20261217-s48-intro-sheep-r1/`.

### 11.23 Session 49 zero-mask TMEM intro-only hardware run (2026-12-18)

The Session 49 production candidate `out/native/build-m04a-s49-tmem` (build ID
`sssv-nx-20261218-s49-tmem`, fresh stage `out/native/staged/sssv-s49-tmem`,
DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`f7e98b7757a0c56ef95c652de2ae3648e7c59ac3`, NRO SHA-256
`DC581709333FE9FFEF1CA5BAA237A4A0798D1EA03617F9BBD5DD40D75E5860FA`,
13,585,675 B; ELF
`E97B85B2792ED45585741451D20E7A7A9A614367106B9E86422EF5AAA83C7C87`,
34,625,216 B; map
`E7CE90A39C699C229F9226518358ED3913EE4B3E1E197F203AFD4615C0B9A155`,
16,516,417 B; NACP `DDAD6FCA...5ED88`) passed `audit_artifact --profile
full-native` (errors=0 nro_bytes=13585675 mapped=0x1178000 rela=638
relr=984/32737), `audit_link --phase native` (bytes=16,325,945),
`audit_uam_isolation --expect-trace off` (13/0) and `nm -u` empty.
Non-restarting preflight `ready` `recovery-20261218-055355-bogd` was
`ok=true state=netloader-ready canTransfer=true authEnforced=true` battery
100% charging, uptime 314,068 s, firmware 22.5.0 Atmosphere 1.12.2,
`restartAuthorized=false`. One bounded intro-profile run
`nxlink-20261218-s49-intro-tmem-r1` (fresh isolated save
`m04-s49-tmem-r1`, `--seconds=110 --stall-seconds=30`,
`--save-id=m04-s49-tmem-r1`, `--run-id=nxlink-20261218-s49-intro-tmem-r1`,
empty input plan, canonical `/switch/sssv-game/sssv-nx.nro`) returned
**PASS observerComplete=true missingStages=[] finalLogIdentityValid=true
20/20 stages**, all `introChecks` true, final title frame 4149 seq 4148
`tcnt=0 pwin=1 pdrawn=1 level=0 state=3 overlay_state=1`,
`finalSceneAnomalies=[] finalIntroAnomalies=[]`, local/on-card SHA matched,
nxlink exit 0, elapsed 116,901.19 ms, `deployment_method = nxlink`,
`RESULT: PASS`, `APP_EXIT=clean`, `inputPlan=[]`, `inputsApplied=[]`,
`inputCleared=true`, save report `mode=isolated id=m04-s49-tmem-r1
path=/switch/sssv-game/saves/m04-s49-tmem-r1/default.sav` reads=4
read_fail=4 writes=6 write_fail=0, final GFX report accepted=5777
translated=5777 executed=5777 presented=5777 dropped=0 rejected=0 failed=0.
Non-restarting restore `recovery-20261218-055602-ywp8` was `ok=true
state=netloader-ready canTransfer=true screen=home inputCleared=true
restartAuthorized=false` uptime 314,195 s (+127 s continuous; console
restarted **NO**). Compared with Session 48, particle trigger phases are
identical (`dma_dog_particles` frame 436 particles 0; `dma_sheep` frame 580
particles 4; `dma_sheep_closeup` frame 727 seq 726 tick 481 particles 52
animals 11 objects 8); trademark, `dma_intro_start`, `dma_dog_particles`,
`dma_sheep`, news thumbnail/full space_station and news_full
professor/president are static byte-identical; `dma_sheep_closeup` changed
from `F4F5F1C789BD...` 58,164 B to `F98DEA55B76A...` 66,295 B. Particle
regions that were previously pure black `(0,0,0)` now show newly rendered
bright dotted circular I8 billboard sprites, e.g. `(587,672)-(638,687)`
537 px old avg `(0,0,0)` new avg `(82.3,81.4,76.7)`;
`(910,605)-(958,633)` 1182 px old 0 new `(64.1,64.3,60.2)`;
`(614,608)-(667,639)` 1201 px old 0 new `(84.9,83.4,78.9)`;
`(412,581)-(458,603)` 735 px old 0 new `(69.9,69.4,65.5)`.
Agent-observed screenshots only; named-human N08 visual acceptance remains
NOT VERIFIED. S47-V02 black fog/missing white translucent cells 12..23 are
unchanged/open; no white clear was forced. Evidence
`out/native/evidence/session49/hardware/README.md`,
`hardware-stage-comparison.txt`, `hardware/r1/` and comparison images, raw
run `out/hil/runs/nxlink-20261218-s49-intro-tmem-r1/`.

### 11.24 Session 50 V02/id20/id35 intro-only hardware validation (2026-12-18)

Session 50 validated the V02 correction (generic balanced MODELVIEW rig stack +
world-state barriers), the id20 dust TEXEL1 line-stride/import-planner SDK fix,
and id35 RGB colour/combiner preservation. The final production candidate
`out/native/build-m04a-s50-final` (build ID `sssv-nx-20261218-s50-final`, fresh
stage `out/native/staged/sssv-s50-final`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED
ON, pinned `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`4a206097f7d34e0fa3835b95f32d5d7f3df4102e`) had NRO SHA-256
`830729CFA5B380340C08EF87C37728CE7EC97D46E7CCDCEC0A54A9F4919489D5` (13,589,771 B),
ELF `6F06BEBE1E478421BBEC6DB2EA029BECC48241492A3ABCB77A8C7FA727A621B7` (34,641,176 B),
map `46165302F28DDC0818148829DA5CC24D269A81FAF1C6BA28062089B5F46BD181` (16,516,469 B),
NACP `DDAD6FCA...5ED88`; audits PASS (`audit_artifact --profile full-native` errors=0
`nro_bytes=13589771 mapped=0x1179000 rela=638 relr=984/32737`; `audit_link --phase
native` bytes=16,325,998; `audit_uam_isolation --expect-trace off` 13/0; `nm -u`
empty). Three bounded intro-profile runs were made, all non-restarting (D-79),
canonical `/switch/sssv-game/sssv-nx.nro`, empty input plan, fresh isolated
`m04-*` saves, `deployment_method=nxlink`, **PASS** 20/20 `observerComplete=true`,
all `introChecks` true, final title frame 4149 `state=3 overlay_state=1 level=0
tcnt=0 pwin=1 pdrawn=1`, anomalies `[]`, clean exit. Uptime remained continuous:
331,848 → 332,008 → 333,413 → 333,549 → 337,943 → 338,071 s; console restarted
**NO**. Diagnostic r1 `nxlink-20261218-s50-diag-r1` (NRO `AFA886B3...ACC2`, save
`m04-s50-diag-r1`, elapsed 115,930.89 ms) showed 158 tile-1 missing-TMEM warnings,
black fog + partial white rectangle, dashed id20 dust; V02 r1
`nxlink-20261218-s50-v02-r1` (Dan balance only, SDK `f7e98b77`, NRO `EF434B30...5DE2`,
save `m04-s50-v02-r1`, 120,033.82 ms) showed the white translucent field but 158
tile-1 warnings, dashed dust and pre-barrier stretched dog world-cells.

Final run: preflight `recovery-20261218-123151-7wxh` (`ok=true state=sphaira-visible
canTransfer=true`, FW 22.5.0/Atmosphère 1.12.2/1.6.0, battery 100% charging, uptime
337,943 s, `restartAuthorized=false`); **`nxlink-20261218-s50-final-r1`** (save
`m04-s50-final-r1`, `--seconds=110 --stall-seconds=30 --save-id=m04-s50-final-r1
--run-id=nxlink-20261218-s50-final-r1`, elapsed 115,810.61 ms): local/on-card SHA
matched, `RESULT: PASS`, `APP_EXIT=clean`, `inputPlan=[]`, `inputsApplied=[]`,
`inputCleared=true`, save report `mode=isolated id=m04-s50-final-r1
path=/switch/sssv-game/saves/m04-s50-final-r1/default.sav` reads=4 read_fail=4
writes=6 write_fail=0 io_failed=0, final GFX accepted/translated/executed/presented=5778
dropped=0 rejected=0 failed=0, final anomalies `[]`, malformed false, guard 0.12 s.
Non-restarting restore `recovery-20261218-123359-6w7c`: `ok=true
state=netloader-ready canTransfer=true screen=home inputCleared=true
restartAuthorized=false` uptime 338,071 s (+128 s continuous). Host-retrieved
`native-snapshot.log` is stale `sssv-nx-20261217-s46-diag` data (production builds
do not write it); runtime evidence is `nxlink.stdout.log` (335 intro observer rows,
37 fields) and fresh `native-diag.log` (`BUILD=sssv-nx-20261218-s50-final`, #0..#65
PASS).

Observed results (agent screenshots only; named-human N08 **NOT VERIFIED**):
- V02: white field fractions `dma_sheep`/`dma_sheep_closeup`/`dma_logo`/`dma_end` =
  0.7293/0.6558/0.7434/0.6546 (black 0.2079/0.2086/0.2079/0.2041) vs diag
  0.0709/0.0344/0.0/0.0385 (black 0.8803/0.847/0.9711/0.8465); `dma_sheep` shows
  outer 255 / inner 251 white translucent panel; diag showed black fog + partial
  white rectangle. World-state barrier corrected `dma_dog` hill/terrain and
  dog/logo + sheep/logo occlusion crops. No white clear was forced.
- id20 dust: 0 tile-1 missing-TMEM warnings vs 158 (one unrelated tile-0 fmt0 siz2
  boot warning remains); `dma_sheep_closeup` low-chroma dust field vertical
  second-difference mean 18.41 (v02 dashed) → 2.56 (final smooth puffs);
  representative patches 31.91/66.89 → 2.62/1.31; S48/S49/v02/final dust sheet in
  `out/native/evidence/session50/particle-textures/`.
- id35 RGB: observer frame 727 `p35=10 p35rgb=(3,2,4,1) envbad=0`, frame 870
  `p35=9 p35o=9 envbad=0`, max `p35envbad=0`; final closeup tinted rose/lavender
  cluster bbox `(848,389)-(862,404)` 32 chromatic px weighted mean RGB
  `(174,140,157)`; `dma_logo` sparkle cloud (593+132 px, mean `(246,246,217)` /
  `(246,247,221)`); `dma_logo` byte-identical v02↔final.
- Regression gallery (trademark, sheep, DMA logo, newsflash, space station,
  professor, president, heroes, title, PRESS START), timeline/metrics, occlusion
  and RGB marked/unmarked crops: `out/native/evidence/session50/hardware/final-r1/`,
  `hardware/README.md`, raw runs `out/hil/runs/nxlink-20261218-s50-*`. Static stages
  byte-identical; animated stages differ by capture phase; newsflash differs by
  transient CRT noise phase. External reference webps absent → reference comparison
  **NOT PERFORMED / BLOCKED**. R77 records residuals; named-human N08 remains open.

### 11.25 Session 51 offline analysis of DMA intro upper-right black notch (2026-12-18, no hardware run)

**No hardware run and no console restart (D-79).** Session 51 performed offline root-cause analysis of the preserved Session 50 final/v02 raw hardware captures and logs (`out/hil/runs/nxlink-20261218-s50-{final,v02}-r1/`), with all derived evidence under gitignored `out/native/evidence/session51/` (root `README.md`, `metrics.json`, `reviews.md`, `TDD.md`, `owner-comparison-sheet.png`, sections A-E, scripts, host-checks). No production game/SDK/rendering/aspect/audio/legacy code, pin, build or artifact changed; no Session 50 hardware evidence was overwritten.

**Root cause (Outcome B).** The conspicuous upper-right black region in the white DMA intro background is **not** missing geometry/culling/depth/matrix state. `.geo` cells 12..23 contain 12 translucent-enabled cells = 16 white quads / 32 triangles; camera1 cmask/xlu/xludl are `0xfff000`/`0xfff000`/`0xffffff`; queue order `[18,14,19,15,17,22,13,23,21,16,12,20]`, all 12 cells submitted; `G_CULLDL` is a no-op and clipping/depth do not remove room coverage. Projection (`guPerspective(75,1,5,7000)*guScale(0.5)*guLookAt`, viewport center 608, AdjX 0.75) places wall corner `(X=4352,Y=320,Z=6656)` at `(1060.53,377.66)` and the floor right edge along y=378..381, matching the observed mask; raster-vs-raw IoU is 0.99142 (dma_logo) / 0.99951 (dma_end) with 0 mismatch >1 px. The black background is the game's rendered fog-color rectangle (`starfield.c` arg1=2 from `gCameraVisibilityMask[0]=0x80` -> `draw_rectangle(8,8,gScreenWidth-8,gScreenHeight-8,0,0,0,255)`), visible where the finite white room ends inside the SDK-expanded scissor. Published canonical luma<=5 8-connected scissor-interior mask: `dma_sheep`/`dma_sheep_closeup`/`dma_logo` **44,139 px**, bbox `(1060,24)-(1183,381)`; `dma_end` **40,598 px**, bbox `(1070,24)-(1183,381)`; final and v02 masks pixel-identical. 100% lies inside active scissor `x=32..1183,y=24..695`; **0%** lies inside the original N64 visible scissor mapped to 3D pixels `x=176..1039` (2D mapping `184..1047`); 1,416 px (3.21%) overlap effective 3D full-NDC x `152..1064` (0 for dma_end); 21,286 px (48.22%) fall inside R65's 4:3 rect `x=160..1119` (`dma_end` 17,745 / 43.71%), so a plain center 4:3 crop is **not** a fix. R65's earlier `1247/1248` scissor referred to a 320-wide overlay1 stage; Session 50 overlay2 has `gScreenWidth=304` and scissor `32..1183`, with 3D `x=152+3*native` (center 608) and 2D `x=160+3*native` (center 640).

**Decision Gate and scope.** A (renderer/geometry regression) rejected; **B (exposed expanded-scissor/widescreen margin outside original N64 visible scissor) selected**; C (generic scissor/aspect correction) deferred to the owner R65 output-aspect policy decision (C1 coherent original-framing mapping vs C2 explicit generic widescreen policy; any such change alters global framing and requires owner sign-off + host TDD + bounded hardware, safe upstream #1155 edge-rounding prerequisite not done); D (pcport `level==36 && gCameraVisibilityMask[0]==0x80` white fullscreen rect) rejected as prohibited scene-specific fill. No production fix was implemented; no TDD production RED/GREEN cycle was applicable; no Session 51 hardware validation or named-human N08 claim is made. Secondary verification from raw Session 50 files confirmed PASS 20/20 integrity, tile-1 missing-TMEM warnings 158->0, id20 dust vertical second-difference 18.41->2.56, id35 32 px cluster `(848,389)-(862,404)` mean RGB `(174,140,157)` + logo sparkles, white/251 panel restoration and static identities; occlusion barrier causality is recorded as PARTIAL (visible overlap verified, but dma_logo is byte-identical v02 vs final and animated closeup captures differ by phase). Minor correction: Session 50 `dma_dog_particles` is byte-identical across s48/s49/v02/final but diag differs by 28 B. Host checks unchanged: native Python 218 OK, HIL 262 OK, self-check 37/37, hygiene PASS, SDK consumer 5 OK, evidence selftest 54/54. R65/R78 record the open aspect-policy residual; named-human N08 remains NOT VERIFIED; raw Session 50 hardware runs remain authoritative. Next single action: owner review of `out/native/evidence/session51/owner-comparison-sheet.png` and R65 output-aspect policy decision (C1/C2/status-quo); no scene-specific fill.

### 11.26 Session 52 RDP task-default/viewport-Z title-depth hardware validation (2026-12-18)

**Generic SDK fix (pin `8a9928f6`).** Session 52 root-caused the owner-reported title-screen occlusion ("spaceship always behind lettering") to Fast3D state divergence: title state 3 draws the 3D ship first through `gOpaqueLit3DRenderSetupDl` (`D_801582C0.c:27-48`), which sets `G_RM_ZB_OPA_SURF` but no depth source; N64 task defaults reset depth source to `G_ZS_PIXEL`, but pre-fix `Interpreter::Run` preserved stale `other_mode_l`/`other_mode_h`, so the previous frame's last Sprite2D (`init_sprite2d_render_zdepth`, `main_10DC0.c:135-152`) left `G_ZS_PRIM` + prim depth `0xFFFF` active and rendered the ship at far prim depth; the title logo sprite at `0xFDE8`/`0.983643` then always covered it. Fast3D also mapped clip `z/w` directly to `[0,1]` instead of N64 ch.12.7.6 `screenZ = 32*((z/w)*vscale[2]+vtrans[2])` (viewport `vscale=vtrans=511`). SDK fork commits `1e0c83f7`->`b1462b43` apply documented task-start RDP defaults in `Run` after `SpReset`, capture viewport Z (`vscale[2]/vtrans[2]`) and map non-rect triangles through the N64 window-Z formula; follow-up `b5cc38e8`->`8a9928f6` removes the clip-Z division (finite for tiny `w`), extracts `n64_vertex_clip_z(is_rect,...)` preserving legacy near depth for screen-space/TEXRECT/Sprite2D rectangles and keeps 3D triangles on viewport mapping; `9eb8535c` hardens source contracts. No game/scene-specific workaround, no asset addresses, no forced draw order/depth clear/bias, no aspect policy change. Normal fast-forward push `4a206097..8a9928f6`; fresh clone verified clean at new pin; SDK suites (contracts 14 OK, tools 27 OK/2 skips, diagnostics 36/0+1/0+OFF, semantics 560/0+legacy 7/0, texture import 705/0+3/0, cache 76/0; standalone library and minimal consumer build exit 0).

**Candidate and audits.** `out/native/build-m04a-s52-final` (build `ssv-nx-20261218-s52-final`, fresh stage `sssv-s52-final`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, `mkst/sssv` `1ed404c`, SDK `8a9928f6`): NRO `D7310C7D55F8089F29C000C6A976741BA12BDCAC5FE69E1D96285F51CFA04F97` (13,589,771 B), ELF `872A501D83986670EA1B9321658DFBFFF6A81C85E23BAE4D5EDBA52A6D41DCF3` (34,641,224 B), map `FAA4AB1BFA62F7089972C7BD01496223387285E515591CB11288567A08B7654E` (16,516,517 B), NACP `DDAD6FCA...5ED88`. Audits PASS: artifact errors=0 nro_bytes=13589771 mapped=0x1179000 rela=638 relr=984/32737; link bytes=16,326,045; UAM isolation 13/0 diagnostic markers absent; `nm -u` empty.

**Bounded intro-only hardware run (D-79 non-restarting).** Preflight `recovery-20261218-153404-bb0q` `ok=true netloader-ready canTransfer=true`, FW 22.5.0/Atmosphère 1.12.2/auth 1.6.0, battery 81%, uptime 348,876 s, `restartAuthorized=false`. Run **`nxlink-20261218-s52-intro-r1`** (save `m04-s52-intro-r1`, args `--seconds=110 --stall-seconds=30 --save-id=m04-s52-intro-r1`, canonical `/switch/sssv-game/sssv-nx.nro`, empty input plan, `--profile intro`, timeout 150 s): **PASS**, elapsed 115,405.53 ms, nxlink exit 0, local/on-card SHA match, `deployment_method=nxlink`, `inputPlan=[] inputsApplied=[] inputCleared=true`, isolated save report `mode=isolated id=m04-s52-intro-r1 reads=4 read_fail=4 writes=6 write_fail=0 io_failed=0`, final GFX accepted/translated/executed/presented=5777 dropped=0 rejected=0 failed=0, `observerComplete=true missingStages=[] finalLogIdentityValid=true`, all introChecks true, 20/20 captures, final title frame 4149 seq 4148 `state=3 overlay_state=1 level=0 tcnt=0 pwin=1 pdrawn=1`, anomalies `[]`, malformed false, fresh `native-diag.log` `BUILD=ssv-nx-20261218-s52-final` #0..#65 PASS, `RESULT: PASS`, `APP_EXIT=clean`. Non-restarting restore `recovery-20261218-153610-movk`: `ok=true netloader-ready canTransfer=true screen=home inputCleared=true restartAuthorized=false`, uptime 349,002 s (**+126 s continuous; console restarted NO**).

**Observed result (agent-observed screenshots; named-human N08 NOT VERIFIED).** New `title_screen` capture (`title_screen-153536-913040.jpg`) shows the 3D ship in front of the logo lettering: 1,582 screen pixels (diff>20) inside the decoded 256x128 title-logo alpha mask (mapped 15,182 native opaque pixels to 1280x720) in bbox `(599,270)-(744,344)` changed from baseline Session 50 dark-blue logo extrusion mean RGB `(31.1,4.6,53.4)` to fixed purple ship mean RGB `(127.4,37.5,156.4)` (1,663 px at diff>12); zoom/compare crops in `out/native/evidence/session52/section_D_hardware_validation/`. Regression check vs Session 50 final: `trademark`, `dma_intro_start`, `dma_end` byte-identical; `dma_sheep` 0 px diff>12; `dma_dog_particles` 17 px diff>12; animated DMA/news/logo/title stages differ by capture phase/CRT noise (request timing shifted 0.4-0.8 s), no static regression. Issue B first-divergence matrix and Issue C offline starfield report are under `out/native/evidence/session52/section_B_occlusion/` and `section_C_starfield/`; no production fix was made for Issue C (deferred R65 + original game `y*4` behavior, no scene-specific change). Evidence: `out/native/evidence/session52/`. Residuals in `docs/RISKS.md` R79; R65/R78 remain open; named-human N08 remains NOT VERIFIED.

### 11.27 Session 53 SMASHING START starfield root cause, read-only diagnostics and post-save hardware validation (2026-12-18, no console restart)

**No console restart (D-79).** Owner clarified during Session 53 that post-save
progression is always allowed; previous runs stopped before post-save gameplay
only because intro fixes were pending, not because of a standing restriction.
Initial Session 53 work was host/offline; after that clarification one bounded
non-restarting post-save hardware run was performed (below). Session 53 proved the missing
SMASHING START cutscene stars were caused by native `gu_compat.c:guRandom()`
using a 15-bit LCG (`seed=0x12345678`) instead of original libultra `random.o`
(`xseed=0x0A6B99CD`; `x=((xseed<<2)+2); x*=x+1; x>>=2`, 30-bit return).
`RAND(65530)` narrowed star X to `[-32760,7]`, so all opening-camera base stars
failed the `z_cam <= -3.0` gate (`min z_cam +762.4`), yielding 0 of 1440 flag-4
candidates (exact opening model expects 219 in the initial-seed sample, mean
209.39 over 300 batches). Fixed generically in `ce4efde` (no scene-specific
workaround) and host-verified RED 31/15 -> GREEN 35/0.

**Read-only diagnostics added.** New trailing snapshot fields capture full
`gCameraVisibilityMask[0]`, decoded background mode, camera-area index/mode/table
mask0, camera modeId, cumulative starfield init calls and per-frame dispatcher/
producer/candidate/gate/emit counters. A new bounded marker
`SSSV_NATIVE_STARFIELD_PRESENTED` is emitted only after presentation for overlay2
levels 1..32 with `star_dispatch != 0`, via change/30-frame heartbeat and hard
512-line cap; legacy marker formats/fields are unchanged. `tools/hil/observe_starfield.py`
is a pure read-only parser with bounded integers, level/background/dispatch/
counter invariants, CRLF support and 512-anomaly cap. **It is standalone and not
wired into auto-start/post-save execution**; intro-only observer/HIL profiles
and D-79 recovery rules are unchanged. Staged transforms are insertion-only and
fail closed on drift/duplication/retransform; `observe_starfield` is lookup-only
so unknown framebuffers cannot contaminate occupied slots.

**Historical evidence clarified.** All 10 SMASHING START `.cam` configs
(including sentinel `0xFF3F`) have `bg_mode=((mask0 & 0xC0)>>6)==0`, correcting
Session 52's mode-3 arithmetic error. Opening script cmd 89 selects camera mode
177 (`FIXED_64`, target 4000/6368/1056, pitch 14, yaw 64, distance 618.75), cmd
91 sets fovY 100 (not .dat 65), cmd 90 freezes scroll 10000, cmd 71 sets
`gLevelProgress=28` (four-copy flag). Historical first frames are planet-only on
pure black; S44/S45 frozen dots cannot be proven stars from pixels alone; S46
completed the cutscene. Actual native level scissor maps to GPU
`x[32,1184) y[24,696)`; R65 horizontal 2D mismatch/content remap
`184..1048` remains deferred. TEXRECT packet order is `E4+B4(RDPHALF_1)+B3(RDPHALF_2)`;
inherited `G_TF_BILERP`/`FILTER_THREE_POINT` GPU sampling phase and low-`phi`
s15.16 slope edges remain unverified rendering risks (no host rasterization
fixture or hardware capture).

**Post-save hardware validation (owner clarified always allowed; D-79 non-restarting).**
Preflight `recovery-20261218-170001-8i2g`: ready/netloader-ready/home, canTransfer=true,
`restartAuthorized=false`, uptime 354,033 s. Run **`nxlink-20261218-s53-postsave-r1`**
(`interactive_gameplay.py` normal mode, canonical `/switch/sssv-game/sssv-nx.nro`,
isolated fresh save `m04-s53-post-r1`, timeout 600 s, on-card SHA matched
`D14B1859...ADCB10C`): **PASS**, elapsed **397,865.96 ms**, nxlink exit 0,
`RESULT: PASS`, `APP_EXIT=clean`, `inputCleared=true`, `observerComplete=true`,
`failureClassification=null`, `inputFailure=null`; actions start 89.9 s, bank_menu
92.0 s, bank_confirm 94.2 s, stick_probe 237.2 s, inlevel_brief 239.3 s, action_a
241.5 s, soak_move_1 284.5 s, soak_action_1 326.5 s, soak_move_2 369.5 s, exit
397.9 s all confirmed. Gameplay 303,676.59 ms, frame advance 9104, tick advance
8947; first progress frame4547 gtick777 pcan=0; last frame13651 gtick9724 pcan=1
phealth=96; save report `reads=9 read_fail=4 writes=7 write_fail=0 io_failed=0`;
final GFX 13,677 presented / 0 failed, `fb_cpu=coherent`. Live log marker analysis
(`tools/hil/observe_starfield.py`): **512** `SSSV_NATIVE_STARFIELD_PRESENTED`
lines (hard cap reached frame5877), anomalies 0, malformed false; all
level=1/src=2/dispatch=1/producer=1/cand=1440; emitted 61..399, 0 zero-emitted
lines; frame4547 emitted61 (`camfull=0xFF3F`, bg0), frames4550/4551/4552 emit
213/216/218 (`cammodeid=177`), frame4666 planet/ship shot emitted217.
`first_gameplay` capture (`first_gameplay-170149-201460.jpg`, 1280x720, 38,990 B,
SHA `A926DFE99092E42EA4E051D354FE83EAA7B68700DFBA7C9917A33950C28B8DF9`, trigger
frame4547, localVerified true) has **2,578 px / 190 small components outside
planet** >16 (max channel 158) vs **0** in historical Session46 first_gameplay;
comparison/zoom under `out/native/evidence/session53/hardware/`. Agent-observed
only; named-human N08 **NOT VERIFIED**. `native-snapshot.log` is stale S46-diag
copy (SHA `B2E13A1A...1CAFD`), not used. Non-restarting restore
`recovery-20261218-170708-p1ao`: netloader-ready/home/inputCleared/restartAuthorized=false,
uptime 354,460 s (**+427 s continuous; console restarted NO**). Raw run
`out/hil/runs/nxlink-20261218-s53-postsave-r1/`.

**Host verification and evidence.** Candidate built/audited; core 22
MSVC C++ suites PASS, builder suites PASS with negatives (starfield 35/0, scene
observer 174/0, GU 62/0+178/0+29/0, Dan 4734/0 legacy 4734/12, sheep 74/0
legacy 74/20, overlay2 473/0, etc.), native Python 224 OK, HIL 270 OK, self-check
37/37, hygiene PASS, SDK consumer 5/5; TDD RED/GREEN logs, 13-stage matrix,
camera table, projection model/counts and review records under
`out/native/evidence/session53/`. No console restart (D-79), no milestone
closure/binary release; external reference comparison blocked; coverage NOT
PERFORMED. R65/R78/older risks preserved; R80 updated (post-save marker/visual
stars observed; cap frame5877; GPU sampling/filter residual); owner-confirmed
prior Take-Two intro/title visual improvements remain recorded and are not
reopened; no N08 closure is claimed.


### 11.28 Session 54 opt-in native audio bounded hardware validation (2026-12-18, no console restart)

**Artifact:** `out/native/build-m04a-s54-audio/sssv-nx.nro` (build `m04a-s54-audio-20261218`,
`SSSVNX_NATIVE_AUDIO=ON`, DIAGNOSTIC=OFF, LINK_GAME/OVERLAY2_LINKED ON, pinned game
`1ed404c`, SDK `8a9928f6`): NRO
`DF709DB700E91286A9ADD8B42BA61C5A5C1B332FB9A0DCDE5458B180C660EF3C` (13,651,211 B), ELF
`E70A365C82671A441E25D4F5653DA97565A0ACD68082A0BC13DE3A331C4244DD` (34,908,408 B), map
`2BAB7D2B68FE5CD501370E3FBE838DD6A3CFEB2430F176A276960682BF0309DF` (16,573,967 B), NACP
`DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88`. Link audit PASS
bytes=16,382,648; UAM isolation 13/0 trace absent.

**Pre-fix r1 failure diagnosed on hardware (not shipped):** run
`nxlink-20261218-s54-audio-r1` (earlier NRO `8AE406...`, 150 s bound, isolated save
`m04-s54-audio-r1`) stopped at intro frame 610 with `SSSV_NATIVE_AUDIO_ERROR
reason=player-zero-delta` / `SSSV_NATIVE_FATAL audio_runtime`; audio had generated
536,064 stereo frames and submitted 535,520 accepted frames with 0 rejected/errors before
the failure. Root cause: a positive csplayer ALMicroTime delta shorter than one 32000 Hz
sample rounded to 0 samples and was treated fatal. `audio_al_synth.c` now fails only on
`delta <= 0` (`player-nonpositive-delta`) and advances a positive sub-sample delta by one
output sample; host regression `test_subsample_player_delta` added (AL host 182/0).

**Final artifact runs (all canonical `/switch/sssv-game/sssv-nx.nro`, D-79 non-restarting):**

- `nxlink-20261218-s54-audio-r2` (`--seconds=150 --stall-seconds=30 --save-id=m04-s54-audio-r2`,
  timeout 220 s): **PASS**, elapsed 155,640.91 ms, on-card SHA matched, `RESULT: PASS`,
  `APP_EXIT=clean`, inputCleared=true. Audio report frames=4,799,952 nonzero=8,036,678
  peak=9848 rms_milli=806470 clipped=0 voices=1993 failures=0 ai_sub=ai_acc=4,799,408
  rej/drop/under/over/err=0; bridge accepted 4,799,408 rejected/skipped/errors=0
  queue_max=1856 desired=3200 channels=2; GFX 8,169 presented/0 failed. Restore
  netloader-ready/home, restartAuthorized=false, uptime 374,503 -> 374,661 s (+158 s).
- `nxlink-20261218-s54-audio-r3` (`--seconds=180 --stall-seconds=30 --save-id=m04-s54-audio-r3`,
  timeout 250 s; preflight `recovery-20261218-224418-r3dq` sphaira-visible canTransfer=true
  uptime 374,689 s): **PASS**, elapsed 185,806.78 ms, nxlink exit 0, local/on-card SHA match,
  `SSSV_NATIVE_RESULT PASS`, `RESULT: PASS`, `APP_EXIT=clean`, isolated save
  `m04-s54-audio-r3` reads=4 read_fail=4 writes=6 write_fail=0 io_failed=0, inputCleared=true.
  No audio/fatal error markers in 11,493 live lines. Markers:
  `SSSV_NATIVE_AUDIO_INIT engine=native-2.0i rate=32000 pvoices=20 vvoices=24 banks=2
  instruments=318 sounds=381 loops=110 books=381 seqs=30 fx=6`,
  `SSSV_NATIVE audio=enabled engine=native-2.0i`,
  `SSSV_NATIVE_AUDIO_CONFIG requested_rate=32000 sample_length=1024 desired_buffered=3200
  channels=2`, bridge `rate=32000 channels=2 format=s16 desired=3200`; 29 PROGRESS lines.
  Final audio report: frames=5,759,872 (179.996 s @32 kHz), samples=11,519,744,
  nonzero=9,849,814, peak=9848, rms_milli=834930, clipped=0, voices_started=2334, stolen=0,
  freed=2325, arena=101632/393216, heap=250000/278000, failures=0, ai_sub=ai_acc=5,759,328,
  ai_rej=0, ai_drop=0, ai_under=0, ai_over=0, ai_err=0, q=676, peak_q=2. Bridge:
  submit_calls=10,779, submit_frames=accepted_frames=5,759,328, rejected_frames=0,
  skipped_buffers=0, skipped_frames=0, errors=0, queue_min=0/max=1904/last=1328
  (desired 3200, never reached SDK 6000 silent-drop gate), channels=2. Graphics preserved:
  `SSSV_NATIVE_GFX_REPORT` accepted=translated=9974, executed=presented=9973, dropped=0,
  rejected=0, failed=0, frames=9973, sprite_frames=5400, sprite_draws=8224,
  sprite_rects=238732, rects_max=60, arena_peak=12004. Scene states observed
  0,1,2,3,5,6,9; title state 3 at frame 4149 (`tcnt=0 pwin=1 pdrawn=1`) and frame 9159
  (`tcnt=0 pwin=1 pdrawn=1`); 388 `SSSV_NATIVE_INTRO_PRESENTED` lines; audio progress across
  the title window grew nonzero samples 3,676,075 -> 8,982,883 and voices 1211 -> 2265 with
  zero failures. Non-restarting restore
  `out/hil/runs/nxlink-20261218-s54-audio-r3/restore.json`: netloader-ready/home,
  inputCleared=true, restartAuthorized=false, uptime 374,689 -> 374,877 s (**+188 s
  continuous; console restarted NO**).

**Evidence levels:** backend initialized VERIFIED; PCM generated VERIFIED; PCM
submitted/accepted VERIFIED; device queue consumption VERIFIED INDIRECTLY (bounded SDL
queued-audio depth 0..1904 frames over 10,779 submissions while AI underrun=0; no direct
speaker capture); original game content verified on host (original staged `audiomgr.c` +
pinned `csplayer.c` against local ROM: title seq 18 128,208 frames peak 4312, SFX 143
64,000 frames peak 4216; WAVs local-only under `out/native/evidence/session54/audio/`)
and on hardware path; **named-human audible confirmation and N08 NOT VERIFIED**;
SysDVR capture remained deferred. Raw runs:
`out/hil/runs/nxlink-20261218-s54-audio-{r1,r2,r3}/`. Evidence:
`out/native/evidence/session54/hardware/hardware-summary.md`,
`audio-hardware-extract-r3.txt`, `metrics.json`, `reviews.md`, `TDD.md`.

### 11.29 Session 55 newscaster/SFX parameter-order fix and bounded intro-only hardware validation (2026-12-19, no console restart)

**Root cause and fix (generic; no newscaster workaround).** Owner reported music audible
but intro newscaster silent on the Session 54 opt-in audio build. Host reproduction and
source tracing proved `switch/native/src/audio_al_synth.c:pv_push_event()` coalesced
same-timestamp same-type voice events (last wins): `ALSndPlayer` PLAY emitted immediate
attack `SET_VOL` (`attackTime=0`) at timestamp T and the same-callback `DECAY_EVT` pushed
a `decayTime/pitch` ramp at the same T, replacing the immediate set and ramping from
`floor_gain=1e-4` (0.4-0.92 s for IDs 288-298; IDs 157/158 silent). Commits `6943f7b`,
`526a5cc`, `3e26450`: append-only FIFO parameter ordering (only provably equivalent
consecutive same-type same-timestamp scalar updates collapse; immediate-vs-ramp preserved),
voice-event queue capacity 64, `AL_SNDP_DECAY_EVT` `AL_PLAYING` guard, queued plus latched
`sndp->nextEvent` purge on allocate/deallocate, bounded read-only SFX/source diagnostics and
six staged `audiomgr.c` hooks (hook after `alSndpPlay`), actual `func_80132F70` pitch and
pitch-range rejection logging, `*_preclip` metric rename. Host final (`3e26450`): AL 281/0;
original game manager base 10961/0, news_sfx 9737/0, news_music 9735/0, news_combined
9737/0, exact mix 2,816,000 samples 0 mismatches / 0 steals / 0 isolated clipping; raw
bank coverage 662/0 (262 valid IDs, 37 empty slots 188-219/283-287, 0 decode/silent failures,
46 loops); mixed coverage 38/0 (262 valid, 0 alloc/start/cleanup failures, 45 forced / 217
natural stops); staging/contract 15 OK; native Python 232 OK; audio probe ok. Local-only
before/after WAVs under `out/native/evidence/session55/audio/`: newscaster_sfx_only peak
1677/RMS 70509 -> 5423/679659; IDs 288-298 peaks 123-2610 -> 5348-8474; control 87 peak
64 -> 1823; control 143 4216 -> 5397; title music unchanged (4312 / RMS 1153920); aliases
288-298 vs 32-42 are distinct samples; required owner WAVs `newscaster_combined.wav`,
`newscaster_sfx_only.wav`, `sfx_288.wav` (+ `before/`, `raw/`); no ROM-derived audio
committed.

**Artifact:** `out/native/build-m04a-s55-audio/sssv-nx.nro` (build
`m04a-s55-audio-20261219`, `SSSVNX_NATIVE_AUDIO=ON`, DIAGNOSTIC=OFF,
LINK_GAME/OVERLAY2_LINKED ON, pinned game `1ed404c`, SDK `8a9928f6`): NRO
`64C863842EFEC606FAD78C5CE753D59932989FED236B5AA06407D025C06859BF` (13,655,307 B),
ELF `45356FDF190C048BB4E5F6CB845A4A6F1389AD585868DD056B07409A9CCC953D` (34,916,416 B),
map `AE89CABBDC2323C0136955A6B4CEC0EF6B8917C6B1940B91733331724D03754C` (16,579,376 B),
NACP `DDAD6FCA...5ED88`; build audits native link PASS bytes=16,388,013, UAM isolation
PASS 13/0, public API/UAM checks PASS, trace markers absent.

**Bounded non-restarting intro-only hardware run (D-79).** Preflight
`recovery-20261218-235517-3jyk`: `ok=true canTransfer=true`, screen `sphaira`, FW
22.5.0 / Atmosphère 1.12.2 / sys-autopilot 1.6.0, uptime 378,948 s,
`restartAuthorized=false`. Run **`nxlink-20261219-s55-audio-r1`** via
`production_run.py --profile intro` (canonical `/switch/sssv-game/sssv-nx.nro`, args
`--seconds=110 --stall-seconds=30 --save-id=m04-s55-audio-r1`, timeout 150 s, empty
input): **PASS**, elapsed 123,151.79 ms, nxlink exit 0, local/on-card SHA matched,
`RESULT: PASS`, `APP_EXIT=clean`, `observerComplete=true` 20/20 stages,
`finalLogIdentityValid=true`, final title frame 4149 `state=3 overlay_state=1 level=0
tcnt=0 pwin=1 pdrawn=1`, isolated save `m04-s55-audio-r1` reads=4/read_fail=4/writes=6/
write_fail=0/io_failed=0, `inputCleared=true`. Markers: `SSSV_NATIVE_AUDIO_CONFIG
requested_rate=32000 sample_length=1024 desired_buffered=3200 channels=2`;
`SSSV_NATIVE_AUDIO_INIT engine=native-2.0i rate=32000 pvoices=20 vvoices=24 banks=2
instruments=318 sounds=381 loops=110 books=381 seqs=30 fx=6`; `SSSV_NATIVE
audio=enabled engine=native-2.0i`; final report frames=3,519,600 samples=7,039,200
nonzero=5,811,895 peak=12,528 rms_milli=961,129 clipped=0 voices=1,424 stolen=0
freed=1,415 failures=0 ai_sub=ai_acc=3,519,072 ai_rej/drop/under/over/err=0 peak_q=2;
SOURCES REPORT sfx_req=226 sfx_req_invalid=0 sfx_sched=229 sfx_alloc=229 sfx_start=229
sfx_stop=229 sfx_done=229 sfx_reject=0 sfx_expire=0 sfx_voices=229
sfx_voices_freed=229 sfx_frames_nz=1,514,433 sfx_peak_l=12,373 sfx_peak_r=12,528
sfx_preclip=0 music_voices=1,195 music_voices_freed=1,186 music_frames_nz=2,343,136
music_peak_l=9,729 music_peak_r=9,848 music_preclip=0 last_req_id=86 last_req_vol=20,480
last_req_pitch_milli=1,000. Exactly 37 newscaster high-ID requests matched the host
timeline ID counts and order (288:5 289:2 290:3 291:2 292:3 293:2 294:3 295:6 296:4
297:3 298:4), all vol 21,760 / request pitch 1,200 / pan 0; scheduled effective pitch
900 milli / vol 17,408; reward 86 at last request logged actual pitch 1,000; ID 87 18
requests/18 scheduled; no reject/expire/audio/fatal markers. GFX accepted=translated=
executed=presented=5,774 dropped/rejected/failed=0, sprite_frames=3,093, sprite_draws=
4,781, 375 intro lines, scene states 0,1,2,3,5,6,9. Non-restarting restore
`recovery-20261218-235819-mmi0`: netloader-ready/home, `canTransfer=true`,
`inputCleared=true`, `restartAuthorized=false`, uptime 379,130 s (**+182 s continuous;
console restarted NO**). A first restore attempt
(`recovery-20261218-235745-7hx2`) hit transient transport errors and ended
`screen-unverified` with HOME visible on the post-run screenshot; no restart/input leak;
both attempts preserved under `out/native/evidence/session55/hardware/`.

**Evidence levels:** hardware markers verify audio backend init, original game request/
schedule of all 37 newscaster high IDs + reward 86, SFX source 1,514,433 nonzero frames
(peaks 12,373/12,528), music source 2,343,136 nonzero frames (peaks 9,729/9,848), AI
3,519,072/3,519,072 accepted, clean exit and isolated save; host evidence verifies root
cause, before/after PCM, full bank coverage and exact mix sum; **human audible/listening
confirmation remains NOT VERIFIED** (no speaker/PCM capture; SysDVR deferred). Residuals
in `docs/RISKS.md` R82; full evidence `out/native/evidence/session55/` (`README.md`,
`baseline-investigation.md`, `newscaster-timeline.{json,csv,md}`,
`full-width-id-alias-trace.md`, `first-divergence-matrix.md`, `voice-lifetime-audit.md`,
`TDD.md`, `reviews.md`, `final-regression-results.md`, `audio/`, `hardware/`,
`host-checks/`); raw run `out/hil/runs/nxlink-20261219-s55-audio-r1/`.

### 11.30 Session 57 user-file safety/O2R v2/deadzone/menu hardening bounded hardware validation (2026-12-20, no console restart)

Final audio-enabled candidate `out/native/build-m04a-s57-audio/sssv-nx.nro`
(`m04a-s57-audio`, SDK pin `43bca98634e93f7f4ef7eddec4be12f70d74f0a2`, NRO
`9670B5A46AADFD26F465308AB3C603C2402FF72519BB62F27FC636AB9E1F74D0`,
12,877,067 B). Preflight via the one-call `switch_nxlink_run(ensure=true)`
non-restarting readiness flow: `netloader-ready`, `canTransfer=true`,
`restartAuthorized=false`, firmware 22.5.0 / Atmosphère 1.12.2 / sysmodule
1.6.0, auth enforced, uptime 506,376 s. Run
**`nxlink-20261220-s57-audio-r1`** (canonical `/switch/sssv-game/sssv-nx.nro`,
args `--seconds=110 --stall-seconds=30 --save-id=m04-s57-audio-r1
--run-id=nxlink-20261220-s57-audio-r1`, log
`/switch/sssv-game/native-diag.log`, timeout 150 s, input plan two `RSTICK`
taps at 45 s/50 s): **PASS**, elapsed 122,783.15 ms, nxlink exit 0, local and
on-card SHA-256 matched, `RESULT: PASS`, `APP_EXIT=clean`, input plan 2/2
applied, `inputCleared=true`. Live log: ROM discovery selected
`sdmc:/switch/sssv-game/rom.z64` (US 1.0 SHA-256 verified); startup created
the new app-owned archive at `sdmc:/switch/sssv-game/cache/sssv-assets.o2r`
(`SSSV_NATIVE_ASSETS_READY source=rebuilt recovered_backup=0
migrated_legacy=0 entries=3479 version=2 bytes=1748139`), then mounted it
through the SDK ResourceManager (`SSSV_NATIVE_ASSETS_MOUNTED path=... name=SSSV-NX Runtime Assets version=1.0 entries=3481`);
isolated save `m04-s57-audio-r1` (`reads=4 read_fail=4 writes=6 write_fail=0
io_failed=0`); GFX accepted/translated/executed/presented 5,775/5,775 with 0
failed; audio frames 3,519,792, failures=0, clipped=0, SFX nonzero frames
1,514,589 / music 2,343,832, AI/bridge accepted 3,519,264/3,519,264 with 0
rejects/underruns; both R3 taps applied without crash and bounded run exited
cleanly. Non-restarting restoration returned `netloader-ready`/home with
`inputCleared=true`, `restartAuthorized=false`, uptime **506,500 s** (+124 s
continuous; **console restarted NO**, D-79). Post-exit HOME screenshot
`6C7D5256...4B256`; raw run `out/hil/runs/nxlink-20261220-s57-audio-r1/`.
Evidence scope: agent-observed hardware verifies first-run archive
creation/mount, ROM discovery, bounded gameplay/audio/save path, R3 input
injection no-crash and clean exit. On-screen menu navigation/dialog/settings
persistence across relaunch, no-ROM screen interaction, audio listening and
named-human N08/N07 acceptance remain **NOT VERIFIED** (host/static-contract
or pending). Residuals in R84.

### 11.31 Session 58 interactive menu, settings relaunch and rebuild hardware validation (2026-12-20, no console restart)

Final audio-enabled candidate `out/native/build-m04a-s58-audio/sssv-nx.nro`
(`m04a-s58-audio`, SDK pin `43bca98634e93f7f4ef7eddec4be12f70d74f0a2`, NRO
`A02FC77CA1FFB9DFED544C07F3189DBC32D170056FA563258631E592ACB6A897`,
12,893,451 B) and final audio-disabled fallback
`out/native/build-m04a-s58-fallback/sssv-nx.nro` (`m04a-s58-fallback`, NRO
`CAF58B07D9642FC3DA59C9F877E46A1C6C7981FAAE800EBDE63075752A88F7E5`,
12,827,915 B), both with full-native/link/UAM/payload audits PASS and `nm -u`
0. New dedicated normal-mode observer `tools/hil/interactive_menu.py` was used
for all runs: only RSTICK, D-PAD, A, B and the single MINUS+ZR exit chord are
ever sent (plus never PLUS/START), every input is preceded by a freshly
captured locally verified guard screenshot and state precondition, the
isolated `--save-id` save is fresh per launch, and the observer never restores
or restarts the console. The observer rejects gameplay markers, accepts only
the real level-0/36 overlay-2 intro before title, validates restore state files
strictly and re-derives final evidence from the fresh log; its offline tests
are **20 OK** (full HIL offline **290 OK**).

Nine bounded non-restarting interactive runs on the final artifacts, all
`observerComplete=true`, `missingEvidence=[]`, policy violations `[]`, clean
user exit (`RESULT: PASS`, `APP_EXIT=clean`), `inputCleared=true`, no input
plan and matching local/on-card SHA-256 (raw runs under `out/hil/runs/`,
collected evidence `out/native/evidence/session58/hardware/`):

| Run ID | Scenario | Elapsed ms | Key observed result |
|---|---|---:|---|
| `nxlink-20261220-s58-warm-final` | audio warm | 93,474.46 | archive source=archive, title ready, clean exit |
| `nxlink-20261220-s58-menu-r2` | audio menu tour | 203,956.16 | 54 verified captures; all 7 categories; CONTROLS boundary wrap at default scale; ABOUT controller scroll; rebuild modal B cancel, Right focus Confirm, R3 cancel, B close; settings restored |
| `nxlink-20261220-s58-set-change` | settings-change | 139,143.88 | master 99, muted 1, fps 1, diag 1 applied; state file phase completed |
| `nxlink-20261220-s58-set-verify` | settings-verify | 138,567.20 | real relaunch startup showed changed values; UI restored originals (100/0/0/0) |
| `nxlink-20261220-s58-set-final` | settings-final-verify | 93,440.80 | third real relaunch startup showed originals persisted |
| `nxlink-20261220-s58-rebuild-sched` | rebuild-cancel-confirm | 129,558.46 | B cancelled; D-pad Right focused Confirm; A accepted; rebuild=1 persisted |
| `nxlink-20261220-s58-rebuild-verify` | verify-rebuilt | 101,790.93 | next launch source=rebuilt entries=3479 version=2 bytes=1,748,139; rebuild flag cleared to 0 |
| `nxlink-20261220-s58-warm-after` | warm-after-rebuild | 93,890.75 | following launch source=archive, rebuild 0 |
| `nxlink-20261220-s58-fallback-warm` | fallback warm | 93,683.76 | audio-disabled NRO booted from archive, empty audio report, clean exit |

Non-restarting restores returned `netloader-ready`/HOME with
`restartAuthorized=false` and `inputCleared=true`; console uptime ran
continuously 519,662 -> 522,317 s (**console restarted NO**, D-79). Key captures
(1280x720 JPEG) are preserved under
`out/native/evidence/session58/hardware/captures/menu-r2/` (for example
`startup_title.jpg` 124,165 B SHA `556A73FC8902...`, `cat_gamedata.jpg`
161,491 B SHA `247E73DA89E3...`, `modal_rebuild_cancel_focus.jpg` 145,246 B
SHA `CC69652CBC1C...`, `modal_rebuild_confirm_focus.jpg` 145,122 B SHA
`006AF354FC15...`) and `captures/rebuild-schedule/`, with per-run metadata in
`out/native/evidence/session58/hardware/*.summary.json` and
`summary.json`.

**Pre-fix diagnostic runs retained:** `nxlink-20261220-s58-warm-r2` on an
intermediate build failed at title init with
`SSSV_NATIVE_GFX_TRANSLATE_FAIL ... G_MOVEMEM operand 0xCDFEB8B8 ... token is
not in the static or dynamic address registry`. Root cause was a pre-existing
ASLR-dependent bug in `sssvnx_gfx_token_from_ptr`: host pointers below 4 GiB
with the high bit set (Switch NRO/heap around `0xCD..`/`0xCE..`) were
misclassified as original N64 KSEG tokens; `&gIntroLogoLight.l` then emitted a
raw host pointer token the resolver could not map. `gfx_token.c` now passes
through as KSEG only values inside registered static N64 VRAM ranges and
interns all other host pointers dynamically (LookAt host test 48/0, legacy
control 15/48). The final audio and fallback NROs were rebuilt after this fix
and passed all final runs. `nxlink-20261220-s58-menu-r1` on the earlier
observer timed out waiting for CONTROLS scroll at default scale because the
real menu wraps to item 0 when already at the end of a short list; the
observer now accepts either scroll increase or wrap, and `menu-r2` passed.

**Not verified / gaps:** Scenario E no-ROM/error startup screens were not
exercised on hardware because normal-mode launch rejects `--rom` and there is
no safe HIL isolation path without modifying the owner ROM; the actual-ImGui
host harness covers those screens at both scaling profiles (recorded as a
hardware coverage gap). Named-human visual menu acceptance and audio
listening/N07/N08 remain **NOT VERIFIED** (agent-observed 54 captures + logs
only); SGI `csplayer.c` local-only licensing blocker and R65 output-aspect
deferral are unchanged. Residuals in R85.

### 11.32 Session 59 clean-room ALCSPlayer replacement bounded hardware validation (2026-12-20, no console restart)

**No console restart (D-79).** Non-restarting readiness flow
`recovery-20261220-181324-sl9w` returned `sphaira` visible, `canTransfer=true`,
FW 22.5.0 / Atmosphère 1.12.2 / sys-autopilot 1.6.0, auth enforced, uptime
531,234 s, `restartAuthorized=false`. No automatic or manual restart was
performed.

Final candidates (after all review fixes and rebuilds):

| Build | NRO SHA-256 | ELF SHA-256 | Map SHA-256 |
|---|---|---|---|
| audio `m04a-s59-audio` | `10A9230809670544EC1641D7474E527052466B1B670617D4CD8F46BCBEEB8DA4` (12,897,547 B) | `644B5F586CB7A1A99548EBC5E0378607BDDFB7C428B56395A5AA357CD42E2DC7` (34,865,416 B) | `7DFA6E8AD58341247404033E27DFED459C82296DEE6433B1EA79DCE7F11E0ADE` (16,311,379 B) |
| fallback `m04a-s59-fallback` | `924DECF43F7C933B54FEF5AF2222A7A5AC85EA6456FF255F88A53B067D0BDBA5` (12,827,915 B) | `DD7AC1D2979899E33C2BC407A475DDF60FDBA375FDAF234B0EBD4570479782DD` (34,493,016 B) | `8211E72910603EB786A8F97809062D594D1ABC0543D873471184D9E48BBBCE0A` (16,236,092 B) |

Both builds passed POST_BUILD link (`bytes=16,123,364` audio, `16,049,149`
fallback), UAM isolation 13/0, runtime payload 28/29/192/0/0, and the new
`audit_audio_provenance.py` (`AUDIO_PROVENANCE: PASS issues=0`; clean-room
marker present in ELF/NRO, no pinned csplayer path/symbol/stale object/stage
artifact). `audit_artifact.py --profile full-native` PASS and `nm -u` 0 on both.

Two bounded non-restarting NXLink runs on the final artifacts (canonical
`/switch/sssv-game/sssv-nx.nro`, isolated fresh `--save-id`, timeout 150 s;
raw runs under `out/hil/runs/`):

| Run ID | Artifact | Elapsed ms | Uptime after restore s | Result |
|---|---|---:|---:|---|
| `nxlink-20261220-s59-audio-r2` | audio | 116,797.50 | 531,356 | **PASS**; on-card SHA matched; `RESULT: PASS`/`APP_EXIT=clean`; startup/intro/newscaster reached title state 3 frame 4149 (`pwin=1 pdrawn=1 tcnt=0`); one R3 tap at 95 s opened menu (`SSSV_NATIVE_GUI_STATE visible=1 screen=menu cat=AUDIO modal=none`); audio frames=3,519,552 failures=0 clipped=0 peak=12,528, SFX 227 req/229 sched/alloc/start/stop/done reject/expire=0, music voices=1,165 frames_nz=2,344,028 peaks 9,729/9,848, AI 3,519,024 accepted rejects/drop/under/over/err=0; input plan 1/1 applied, `inputCleared=true` |
| `nxlink-20261220-s59-fallback-r2` | fallback | 116,407.34 | 531,485 | **PASS**; on-card SHA matched; `RESULT: PASS`/`APP_EXIT=clean`; title state 3 frame 4149; no audio report (disabled fallback); `inputCleared=true` |

Non-restarting restores returned `netloader-ready`/HOME with
`restartAuthorized=false`; console uptime ran continuously
531,234 -> 531,356 -> 531,485 s (**console restarted NO**, D-79). Final
`switch_clear_input` succeeded; status uptime 531,495 s continuous. Scope was
startup/intro/newscaster/title and one R3 menu open only; no save slot
selection, save load or world entry was performed. Named-human audio/visual
review (N07/N08) and Session 58 named-human acceptance remain **NOT VERIFIED**;
audio playback is agent-observed metric/PCM-path evidence only, no SysDVR
capture, no human listening; legal clearance of remaining game/SDK header
boundary is not claimed. Residuals in R86.

**Interactive owner audio verification (2026-12-20, after final fallback run).**
The user reported that the build currently on the Switch (the fallback NRO
`924DECF4...D0BDBA5`) had no audio. The final audio NRO
(`10A9230809670544EC1641D7474E527052466B1B670617D4CD8F46BCBEEB8DA4`) was
deployed again to canonical `/switch/sssv-game/sssv-nx.nro` via non-restarting
NXLink and launched as `nxlink-20261220-s59-audio-verify` (`--seconds=240
--stall-seconds=30 --save-id=m04-s59-audio-verify --run-id=...`). The user
interacted with the console, confirmed **"Yes, this version has audio now"**,
and closed the NRO themselves. Log evidence: on-card SHA matched
`10A92308...EB8DA4`, `RUN_ID` seen, startup/intro/title/gameplay markers
present, log ends `exiting ...` without `RESULT`/`APP_EXIT` because of the
manual close, so this interactive run is **not** counted as a formal harness
PASS (bounded `nxlink-20261220-s59-audio-r2` on the same NRO remains the
formal PASS). The console was restored non-restartingly to
netloader-ready/Sphaira with `inputCleared=true`, `restartAuthorized=false`,
uptime continuous 532,024 -> 532,288 s; **console restarted NO** (D-79).
This is recorded as owner/user audible confirmation for the final audio NRO;
full named-human N07/N08 visual/audio acceptance and Session 58 named-human
acceptance remain not claimed beyond it. Raw run:
`out/hil/runs/nxlink-20261220-s59-audio-verify/`.

### 11.33 Session 60 preview release candidate bounded validation (2026-12-20, no console restart)

**No console restart (D-79).** Starting reviewed snapshot
`abf38a467f29b42db1d9a048d8e3941cd707966e`; release source commit
`e0e30580ebecc710a53e0b35b9b0bf61d3707ec2`; pins clean/unchanged (`mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`43bca98634e93f7f4ef7eddec4be12f70d74f0a2`). Final local release candidate:
`out/native/release-0.1.0-preview.1/sssv-nx.nro` build ID
`sssv-nx-0.1.0-preview.1`, NACP title/author/version
`sssv-nx`/`Hellsing`/`0.1.0-preview.1`, NRO SHA-256
`B6DB06457EB4DBE5CC7359895E6E2251FC6D58F38BF67A11CDB69505740CCBF8`
(12,991,755 B; full ELF `14153D51...C8956F`, map `CF9FF1FE...2FFFA7`).
`audit_artifact.py --profile full-native --expect-build-id
sssv-nx-0.1.0-preview.1 --expect-nacp-version 0.1.0-preview.1` PASS
(errors=0), build link/UAM/payload/audio-provenance audits PASS, `nm -u`
empty; no local user-profile/build paths in NRO/ELF.

Non-restarting readiness `recovery-20261220-201832-w8h3` returned
`sphaira-visible`, `canTransfer=true`, FW 22.5.0 / Atmosphère 1.12.2 /
sys-autopilot 1.6.0, auth enforced, uptime 6,129 s,
`restartAuthorized=false`. Two bounded non-restarting NXLink runs on the final
artifact (canonical `/switch/sssv-game/sssv-nx.nro`, fresh isolated save IDs,
timeout 170/160 s; raw runs under `out/hil/runs/`):

| Run ID | Mode / input | Elapsed ms | Uptime after restore s | Result |
|---|---|---:|---:|---|
| `nxlink-20261220-release-preview-r1` | bounded 115 s; R3 at 95 s, then 5 D-pad Down taps (AUDIO -> GRAPHICS -> CONTROLS -> INTERFACE -> GAMEDATA -> ABOUT) | 122,152.86 | 6,258 | **PASS**; on-card SHA matched; ROM discovery verified canonical `rom.z64` US 1.0; archive source=archive entries=3479 version=2 bytes=1,748,139; title state 3 frame 4149 (`pwin=1 pdrawn=1 tcnt=0`); R3 opened menu (`SSSV_NATIVE_GUI_STATE visible=1 screen=menu cat=AUDIO ...`) and navigation reached `cat=ABOUT`; audio final report frames=3,679,728 failures=0 clipped=0 peak=12,528, SFX requests=227 scheduled=229 (newscaster IDs 288-298 + reward 86 observed), SFX nonzero frames=1,506,881, music voices=1,199 nonzero frames=2,438,676 peaks=9,729/9,848, AI accepted=3,679,184 rejects/drop/under/over/err=0; isolated save `m04-release-preview-r1` reads=4/writes=6/write_fail=0/io_failed=0; `RESULT: PASS`/`APP_EXIT=clean` |
| `nxlink-20261220-release-preview-r2` | bounded 110 s; relaunch, no input | 116,353.46 | 6,391 | **PASS**; on-card SHA matched; relaunch from existing archive source=archive entries=3479 version=2 bytes=1,748,139; title state 3 frame 4149; audio final report frames=3,520,048 failures=0 clipped=0, SFX requests=227 scheduled=229 nonzero frames=1,507,498, music voices=1,165 nonzero frames=2,345,028 peaks=9,729/9,848, AI accepted=3,519,520 rejects/drop/under/over/err=0; isolated save `m04-release-preview-r2` reads=4/writes=6/write_fail=0; `RESULT: PASS`/`APP_EXIT=clean` |

Both runs recorded `deployment_method=nxlink`, `inputCleared=true`, no
post-exit HOME screenshot (netloader hazard; NOT PERFORMED), `restore` state
`netloader-ready`/`home`, `restartAuthorized=false`; console uptime ran
continuously 6,129 -> 6,258 -> 6,391 s (**console restarted NO**, D-79).
Final `switch_clear_input` succeeded. Scope was startup/intro/newscaster/title,
audio metric paths, one R3 menu open with category navigation to ABOUT, clean
bounded exit and relaunch only; no save slot selection, save load or world
entry was performed. Named-human viewing/listening for this release build was
not re-run (the owner audible confirmation in §11.32 applies to the Session 59
NRO); release publication is blocked by unresolved compiled-game/SGI-header
rights per `docs/licensing/position.md` §10.

The `r1`/`r2` artifact above was superseded by the notice-completeness
correction (full newlib `COPYING.NEWLIB`), rebuild and re-verification in
§11.34; `r1`/`r2` remain historical evidence for the pre-correction NRO only.

### 11.34 Session 60 final notice-complete preview candidate validation (2026-12-20, no console restart)

**No console restart (D-79).** Final local candidate rebuilt after source commit
`b5c6a11107b492a83fc7eedde112358d2e0a1e4e` from the same reviewed snapshot and
unchanged pins (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, SDK fork
`43bca98634e93f7f4ef7eddec4be12f70d74f0a2`). Artifact:
`out/native/release-0.1.0-preview.1/sssv-nx.nro`, build ID
`sssv-nx-0.1.0-preview.1`, NACP title/author/version
`sssv-nx`/`Hellsing`/`0.1.0-preview.1`, NRO **13,069,579 B**, SHA-256
`C2824780C878DE78F02CD7CD13379A262C205E9874C8F69A452265692E061185`
(ELF 35,054,584 B `D3F882A4DDE77F9F99FF2ACFEE4858D5C4F6DE3F1332DDB018203C78DF717245`;
map 16,316,436 B `5C2FA6E6F63A6E396D148F14D401CF73D7B9942F351817529FC0C2F9AC455646`).
The embedded notices now include the full newlib `COPYING.NEWLIB`
(`THIRD_PARTY_NOTICES.txt` 169,665 B, SHA-256
`7E94612B59C0C1E1EB16DA17E0D08EE29D4A2700677F8BA03F0279786311850B`,
byte-match verified in the NRO; header sync 169,897 B). Build audits PASS:
link `bytes=16,128,405`, UAM isolation 13/0, payload `28/29/192/0/0`,
`AUDIO_PROVENANCE: PASS issues=0`; `audit_artifact.py --profile full-native
--expect-build-id sssv-nx-0.1.0-preview.1 --expect-nacp-version
0.1.0-preview.1` PASS `errors=0 mapped=0x1372000 rela=645 relr_entries=1188
relr_targets=39864`; `nm -u` empty; NRO free of owner/user-profile paths and `C:/devkitPro`
strings (four upstream `/home/davem/...` assert strings remain from prebuilt
newlib/SDL2).

Non-restarting readiness `recovery-20261220-204233-2zu1` returned
`sphaira-visible`, `canTransfer=true`, FW 22.5.0 / Atmosphère 1.12.2 /
sys-autopilot 1.6.0, auth enforced, uptime 7,570 s,
`restartAuthorized=false`. Two bounded non-restarting NXLink runs on the final
artifact (canonical `/switch/sssv-game/sssv-nx.nro`, fresh isolated save IDs,
timeout 170/160 s; raw runs under `out/hil/runs/`):

| Run ID | Mode / input | Elapsed ms | Uptime after restore s | Result |
|---|---|---:|---:|---|
| `nxlink-20261220-release-preview-r3` | bounded 115 s; R3 at 95 s, then 5 D-pad Down taps (AUDIO -> GRAPHICS -> CONTROLS -> INTERFACE -> GAMEDATA -> ABOUT) | 125,097.98 | 7,706 | **PASS**; on-card SHA matched the final NRO; archive `source=archive` entries=3479 version=2 bytes=1,748,139; title state 3 frame 4149 (`pwin=1 pdrawn=1 tcnt=0`); R3 opened menu (`cat=AUDIO ...`) and navigation reached `cat=ABOUT`; audio final report `frames=3,679,728 failures=0 clipped=0 peak=12,528`, `ai_sub=3,679,184 ai_acc=3,679,184`, AI rejects/drops/underruns/overruns/errors=0; SFX requests=227 scheduled=230 started=230 stopped=229 done=229, nonzero frames=1,508,680, peaks=12,373/12,528, preclip=0; music voices=1,198, nonzero frames=2,438,668, peaks=9,729/9,848, preclip=0; newscaster IDs 288-298 and reward 86 observed; isolated save `m04-release-preview-r3` reads=4/read_fail=4/writes=6/write_fail=0/io_failed=0; input plan applied 6/6; `RESULT: PASS`/`APP_EXIT=clean` |
| `nxlink-20261220-release-preview-r4` | bounded 110 s; relaunch, no input | 117,297.85 | 7,836 | **PASS**; on-card SHA matched the final NRO; relaunch from existing archive `source=archive` entries=3479 version=2 bytes=1,748,139; title state 3 frame 4149; audio final report `frames=3,520,064 failures=0 clipped=0 peak=13,368`, `ai_sub=3,519,536 ai_acc=3,519,536`, AI rejects/drops/underruns/overruns/errors=0; SFX requests=227 scheduled=229 started/stopped/done=229, nonzero frames=1,507,156, peaks=13,202/13,368, preclip=0; music voices=1,165, nonzero frames=2,345,044, peaks=9,729/9,848, preclip=0; isolated save `m04-release-preview-r4` reads=4/read_fail=4/writes=6/write_fail=0/io_failed=0; `RESULT: PASS`/`APP_EXIT=clean` |

Both runs recorded `deployment_method=nxlink`, `inputCleared=true`, no
post-exit HOME screenshot (netloader hazard; NOT PERFORMED), `restore` state
`netloader-ready`/`home`, `restartAuthorized=false`; console uptime ran
continuously 7,570 -> 7,706 -> 7,836 -> 7,850 s (and from 6,129 s across the
earlier runs; **console restarted NO**, D-79). Final `switch_clear_input`
succeeded and status read uptime 7,850 s. Scope was startup/intro/newscaster/
title, archive reuse, audio metric paths, one R3 menu open with category
navigation to ABOUT, clean bounded exit and relaunch only; no save slot
selection, save load or world entry was performed. Named-human viewing/listening
for this final artifact was not re-run (the owner audible confirmation in
§11.32 applies to the Session 59 NRO); release publication remains blocked by
unresolved compiled-game/SGI-header rights per `docs/licensing/position.md`
§10.

### 11.35 Session 61 public v1.0.0 release native validation (2026-12-20, no console restart)

Bounded non-restarting validation of the exact published 1.0.0 NRO
(`out/native/release-1.0.0/sssv-nx.nro`, 13,069,579 B, SHA-256
`3EA3FCCB36840A6BC2F05EFCA783927D5830FD44B9ACE86B22C27F83F4A828E3`, build
`sssv-nx-1.0.0`, release version `1.0.0`) from release source commit
`95cd8442f8cf3a82330b732656c3b462e9eece7e`. Non-restarting readiness
`recovery-20261220-215822-l0a3` / `recovery-20261220-220036-96ms` returned
`sphaira-visible`, `canTransfer=true`, FW 22.5.0 / Atmosphère 1.12.2 /
sys-autopilot 1.6.0, auth enforced, uptime 12,118 / 12,252 s,
`restartAuthorized=false`. Two bounded non-restarting NXLink runs on the
exact artifact (canonical `/switch/sssv-game/sssv-nx.nro`, fresh isolated save
IDs, timeout 150 s; raw runs `out/hil/runs/nxlink-20261220-v100-r1/` and
`out/hil/runs/nxlink-20261220-v100-r2/`):

| Run ID | Mode / input | Elapsed ms | Uptime after restore s | Result |
|---|---|---:|---:|---|
| `nxlink-20261220-v100-r1` | bounded 115 s; R3 at 95 s, then 5 D-pad Down taps (AUDIO -> GRAPHICS -> CONTROLS -> INTERFACE -> GAMEDATA -> ABOUT) | 121,531.08 | 12,242 | **PASS**; on-card SHA matched; archive `source=archive` entries=3479 version=2 bytes=1,748,139; title state 3 frame 4149 (`pwin=1 pdrawn=1 tcnt=0`); R3 opened menu and navigation reached `cat=ABOUT`; GFX accepted=6077 translated=6077 executed=6076 presented=6076 dropped=0 rejected=0 failed=0; audio report `frames=3,679,680 failures=0 clipped=0 peak=13,368`, `ai_sub=3,679,136 ai_acc=3,679,136`, AI rejects/drops/underruns/overruns/errors=0; isolated save `m04-release-v100-r1` reads=4/read_fail=4/writes=6/write_fail=0; input plan 6/6; `RESULT: PASS`/`APP_EXIT=clean` |
| `nxlink-20261220-v100-r2` | bounded 110 s; relaunch, no input | 116,606.52 | 12,371 | **PASS**; on-card SHA matched; relaunch archive `source=archive` entries=3479 version=2 bytes=1,748,139; title state 3 frame 4149; GFX accepted=5777 translated=5777 executed=5777 presented=5777 dropped=0 rejected=0 failed=0; audio report `frames=3,519,632 failures=0 clipped=0 peak=12,528`, `ai_sub=3,519,104 ai_acc=3,519,104`, AI rejects/drops/underruns/overruns/errors=0; isolated save `m04-release-v100-r2` reads=4/read_fail=4/writes=6/write_fail=0; `RESULT: PASS`/`APP_EXIT=clean` |

Both runs recorded `deployment_method=nxlink`, `inputCleared=true`, no
post-exit HOME screenshot (netloader hazard; NOT PERFORMED), `restore` state
`netloader-ready`/`home`, `restartAuthorized=false`; console uptime ran
continuously 12,118 -> 12,242 -> 12,252 -> 12,371 s (**console restarted NO**, D-79).
Final `switch_clear_input` succeeded. Scope was startup/intro/newscaster/title,
archive reuse, audio metric paths, one R3 menu open with category navigation
to ABOUT, clean bounded exit and relaunch only; no save slot selection, save
load or world entry was performed. Named-human viewing/listening was not
re-run. The release was published as public v1.0.0 under the owner-confirmed
clearance in `docs/licensing/position.md` §11 and verified anonymously per
`docs/PROGRESS.md`.
