# M04 — title-exit stall: instrumented trace and verified failing edge (2026-12-13)

- **Status:** the stall is **reproduced** and the **failing edge is verified**. The
  cause is a guest counter underflow that permanently closes the frame gate, fed
  by one duplicate graphics-task done message. The mechanism that produces the
  duplicate is **not yet proven**; no source fix is claimed.
- **Starting HEAD:** `790c0ea09a94fe4a49240abb69654d1b8b8881b0`, `main`, clean.
  This is the reported checkpoint; the repository had not advanced, so no
  successor work needed preserving beyond the frozen M04 evidence.
- **Not** a renderer change, not a guest-state patch, not a milestone close.

---

## 1. What was instrumented

Runtime patch `0006-n64modernruntime-switch-transition-trace.patch`
(`E1FE0DF2238801D1A61B689750BF0D5925596F663F572FD363F25C13ECBCD5FA`), applied
after `0001`, `0002`, `0004` and `0005`. It is inert unless the application arms
it, records into a fixed in-memory ring, and dumps the ring once after the
window. Marking takes no lock and performs no I/O, so the measured frame is not
perturbed.

| Marker | Meaning |
|---|---|
| `SEND_B` / `SEND_NB` / `SEND_FULL` | message send, with the destination queue, its depth, and the message identity |
| `RECV_B` / `RECV_NB` / `RECV_STUCK` / `RECV_WAKE` / `RECV_GOT` | receive attempt, block, wake, and the dequeued message |
| `SI_TX` / `SI_DATA` | `osContStartReadData` and `osContGetReadData` |
| `TASK_ENQ` / `TASK_DEQ` | graphics task reaches the runtime, and the gfx thread dequeues it |
| `SP_GFX` / `DP_GFX` / `DL_IN` / `DL_OUT` | graphics RSP/DP completion and the runtime `send_dl` window |
| `ROM_READ` | PI DMA of 16 KiB or more (the overlay load) |
| `GSTATE` | 60 Hz raw guest read: intro, countdown, pending, current overlay, `gOverlayState`, `D_80152EBC`, framebuffer id |

Application: `--trace-transition=on` (default off) arms once during the title-exit
countdown and stops after a fixed record count or 6 s. Runner:
`tools/m04/title_gate_run.py --trace-transition on|off`.

Known diagnostic wart, recorded rather than hidden: the arm call passes a
requested record budget, but the effective bound is the ring size (8192) — the
run r5-r10 artifact prints `capacity=4096` while 6994 records were captured. The
bound is still hard (the ring cannot grow); the parameter is informational until
the clamp is corrected. This does not affect any observation above.

Traced guest queues: `sc->interruptQ` `0x80160410`, `sc->cmdQ` `0x80160448`,
thread 6's scheduler client queue `0x8028D060`, the PI completion queue
`0x8028D078`, the thread 6/7 dispatch and acknowledgement queues `0x80291060` and
`0x80291078`, and the SI event queue the game registers itself (`0x8028D0A8` in
these runs).

## 2. Provenance checks performed before building

| Check | Result |
|---|---|
| Runtime checkout vs pin `ca568b6` + tracked patches | `git archive` of the pin + `0001`, `0002`, `0004`, `0005` reproduces **all** tracked files byte-for-byte; `0003` touches the nested N64Recomp header copy only |
| RT64 staged tree vs pin `9166076` + tracked patches | re-staging with `tools/m03/t05b/stage_rt64.py` produces a tree byte-identical to `out/rt64-frame-sp/src` (only `.sssvnx-stage.json` differs) |
| Frozen RT64 stage manifest | records `0004 = e7ec9f3e…`; the tracked and frozen patch both hash `37DAB989…`, and the staged code equals the `37DAB989` patch. **The manifest digest is stale; the code identity is the `37DAB989` patch.** Corrected here |
| Built artifact vs frozen | a no-change rebuild of `out/m04-sp-build` reproduces NRO `C07DF972…`, ELF `1A4A7439…`, map `555AA4ED…` exactly |
| Guest symbol addresses | `gCurrentOverlay` `0x80152E90` (= `D_80152E90`), `gIntroSceneState` `0x80299DFC` u8, `gIntroTransitionPending` `0x80299E24` s8, `D_8029A00C` `0x8029A00C` u8, `gOverlayState` `0x80204284` s16, `D_80152EBC` `0x80152EBC` u16 — all match `SSSVRecompSyms` and `mkst/sssv e02cd903` |
| Which `render_intro_overlay_frame_63BF88` runs | the **desktop patch** version (`patches/graphics_patches.c`), which wins over the generated base at link time. It writes `gCurrentOverlay = 0` and `gOverlayState = 4` after `render_title_screen_frame`, and adds the black-border mask and widescreen width |
| Logged `count` / `pend` / `intro` sampling point | `poll_input` → `LogTitleDiagnostics` on guest **thread 6**, *before* thread 7 renders that frame. The last sample is therefore one frame stale, and the fields are gated on `gOverlayState ∈ {1,2,5,8}` and `gCurrentOverlay == 1`. `pend = 0` at the last sample does **not** mean the pending flag was never set |
| Frame gate semantics in the recompiled code | `funcs_0.c` `thread6_loop`: `0x80129FB8 lhu $t5,0($s2)` then `0x80129FBC slti $at,$t5,2` — an unsigned load followed by a **signed** compare of the zero-extended halfword. `65535` and `65534` therefore fail the gate permanently |

## 3. Hardware runs (same artifact family, save `2713D2A6…`, isolated folder, handheld)

| Run | Configuration | Outcome |
|---|---|---|
| `m04-sp-trace-r5-20261213-1` | single-pass, trace v1 (host I/O during the window) | passed through to gameplay |
| `m04-sp-trace-r6-20261213-1` | single-pass, trace v2 (cmdQ traced, level) | passed through to gameplay |
| `m04-sp-trace-r7-20261213-1` | single-pass, trace v3 (ring buffer) | **STALL** — frozen at `count=1`, `cur=1`, `ov=1`, `D_80152EBC=65534` |
| `m04-sp-trace-r8-full-20261213-1` | **full renderer**, trace v3 | passed (control arm) |
| `m04-sp-trace-r9-20261213-1` | single-pass, trace v4 (message identity) | **STALL** — overlay switched, `D_80152EBC=65535` |
| `m04-sp-trace-r10-20261213-1` | single-pass, trace v5 (interrupt queue) | **STALL** — overlay switched, `D_80152EBC=65535` |

Every run: `APP_EXIT=clean`, `forced=0`, `grace=0`, on-card NRO hash match,
netloader restored, input cleared, idle work on. All three stalls ended at the
watchdog with the host renderer healthy (`screen_n ≈ 60/s`, `pend = 0`, `pr_rate = 0`).

**Harness finding:** `title_gate_summary.json` reports `verdict: PASS` for the
stalled runs as well. The runner's verdict covers launch, on-card identity,
clean exit and input cleanup; it is **not** a progression predicate. A stalled
run and a completed run are only separable by the guest markers.

## 4. Verified failing edge (run r10, 4096-record window)

Guest thread 6 posted graphics task `80162658` to `sc->cmdQ` **once**
(`t = 79918`). The guest scheduler then started **four** graphics tasks
(`TASK_ENQ` at 79927, 79938, 79948, 79971), i.e. one more start than there were
posts; the extra start is the `8019E728` display list at 79948.

The runtime completed exactly four tasks (`DL_OUT`/`DP_GFX` at 79937, 79948,
79958, 79979) and sent exactly one `SP_GFX` and one `DP_GFX` per task
(`SP_GFX` at 79927, 79938, 79948, 79971). The scheduler nevertheless posted
**five** done messages (type 2) to `D_8028D060`: 79918, 79948, 79948, 79960,
79979.

The guest counter then read:

| Time | `D_80152EBC` | Event |
|---|---|---|
| 79954 | 0 | `GSTATE` after two done messages |
| 79960 | **65535** | done message with no in-flight task |
| 79961 | 0 | next frame's `+1` (wraps back) |
| 79979 | **65535** | next done message |
| 79986 → 196.7 s | 65535 | frozen, no further frames |

Because `0x80129FBC` treats `65535` as not-less-than 2, the frame path at
`thread6.c:313` is closed for the rest of the process: no poll, no thread 7
dispatch, no display list. Host VI continues; the application exits cleanly at
its watchdog. That is exactly the frozen R3/R4 signature.

Run r7 shows the same underflow one frame earlier (`D_80152EBC = 65534`, overlay
request not yet consumed); run r9 shows it after the overlay switch
(`D_80152EBC = 65535`). The wrap therefore does not depend on the overlay logic;
the overlay logic only decides which side of the request the freeze lands on.

## 5. What is proven and what is not

**Proven**

1. The stall is not a blocked call. Thread 6 keeps servicing retrace messages;
   the frame path is gated off by `D_80152EBC >= 2` after a wrap.
2. The wrap is one more `D_80152EBC -= 1` than there were in-flight tasks.
3. The extra done message follows a **duplicate graphics-task start** by the
   guest scheduler: four `TASK_ENQ` for three client posts.
4. The runtime side is balanced in run r10: one `SP_GFX` and one `DP_GFX` per
   dequeued task, four of each, no duplicate `dp_complete`.
5. The guest scheduler posts done messages with `OS_MESG_BLOCK` to
   `D_8028D060`; thread 6 decrements on each one without saturation.

**Not proven**

- Why the guest scheduler starts the same task structure twice. The strongest
  candidate is the runtime's **early SP completion** (`sp_complete()` runs at
  `TASK_DEQ`, before `send_dl`, and the runtime comment already flags this as a
  deviation that can be replaced if it causes issues): an SP-done event can reach
  the scheduler while its RSP pipeline bookkeeping is mid-update, letting one
  task advance the pipeline twice. No trace line yet distinguishes that from a
  scheduler-internal duplicate.

## 6. Why no source fix was landed

The failing edge is in guest logic (a non-saturating counter and a duplicate
scheduler start), and the only runtime lever that could plausibly remove the
duplicate — moving the SP completion from `TASK_DEQ` to after `send_dl`, paired
with `DP_GFX` — is not yet shown to prevent it. Landing that change would alter
the completion ordering for every graphics task on the strength of inference,
which the project's evidence rule forbids. It is prepared as the next controlled
experiment instead.

## 7. Next discriminating measurement

1. Build patch `0007` (runtime): send the graphics `SP` completion **after**
   `send_dl`, together with `DP`; keep exactly two messages per task and keep
   audio SP completions unchanged. Build it as a separate artifact, default off
   if practical.
2. Run the same 200 s single-pass reproducer, same fixture and inputs, with the
   trace armed. Predicate: `TASK_ENQ` count equals the client-post count and
   `D_80152EBC` never exceeds the in-flight task count for the whole window.
3. Only if that holds across repeated runs, treat patch `0007` as the candidate
   correction and re-run the full acceptance sequence (game select, same save,
   Level 1, controls, writeback).

Until then the single-pass candidate stays **PARTIAL** and the full renderer
stays the shippable baseline.

## 8. Artifacts

| Item | Value |
|---|---|
| Trace artifact NRO | `E740F508BA12F37E24E00F0544D63E26AB0F42F1A082F5C9AB9E4BBF1473C09B` |
| Trace artifact ELF | `E76B90012B0A2AA430F9A38FDEB0C316038EDF7F475AA8947AA2EBFBC89E0742` |
| Trace artifact map | `6B3EE3EBC2B6E2F8DF5DA2BC02B1916AB7E8BCDD7FD11AB73814E04B6ADFF090` |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |
| Earliest reproducing artifact (r7) | `49A75A570E245A83212FC3E3052A263836D181264F0F90482EC7E2BAF008D0A3` |
| Mid reproducing artifact (r9) | `75B18392E7AAD9F6DF26B1346214B660F176CFF116E1D8141DC3B2276C4FB6E5` |
| Runtime patch 0006 | `E1FE0DF2238801D1A61B689750BF0D5925596F663F572FD363F25C13ECBCD5FA` |
| Frozen evidence | `out/frozen/m04-sp-trace-20261213/` (`artifact/`, `host/`, `runs/r5…r10`, `SHA256SUMS.txt`) |
