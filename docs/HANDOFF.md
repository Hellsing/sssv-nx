# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`**, **M01 `DONE`**, **M03 `ACTIVE`** (T05 at the V01/V02 hardware gate; ADR 0002
accepted, ADR 0003 proposed). **HIL is in INCIDENT state**: the first physical boot with the
new harness failed, and **B00** (known-good baseline) is prepared and waiting for a boot test.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`. This incident session
started at `ebf3228`.

## The one thing to know

**The console did not boot with the HIL additions.** Fatal **2001-0132 (`0x10801`)** in
`am`, firmware **22.5.0**, Atmosphère **1.12.2-master-4e3f37038**, before either test NRO ran.
`0x10801` is kernel **LimitReached**, not "out of RAM" and not proof that `am` is the culprit.

Leading hypothesis, from evidence rather than guesswork: **sys-autopilot 1.6.0 starves System
Memory Pool 2**. Its NPDM sets `pool_partition: 2`; the pinned source reserves a 4 MiB inner
heap (`source/main.c:19`) plus a 1 MiB installer chunk (`source/common/install.c:191,216`) and
other static buffers. Upstream issue/PR **#30** documents this exact boot crash (`2001-0131/0132`,
`0x10801`, `am`) on firmware 22.x with other sysmodules resident; **#28** reports the same code
from the screenshot path. This console already ran sys-clk, sys-patch, ldn_mitm, SaltyNX,
nx-ovlloader and MissionControl.

The GDB stub is a **weak** candidate: Atmosphère #2834 has the same `am` offsets but blames
`enable_htc = 1`, and htc stayed disabled here. It was still removed so B00 matches the last
known-good state exactly. **None of this is proven yet** — B00/B01 are the discriminating
experiments.

## What changed this session

1. **Evidence preserved** in `out/hil/incidents/boot-2001-0132/`: the fatal report, the 99 KB
   `am` crash report, sys-autopilot's log, dns.mitm startup log, a redacted config, and snapshots
   of the relevant upstream issues. Originals were left on the card.
2. **B00 applied.** `atmosphere/contents/4200000000004150/flags/boot2.flag` removed and
   quarantined host-side; `atmosphere/config/system_settings.ini` restored by targeted removal
   and verified **byte-identical** to its pre-install hash `DC87C2CC…` (`git diff` exit 0).
3. **Incident backup** `out/hil/sd-backups/20261211-081644-incident/`; manifest
   `out/hil/manifests/20261211-081644-b00-recovery.json`.
4. **Skill updated** with the boot-change serialization lesson and the `0x10801` interpretation.
5. **Security follow-up applied**: stale installer retired (it had targeted the OneDrive
   path), `Restore-B00.ps1` added as the hash-verified inverse of B00, rollback manifest
   `backupPath` confined, and the boot2 inventory corrected to **seven** sysmodules
   (emuiibo and MissionControl were missed because their title IDs start with `0100`).
6. **Token rotation is DEFERRED — REQUIRES_CARD.** The owner removed the SD card during
   this step; the rotation aborted before writing, so host and card tokens still match.
   Rotate both together before B01.

ECC `cpp-reviewer` (sysmodule resource audit) and `security-reviewer` (recovery safety)
were run; findings are applied or recorded.

## What is not done

- **B00 hardware result** — the gate.
- **B01** (autopilot only) and **B02** (GDB only) isolation — not prepared, deliberately.
- All C01–C07 capability checks, HIL-001…004, V01/V02.
- SysDVR stays staged and inactive.

## Immediate next action

Owner: safely eject the card, insert it, boot Atmosphère normally, and report **booted** /
**same fatal** / **different fatal**. Then resume the incident workflow from B00.

## Non-negotiables

- Do **not** re-enable sys-autopilot or the GDB stub before B00 is known.
- Do **not** enable two boot-affecting components in one transition again.
- Do **not** remove pre-existing sysmodules without a specific evidence-backed proposal and
  owner approval.
- Do **not** update CFW, firmware or bootloader as a speculative fix.
- Public **source** only (D-14): no binaries, ROM data, ROM-derived files, `SSSV_Recomp` code,
  GLideN64. Never commit console addresses, volume serials, tokens, backups or crash dumps.
- Do not start V03/V04 or integrate RT64 while T05 is at the hardware gate.

## If the console does not boot with B00

Re-inspect the recovery diff before changing anything else. The baseline is exact: the settings
file hashes to its pre-install value and no other file was modified. If the same fatal recurs
with no HIL components active, the cause is not this installation; collect the new report and
compare process, result code and module offsets against the preserved evidence.

## Re-enabling later

Copy the quarantined flag back only after the B01 decision. A slimmer sys-autopilot build
(upstream PR #30: 512 KiB heap, 64 KiB chunk) would be a new artifact needing its own review and
hash. It is not installed.
