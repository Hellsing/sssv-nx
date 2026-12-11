# Native nxlink acceptance — hardware record

- **Date:** 2026-12-11
- **Console:** FW 22.5.0 / Atmosphère 1.12.2, application mode
- **Artifact:** `out/nxlink-accept/nxlink-accept.nro`, 258,104 B,
  SHA-256 `044ADE4E98C7B08A03CC6C2C97222A831EFE5751AAAD1BE4BFB7696F8ECDC839`
  (the pre-self-hash build)
- **Source:** `switch/experiments/nxlink-accept/main.cpp` at the time of the run
- **Command:**

```
nxlink -a 192.168.178.25 -s -p /switch/sssvnx-hil/nxlink-accept.nro \
  out/nxlink-accept/nxlink-accept.nro \
  --args "--test=NX-002 --mode=accept --run-id=accept-20261211-113824"
```

- **Evidence:** `out/hil/evidence/nxlink-accept-accept-20261211-113824.log`;
  on-card `/nxlink-accept.log` (584 B, read back after exit).

---

## 1. Result per required check

| # | Check | Result | Evidence |
|---|---|---|---|
| 1 | Native build and packaging | **PASS** | AArch64 ELF + NRO, SHA-256 above; `elf2nro` packaging |
| 2 | Explicit nxlink deployment | **PASS** | `-p /switch/sssvnx-hil/nxlink-accept.nro`; upload log |
| 3 | Launch in required mode | **PASS** | `APPLET_TYPE=0`, `APPLET_NAME=Application` (`appletGetAppletType`) |
| 4 | Unique run-ID marker via live nxlink logging | **PASS** | `RUN_ID=accept-20261211-113824` received in `nxlink -s` stdout |
| 5 | On-card artifact identity | **PASS** | console `hash_file` = `044ADE4E…CDC839`, equal to local |
| 6 | Fresh screenshot | **NOT PERFORMED** | the capture path was not used during this run; the app exited before a safe capture could be scheduled. See the Sphaira hazard in §3 |
| 7 | Actual test-result collection | **PASS** | `RESULT: PASS checks=5 failures=0`; durable log matches |
| 8 | Clean application exit | **PASS** | `APP_EXIT=clean`; `nxlink` stream ended with `exiting ...`; console at HOME |
| 9 | Input cleanup | **PASS (caveat)** | the launch used momentary Sphaira input, cleared before/after; no test input was injected. The runner's post-run clear could not run after Sphaira's HTTP wedge |
| 10 | Return to verified netloader | **NOT PERFORMED** | Sphaira showed `NXLink | Verbunden` and stopped processing the launch event; a fresh launch/reboot is needed |
| 11 | Second nxlink launch without file browser | **NOT PERFORMED** | blocked by #10 |

The result is **9 checks, 5 PASS, 2 NOT PERFORMED (screenshot, netloader
restore), 1 caveated PASS (input cleanup)**. It is not a full 11/11 acceptance.

## 2. Live log (excerpt)

```
Sending /switch/sssvnx-hil/nxlink-accept.nro, 258104 bytes
107011 sent (41.46%), 11 blocks
starting server
server active ...
SSSVNX nxlink acceptance probe
RUN_ID=accept-20261211-113824
TEST_ID=NX-002
MODE=accept
NXLINK_SOCKET=3
NXLINK_HOST_SET=1
SD_LOG=open
ARGV[0]=sdmc:/switch/sssvnx-hil/nxlink-accept.nro
ARGV[1]=--test=NX-002
ARGV[2]=--mode=accept
ARGV[3]=--run-id=accept-20261211-113824
APPLET_TYPE=0
APPLET_NAME=Application
[PASS] run_id_present accept-20261211-113824
[PASS] test_id_present NX-002
[PASS] durable_sd_log sdmc:/nxlink-accept.log
[PASS] nxlink_connected 3
[PASS] application_mode Application (0)
MARKER_AFTER_RUN_ID=accept-20261211-113824
RESULT: PASS checks=5 failures=0
APP_EXIT=clean
exiting ...
```

The `socket error 0x0 on poll` line from `nxlink` is a benign close-path message;
the app's `APP_EXIT=clean` and the on-card hash are the success signals, not the
nxlink process exit.

## 3. Why checks 6, 10 and 11 are not performed

Sphaira's NXLink receiver accepts TCP 28280, then shows its "NXLink | Verbunden"
notification and **stops processing the launch event**. The requested upload
never reaches the file/launch path. A `caps:sc` screenshot while Sphaira is in
that state has also hung the sys-autopilot HTTP thread. A fresh Sphaira launch
sometimes clears it; a reboot is reliable, but the console then sleeps at HOME
before the network/input is usable.

The nxlink transport itself is proven; the remaining checks are blocked by the
netloader state, not by nxlink. The newer self-hashing build
(`33A3E26C…792260EF`) adds `SELF_SHA256` and a short hold but has **not** run on
hardware.

## 4. Artifact-identity gap

The tested `044ADE4E…` NRO's ELF and linker map were overwritten when the
self-hash build replaced `out/nxlink-accept/`. The tested NRO hash and its live
log are preserved, and the source revision is in the tree, but a matching ELF/map
for that exact binary is **not archived**. This is the same class of gap recorded
for the V03/V04 probe. Every future hardware run must archive ELF + map + NRO
together before the next build overwrites them.

## 5. Tooling changes that came out of this run

- `nxlink_runner.py` now defaults to nxlink, records `deployment_method`,
  enforces process ownership/timeout, rejects stale markers, verifies on-card
  identity, and classifies fallbacks.
- `Sys-autopilot`'s `POST /power/restart` is exposed as `reboot --confirm` and was
  executed successfully on hardware (uptime 8 s after return).
- The screenshot guard refuses captures while TCP 28280 is active.
- Sphaira freeze and HOME sleep are recorded as HIL blockers in `docs/HIL.md` §11.

## 6. Verdict

**Native nxlink deployment and launch: PASS.** The full owner-defined 11-check
operational acceptance is **INCOMPLETE** due to the Sphaira netloader freeze and
the console's HOME sleep. Do not describe it as 11/11.
