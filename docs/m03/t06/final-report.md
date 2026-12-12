# T06 - native SSSV integration: final report (2026-12-11)

- **Status:** T06 is **not closed** in this historical record. Stages B-E are proven on hardware. The
  first real game graphics task was **submitted**, but the Vulkan device was
  lost during the first VI presentation **before** the task reached the GPU;
  GPU execution and presentation are **NOT proven**. There is no verified
  game-generated frame and no T06 panel observation. M04 remains `PENDING`.
- **Continuation status (2026-12-12): T06 COMPLETE for the official A-H matrix.**
  The first-frame blocker was the pre-game dummy workload fill, not the game's
  16-bit VI. Replacing the desktop frontend's dummy fill with the reference
  Switch port's empty implementation removed the reproducible
  `VK_ERROR_DEVICE_LOST`. The game then processed **428-1297 real F3DEX display
  lists per run**, presented **569/569** and **1181/1181** VIs with
  `VK_SUCCESS`. The panel-observed artifact `2C2A4CA2…` completed **three
  same-artifact 120 s runs** with `SHUTDOWN: clean` / `APP_EXIT=clean`; the
  final fixed-source artifact `F14EEB73...` completed **four same-artifact 120 s runs** with the same markers. The owner observed native game rendering on
  the physical panel in run `t06-panel-observe-20261212-2212` (artifact
  `2C2A4CA2…`); the owner confirmed the **same behavior** on the final fixed-source artifact `F14EEB73...` in run `t06-final2-panel2-20261212`. The rendering path is unchanged between the two artifacts (only diagnostic readback teardown,
  parser and trace caps changed). The save-write failure remains a separate
  open persistence issue (`failures=1`, `RESULT: FAIL`) and is **not** claimed
  fixed. Readback is not used as evidence: the 3.52 MiB buffer hung
  `Application::end()` and mapped zero bytes. M04 remains `PENDING`. Full
  continuation record: §21.
- **Post-consolidation update (2026-12-12):** the save-write failure is fixed
  and verified in the separate persistence task; see §22 and
  [`persistence.md`](persistence.md). The §21 statements remain the historical
  record of the 2026-12-12 continuation. The final persistence artifact is
  `7D754719...`; the T06 A-H matrix is unchanged. M04 remains `PENDING`.
- **Starting HEAD:** `fea53682a4fcf6a6b252c5576a17489c1f9e13a8`.
- **Continuation starting HEAD:** `2b9ef5096bef6074febc6f9fab48aba7ff1ea6fb`.
- **Continuation source commit:** `2524b98cdb5a981736613720e3d07b74a1b5a9ef`; the docs commit that adds this continuation follows.
- **Final code HEAD for the hardware artifact:** `ff94a90` (the control build
  with the C++ lifetime fixes); the earlier diagnostic frame/device-loss build
  is `11c4e5a`. The docs commit that adds this report follows.
- **Frozen evidence:** `out/frozen/m03-t06-20261211/` (historical) and
  `out/frozen/m03-t06-20261212/` (continuation).
- **Related:** [T05 closure](../t05/closure-20261211.md) ·
  [memory design](rdram-allocation.md) · [build configuration](build-configuration.md) ·
  [run protocol](run-protocol.md) · [PROGRESS](../../PROGRESS.md)

---

## 1. HEAD and repository state

| Item | Value |
|---|---|
| Start | `fea5368` (T05c final evidence; tree clean) |
| T05 closure commit | `605cd30` |
| T06 link/bootstrap commit | `25cc9d9` |
| T06 entrypoint/frame commit | `11c4e5a` |
| Final docs commit | the commit that adds this file (recorded in PROGRESS/HANDOFF) |
| Branch / remote | `main`; `origin` is public, **nothing pushed** |
| ROM | local only, ignored; XXH3-64 `912a068aadb0d0c5` |

## 2. T05 closure and owner amendments

T05 was closed on 2026-12-11. Full record:
[`../t05/closure-20261211.md`](../t05/closure-20261211.md). In summary:

- C7 was satisfied by the owner's physical-panel observation of the frozen
  textured artifact `AC0742F5…` (`--textured --frames=1`, run
  `t05c-panel-observe-20261211-2032`, `PASS checks=33 failures=0`, on-card
  hash matching). The owner reported **approximately 2-3 seconds**; the
  observation is not inflated to ten seconds.
- The C7 criterion is an observation predicate, not a minimum-duration
  predicate, so **no duration waiver was required**. The shorter duration than
  the procedure's "~10 s exit window" is recorded as a note.
- In-app capture returned `0xe0ce`; there is **no screenshot or video** of the
  observed frame. Correlation is artifact identity + workload + documented
  pattern, with that limitation recorded.
- The Vulkan-route T05 exit-criterion amendment was **accepted**; deko3d/uam
  are superseded as the documented contingency.
- ADR 0003A remains **ACCEPTED route-only**; ADR 0003B remains **PROPOSED**.
- Option P is confirmed as the **experimental** driver; production
  provenance/reproducibility/release remain deferred.
- The specification-compliant order-B resource lifetime is accepted for the
  experimental integration; the historical order-A hang is not required to be
  reproduced (order-A remains NOT PERFORMED).
- Production pipeline-cache/performance work is deferred; C6 YUV/32-bit
  non-RGBA, C8 clocks/full microcode content and gameplay remain untested.
- T06 was opened under the owner-authorized integration-smoke scope
  (T06-D1..D4). It does not close M04.

## 3. Physical display observation record

| Field | Value |
|---|---|
| Artifact | `AC0742F5D0EE85DC23B81E90A82FD8368D92248CBD91F3275126BA2030EA7193` |
| Run | `t05c-panel-observe-20261211-2032` |
| Workload | `--textured --frames=1` |
| Result | `RESULT: PASS checks=33 failures=0`; clean exit |
| On-card hash | matches the local artifact |
| Observed output | four-colour test pattern (red/green/blue/white on black), physical display visible |
| Duration | **approximately 2-3 seconds** |
| Image evidence | **none**; in-app capture `0xe0ce`; post-exit HOME frame only |
| Correlation limits | no live run log/photo of the observation; artifact+workload+pattern identify the tested binary |

For T06, the owner additionally reported that the **earlier game runs** left
the panel black. No T06 frame has a named human panel observation, so no T06
panel claim is made in this historical section. The 2026-12-12 owner panel
observation is in §21.5. The mapped readback buffer in section 11 is **not**
frame evidence because its submit failed with the device.

## 4. ECC specialist invocations and actionable findings

| Specialist | Scope | Key findings applied |
|---|---|---|
| `architect` | T05 closure consistency, memory architecture, T06 boundaries | C7 status propagation (ADR/milestone/PROGRESS), T06/M04 wording, KSEG1 claim not evidenced, patch reproducibility, weak-symbol/T03 contradiction, missing unknown-ucode fallback, ROM fail-closed, forced-PASS semantics, experiments dependency, build provenance |
| `security-reviewer` | secrets, ROM path, memory safety, diagnostics, publication | HIL game folder was readable (ROM/saves); fixed to write-only with exact log/NRO reads. Adapter publication gate. Upload XXH3 identity. Run-ID injection. Forced-exit PASS. ROM size/stored-copy fail-closed. Patch notices. Pointer logging (accepted low-risk, local log). |
| `cpp-reviewer` | C++ memory/lifetime/threading | **Returned.** HIGH: RDRAM was released while the leaked timer thread could still dereference it → RDRAM is retained on Horizon until process exit; `ucode`/`ucode_data` were hashed before a bounds check → now rejected above 8 MiB; the capture buffer was destroyed before the present thread joined → destroyed after `Application::end()`; a failed `plume` buffer handle was unchecked → `VK_NULL_HANDLE` rejected; partial-init exceptions skipped `Application::end()` → now torn down; `FindRom` throwing filesystem calls → `error_code`; save failure and grace exits now count as failures. |
| `code-reviewer` | evidence integrity/failure handling | **Returned.** Found that the G-render/readback claim was unsupported: the device was lost at `update_screen #4` **before** the first `send_dl`, and the mapped buffer was an undefined copy. Also identified the 3.52 MiB capture buffer against 3.95 MiB free memory as the leading confound and the misleading `RESULT: PASS`/watchdog wording. All applied in this revision. |

Build-resolution work was performed directly in the main session (the
`cpp-build-resolver` workstream): the link-order/weak-symbol interposition,
the incomplete `DynamicLibrary` type, the `LiveRecompilerCodeHandle` vtable,
the mods API signature mismatches and the `plume_capture` include path were
resolved with evidence from the linker and the pinned headers.

Applied corrections from the reviews:

1. HIL `READ_PREFIXES` no longer includes `/switch/sssvnx-game/`; only
   `boot.log` and the NRO are readable. `.z64` and `saves/` are write-only.
   `hash_file` uses write-path approval (metadata only) so ROM upload can still
   be verified.
2. Forced watchdog exit is `RESULT: FAIL` and `_Exit(EXIT_FAILURE)`; a
   start failure logs `APP_EXIT=start-failed`, not clean.
3. `--run-id` is validated against `[A-Za-z0-9._-]{1,64}`.
4. ROM size is bounded (4 KiB..64 MiB); after `select_rom` the stored copy is
   re-checked with `check_all_stored_roms`/`is_rom_valid`; the pinned
   `wait_for_game_started` now fails closed if the stored ROM cannot be loaded.
5. `CreateRendererContext` catches construction exceptions and returns a
   failed context; the gfx thread always signals readiness.
6. The SSSV unknown-ucode F3DEX/S2D/S2DEX compatibility policy from the pinned
   desktop frontend is restored. On hardware the real ucode hash **hits**
   RT64's table (`detected_id=6`, F3DEX), so the fallback is not the active
   path.
7. ADR 0003A/0003B and the milestone carry explicit post-closure notes; the
   historical C7/PARTIAL rows are marked as history.
8. Patches 0002/0003 are UTF-8/LF with GPL-3.0 section 5(a) notices and pass
   `git apply --reverse --check` against the applied trees.
9. `switch/game` no longer depends on `switch/experiments` for the window,
   shader or memory fixture; those are re-homed under `switch/game/`.
10. The code-reviewer's evidence audit is applied: the G-render claim and the
   "rendered and read back" ordering are withdrawn; the device was lost at
   `update_screen #4` **before** the first `send_dl`; the mapped buffer is not
   a frame proof; the 3.52 MiB capture buffer against 3.95 MiB free memory was
   the leading hypothesis, **ruled out** by the no-readback control; game5's
   `RESULT: PASS` was a grace-triggered return, now `RESULT: FAIL grace=1`; the
   save-write failure now counts as a failure; the unknown-ucode fallback is
   prepared only on a hash miss.
11. The cpp-reviewer's lifetime findings are applied: RDRAM is retained on
   Horizon while the leaked timer thread exists; `ucode`/`ucode_data` are
   bounds-checked before hashing; the capture buffer is destroyed after
   `Application::end()`; the readback `VkBuffer` handle is validated; partial
   initialization calls `Application::end()`; **historical:** the capture
   buffer is now diagnostic-only and leaked rather than destroyed after
   `Application::end()` because the device allocator is already gone (see
   §21.6); `FindRom` uses `error_code`;
   the quit/current-game race is gated on Switch.

## 5. Native RDRAM implementation and invariants

Full record: [`rdram-allocation.md`](rdram-allocation.md). Recorded patch:
`docs/m03/patches/0002-n64modernruntime-switch-rdram.patch`
SHA-256 `39EBEB1CE84FFFF31A10352C68BA30B3FC0BE53C1F1159FE4BA56FAEC032A825`.

- `mem_size` is **64 MiB** under `__SWITCH__`; the desktop 512 MiB KSEG0 commit
  and 4 GiB `PROT_NONE` reservation are not reproduced.
- `recomp::start` calls `sssvnx_rdram_allocate(mem_size)`:
  `aligned_alloc(4096, 64 MiB)` + `memset(0)`, single allocation, exact-size
  check, `svcGetInfo` telemetry, matching `sssvnx_rdram_release`.
- Guest KSEG0 `0x80000000..0x83FFFFFF` maps to offsets `0..64 MiB`; the
  runtime floor is `0x81000000` (16 MiB); the o1heap arena is 48 MiB.
- PI handles/patch data at `0x80800000`/`0x80801000`; the initial 1 MiB boot
  DMA and the entrypoint region are within 8 MiB; the heap starts at 16 MiB.
- KSEG1/KSEG2 aliases are 512 MiB/1 GiB offsets and are outside the backing.
  No automated whole-program alias analysis is recorded; that claim is
  **NOT PERFORMED** and remains an open diagnostic risk. The documented
  fallback is 128 MiB, same layout, only with evidence.
- The desktop guard region cannot be preserved. Out-of-range guest accesses are
  not masked or silently truncated; targeted display-list bounds checks are
  added at the RT64 boundary.

## 6. Actual memory allocation and Runtime initialization

### 6.1 Memory fixture through the exact allocator

Run `t06-mem2-20261211-2105`, artifact
`7B0BE8759C389973C58A1951D47213D2FDD3E6442432E225A413AB102F0A6ACE`:

```text
[rdram] allocated base=0x3efe7d000 size=0x4000000 align=4096 zeroed=1
        total_mem=3343908864 used_mem=3339763712
[mem-probe] SUMMARY checks=78 failures=0
[mem-probe] RESULT: PASS
[rdram] released
MEMFIXTURE: PASS checks=78 failures=0
RESULT: PASS stage=memfixture checks=78 failures=0
```

The app-level 78/78 result is real. The cited nxlink log ends at `exiting ...`
and does **not** contain an `APP_EXIT` marker; the HIL record therefore says
`app_exit_clean: false` and `verdict: FAIL`. `APP_EXIT` was added to the
mem-probe mode after this run, but no later mem-probe run was performed, so the
clean-exit marker for the fixture is **NOT CAPTURED**. The 78/78 result is not
affected.

This is the exact T05a fixture (T0-T7, 383/23 capacity counts, 1000
alloc/free cycles) against the exact allocator the Runtime uses.

### 6.2 Allocation through real `recomp::start`

Run `t06-game6-20261211-2220`:

```text
[rdram] allocated base=0x1278db000 size=0x4000000 align=4096 zeroed=1
        total_mem=3343908864 used_mem=3339763712
Initializing recomp heap at offset 0x01000000 with size 0x03000000
```

The 48 MiB (`0x03000000`) o1heap arena is exactly the configured layout.

### 6.3 Horizon timer detach root cause

The first timer-fixed run (`t06-game2-20261211-2112`) failed on the game-start
thread with `Function not implemented` after renderer setup. Root cause:
newlib's `pthread_detach` on Horizon calls an unset
`__syscall_thread_detach` hook and returns `ENOSYS` (`0x58`). `init_timers`
called `std::thread::detach()` and threw. The runtime patch now leaks one
joinable timer-thread handle on `__SWITCH__` (the OS reclaims it at process
exit) and guards the cleaner/event joins with `joinable()`. This removed the
hang and allowed the real entrypoint to execute.

## 7. Full generated SSSV code compilation and linking

- The locally generated `RecompiledFuncs/*.c` (34 units + `lookup.cpp`),
  `RecompiledPatches/patches.c` + `patches_bin.c`, the game-side sources
  (`register_overlays`, `register_patches`, `recomp_api`,
  `trophy_collision_patch`, `sssv_log`, `rsp/aspMain`) and the pinned runtime
  were compiled with devkitA64 GCC 16.1.0.
- `RECOMP_FUNC` is weak on `__SWITCH__` (patch `0003`,
  SHA-256 `386F094D90B547D0CAC2DDD0F03EAFCE30FCA2B7F06B0ADABB2D14551D4C76E6`)
  so the recompiled patch definitions interpose on the base functions, as the
  clang desktop build does.
- The patch archive is linked **before** the base archive. The map proves the
  selection: `func_80127ED4` at `0x4a8f0` and `clear_depth_buffer` at `0x4abb0`
  come from `game/libsssvnx_game_patches.a(patches.c.obj)`; the base weak
  definitions in `funcs_*.c` are discarded.
- Real symbols in the final ARM64 ELF: `recomp_entrypoint` (W), `func_80125950`,
  `get_entrypoint_address`, `recomp::start`, `sssvnx::SwitchRT64Context`,
  `sssvnx_rdram_allocate`/`sssvnx_rdram_release`.
- The final link contains `libsssvnx_game_funcs.a`, `libsssvnx_game_patches.a`,
  `libsssvnx_game_rt64.a`, `libsssvnx_librecomp.a`, `libsssvnx_ultramodern.a`,
  `libvulkan.a` (Option P, absolute path) and `libnx.a`.

## 8. Native NRO and artifact identity

| Item | Value |
|---|---|
| Diagnostic build (readback) ELF | `64647DFDE60840D9E5D5AC00C052B348781CA56F1F2F46068BA3BFE83AA28CDC` (134,266,960 B) |
| Diagnostic build NRO | `3D613325CF82047A5B8B4AF96E7CE6AC2F8D0873AEC0A6B009787BC2188D7D6F` (18,948,152 B) |
| Control build (no readback) ELF | `0C41958FA282E3898B50F6C930143124BF2A935323B40F423AAFB845A5B907C4` |
| Control build NRO | `3823021CE2BFD25261A2B15E0DFE2354D6280C984535E99654F3FD2A923E357F` |
| Diagnostic map | `F581E2CB85296F0DEAC6B056666C5BE27FFA0DBBEDB669A914EDE5B8743C5E81` |
| Control map | `B73B22337D04CA72B82395A1ABBD0EAD61B46171890E300C0575A0E3C5AE1323` |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |
| Build ID | `t06-native-1` |
| Launch mode | Application (`AppletType_Application`), title override |
| Deployment | native `nxlink`, on-card hash re-verified |

The on-card NRO hash matched the local hash in every run
(`t06-mem2`, `t06-game2..6`).

## 9. Actual game entrypoint execution

Run `t06-game6-20261211-2220`:

```text
STAGE: renderer-ready
STAGE: gfx-init
STAGE: first-vi
[runtime] first VI ready; starting the game
STAGE: start-game
[runtime] start_game returned
Initializing recomp heap at offset 0x01000000 with size 0x03000000
STAGE: entrypoint
STAGE: entrypoint-return
```

The Runtime calls the generated `recomp_entrypoint` through the instrumented
wrapper; the wrapper logs immediately before the real call. The entrypoint
returns after spawning the game's own Runtime threads; the game continues on
them. This is real recompiled SSSV code, not a stub or a synthetic callback.

## 10. Game-thread and Runtime event progression

| Milestone | Evidence |
|---|---|
| Applet / native entry | `STAGE: native-entry`, applet type 0 (Application) |
| ROM registration/validation | `select_rom` Good; stored copy verified; XXH3 `912A068AADB0D0C5` |
| `recomp::start` entry | `STAGE: recomp-start` |
| RDRAM allocation | base `0x1278db000`, 64 MiB, zeroed |
| Renderer construction/setup | NVK device `NVIDIA Tegra X1 (NVK gm20b)`, VI 1280x720, setup result 0 |
| Gfx init | `STAGE: gfx-init` |
| First VI | `STAGE: first-vi` |
| `start_game` | `STAGE: start-game`, returned |
| Recomp heap | 16 MiB offset, 48 MiB |
| Entrypoint | `STAGE: entrypoint` / `entrypoint-return` |
| VI updates | 5 logged: origin `0x700280`/`0x725A80`, width 320, status `0x311E` |
| First graphics task | `STAGE: first-send-dl`, `send_dl type=1` (submitted **after** the device was already lost) |
| Microcode | hash hit, `detected_id=6` (F3DEX) |
| First failure | `vkQueueSubmit` `VK_ERROR_DEVICE_LOST` at `update_screen #4`, before the first `send_dl` |
| Readback buffer | mapped but its copy submit failed; **not frame proof** |

## 11. Game-generated graphics task, microcode and frame

### 11.1 Task submission (after the device was already lost)

```text
[renderer] update_screen #4 ...        <- first vkQueueSubmit DEVICE_LOST here
[renderer] send_dl type=1 ucode=0014F1D0 ucode_data=0015D710
           data=00162B38 size=2440
[renderer] ucode detection=hit detected_id=6
[ucode] unknown-ucode compatibility fallback -> F3DEX
```

- `type=1` is `M_GFXTASK`; the display list is 2,440 bytes at physical
  `0x162B38` (inside the 8 MiB RDRAM).
- The real ucode image matched RT64's hash table: `GBIUCode` value 6 =
  **F3DEX**. The fallback log is the old build's unconditional Unknown-slot
  preparation; the hit path used the detected F3DEX GBI. The corrected build
  only prepares the fallback on a miss and says so.
- The task passed the CPU-side bounds check. `processDisplayLists` is a
  CPU-side parse/queue call; its return does **not** prove GPU submission or
  execution. The queue submits in this run were already failing.

### 11.2 The mapped readback buffer is not a frame proof

The run armed the local readback hook after the first task and later mapped the
buffer. The historical log line is:

```text
FRAME: attempt=1 readback=1 nonblack=643734 total=921600 channel_sum=176992765
```

This line is **withdrawn as frame evidence**. The device was lost before the
first `send_dl`; the capture copy was recorded into a command list whose
submit failed. `presentQueue->waitForIdle()` returned and the buffer mapped,
but the bytes are an undefined/unwritten buffer, not a completed GPU readback.
The non-black count cannot be used to claim rendered content. The corrected
build only sets `recorded` on a successful `CaptureFramebufferColor`, logs
`FRAME: buffer-map=0 copy=failed` otherwise, and labels a map
`copy=unproven` rather than `readback=1`.

### 11.3 Earliest blocker

The same run repeatedly logs:

```text
vkQueueSubmit failed with error code 0xFFFFFFFC.
vkWaitForFences failed with error code 0xFFFFFFFC.
vkGetQueryPoolResults failed with error code 0xFFFFFFFC.
```

`0xFFFFFFFC` is `VK_ERROR_DEVICE_LOST` (-4). The **last successful milestone**
is `STAGE: entrypoint-return` plus VI register snapshots `update_screen #1-#4`;
the **first failure** is `vkQueueSubmit` at `update_screen #4`, during the
first game VI presentation, **before** the first `send_dl`. The run produced no
`RESULT:` line and no panel observation; the post-exit capture is HOME.

At allocation, `svcGetInfo` reported only **4,145,152 B (3.95 MiB) free**; the
readback buffer was **3,686,400 B (3.52 MiB)**, so memory pressure was a
leading hypothesis. The control below rules it out.

> **The first game VI presentation path loses the Vulkan device before the
> first real display list reaches the GPU.**

### 11.4 No-readback control (capture-buffer confound ruled out)

A follow-up control run removed the capture buffer and hook entirely:
`t06-norb-20261211-2250`, artifact
`3823021CE2BFD25261A2B15E0DFE2354D6280C984535E99654F3FD2A923E357F`,
`--no-readback`. It logs `frame-attempt readback buffer unavailable/disabled`
and then the **same** `vkQueueSubmit`/`vkWaitForFences`
`VK_ERROR_DEVICE_LOST` at `update_screen #3/#4`, again **before**
`STAGE: first-send-dl`.

This rules out the 3.52 MiB capture buffer as the necessary cause. The
remaining common path is the game's **first 16-bit VI presentation**
(`VI_STATUS_REG=0x311E`, origin `0x700280`/`0x725A80`, width 320). The earlier
game5 run had the same VI registers and no Vulkan errors, so the device loss is
not deterministic across all runs; the control shows it is not the readback
buffer. The next check must isolate the VI path (e.g., a known-good 32-bit VI
control with the same game entrypoint) and add a present-result counter.

## 12. First game-frame result

| Predicate | Result |
|---|---|
| Real game graphics-task submission to RT64 | **PARTIAL** — the `M_GFXTASK` reached `send_dl` (`type=1`, data `0x162B38`, 2,440 B) **after** the first VI submit had already lost the device |
| Real microcode identification | **PASS** (hash hit, F3DEX / id 6) |
| Display-list CPU-side processing | **PARTIAL** — `processDisplayLists` was called and no task-failure was logged; GPU submission is not proven |
| RT64 workload submission | **NOT PROVEN** — queue submits were failing with `VK_ERROR_DEVICE_LOST` |
| GPU execution | **NOT PROVEN** |
| Swapchain readback | **NOT PROVEN** — buffer mapped but the capture submit failed; bytes undefined |
| `vkQueuePresentKHR` success | **FAILING** (`VK_ERROR_DEVICE_LOST`) |
| Physical panel observation | **NOT PERFORMED** for T06; earlier runs reported black |
| Desktop-baseline visual comparison | **NOT PERFORMED** (M05) |

## 13. Desktop baseline comparison

The M02 desktop build reaches the title screen. T06 did **not** compare the
first frame against it: no presented frame was captured, and renderer
correctness comparison is M05. No visual-equivalence claim is made.

## 14. Native Tooling Ledger

| Tool | Use |
|---|---|
| CMake + Ninja (VS18) | configure/build `out/t06-build` |
| devkitA64 GCC 16.1.0 / libnx 4.12.0 | ARM64 compile/link |
| `elf2nro`, `nacptool` | NRO packaging |
| `nxlink` | NRO upload, launch, live log |
| restricted HIL CLI (`switch_hil.py`) | status, screenshot, input, recovery, log reads, crash listing |
| `aarch64-none-elf-readelf/nm/objdump` | ELF class, symbol presence, patch/base selection |
| `xxhsum -H3` | ROM identity `912a068aadb0d0c5` |
| pinned DXC + `gen_spirv_c.py` | corrected `TextureDecodeCS` |
| Option P NVK `libvulkan.a` | driver (`FF65A74B…737D26`) |
| `git apply --reverse --check` | patch reproducibility |

## 15. Temporary diagnostic substitutes and limits

| Substitute | Classification / limit |
|---|---|
| `--mem-probe` mode | Diagnostic-only fixture mode; does not execute the game |
| Watchdog + first-task grace | Bounded run control; a forced exit is FAIL and not stage H |
| Swapchain readback hook | Local diagnostic at the real draw site; not a renderer feature; the game6 copy submit failed, so the mapped bytes are **not** frame proof |
| Readback buffer memory | 3.52 MiB buffer against 3.95 MiB free; the no-readback control also lost the device, so this is **ruled out** as the necessary cause |
| Unknown-ucode F3DEX/S2D/S2DEX fallback | Game-specific compatibility policy from the pinned desktop frontend; the corrected build prepares it only on a hash miss |
| No audio | All audio callbacks null; audio output absent, not reported as success |
| No input | `get_connected_device_info` reports no controller; no fabricated buttons |
| Mods disabled | `ModContext` stubs fail closed; no `dlopen`/JIT; live recompiler no-op |
| Save write failure | Isolated `sdmc:/switch/sssvnx-game/saves/`; write currently fails and logs a message; desktop saves are untouched |
| Timer thread leak | `pthread_detach` is ENOSYS on Horizon; one joinable thread handle is intentionally leaked |
| Readback on the gfx thread | `presentQueue->waitForIdle()` after `updateScreen` returned, but the submit had already failed; the bounded-return claim is **NOT PROVEN** for a lost device |

## 16. Licensing and publication boundaries

- `switch/game/src/runtime_adapter.{h,cpp}` is adapted from RecompFrontend
  (`rt64_render_context.cpp`), whose root licence is unrecorded. It is
  **local-only**; do not push it until the owner records a licence decision or
  it is rewritten clean-room. The same gate applies to the T05b adapter.
- Patches `0002` and `0003` carry GPL-3.0 section 5(a) notices; the nested
  `N64Recomp` header patch is documented in `THIRD_PARTY_NOTICES.md` and
  `docs/licensing/position.md`.
- No ROM, ROM-derived data, generated game code, NRO, ELF, map, NVK archive or
  pipeline cache is committed. `out/` is ignored; the ROM is ignored.
- No push was made. Console address and credentials are not in tracked files
  or logs.

## 17. Frozen artifacts and local commits

`out/frozen/m03-t06-20261211/`:

- `sssvnx-game.elf` / `.nro` / `.map` / `.nacp`
- `0002-n64modernruntime-switch-rdram.patch`
- `0003-n64recomp-switch-weak-functions.patch`
- `runs/t06-game6-20261211-2220/` (device-loss diagnostic; the mapped buffer is not frame proof)
- `runs/t06-game5-20261211-2200/` (same VI/task, no readback buffer, zero VK errors; grace exit)
- `runs/t06-norb-20261211-2250/` (no-readback control; same device loss at the first VI presentation)
- `runs/t06-mem2-20261211-2105/` (78/78 memory fixture)
- `SOURCE_COMMIT.txt` and `SHA256SUMS.txt`

Commits: `605cd30` (T05 closure), `25cc9d9` (link/bootstrap),
`11c4e5a` (entrypoint + first frame), plus the docs commit that adds this
report. All commits are local.

## 18. Input/process cleanup and final console state

- Every HIL run cleared input in its `finally` path; the stalled game2
  transaction was terminated by stopping its own `nxlink` process, followed by
  `clear` and `close-app` (HOME → X → A). The console returned to HOME.
- No held buttons, sticks or leaked `nxlink` processes remain; the netloader is
  restored through the bounded nxlink transaction.
- The final console state after game6 is recorded by the run's post-exit
  capture; the application was no longer foreground.

## 19. T06 acceptance matrix

> **Historical matrix (2026-12-11).** Superseded by §21.8, which records the
> 2026-12-12 continuation and the completed A-H result. This section is kept
> as the failure record.

| Stage | Predicate | Result | Evidence |
|---|---|---|---|
| A | T05 formally closed | **PASS** | closure record; owner observation |
| B | Native Runtime allocation integrated/executed | **PASS** | 78/78 fixture; `recomp::start` base `0x1278db000`; 48 MiB heap |
| C | Full link with real generated SSSV functions | **PASS** | ELF symbols; patch/base map selection; NVK/libnx in map |
| D | NRO starts, reaches Runtime init | **PASS** | renderer setup, gfx-init, first VI |
| E | Real game entrypoint executes | **PASS** | `STAGE: entrypoint`; generated functions run |
| F | Real game graphics task reaches RT64 | **PARTIAL** — `type=1`, data `0x162B38`, F3DEX hash hit; submitted **after** the first VI submit had lost the device; GPU execution not proven |
| G-render | First game frame rendered/read back | **FAIL / NOT PROVEN** — buffer mapped but capture submit failed; bytes undefined |
| G-present | First game frame presented on the panel | **FAIL / blocker** — `VK_ERROR_DEVICE_LOST`; no panel observation |
| H | Controlled shutdown + repeatability | **PARTIAL** — game5 returned under the first-task grace (not a natural clean shutdown); game6 produced no result after the device loss; forced exits are FAIL |

**T06 is not closed.** It is an integration smoke test that reached real game
code and submitted the first real graphics task; no verified frame or
presentation exists, and a clean post-frame shutdown is not proven. M04 is
still `PENDING`; M05 is the place for the desktop-baseline renderer comparison.

## 20. Exact next executable task

> **Historical next action (2026-12-11).** Superseded by §21.9; the 16-bit vs
> 32-bit control was not needed after the dummy-fill root cause was found.

**One action:** isolate the game's **first 16-bit VI presentation** with a
known-good 32-bit VI control using the same real entrypoint, and add a
present-result counter at the actual `vkQueuePresentKHR` call site (the T05b
probe pattern, gated off by default). The no-readback control already ruled out
the capture buffer; the first `vkQueueSubmit` failure is at `update_screen #4`,
before the first `send_dl`.

Decision rule:

- If the 32-bit VI control is stable and presents while the 16-bit game VI
  path loses the device, fix the 16-bit VI path (format/status, VI renderer
  pipeline, or the NVK format support) and re-test the real game.
- If both VI controls lose the device, tag the failing queue and caller; then
  test a minimal VI-only workload with the same framebuffer format against the
  verified T05b VI path.
- The FRAME/readback line must not be used as a frame proof until the capture
  submit and present result are both successful.

Only after a presented frame is recorded should T06e be marked PASS and a
post-frame clean shutdown (stage H) be attempted. No production driver,
ADR 0003B, M04 or M05 claim follows from this task.

---

## 21. Continuation 2026-12-12 - root-cause correction and first verified game frame

### 21.1 Starting state and controls

| Item | Value |
|---|---|
| Starting HEAD | `2b9ef5096bef6074febc6f9fab48aba7ff1ea6fb`; tree clean |
| Frozen no-readback control | `3823021CE2BFD25261A2B15E0DFE2354D6280C984535E99654F3FD2A923E357F` |
| Control reproduction | 3/3 failures: original `t06-norb-20261211-2250`, `t06-repro-norb-a-20261212`, `t06-repro-norb-b-20261212`; `vkQueueSubmit` `VK_ERROR_DEVICE_LOST` at `update_screen #3/#4` before `send_dl` |
| Rebuilt trace-off control | `B1427B68...` (`t06-notrace-a-20261212`) failed identically |
| Full trace build | `716BFD3D...` (`t06-trace-a-20261212`) passed to the first task |
| Counters-only trace | `8BDDC9C9...` (`t06-mask-none-a-20261212`) passed to grace |

The failure is reproducible for the frozen artifact. The trace build passing
with counters only (no log output) shows the failure is sensitive to timing or
code layout; the trace is a diagnostic, not the production fix. A
`workloadMutex` lock around the `updateScreen` framebuffer access was tested
(`1521F780...`, `t06-lock-a-20261212`) and did **not** fix the failure; it was
discarded.

### 21.2 Reference-first finding and correction

The dummy VI at `update_screen #1-#4` is the Runtime's own pre-game mode, not
the game's VI: status `0x311E`, origin `0x700280`/`0x725A80`, width 320,
`fbAddress` `0x700000`/`0x725800`, `fbSize` 320x240, 16-bit. The Runtime's
`DummyWorkloadAction` is queued before each `ScreenUpdateAction`
(`ultramodern/src/events.cpp`).

The pinned desktop frontend implements `send_dummy_workload` by filling a
320x240 RGBA16 framebuffer (`RecompFrontend/recompui/src/renderer/rt64_render_context.cpp`).
On Switch/NVK that fill creates overlapping 241-row framebuffers at
`0x700000`/`0x725800` and drives the framebuffer upload/present path before the
game owns the VI. The row count follows RT64's inclusive fill semantics:
`RDP::fillRect` forces `lry |= 3` for `G_CYC_FILL`/`G_CYC_COPY`
(`lib/rt64/src/hle/rt64_rdp.cpp`), so `240 << 2` becomes 241 rows; the two dummy
buffers are 0x25800 (153,600) bytes apart while the fill covers
320x241x2 = 154,240 bytes. The frozen control then loses the device at the
first pre-game dummy VI updates.

The reference Switch port leaves the dummy workload empty:
`1weell/RaceWave46-Switch`, branch `switch-port`, revision
`d55ef4b9691529d694fe7357a4e8508e1b4e204e`,
`src/rt64_renderer.cpp`, `RT64Context::send_dummy_workload`. The correction
adopts that empty implementation. The Runtime's dummy VI still presents the
RDRAM snapshot; the game's genuine VI and framebuffer path is untouched. The
accepted `F14EEB73...` ELF disassembles
`sssvnx::SwitchRT64Context::send_dummy_workload` as a single `ret` at
`0x17bb0` (`aarch64-none-elf-objdump -d`), confirming the correction is in the
artifact, not only in the source.

**Root-cause status:** the failing *trigger* is confirmed (the dummy fill); the
exact GPU fault address is not available (`VK_EXT_device_fault` is not exposed
by this NVK build), so the precise engine-level mechanism remains **partially
understood**. The correction is the smallest compatible reference behavior, not
a speculative workaround: without it the pre-game dummy VI updates are a
device-loss-contaminated path; with it the real game path runs and presents.

### 21.3 Game VI and framebuffer evidence

With the empty dummy, the game's own VI and framebuffers appear:

| Item | Observed |
|---|---|
| Game framebuffer addresses | `0x00000400`, `0x00025C00` in the present paths |
| Present path | `framebuffer`, 320x240, `siz=2` (16-bit), RGBA8 target |
| Real tasks | `send_dl type=1`, `ucode=0014F1D0`, `ucode_data=0015D710`, `data=00162B38`/`0019E728`, F3DEX `detected_id=6`, no fallback |
| Real task count | 428-1297 per run |

The VI trace shows a transition to `0x00013006` at the 96-update logging cap,
but that line still carries the dummy origin `0x00725A80`/`0x00725800`; it is
**not** cited as the final game VI state. The genuine game output evidence is
the `present-path=framebuffer` stream at `0x00000400`/`0x00025C00` with nonzero
workload IDs, plus the owner panel observation.

The 16-bit vs 32-bit controlled experiment from §20 was **not performed**: the
failure was established as the pre-game dummy fill, not the 16-bit format, and
the genuine 16-bit game path presented successfully. Constructing a synthetic
32-bit control would not strengthen the T06 result and was outside the smallest
necessary experiment.

### 21.4 Hardware results

| Run | Artifact | Configuration | Result |
|---|---|---|---|
| `t06-gamecounts-a-20261212` | `FFA1B1B3...` | trace build, counters only, no readback | 428 `send_dl`; **569/569 acquire/present success**; 0 device lost; clean |
| `t06-gamevi-a-20261212` | `C300E76C...` | trace build, full VI logging, no readback | 971 `send_dl`; **1181/1181 present success**; 0 device lost; clean |
| `t06-final-r1-20261212` | `2C2A4CA2...` | production, no readback, 120 s | 1250 `send_dl`; 0 Vulkan errors; `SHUTDOWN: clean`; `APP_EXIT=clean` |
| `t06-final-r2-20261212` | `2C2A4CA2...` | same | 1092 `send_dl`; 0 Vulkan errors; clean |
| `t06-panel-observe-20261212-2212` | `2C2A4CA2...` | same, owner observation | 1262 `send_dl`; 0 Vulkan errors; clean; **owner observed the game** |
| `t06-final2-r1-20261212` | `F14EEB73...` | final fixed source, no readback, 120 s | 1297 `send_dl`; 0 Vulkan errors; clean |
| `t06-final2-r2-20261212` | `F14EEB73...` | same | 1254 `send_dl`; 0 Vulkan errors; clean |
| `t06-final2-panel2-20261212` | `F14EEB73...` | same, owner confirmation | 1278 `send_dl`; 0 Vulkan errors; clean; **owner confirmed same behavior** |
| `t06-final2-panel-20261212` | `F14EEB73...` | same, not watched | 1295 `send_dl`; 0 Vulkan errors; clean; owner did not watch this run |

### 21.5 Owner physical-panel observation

Run `t06-panel-observe-20261212-2212`, artifact `2C2A4CA2...`, on-card hash
matched. Owner report (verbatim, 2026-12-12):

> It takes 25 seconds for the game rendering to start. There is "Controller not
> connected" info present after that at all times at the top of the video output.
> The rendering is slow, but I see no artefacts so far. If feels like an old PC
> running a game which it is not powerful enough to run it so it slows down and
> stutters a bit.

This is an owner observation of native game rendering on the physical panel. It
is associated with artifact `2C2A4CA2...`. The owner also watched the final fixed-source `F14EEB73...` in run `t06-final2-panel2-20261212` and reported: **"Same behavior as before reported by me."** The detailed description above therefore applies to both; the rendering path is unchanged between
the two artifacts (empty dummy and no readback in both; only diagnostic
readback teardown, parser and trace caps changed). It does **not** establish
pixel-perfect equivalence, frame rate, or GPU readback.
The "Controller not connected" text is the Runtime's input status, not a render
artifact. The slow/stuttering output is a performance observation, not a
correctness failure.

### 21.6 Readback and save-file limitations

Readback is **not** used as frame evidence. The 3.52 MiB readback buffer
(`1280x720x4`) exhausted the remaining system memory; the readback runs stopped
at `shutdown begin` with no `shutdown end` (a/b timed out, c produced no
`FRAME` line). Two maps returned all zeros (`nonblack=0`). A map moved after
`Application::end()` was never exercised and would dereference the destroyed
device; the final source removes that block and leaks the diagnostic buffer
instead of destroying it after the device. The no-readback path is the accepted
path; the owner panel observation is the rendering evidence.

The save-write failure remains: `saves/sssv.n64.us.1.0.bin` fails to write,
`failures=1`, and the app prints `RESULT: FAIL`. This is a separate persistence
issue. It is counted and not claimed fixed; it does not affect rendering or the
clean application exit.

### 21.7 Threading and memory

The Horizon `pthread_detach` `ENOSYS` workaround is unchanged: one joinable
timer-thread handle is intentionally leaked and RDRAM is retained until process
exit. The seven final 120 s runs (three `2C2A4CA2...`, four `F14EEB73...`)
returned through `recomp::start` and logged `SHUTDOWN: clean`; no use-after-free
was observed. KSEG1/KSEG2 alias analysis
remains **NOT PERFORMED**; the 64 MiB RDRAM layout is unchanged.

### 21.8 Continuation acceptance matrix

| Stage | Predicate | Result | Evidence |
|---|---|---|---|
| A | T05 formally closed | **PASS** | T05 closure record; owner observation |
| B | Native Runtime allocation integrated/executed | **PASS** | 78/78 fixture; real `recomp::start`; final artifact runs |
| C | Full link with real generated SSSV functions | **PASS** | ELF/map; 34 generated units; patches; NVK/libnx |
| D | NRO starts, reaches Runtime init | **PASS** | final runs; renderer setup/VI |
| E | Real game entrypoint executes | **PASS** | `STAGE: entrypoint`; game continues |
| F | Genuine game graphics task reaches RT64 | **PASS** | 428-1297 real `send_dl`, F3DEX `detected_id=6`, no fallback, after the fix no device loss |
| G-VI | Genuine game VI presentation | **PASS** | game framebuffers `0x400`/`0x25C00` in the present paths; the `569/569` and `1181/1181` presents were measured on the separate counter artifacts `FFA1B1B3...`/`C300E76C...`; owner panel on `2C2A4CA2...`/`F14EEB73...` |
| G-render | Genuine game-frame rendering | **PASS (panel-observed only)** | display lists processed and presented; the owner panel shows game rendering on `2C2A4CA2...` and confirms the same behavior on `F14EEB73...`; no GPU readback, frame capture or image (buffer unsafe) |
| G-present | Genuine game-frame presentation | **PASS** | actual `vkQueuePresentKHR` success on the counter artifacts; owner panel observation is the presentation evidence for `2C2A4CA2...` and `F14EEB73...`; no present counter was re-measured on those panel artifacts |
| H | Controlled shutdown + repeatability | **PASS** | seven runs (three `2C2A4CA2...`, four `F14EEB73...`), `SHUTDOWN: clean`, `APP_EXIT: clean`, `forced=0`, `grace=0`; the 120 s run-bound requested quit and the app returned naturally; save failure remains separate |

**T06 is COMPLETE for the official A-H matrix.** The save-file write failure
is an open persistence issue outside the rendering/shutdown predicates and is
**not** claimed fixed. G-render's evidence is the owner panel observation plus
the source-identical game VI path; the `569/569` and `1181/1181` presents belong
to the counter artifacts, not a GPU readback on the panel artifact. Readback
remains unavailable under the current memory budget. M04 remains `PENDING` at
the time of this continuation section; it was opened later on 2026-12-12 by the
owner's M03 acceptance (see §22.5 and the M03 milestone).

### 21.9 ECC specialist reviews

The mandated specialists were run against the continuation changes and
evidence. Their actionable findings were applied:

| Specialist | Key findings | Disposition |
|---|---|---|
| `architect` | The empty dummy is consistent with the Runtime VI contract and the reference port; it does not bypass the game's real 16-bit path. Residual risks: RT64's 241-row fill/overlap class remains for any adjacent fill, narrow 16-bit/120 s coverage, the 8 MiB display-list bound, and readback default-on. | Correction **accepted**. The 241-row RT64 behavior is not fixed generally; it is avoided for the pre-game dummy. The 8 MiB display-list bound is retained as a known check. |
| `cpp-reviewer` | **CRITICAL:** readback buffer destructor ran after `Application::end()` destroyed the device/allocator; the moved map was dead code and would be a UAF if activated; readback was default-on. **MEDIUM:** `presentQueue->presentId` cross-thread read; unbounded present/swapchain logging; `apply_trace_patch.py` default/arbitrary root. | Fixed: readback defaults **off**; the buffer is **leaked** rather than destroyed after the device; the dead map block is removed; the `presentId` read is removed; present/swapchain logs are capped; the patch script is removed. |
| `code-reviewer` | The tested artifact `2C2A4CA2...` was not the current source; the `--task-grace=0` parser had regressed to 15 s; stale ?3/?19/?20 and the `0x00013006` status association; `1294` came from an unfrozen run; readback wording and the owner-run association needed correction. | Fixed: `--task-grace=0` returns 0 again; final artifact `F14EEB73...` was rebuilt from the fixed source and run twice (1297/1254 tasks, 0 Vulkan errors, clean); docs now use the `present-path` game framebuffers, not `0x13006`; the task range is 428-1297 and the old 1294 count is withdrawn; ?3/?19/?20 are marked historical; the panel evidence is tied to `2C2A4CA2...` and the owner's non-observation of `F14EEB73...` is recorded. |
| `security-reviewer` | Readback/dead block (fixed); `apply_trace_patch.py` could write an arbitrary tree (removed); unbounded trace (fixed); frozen evidence contains the console LAN address and host paths; trace/stdout interleaving. | Boundary checks passed: no secrets, ROM, generated code, NRO/ELF/map or save data tracked; `out/` ignored; adapter remains local-only. The frozen evidence is local-only and will be redacted/warned before any publication. Trace interleaving is a diagnostic limitation only. |

The architect's residual risks and the code-reviewer's provenance findings are
recorded as open limitations below; they do not invalidate the tested A-H
result. The final `F14EEB73...` artifact was rebuilt after the fixes and run
twice; it was not re-reviewed by every specialist, but the changes are the
reviewers' requested minimal fixes.

### 21.10 Exact next executable task

**One action:** investigate the save-write failure in the isolated
`sdmc:/switch/sssvnx-game/saves/` path (open/`copy_file` semantics on Horizon)
and, if it is a newlib filesystem limitation, add the smallest verified
Switch-specific finalize path. Do not claim persistence until a save writes and
a reload reads back. This is a separate persistence task; T06's rendering and
shutdown evidence is complete.

---

## 22. Persistence consolidation (2026-12-12, separate owner-authorized task)

This section is an update, not a rewrite of the historical A-H matrix in
section 21.8. The save-write failure described there is now fixed and verified.

### 22.1 Starting point

| Item | Value |
|---|---|
| Starting HEAD | `39f6e391cd4979c7c511278029d93a14463e434e`; branch `main`; tree clean |
| Starting artifact | `F14EEB73...` (T06 rendering) |
| Scope | save finalization only; renderer, VI, driver, RDRAM, game code and accepted architecture unchanged |

### 22.2 Exact failure

The pinned Runtime writes the save buffer to `.temp` and then uses
`std::filesystem::copy_file` (primary -> `.bak`, temp -> primary).
The hardware diagnostic proved the actual first failure:

- `copy_file(src, dst, overwrite_existing)` returned `ec=17 "File exists"`
  and left the 8-byte destination **unchanged**;
- libnx 4.12.0 `fsdev_fstat` zeroes `struct stat` and leaves `st_dev`/`st_ino`
  at 0; libstdc++ `equiv_files` compares those fields, so distinct files are
  reported as the same and `copy_file` returns `EEXIST` before opening or
  copying;
- `chmod`/`fchmod` independently returned `errno=88` (ENOSYS); the `fchmod`
  call is real but is not reached before the `EEXIST` return;
- `fsFsRenameFile` with an existing destination returned `EEXIST` and left
  both files intact.

The reference ports' rename rotation is the compatible correction for both the
zero-inode equivalence check and the later `fchmod` incompatibility. The exact
toolchain and libnx evidence is in
[`persistence.md`](persistence.md) sections 1-2.

### 22.3 Production change

Patch `docs/m03/patches/0004-n64modernruntime-switch-save-finalize.patch`
(SHA-256 `E158A63E58A4349F961000E6C546D1F56E38C27C18DC334F45895DD4E18A7296`)
against `N64ModernRuntime` `ca568b6`:

- `__SWITCH__` finalize: verify the temp size, validate the primary before it
  replaces the backup, remove an existing backup only when the primary is
  complete, rotate by rename, restore on promotion failure, retain the temp on
  failure;
- `update_save_file`: check write, flush and close; pass the exact save-buffer
  size to finalize;
- `read_save_file`: retry the backup on a short primary read;
- saving thread: keep running until `join_saving_thread` and drain the last
  pending write after the game/event joins.

The desktop branch is unchanged by source inspection; the `expected_size`
default preserves `config.cpp`/`mods.cpp`. A desktop save/config smoke test was
**NOT PERFORMED** and is recorded as a residual risk. The host fixture
`tools/m03/t06/save_finalize_host.cpp` exercised the `__SWITCH__` branch
32/32 PASS, including the existing-backup removal, short-temp rejection,
invalid-primary preservation, absent-primary backup preservation and missing
temp.

### 22.4 Hardware evidence

Final artifact `t06-save-1`:
NRO `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B`,
ELF `515178861898176EB14099D6DC822607BB66A15BFC679B4EC55774E149A48DC4`,
map `C973FDD3CF7B7D1E33AA59A6B0C1B3A229059BBBE6EBACDF297BE851A60DB3FE`,
NACP `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6`.

| Run | Result |
|---|---|
| `t06-save-diag-first-20261211-2350` | Runtime persistence first/replacement/backup/short-primary/drain; `RESULT: PASS checks=23 failures=0`; HIL PASS |
| `t06-save-diag-verify-20261211-2353` | new process, same folder; loads payload C `DFB9495AF1FB86C2`; `RESULT: PASS checks=13 failures=0`; HIL PASS |
| `t06-save-game-r1-20261211-2355` | real game 120 s; creates a 512-byte save; `RESULT: PASS checks=10 failures=0`; HIL PASS |
| `t06-save-game-r2-20261211-2357` | same artifact repeat; loads the save, no new write; `RESULT: PASS checks=10 failures=0`; HIL PASS |

All four: `deployment_method=nxlink`, on-card NRO hash match, `APP_EXIT=clean`,
`forced=0`, `grace=0`, readback disabled. Frozen evidence:
`out/frozen/m03-t06-save-20261212/`; full record
[`persistence.md`](persistence.md) section 5.

### 22.5 T06 acceptance reconciliation

The official A-H matrix is **unchanged** and remains complete as recorded in
section 21.8. The save work is **outside** that matrix: the T06 scope amendment
(T06-D1..D4) explicitly excludes persistence, and the A-H predicates are
startup, execution, rendering/presentation and shutdown. The previous
classification was a scope exclusion, not a waiver.

- **G-render:** the official wording is "first game frame rendered/presented"
  and the acceptance text permits a named human observation; it does not
  mandate GPU readback. The historical section 19 used the stricter
  "rendered / read back" wording and failed it. The continuation's
  `PASS (panel-observed only)` is consistent with the official wording, but it
  is **not** a pixel-perfect or readback claim. The 3.52 MiB readback buffer
  remains unsafe and default-off. If the owner wants a readback predicate, it
  is a new criterion, not a retroactive waiver.
- **G-present:** the 569/569 and 1181/1181 counters belong to the instrumented
  counter artifacts `FFA1B1B3...` and `C300E76C...`, not to the final
  uninstrumented `F14EEB73...`/`7D754719...`. `7D754719...` was **not**
  panel-observed; its rendering/presentation is carried by the unchanged
  source-identical VI path from the panel artifacts, with no independent
  present count. `first-send-dl` proves task submission, not presentation. The
  panel observation remains associated with `2C2A4CA2...` and was confirmed on
  `F14EEB73...`.
- **H:** clean shutdown and repeatability pass independently of the prior HIL
  aggregate verdict. The prior HIL `FAIL` came from `app_result_pass`
  consuming `RESULT: FAIL` due to the save error; `app_exit_clean` passed. The
  new artifact's runs produce `failures=0` and HIL PASS, strengthening the
  record without changing H's definition.
- **Save persistence:** not an A-H predicate. The separate persistence
  criterion (a save writes and a reload reads back) is now met for disposable
  Runtime data and for game-generated save creation; actual game-progress
  reload is not demonstrated.

M04 remains `PENDING` in this historical continuation record. **Superseded
2026-12-12:** M03-T07 was closed by owner acceptance and M04 was opened; see the
M03 milestone T07 record and `docs/milestones/M04-runtime-bringup.md`. This
section does not close M04 or M05.

### 22.6 Evidence timestamps

The T06 continuation run ids/directories contain `20261212` and the observation
id `...-2212`, while the authoritative `result.json` windows are
2026-12-11T22:04:54Z through 22:47:16Z. The host is UTC+1 in December, so the
local date was still 2026-12-11 (23:04-23:47), and the commits are dated
2026-12-11 23:43-23:48 +0100. The harness's `new_run_id()` uses UTC plus a
random suffix; the observation id lacks that suffix, so it was supplied
manually. The `20261212` label is a session/document label, and `2212` is not
the actual UTC or local window. The frozen evidence was not renamed; the
authoritative correlation remains the artifact SHA-256 plus
`startedUtc`/`completedUtc`. The exact manual-label intent cannot be
established and is recorded as uncertain.

### 22.7 Remaining limitations

- Game progress is not saved/restored; controller input and M04 gameplay are
  not integrated.
- The read path now falls back on open failure and short reads, but a present,
  openable, size-correct corrupt primary is not detected.
- No crash-consistency/power-loss atomicity guarantee.
- Desktop regression is `NOT PERFORMED`; the desktop branch is source-unchanged.
- KSEG1/KSEG2 alias analysis remains `NOT PERFORMED`.
- Timer-thread lifetime and RDRAM retention remain as before; the saving-thread
  drain relies on the documented join order.
- EEPROM save writes still use `assert` bounds in the release build; future
  hardening.

### 22.8 Exact next executable task

**One action:** close **M03-T07** (docs, final reviews, owner acceptance). After
acceptance, the first gameplay-advancing task is **M04 controller-input
integration**, not another renderer fixture: implement real libnx pad input in
the Runtime input callbacks and `UpdateGfx`, starting from artifact
`7D754719...`, using the upstream desktop input mapping and a Switch
recompilation port reference. M04 remains `PENDING` until the owner accepts M03.

### 22.9 ECC reviews

| Specialist | Key findings | Disposition |
|---|---|---|
| `architect` | ACCEPT. The pinned contract and the three reference patterns are compatible; the rename rotation is the smallest justified correction. Caveats: the no-producer assumption for the saving-thread drain is SSSV-specific; the pending-write test is not a deterministic race injection; the desktop binary was not rebuilt. | Accepted. The join-order assumption is documented; the drain test is described as best-effort; desktop regression is recorded `NOT PERFORMED`. |
| `cpp-reviewer` | REVISE. **MEDIUM:** throwing `exists()` in the diagnostic path could abort after a clean run; a present-but-invalid primary could replace a valid backup; the host fixture did not execute the backup-removal path. **LOW:** spurious `remove` result, size check is Switch-only, folder `.`/`..`, environment observations as failures, one-game-per-process, assert-only EEPROM bounds. | Fixed: error-code `exists`, primary-size validation, short-read read fallback, host fixture backup-removal/invalid-primary cases (32/32), dot-folder rejection, observations separated from PASS/FAIL, shutdown flag reset in `init_saving`. Documented: Switch-only size check, assert-only EEPROM bounds, one-process/join precondition. |
| `security-reviewer` | ACCEPT. No traversal: `[A-Za-z0-9._-]{1,64}` plus a literal `save-diag-` prefix; the production save is only read by normal startup before `change_save_file`; all helper files are inside the run-scoped folder; logs contain sizes/hashes, not save contents or credentials. LOW: diag folders are not auto-cleaned; helper cleanup errors are ignored. | Accepted. A unique folder per session is used; the frozen evidence is local-only and addresses are redacted. No HIL read boundary was broadened. |
| `code-reviewer` | REVISE. The rename class is correct and the references' unrelated changes are excluded; `expected_size` is defensible; the diagnostic uses the real Runtime path. Findings: cross-process folder issue, P5/P8 claims need precision, `chmod` observations should not be failures, desktop regression absent, patch/deps/licensing/frozen documentation must be updated. | Fixed: shared `--save-diag-folder`, observation classification, explicit P5/P8 wording, patch 0004 registered in `deps.lock`/notices/licensing, frozen directory and extracts, T06 A-H reconciliation. Desktop regression remains `NOT PERFORMED` with R23. |

The local host fixture was re-run after the revisions: **32/32 PASS**. The patch
applies cleanly to a detached `ca568b6` worktree and the applied diff equals the
working-tree diff. The primary agent verified the specialists' material claims
against the actual source, the installed toolchain archive and the hardware
logs; the `copy_file` `EEXIST`/zero-inode finding is the main correction to the
reference hypothesis.
