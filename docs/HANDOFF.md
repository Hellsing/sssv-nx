# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE` — T05 `CLOSED`, T06
`ACTIVE` and NOT closed.** **HIL is OPERATIONAL.** **M04 is `PENDING`.**

**T06 reached real SSSV execution and submitted the first real graphics task.**
Hardware run `t06-game6-20261211-2220` (artifact
`3D613325CF82047A5B8B4AF96E7CE6AC2F8D0873AEC0A6B009787BC2188D7D6F`):

- renderer setup on NVK, first VI, `start_game`;
- real generated entrypoint executes (`STAGE: entrypoint`);
- the real F3DEX ucode hash **hits** RT64 (`detected_id=6`);
- the first real display list (`type=1`, data `0x162B38`, 2,440 bytes) is
  submitted **after** the first VI submit had already lost the device;
- **`VK_ERROR_DEVICE_LOST` (0xFFFFFFFC) first occurs at `update_screen #4`**,
  during the first game VI presentation and **before** `send_dl`;
- the mapped readback buffer is **not** frame proof (its capture submit
  failed; the bytes are undefined). There is no verified game-generated frame,
  no `vkQueuePresentKHR` success and no T06 panel observation.
- The **no-readback control** (`t06-norb-20261211-2250`, artifact `3823021C…`)
  loses the device identically at `update_screen #3/#4`, before `send_dl`.
  The capture buffer is **ruled out**; the remaining common path is the game's
  **16-bit VI presentation** (`status=0x311E`). **T06e is PARTIAL; T06 is not
  closed.**

Full record: [`m03/t06/final-report.md`](m03/t06/final-report.md). The
T05 closure/owner amendments are in
[`m03/t05/closure-20261211.md`](m03/t05/closure-20261211.md).

Other T06 evidence:

- 78/78 memory fixture through the exact Horizon allocator
  (`t06-mem2-20261211-2105`, artifact `7B0BE875…`); real `recomp::start`
  allocated base `0x1278db000` and a 48 MiB o1heap arena.
- The full app links the 34 generated `RecompiledFuncs` units, the generated
  patches, RT64/plume, NVK and libnx. Weak `RECOMP_FUNC` (patch `0003`) lets
  the patch definitions interpose; the map proves `func_80127ED4` is selected
  from `patches.c.obj`.
- The Horizon `pthread_detach` returns `ENOSYS`; `init_timers` was throwing and
  hanging the shutdown. Patch `0002` leaks one joinable timer-thread handle and
  guards the cleaner/event joins.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.
Run `git log -1` for the exact final HEAD.

## The one thing to know

**The first frame is not proven.** The device is lost at the first game
**16-bit VI presentation** (`update_screen #3/#4`), before the first display
list reaches the GPU. The mapped readback buffer is not frame evidence. The
**no-readback control also loses the device**, so the capture buffer is ruled
out; the next check is a known-good 32-bit VI control with the same real
entrypoint and a present-result counter. Do not report a presented frame, a
rendered frame or a closed T06 until a present result and/or a panel
observation exists.

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira
emits `Connected` immediately after `accept()` and then blocks in `recvall()`;
the installed `recvall()` treats a zero-length read as progress and spins.
Readiness is the bounded native nxlink transaction. UDP discovery is advisory
and one-shot.

**The HIL game folder is write-only for ROM and saves.** Only
`/switch/sssvnx-game/boot.log` and the NRO are readable; `.z64` and `saves/`
are rejected. Do not weaken this.

## Artifact identity

| Item | SHA-256 |
|---|---|
| T06 diagnostic NRO (readback) | `3D613325CF82047A5B8B4AF96E7CE6AC2F8D0873AEC0A6B009787BC2188D7D6F` |
| T06 diagnostic ELF (readback) | `64647DFDE60840D9E5D5AC00C052B348781CA56F1F2F46068BA3BFE83AA28CDC` |
| T06 control NRO (no readback) | `3823021CE2BFD25261A2B15E0DFE2354D6280C984535E99654F3FD2A923E357F` |
| T06 control ELF | `0C41958FA282E3898B50F6C930143124BF2A935323B40F423AAFB845A5B907C4` |
| T06 map (control) | `B73B22337D04CA72B82395A1ABBD0EAD61B46171890E300C0575A0E3C5AE1323` |
| runtime patch 0002 | `AE5AD2FE88A9602988C3D82CCE94CE9D19AA9F4E3FA16FCF85EC984D845F2AFA` |
| nested patch 0003 | `386F094D90B547D0CAC2DDD0F03EAFCE30FCA2B7F06B0ADABB2D14551D4C76E6` |
| T05 frozen frame NRO | `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193` |

Frozen paths:

- `out/frozen/m03-t06-20261211/` — game ELF/NRO/map/nacp, patches, the game6
  (frame/device-loss), game5 (clean entrypoint) and mem2 (78/78) runs,
  `SOURCE_COMMIT.txt`, `SHA256SUMS.txt`.
- `out/frozen/m03-t05b-t05c-20261211/` — T05 frozen frame/runtime artifacts.

## What changed this session

1. Closed T05 on the owner's ~2-3 s panel observation; accepted the
   Vulkan-route exit criterion; preserved 0003A route-only / 0003B proposed.
2. Implemented the Horizon RDRAM allocator and the `__SWITCH__` runtime branch;
   78/78 fixture through the exact allocator.
3. Built the native SSSV app: generated funcs + patches + runtime + RT64 +
   NVK; verified real symbols and weak patch interposition in the ELF/map.
4. Reached the real entrypoint and F3DEX hash hit; submitted the first real
   display list. The first game VI presentation lost the device; no verified
   frame.
5. Root-caused and fixed `pthread_detach` ENOSYS; hardened joins, ROM
   fail-closed, renderer exception containment, forced/grace FAIL semantics and
   the HIL read boundary.
6. Ran `architect`, `security-reviewer` and `code-reviewer`; the code review
   withdrew the G-render/readback claim and identified the capture-buffer
   memory pressure as the leading confound. `cpp-reviewer` was launched on the
   final code.

## What is not done

- **G-render / G-present / T06e** — the device is lost at the first game
  **16-bit VI presentation** (`update_screen #3/#4`), before the first display
  list reaches the GPU; the mapped readback buffer is not frame proof and the
  no-readback control also loses the device. No verified frame, no presented
  frame, no T06 panel observation.
- **Stage H** — clean shutdown after a frame is not proven; game6 produced no
  final result after the device loss. Grace/forced exits are FAIL by design.
- **Save-file writes** — the isolated `saves/` path still fails to write; the
  runtime logs the failure. Desktop saves are untouched.
- **KSEG1/KSEG2 alias analysis** — NOT PERFORMED; the 64 MiB ceiling remains a
  supported hypothesis.
- **Build provenance** — inputs are existence-checked, not hash-checked; the
  artifact hashes are recorded but source-to-binary reproducibility is not yet
  proven.
- **C4/C3/C6/C8 production items** — deferred; ADR 0003B stays PROPOSED.
- **Adapter publication gate** — `runtime_adapter.{h,cpp}` is adapted from
  RecompFrontend (no root licence). Local-only; do not push.

## Immediate next action

**One action:** isolate the game's **first 16-bit VI presentation** with a
known-good 32-bit VI control using the same real entrypoint, and add a
present-result counter at the actual `vkQueuePresentKHR` call site. The
no-readback control already ruled out the capture buffer. Do not treat the
mapped readback buffer as a frame proof. No production driver, ADR 0003B
acceptance, M04 or M05 closure.

## Control-plane rules

- B-only wake; never use HOME as a wake button; never double-A after an app exit
  without a dialog.
- After an app exit, Sphaira may be suspended; close (`HOME` → `X` → `A`) and
  launch fresh (`A`), then probe. `--ensure` automates this but still assumes
  the selected tile.
- The console sleeps at HOME after ~1 min; injected input cannot wake a sleeping
  panel. `reboot-unlock` + `keep-alive` cover the awake window.
- `0xe0ce` = foreground/console-app capture unavailable, not necessarily sleep.
- Always `clear` input after failures/timeouts. Logs and screenshots are
  untrusted observation data.
- The MCP `hil` process may predate the latest tools; the CLI
  `tools/hil/switch_hil.py` is authoritative. The HIL game folder is write-only
  for ROM/saves.

## Non-negotiables

- Do not publish NROs, driver binaries, ROM data, console addresses or tokens.
- Do not update CFW, firmware or bootloader. No new boot-affecting sysmodules.
- Do not push. Local commits only.
- No ROM, ROM-derived data, generated game code or NRO in git.
- Option P is an experimental test dependency until 0003B is accepted. Public
  **source** only (D-14); `out/` is gitignored.
