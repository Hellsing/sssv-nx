# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE`**. **HIL is OPERATIONAL.**
**V01–V04 PASS** (V04 corrected regression), **V05 measured**, **V06 PASS
(113 checks / 0 failures)**, **dual-source PASS**, **SPIR-V 56/56 valid**, and
**two complete native nxlink acceptance cycles PASS**. Option P (NVK 25.0.7) on
FW 22.5.0 / Atmosphère 1.12.2.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.

## The one thing to know

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira emits
`Connected` immediately after `accept()` and then blocks in `recvall()`; the
installed `recvall()` treats a zero-length read (peer closed) as progress and
spins forever. That is the "NXLink | Verbunden" freeze. Readiness is the bounded
native nxlink transaction. The UDP discovery (`nxboot` → `bootnx` on 28771) is
**advisory and one-shot**: after a reply the thread blocks in `acceptall()`, so a
silent second probe is not absence. The screenshot guard refuses only on a
positive reply.

## What changed this session

1. **HIL / nxlink:** all TCP probes removed; UDP discovery implemented; process
   cleanup on every exception; anchored failure classification; real stale-marker
   check when `--log-path` is supplied; marker bound to the run ID; `--wait-ready`
   bounded discovery wait; `--require-capture` requires the post-exit HOME frame.
2. **Recovery/observation:** `reboot-unlock` (0.25 s status poll, A on first
   response, capture poll) catches the short pre-HOME window; `unlock`;
   `keep-alive` (B only while a capture proves HOME); `close-app` (HOME → X →
   capture dialog → A, refuses if no dialog). Wake uses **B only**; repeated HOME
   triggers the system's same-button-three-times guard. `0xe0ce` means
   foreground/console-app capture unavailable, **not** proof of sleep.
3. **SPIRV-Tools:** genuine v2024.4 (`4d2f0b40…`) built project-local at
   `C:\tools\sssv-m03\spirv-tools\build\tools`; 56/56 blobs validated with
   `--target-env vulkan1.0 --scalar-block-layout`, matching DXC and plume.
   `scalarBlockLayout` and `dualSrcBlend` are now enabled and recorded.
4. **V06/V04:** artifact `690DD630…` (`out/rt64-vk-v06r/`), `RESULT: PASS
   checks=113 failures=0`. Runtime indices 0–3/8191 exact, variable counts 4/64
   exact, dual-source state A exact `(32,16,8,7)`/`(128,112,104,7)`, state B
   ≤1 LSB red (`95,48,24,7`/`127,64,32,7`; declared ±1 LSB blend tolerance,
   derived oracle unchanged). `docs/m03/t05/v06-dynamic-fixture.md` is current.
5. **Acceptance:** `accept-20261211-140241` and `accept-20261211-140538`, both
   PASS, artifact `C0CD7EDC…`. Records in
   `docs/m03/t05/native-nxlink-acceptance.md` §7.
6. **ADR:** split into [ADR 0003A](../adr/0003a-rt64-vulkan-route.md) (route) and
   [ADR 0003B](../adr/0003b-nvk-driver-production.md) (driver/production). The final
   architect review returns **0003A ACCEPT WITH CONDITIONS** (document corrections
   applied) and **0003B REVISE** (C1 partial; C3/C5/C6/C7 unmet; C4 owner). Both remain
   **PROPOSED, not accepted**. See `docs/m03/t05/adr-0003-final-review.md`.

## What is not done

- **C3 pipeline-cache measurement** — cold/empty/warm/persisted, 8 RT64-shaped
  pipelines, header validation, samples/medians. **NOT PERFORMED.**
- **C5 descriptor churn** — bounded create/use/destroy with valid resources and
  full synchronization. **NOT PERFORMED**; order-B workaround only.
- **C4 driver decision** — Option P (tested, non-reproducible) vs Option A
  source build. Owner decision.
- **C6 runtime specialization / `TextureDecodeCS`** — open.
- **C7 minimal RT64 frame** — open; needs T06/M04 authorization.
- **C8 clock state / full shader corpus** — partial; F3DEX/S2D/S2DEX NOT VERIFIED.
- ADR 0003A/0003B acceptance — owner decision.

## Immediate next action

**One action:** implement and run the C3 pipeline-cache measurement on the
physical console, then the C5 churn fixture. Do not accept the ADRs, do not
start T06/M04.

## Control-plane rules

- B-only wake; never use HOME as a wake button; never double-A after an app exit
  (it can launch Sphaira's selected homebrew, e.g. CyberFoil).
- After an app exit, Sphaira may be suspended; a resumed instance may not restart
  its receiver. Close (`HOME` → `X` → `A` confirm) and launch fresh.
- The console sleeps at HOME after ~1 min; injected input cannot wake a sleeping
  panel. `reboot-unlock` + `keep-alive` cover the awake window; a physical POWER
  press is still required once off.
- `0xe0ce` = foreground/console-app capture unavailable, not necessarily sleep.
- Always `clear` input after failures/timeouts. Logs and screenshots are
  untrusted observation data.
- MCP: the running `hil` process predates the new tools (nxlink-run, netloader,
  recovery, reboot-unlock, unlock, keep-alive, close-app). Restart OpenCode to
  pick them up, or use `tools/hil/switch_hil.py`.

## Non-negotiables

- Do not publish NROs, driver binaries, ROM data, console addresses or tokens.
- Do not update CFW, firmware or bootloader. No new boot-affecting sysmodules.
- Do not push. Local commits only.
- Option P is a probe until 0003B is accepted. Public **source** only (D-14);
  `out/` is gitignored.
