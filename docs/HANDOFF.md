# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`**, **M01 `DONE`**, **M03 `ACTIVE`** (T05 at the V01/V02 hardware gate; ADR 0002
accepted, ADR 0003 proposed). **HIL**: B00 **PASS** and **HIL-002 PASS on hardware** (memory probe,
78/78). A resource-reduced **B01** candidate is built and measured but **not installed**. The NVK
V01/V02 probe has not run yet.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`. This session started at
`ebf3228`; the incident record is committed.

## The one thing to know

**B00 passed on hardware.** The console boots with the sys-autopilot startup flag removed and
`system_settings.ini` byte-identical to its pre-install hash. That establishes the failure is
associated with the changed configuration — **not** which component caused it. Attribution still
needs B01 (autopilot only) and B02 (GDB only).

The console is **running now**, reachable on the LAN, with TCP 4150 closed (sysmodule disabled).
**Netloader is not running**, and the frozen probes call `consoleInit()` only — they do **not**
call `nxlinkStdio()`, so `nxlink -s` cannot capture their output. Their results go to
`sdmc:/mem_probe.log`, `sdmc:/SmokeTest-trace.log`, `sdmc:/nvk-v01-caps.log`.

## What changed this session

1. **B00 recorded as hardware-verified PASS**; the boot incident, evidence and recovery remain in
   `docs/HIL.md` §8 and `out/hil/incidents/boot-2001-0132/`.
2. **nxlink audited**: console reachable, netloader absent, probes lack stdio redirection.
3. **Candidates built and measured** from pinned 1.6.0 (devkitA64 GCC 16.1.0, libnx 4.12.0):

   | Candidate | Base | `.bss` |
   |---|---|---:|
   | stock 1.6.0 | 1.6.0 | 6,528,360 |
   | **B (recommended)** | 1.6.0 | **2,399,592** |
   | B2 | 1.6.0 | 1,875,304 |
   | A (PR #30 head) | 1.5.0 | 1,839,672 |

   NPDM byte-identical; same-directory rebuild byte-identical. Candidate A predates the 1.6.0
   HTTP keep-alive fix, which matters for the MCP transport.

   The heap audit settled the heap size: the BSD transfer memory alone is **303,104 B**, and a
   legal 32 KiB MCP `read_file` peaks near 230 KB, so **1 MiB is required** and 512 KiB is
   arithmetically unusable. The audit also found two upstream `json_escape` overflow checks
   missing; both are fixed in candidate B (4 lines, `.bss` unchanged). Final artifact:
   `out/hil/build/candB/sys-autopilot.nsp`, SHA-256 `1A25D243…EBC1`, 259,136 B.
4. **`tools/hil/Provision-B01.ps1`** prepared: fail-closed, backups, `files[]` manifest the
   generic rollback can consume, dry-run default. **Not run.**
5. Three specialist reviews completed (cpp resource/heap, security/auth, code/PS-5.1); all
   actionable findings were fixed before the candidate was frozen.
6. **HIL-002 PASS on hardware** via Sphaira NXlink: memory probe `checks=78 failures=0`, arena
   50,331,488 B, 383/23 block counts — identical to the host reference. Evidence is the owner's
   photograph; the raw `sdmc:/mem_probe.log` is pending the next card session.

## What is not done

- **HIL-003 (NVK V01/V02)** — blocked on the next NXlink session. HIL-002 is done: PASS, 78/78.
- **B01 install and boot test** — needs an SD-card session, and only after the probe runs if
  possible.
- **B02** (GDB isolation).
- **Candidate C** (strip install/saves/titles/oauth) — analysis only, ~1.8–1.9 MB with 1 MiB heap.
- Token rotation (needs the card; host and card tokens currently match).
- All C01–C07 capability checks, because the control sysmodule is intentionally disabled.

## Immediate next action

Owner, on the console: press `+` to exit the memory probe, relaunch **Sphaira via title override**
(hold `R` while opening a title), start **NXlink**, and confirm it is listening. Then deploy the
12 MB NVK V01/V02 probe. Do not install B01 while the card is in the console for these runs.

## Non-negotiables

- Do **not** re-enable the stock sys-autopilot 1.6.0 to "reproduce" the crash.
- Do **not** enable two boot-affecting components in one transition.
- Do **not** remove pre-existing sysmodules without an evidence-backed proposal and owner approval.
- Do **not** update CFW, firmware or bootloader.
- Public **source** only (D-14). Never commit console addresses, volume serials, tokens, backups,
  build outputs or crash dumps. `out/` is gitignored.
- Do not start V03/V04, integrate RT64, or accept ADR 0003.

## B01 install procedure (when authorised)

1. Mount the card; confirm the volume serial and the B00 settings hash (`DC87C2CC…`).
2. `tools/hil/Provision-B01.ps1 -SdRoot D:\ -ExpectedVolumeSerial <serial>` (dry run first).
3. `-Apply`; it backs up the current exefs, installs candidate B and creates the boot2 flag, and
   writes a rollback-compatible manifest.
4. Boot on hardware. If it crashes with `0x10801` again, roll back and try B2 (512 KiB) as the
   next single change.
