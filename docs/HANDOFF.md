# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`**, **M01 `DONE`**, **M03 `ACTIVE`**. **HIL is OPERATIONAL**: the resource-reduced
sys-autopilot (B01) is installed, boots the console, and gives the agent authenticated status,
screenshots, controller input, and scoped file access. **V01/V02 PASS on hardware** (Option P),
and the memory probe passes 78/78.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`. Incident record began at
`ebf3228`.

## The one thing to know

**The stock sys-autopilot build was the boot crash; the repaired one boots.** Stock 1.6.0 demanded
6,528,360 B of System Pool 2 and fataled `am` with `2001-0132` at boot. B01 (same 1.6.0 source,
1 MiB heap, 64 KiB install chunk, two `json_escape` guards) is 2,399,592 B and boots. Attribution
is still not proven component-by-component — B01 differs from stock in the two constants and the
guards — but the Pool 2 mechanism is strongly supported.

This session proved the agent can drive the console end-to-end: it launched `nvk-smoke.nro` from
Sphaira through injected input, captured the V02 clear frame, and exited cleanly with `+`.

## What changed

1. **B01 installed over Sphaira's FTP** (no card removal): exefs `1A25D243…`, token rotated on card
   and host, `tokens.txt` absent, `boot2.flag` created last; every write verified by read-back.
   Backup `out/hil/sd-backups/20261211-091411-b01-ftp/`, manifest
   `out/hil/manifests/20261211-091411-b01-ftp-install.json`.
2. **Capabilities verified:** 401/200 auth, `/status`, 1280×720 screenshots, `RIGHT` moved the
   HOME selection, on-card NRO hashes match, log read, scoped write + read-back, denied paths.
3. **V01/V02 PASS:** `nvk-v01-caps.log` complete; V02 swapchain 3×1280×720 FIFO with
   acquire/submit/present all `VK_SUCCESS`; uniform clear frame RGB 12/89/229 captured; clean exit.
4. **HIL-002 PASS** (78/78, capacities match the host reference) and **HIL-004** repeatability via
   two independent NVK runs.
5. Evidence in `out/hil/evidence/20261211-nvk/` and results in `out/hil/results/`.

## What is not done

- **V03/V04** — not started; not authorized by this session.
- **ADR 0003** — still proposed, **not accepted**.
- **GDB** — disabled in B01; B02 (stub only) not attempted.
- **SysDVR / streaming** — still deferred.
- **C05 nxlink** — netloader was not used; deployment works through `/files` instead.
- Token rotation happened during the FTP install; the old install-era token is dead.

## Immediate next action

Owner decision on the renderer gate: V01/V02 are cleared, so choose whether to authorise **V03/V04**
(static fixtures already exist at `docs/m03/t05/v03/`) or accept/defer proposed **ADR 0003**. Do not
start production RT64 integration or approve Mesa Option A from this session.

## Non-negotiables

- Option P is a probe, not a production dependency. **Option A is not verified.**
- Do not update CFW, firmware or bootloader.
- Do not install another boot-affecting sysmodule without the serialized process: one change,
  resource assessment, backup, manifest, physical boot.
- Public **source** only (D-14). Never commit console addresses, serials, tokens, backups, builds
  or crash dumps. `out/` is gitignored.
- Do not push.

## Recovery if a future boot fails

Card reader: restore `exefs.nsp` from the B01 backup, delete
`atmosphere/contents/4200000000004150/flags/boot2.flag`, restore `config.ini` from the backup if the
token must return to the previous value. `tools/hil/Rollback-SwitchSd.ps1` can consume the B01
manifest.
