# HIL — hardware-in-the-loop console harness

Status: **PREPARED — AWAITING_CONSOLE_BOOT** (2026-12-11).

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
so its tools appear to the agent as `hil_switch_*`. It exposes **17** tools and
no other console route. The sysmodule's wider surface (title install/uninstall,
saves, power, settings, DNS, arbitrary delete) is not exposed by the adapter and
no tool can construct a request to it. The operator CLI additionally offers
`auth-check` and `nxlink`; `nxlink` is repo-contained, `.nro`-only, hash-printed
and documented, and it is not reachable through the MCP surface.

## 2. Console software state (as prepared)

| Item | Value | Evidence |
|---|---|---|
| CFW pack | HATS 2026-11-17 (`HATS_VERSION.txt`) | card file |
| Atmosphère | **1.12.2** | HATS pack metadata |
| Hekatos | 6.5.5 | HATS pack metadata |
| Firmware | **unknown offline** | established at first `/status` |
| Boot mode | emuMMC present (`emuMMC/emummc.ini`) | card layout |

Firmware is deliberately recorded as unknown: the card proves the CFW version,
not the Horizon version. Do not infer one from the other.

## 3. Installed for HIL

### 3.1 sys-autopilot 1.6.0

- Source: `TooTallNate/sys-autopilot`, release `1.6.0`.
- Archive SHA-256 `F14CECB9E596557ADF15E981FE61BC86CFB61F1AFCEFC4F918F8903BCFDF9BCD`
  matches the digest GitHub publishes for that release asset.
- Installed files:
  - `atmosphere/contents/4200000000004150/exefs.nsp` (258,110 B,
    SHA-256 `4AD31368B74E6CA3858DD515CD9A72FEC5599D58476730A396EDB2469080A789`)
  - `atmosphere/contents/4200000000004150/flags/boot2.flag` (0 B)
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
; Added by the SSSVRecomp-NX HIL setup. Requires enable_htc to remain disabled.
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
`SaltyNX`, `nx-ovlloader`, MissionControl) were left untouched. No clock,
voltage or bootloader setting was changed.

## 4. SD-card paths

Added:

```text
atmosphere/contents/4200000000004150/exefs.nsp
atmosphere/contents/4200000000004150/flags/boot2.flag
config/sys-autopilot/config.ini
switch/sssvnx-nvk-smoke/nvk-smoke.nro      936C3CFB…CAA4BAD
switch/sssvnx-mem-probe/mem-probe.nro      1BD75530…21C4BD2
switch/sssvnx-smoke/sssvnx-smoke.nro       DC28E399…F711F4CD1
switch/sssvnx-hil/README.TXT
```

Modified: `atmosphere/config/system_settings.ini` (one key; original backed up).

Nothing else on the card was written. The frozen artifacts were copied, never
rebuilt; their hashes match the recorded values byte-for-byte.

## 5. Safety model

- Writes are restricted in code to `/switch/sssvnx-{hil,nvk-smoke,mem-probe,smoke}/`.
- Reads are restricted to those paths plus named diagnostics; the sysmodule's
  own config (which contains the bearer token) is explicitly denied, including
  directory listings of its folder.
- Path traversal, backslashes and absolute escapes are rejected; test ids and
  navigation-spec names must match `[A-Za-z0-9._-]`, and local artifact paths
  must resolve inside the repository and end in `.nro`.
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

## 6. Capability status (offline)

| Capability | Status |
|---|---|
| Console reachability / status | NOT PERFORMED — console offline |
| Screenshot acquisition | NOT PERFORMED — console offline |
| Model vision | **PASS** (offline: synthetic target interpreted correctly) |
| Deterministic image oracle | **PASS** (host, 16/16 self-check) |
| Controller input | NOT PERFORMED — console offline |
| File read/write via harness | NOT PERFORMED — console offline |
| nxlink deployment | NOT PERFORMED — console offline |
| GDB stub | NOT TESTED — requires live attach |
| Streaming / audio | DEFERRED — see §3.3 |
| Crash collection | NOT PERFORMED — console offline |

## 7. Post-boot continuation

1. Owner returns the SD card, boots Atmosphère, joins the trusted dev network.
2. Fill `%LOCALAPPDATA%\sssvnx-hil\hil-config.json` with the console address (or
   use `sssvnx-dev.local` if mDNS resolves).
3. Run `python tools/hil/switch_hil.py auth-check`. **401 unauthenticated + 200
   authenticated is mandatory**; if the service answers 200 without a token,
   stop and fix auth before any test.
4. Read `/config/sys-autopilot/log.txt` and confirm it does not contain the
   bearer token. If it does, remove that path from `READ_FILES` before
   continuing and report it.
5. Run C01–C07 in order; record each verdict separately.
6. Record an hbmenu navigation spec in `out/hil/apps/` using screenshots.
7. Run HIL-001 → HIL-002 → HIL-003, then repeat one test for HIL-004.
8. Update this document and `docs/PROGRESS.md` with real results.

Do not mark any capability operational before its own check passes.
