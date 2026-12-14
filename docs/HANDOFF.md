# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

Reviewed HEAD `bed2c1f` plus the 2026-12-14 HIL recovery finish commit; Sprite2D
is `9c0217a`. The frozen title artifact was not rebuilt or substituted.

## HIL recovery finish (2026-12-14)

- **Unified recovery state machine** (`tools/hil/recovery.py`, shared by CLI and
  MCP): `switch_ready` is the one-call first action for unknown state;
  `switch_reboot` requires `confirm=true` which the agent supplies itself;
  `switch_unlock`/`switch_close_app` cover verified-only transitions.
  `switch_ready` checks the 401/200 auth boundary, waits for a booting console
  or reconnecting Wi-Fi (up to 120 s, bounded by `timeout_s` default 180 s minus
  a 100 s fallback boot reserve), prefers UDP receiver evidence (positive reply
  is terminal — no capture/input), otherwise observes verified screens. Young
  boot UP (<120 s) gets a settle window for the Entrance Screen rather than a
  HOME/restart reaction; transient 5xx/malformed JSON, resets and capture
  failures retry inside the bounded deadline; cleanup uses a capped 2 s request
  timeout and only retries transport failures.
- **Boot/sleep timing fixed:** authenticated `/status` is polled every 0.25 s; a
  new boot is proven by uptime reset or a gap-bounded young uptime; a
  non-confirming ZR nudge is sent on the first new-boot response; capture/HTTP
  errors (`0xe0ce`, timeout, reset) are retried; the verified Entrance Screen
  (`start`, "A Start") is unlocked with **A**; the 3-press guard with ZR×3;
  only a verified close dialog/software-error prompt is confirmed once (never
  twice); verified `home` launches Sphaira with A. Input cleanup retries on
  transient transport loss and records failures honestly.
- **Automatic receiver restore:** `switch_nxlink_run` restores Sphaira and
  persists `netloaderRestored`/`postExitScreenshot` in the same `result.json`
  under the run lock; no separate manual restore or owner confirmation.
- **Hardware evidence:** run `recovery-20261214-105300-3qd7`
  (`switch_hil.py reboot --confirm --timeout 180`) — acknowledged, 132 status
  polls (~79.8 s), ZR sent, verified `home` 0.7 s later, A launched Sphaira,
  UDP ready at 83.9 s, `inputCleared=true`, `ok/ready/canTransfer=true`, exit 0.
  MCP `switch_ready({timeout_s: 30})` returned `state: sphaira-visible`,
  `canTransfer: true`, `ok: true` in 862 ms with no input/navigation. Earlier
  failure `recovery-20261214-104805-i2vt` (ZR too early, Entrance Screen held,
  capture timeout aborted) is the regression this fix closes.
- **Offline:** 47 console-free scenarios PASS (`python -m unittest discover -s
  tools/hil -p "test_*.py"`), `switch_hil.py self-check` 30/30. Independent ECC
  Python review findings (fallback budget reserve, helper defaults, transient
  5xx/JSON retry, bounded cleanup, hash-before-UI-window, boot-settle, CLI
  timeout bounds) were applied with regression tests.
- **Research (recorded in `docs/HIL.md` §11.6):** the "A Start" screen is the
  stock Switch **Entrance Screen** (always shown after power-on/wake; Atmosphère
  configuration has no option to disable it; replacing qlaunch or a boot-time
  auto-input sysmodule is not justified/risky). The separate 3-press **Screen
  Lock** is stock System Settings → Screen Lock and is already disabled on this
  console. Wi-Fi/authenticated HTTP is reachable before unlock on this console;
  if slow, `ready` waits (up to 120 s minus the fallback boot reserve).
- **Wiring:** `AGENTS.md`, `.opencode/skills/switch-hardware-testing/SKILL.md`,
  `.opencode/agents/switch-hardware-tester.md`, `docs/HIL.md` and `docs/PROGRESS.md`
  now tell future agents to use the harness for restart/unlock/close/restore
  without asking a human; only a genuine physical/network blocker (powered off,
  panel asleep with no network path, dock/panel observation) is reported.

## What the prior session established

1. **The frozen artifact is exact.** `out/native/build-m04a-sprite2d/` matches
   §14.4 with no rebuild or substitution:

   | Artifact | SHA-256 | Bytes |
   |---|---|---:|
   | `sssvnx-native.nro` | `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE` | 12,312,632 |
   | `native/sssvnx-native.elf` | `CDBEFA39003E7AACBD369A227DF54A7DAA89CE7D1E1E00191EC80A3EAFDBC1FE` | 26,816,208 |
   | `sssvnx-native.map` | `9908BE5DF0AA0C9E95CDE7FE20045550C0E4EEE1EF78712359D1BA581153F62C` | 14,688,430 |

   Build cache: `SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`,
   `SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
   `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`.

2. **The old diagnosis is corrected.** In upstream nxlink the final
   `5,660,625 sent (45.97%), 482 blocks` line is the **compressed byte count
   divided by the original file size**, printed after the send loop consumed the
   whole NRO. It is not a 5.65 MB transfer limit. The sender then received
   Sphaira's post-rename acknowledgement, sent the args, and bound its log
   listener (`starting server` / `server active ...`). The wait was the host
   listener, not an incomplete upload. The 5.65 MB transfer-limit theory is
   **retired**.

3. **Previous run records were corrected.** `m04a-native-20261213-2` was a
   2.3 s `Connection to <configured-switch-address> failed`, not a 300 s stall.
   Run 3 carried the `F069...` build with a duplicate `nxlinkStdio()` in
   `native_main.cpp.obj` as well as `platform_switch.c.obj`; it is not an
   identical logging build to the sprite2d artifact. Run 1's "predated
   `nxlinkStdio`" sentence is withdrawn: `platform_switch.c` had it from the
   first native-route commit. The earlier "Sphaira never launched it" is
   unproven for runs 1/3 and is false for the new run.

4. **One bounded title-only run was made.** Run
   `m04a-title-20261214-110509` on the frozen NRO, native nxlink with live
   logging, `--seconds=240 --stall-seconds=30`, 300 s host bound, exclusive
   lock, no input, overlay 2 disabled. Complete stdout:

   ```
   Sending /switch/sssvnx-game/sssvnx-native.nro, 12312632 bytes
   5660625 sent (45.97%), 482 blocks
   starting server
   server active ...
   ```

   stderr empty. Timeout at 300.2 s, nxlink exit 1, `processLeaked=false`,
   `inputCleared=true`, on-card SHA-256 matched `300EDE65...5EBE`.

5. **The app did launch, but never reached a host-visible marker or a frame.**
   The owner observed the NRO launch and a persistent black screen; the app was
   still active after the 300 s host timeout and the console was not asleep.
   No `SSSV_NATIVE_BOOT`, `RUN_ID`, `HOLD_START`, `SSSV_NATIVE_GAME linked=yes`,
   `SSSV_NATIVE_VERDICT`, `RESULT: PASS`, `APP_EXIT=clean`,
   `SSSV_NATIVE_GFX_SPRITE_LIST` or `SSSV_NATIVE_GFX_SPRITE_PRESENTED` was
   received. There is no title; no first presented frame is claimed.

6. **Cleanup and restoration.** The owner closed the still-active black app
   physically and restored HOME + Sphaira with NXLink enabled. UDP discovery is
   ready, no `nxlink` process remains, the device lock is absent, and input is
   cleared. No crash report was found for this run (latest is 2026-12-11); the
   fatal-report listing failed with a connection reset and is **NOT PERFORMED**.
   No second run was made.

## The exact boundary

**The NRO launches, but the app does not reach `SSSV_NATIVE_BOOT` or a frame.**
The app did not complete the 240 s bounded run or exit on its own. The
`--seconds=240` deadline is checked between `sssv_native_game_run_frame()` calls;
a blocking call in initialization or the first frame can prevent it from firing.
`platform_switch.c` calls `socketInitializeDefault()`/`nxlinkStdio()` with
unchecked returns and prints `SSSV_NATIVE_BOOT` only afterwards. Missing markers
therefore cannot distinguish a failed log connection from an early hang; the
launch itself is proven by the owner observation. The exact blocking call is not
localized.

The previous evidence showed only that no app bytes reached the host; it did not
prove whether Sphaira launched the NRO. The old post-exit HOME image is not
launch evidence because the runner may tap HOME after a failed capture. This run
removes that ambiguity for the sprite2d artifact: it launches and stays black.

## The one thing to know

**Do not treat the upload, the launch or a black screen as a frame.** The next
work is host-side localization of the pre-first-marker hang, not another
deployment. Keep the frozen NRO/ELF/map; do not rebuild or substitute them. The
legacy Recompile/RT64 artifact remains frozen as the regression oracle.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native
  nxlink, bounded watchdog, isolated save, netloader restore. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. A new explicit
  stop is obeyed immediately.
- Owner-authorized recovery/restart/unlock/close/restore is performed by the
  harness (`switch_ready`/`switch_reboot`) without human confirmation. Only
  report a physical blocker after bounded recovery with the exact reason.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not sleep. Always `clear` input after failures.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.

## Immediate next action

**One action:** host-side localization of the launched app's pre-first-marker
black-screen hang. Audit `sssv_native_gfx_job_init`,
`sssv_native_platform_init` (`socketInitializeDefault`/`nxlinkStdio`),
`sssv_native_lus_init` and the first `sssv_native_game_run_frame`; add a durable
pre-logging marker or SD log only in a new reviewed artifact. Do not repeat the
deployment or attempt gameplay until that artifact is reviewed. Full record:
[`m04a/native-source-route.md`](m04a/native-source-route.md) §15; milestone:
[`M04A`](milestones/M04A-native-source-route.md).
