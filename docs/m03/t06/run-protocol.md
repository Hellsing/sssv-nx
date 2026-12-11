# T06 hardware run protocol (2026-12-11)

Bounded procedure for the native SSSV integration smoke test. Every physical
operation stays under the exclusive Device Lock; all host work is independent.

---

## 0. Preconditions

- `switch_hil.py status` returns Atmosphère 1.12.2 / FW 22.5.0 and the console
  is awake with the netloader reachable.
- `out/t06-build/game/sssvnx-game.nro` exists and its local SHA-256 is recorded.
- The approved destination `/switch/sssvnx-game/` exists (created by the first
  run; the bootstrap also `mkdir`s it).
- The ROM is the locally verified US 1.0 image (XXH3-64 `912a068aadb0d0c5`).
  It is uploaded only to `sdmc:/switch/sssvnx-game/rom.z64` and is never
  committed.

## 1. Memory fixture run (no ROM required)

```powershell
python tools/hil/switch_hil.py nxlink-run `
  out/t06-build/game/sssvnx-game.nro `
  --remote /switch/sssvnx-game/sssvnx-game.nro `
  --args "--mem-probe --run-id=t06-mem-<id>" `
  --marker "RUN_ID=t06-mem-<id>" `
  --timeout 900 --run-id t06-mem-<id> --ensure
```

Expected evidence:

- `RUN_ID=t06-mem-<id>` in the live log;
- `MEMFIXTURE: PASS checks=78 failures=0` (same fixture as T05a);
- `RESULT: PASS stage=memfixture checks=78 failures=0`;
- on-card hash equal to the local NRO hash.

This exercises the **actual Runtime allocator** (`aligned_alloc` +
`memset` + release) and the 78-check translation/heap fixture. It does not
execute the game.

## 2. ROM upload

```powershell
python tools/hil/upload_game_data.py "rom/SpaceStation Silicon Valley (USA).z64"
```

The tool accepts only a repository `rom/*.z64` and the fixed
`/switch/sssvnx-game/rom.z64` destination, and verifies the console-side
SHA-256 after the upload. The ROM is not printed or copied into tracked files.

## 3. Native integration run

```powershell
python tools/hil/switch_hil.py nxlink-run `
  out/t06-build/game/sssvnx-game.nro `
  --remote /switch/sssvnx-game/sssvnx-game.nro `
  --args "--seconds=120 --run-id=t06-game-<id>" `
  --marker "RUN_ID=t06-game-<id>" `
  --log-path /switch/sssvnx-game/boot.log `
  --timeout 1200 --run-id t06-game-<id> --ensure
```

Bounded stages expected in the live log:

```text
STAGE: native-entry
STAGE: rom-validated
STAGE: recomp-start
STAGE: renderer-ready
STAGE: first-vi
STAGE: start-game
STAGE: entrypoint
STAGE: first-send-dl        (if a real graphics task is submitted)
```

The run is bounded by the in-app watchdog (`--seconds`, default 120 s) and by
the nxlink host timeout. The watchdog requests the normal Runtime quit path and
only forces process exit after a 5 s grace, logging `SHUTDOWN: forced` and
`APP_EXIT=forced`. A forced exit is **not** evidence for stage H (clean
shutdown).

## 4. Evidence collection

1. Live nxlink stdout/stderr (`out/hil/runs/<id>/`).
2. Durable `sdmc:/switch/sssvnx-game/boot.log` via the HIL read path.
3. Post-exit HOME capture (fresh screenshot, not in-app capture).
4. If the app crashed: `switch_hil.py crash` and symbolization with the matching
   ELF (`aarch64-none-elf-addr2line`).
5. Re-hash the on-card NRO after the run.

The in-app screen is not capturable (`0xe0ce`); a physical observation must be
recorded by a human if one is made, with its actual duration.

## 5. Cleanup and console restoration

- `switch_hil.py clear` after every run, including failures.
- Close a hung app via HOME → X → A; reboot only through the authorized
  recovery path if the console is unresponsive.
- Verify the netloader is ready again with a bounded nxlink transaction, not a
  raw TCP probe.
- Record `deployment_method = nxlink`, input cleanup and final foreground state.

## 6. Failure classification

| Symptom | First check |
|---|---|
| NRO upload stalls | netloader state; restart Sphaira; never probe 28280 raw |
| No `native-entry` | NRO launch/hbmenu; crash report |
| `rom-missing` / `rom-invalid` | `/switch/sssvnx-game/rom.z64` hash and size |
| Allocation failure | heap size, `svcGetInfo` log line, free memory |
| Renderer setup failure | adapter log, NVK load, swapchain |
| No VI within 60 s | gfx thread state; renderer setup result |
| Entrypoint not reached | last stage; crash report; thread scheduling |
| Microcode not found | task ucode/data hash; RT64 GBI table |
| Watchdog forced exit | expected if the game loops; not a stage H pass |
