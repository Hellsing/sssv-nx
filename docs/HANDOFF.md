# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE` — T05 `CLOSED` 2026-12-11,
T06 `ACTIVE`.** **HIL is OPERATIONAL.**

- **T05 is closed as a renderer-feasibility task.** The C7 physical-panel
  predicate was satisfied by the owner's observation of the frozen textured
  artifact `AC0742F5…` (`--textured --frames=1`) in run
  `t05c-panel-observe-20261211-2032`: `RESULT: PASS checks=33 failures=0`,
  on-card SHA-256 matching the local artifact, clean exit. The owner reports
  the four-colour pattern for **approximately 2–3 seconds**. The C7 criterion
  is observation-based, not duration-based, so **no duration waiver was
  required**; the observation is not inflated to ten seconds. In-app capture
  returned `0xe0ce`; **no screenshot or video of the observed frame exists**.
  Correlation is artifact identity + workload + documented pattern.
- **Full closure record:** [`m03/t05/closure-20261211.md`](m03/t05/closure-20261211.md).
  It lists C1–C8 disposition, owner decisions T05-D1..D12, the accepted
  Vulkan-route exit-criterion amendment, and every deferred/untested item.
- **ADR 0003A remains accepted route-only. ADR 0003B remains PROPOSED.**
  Option P is confirmed as the hash-pinned **experimental** integration driver.
  Order-B resource lifetime is accepted for the experimental integration; the
  historical order-A hang is not required to be reproduced. Production driver
  provenance, deterministic rebuild, production pipeline cache and release
  authorization are deferred to explicit later gates.
- **T06 is active with an owner-authorized scope amendment (T06-D1..D4):** an
  integration smoke test of the real natively recompiled SSSV is permitted
  inside M03-T06 even though the roadmap placed execution in M04. M04 remains
  `PENDING` and is not closed by this work.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.
Run `git log -1` for the exact final HEAD.

## The one thing to know

**Never open a raw TCP connection to 28280 as a readiness probe.** Sphaira emits
`Connected` immediately after `accept()` and then blocks in `recvall()`; the
installed `recvall()` treats a zero-length read (peer close) as progress and
spins forever. Readiness is the bounded native nxlink transaction. The UDP
discovery (`nxboot` → `bootnx` on 28771) is **advisory and one-shot**.

`tools/hil/switch_hil.py nxlink-run ... --ensure` is the routine bring-up. It is
bounded, clears input in `finally`, caps HOME at one press, and requires a
non-black capture before X/A. It still assumes the selected HOME tile is
Sphaira; it is not tile identification.

The HIL MCP host config lives at `out/hil/secrets/hil-config.json` (host-only,
gitignored). If `switch_status` reports "Switch address not configured", the
config was not restored on this host; use the CLI or ask the owner for the
address. **Do not write the console address into tracked docs.**

## Artifact identity

| Item | SHA-256 |
|---|---|
| C7 frozen frame NRO | `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193` |
| final runtime NRO (T05b) | `8998809B08947A54EE80DB72268F7E1057A2100931CF918E9CFDDF604775CF8E` |
| platform patch | `4DA2F3161CA1EFFD56742091D0ECA4A9B72DAF7ECD3EF2B0576D288034D5226E` |
| corrected decode SPIR-V | `8D153E665A868B57CB9FF0B927A22AEA56FBF2E69C354FFED9FDA1028CB68BED` |

Frozen paths:

- `out/frozen/m03-t05b-t05c-20261211/` — final frame/runtime NRO/ELF/map,
  patch, stage manifest, CMake cache, SHA256SUMS and the eight run directories.
- `out/frozen/m03-t05b-acceptance-20261211/` — previous T05b 3/10/100/textured
  and C6 runs (historical).
- `out/frozen/m03-t05b-20261211-rt64frame/` — historical two-frame artifact.

The fill-only NRO `CC0E8248…` remains lost.

## What changed this session

1. Closed T05: wrote the closure record, recorded the owner's ~2–3 s panel
   observation against run `t05c-panel-observe-20261211-2032` and artifact
   `AC0742F5…`, and documented the capture/evidence limitations.
2. Accepted the Vulkan-route exit-criterion amendment in the M03 milestone and
   index; recorded C1–C8 disposition and every deferral.
3. Activated T06 (T06a–T06e) under the owner-authorized integration-smoke scope
   amendment; M04 stays PENDING.

## What is not done

- **T06a** — Horizon RDRAM allocation is not implemented. The pinned
  `recomp.cpp:855` still uses the failing POSIX `mmap` shim. The plan is a
  `__SWITCH__` branch: 64 MiB physically backed and zeroed (`aligned_alloc`),
  runtime floor 16 MiB (`0x81000000`), ~48 MiB o1heap arena, 128 MiB only with
  evidence. The desktop guard region cannot be preserved; document and add
  targeted diagnostics.
- **T06b** — the full application has not been linked. The 37 generated
  `RecompiledFuncs/*.c`, `patches_bin.h`, RSP support, RT64/plume, volk and
  Option P NVK are not yet in one ARM64 target.
- **T06c/T06d** — the native bootstrap and real entrypoint have not been run.
  `runtime_adapter.cpp` is still the T05b experiment, local-only pending a
  licensing decision.
- **T06e** — no real game graphics task or frame has been reached.
- **Deferred:** C4 production driver/provenance; C3 production cache; C5
  order-A; C6 YUV/32-bit non-RGBA; C8 clocks/full microcode content; full M04
  runtime bring-up.
- **Licensing (public-push gate)** — `runtime_adapter.cpp` is adapted from
  `RecompFrontend` (`recompui/src/renderer/rt64_render_context.cpp`), whose
  repository has no root licence file. The commits are local; **do not push
  this file publicly** until the owner records a licence decision or the
  adapter is rewritten clean-room. The platform hardware evidence is unaffected.
- **Build hardening** — fail closed on a dirty RT64 tree/unexpected files, pin
  DXC/NVK/55 shader hashes, `-ffile-prefix-map`.
- **Readback hardening** — noncoherent readback memory is still not handled
  explicitly; the readback extent fails closed on a mismatch.
- **HIL `--ensure`** — still assumes the selected HOME tile is Sphaira.

## Immediate next action

**One action:** T06a — implement the `__SWITCH__` allocation/release branch in
the pinned `recomp::start` (patch recorded under `docs/m03/patches/`), then
exercise it through real `recomp::start()` execution and verify allocation,
zero-initialisation, guest/host translation, heap initialisation, renderer/RSP
sharing, failure handling and matching deallocation. No production driver, no
ADR 0003B acceptance, no gameplay scope.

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
  `tools/hil/switch_hil.py` is authoritative.

## Non-negotiables

- Do not publish NROs, driver binaries, ROM data, console addresses or tokens.
- Do not update CFW, firmware or bootloader. No new boot-affecting sysmodules.
- Do not push. Local commits only.
- No ROM, ROM-derived data, generated game code or NRO in git.
- Option P is an experimental test dependency until 0003B is accepted. Public
  **source** only (D-14); `out/` is gitignored.
