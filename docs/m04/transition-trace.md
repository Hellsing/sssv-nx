# M04 — title-exit stall: root cause, 0007 disposition and verified correction (2026-12-13)

- **Status:** the stall is **root-caused** and the **smallest correction is
  verified in a local diagnostic artifact**. The failing agent is the guest's
  title-exit drain `func_8012A400`, which zeroes `D_80152EBC` unconditionally
  while a graphics task is still in flight. The runtime is **balanced**. The
  earlier "duplicate graphics-task start" reading is **withdrawn**: it counted
  only posts inside the trace window and treated the two double-buffered
  display-list pointers as duplicate generations.
- **Starting HEAD:** `4d31746e32101837a673b764fad8567c650214ea`, `main`, clean.
  Frozen `out/frozen/m04-sp-trace-20261213/` was preserved; the corrected RT64
  `0004` identity is `37DAB9899D2F682DCCB9E9E9CDB0175A1ACF8AF60C1A9F2649636602C67B6675`
  as recorded in [`deps.lock.md`](../deps.lock.md) §5.
- **Not** a renderer change, not a guest-state patch, not a milestone close.
  No game code is committed; the correction is local diagnostic evidence only.

---

## 1. Instrumentation carried forward

Runtime patch `0006-n64modernruntime-switch-transition-trace.patch`
(`E1FE0DF2238801D1A61B689750BF0D5925596F663F572FD363F25C13ECBCD5FA`), applied
after `0001`, `0002`, `0004` and `0005`. It is inert unless the application arms
it, records into a fixed in-memory ring, and dumps once after the window.

| Marker | Meaning |
|---|---|
| `SEND_B` / `SEND_NB` / `SEND_FULL` | message send, destination queue, depth and message identity |
| `RECV_B` / `RECV_NB` / `RECV_STUCK` / `RECV_WAKE` / `RECV_GOT` | receive attempt, block, wake and dequeued message |
| `SI_TX` / `SI_DATA` | `osContStartReadData` and `osContGetReadData` |
| `TASK_ENQ` / `TASK_DEQ` | graphics task reaches the runtime and the gfx thread dequeues it |
| `SP_GFX` / `DP_GFX` / `DL_IN` / `DL_OUT` | graphics RSP/DP completion and the `send_dl` window |
| `ROM_READ` | PI DMA of 16 KiB or more (overlay load) |
| `GSTATE` | 60 Hz raw guest read: intro, countdown, pending, current overlay, `gOverlayState`, `D_80152EBC`, framebuffer id |

**Arm change (this session).** The old predicate armed only at the final
countdown (`intro==10`, `count<=3`), i.e. **after** the title-exit drain had
already run. `MaybeArmTransitionTrace` (`switch/game/src/main.cpp`) now also arms
on the genuine title gate (`intro==3`, `count==0`, `spin==0`, connected), the
same predicate the runner uses for `TITLE_GATE_OPEN`. This is read-only and does
not change guest behaviour; it is the only in-repo source change of the
experiment. A 6 s window from the gate covers Start, the drain, the countdown
and the stall.

Known diagnostic wart, unchanged: the arm call's capacity argument is
informational; the effective bound is the ring size (8192). Both new dumps reach
`records=8192` and cover the whole 6 s window (first record 78211/78220, last
84165/84300).

## 2. Provenance checks performed before building

| Check | Result |
|---|---|
| Runtime checkout vs pin `ca568b6` + `0001`/`0002`/`0004`/`0005`/`0006` | the working tree is the pin plus the tracked patches; the 0006 file hashes `E1FE0DF2…` in both `docs/m03/patches/` and the freeze |
| RT64 staged tree vs pin `9166076` + `0001`–`0004` | `out/rt64-frame-sp/src` unchanged; `0004-rt64-single-pass-candidate.patch` hashes `37DAB989…`, matching the lock's corrected identity; the frozen manifest's `e7ec9f3e` digest remains stale and is not used |
| Baseline artifact reproducibility | a no-change rebuild of `out/m04-sp-trace-build` reproduces NRO `7659E1FA…`, ELF `94A4E542…`, map `4058F7AD…` exactly |
| Corrected artifact reproducibility | after the local `func_8012A400` accounting edit is reverted, the same build reproduces the baseline NRO/ELF exactly again, so the edit is the only behavioural difference |
| Guest symbol addresses | `gCurrentOverlay` `0x80152E90`, `gIntroSceneState` `0x80299DFC` u8, `gIntroTransitionPending` `0x80299E24` s8, `D_8029A00C` `0x8029A00C` u8, `gOverlayState` `0x80204284` s16, `D_80152EBC` `0x80152EBC` u16 — all match `SSSVRecompSyms` and `mkst/sssv e02cd903` |
| Frame gate semantics | `funcs_0.c` `0x80129FB8 lhu` then `0x80129FBC slti 2`: an unsigned load and a signed compare of the zero-extended halfword; `65535`/`65534` fail permanently |
| Scheduler branch | `__scSchedule` reads **OSScTask.flags at +0x8**; `submit_graphics_task` writes `0x63` there. `0x63 & 7 = 3` selects the XBUS branch, which starts a task only when **both** SP and DP are free. The nested `OSTask.t.flags` at +0x14 is `6` (DRAM_DLIST|NEEDS_RSP) and is not the scheduler's type. The yield requeue is unreachable (`osSpTaskYield` is a no-op, `osSpTaskYielded` always returns 0) |

## 3. Hardware runs (same artifact family, save `2713D2A6…`, isolated folder, handheld)

| Run | Configuration | Outcome |
|---|---|---|
| `m04-sp-trace-r5-20261213-1` | single-pass, trace v1 (host I/O during the window) | passed through to gameplay |
| `m04-sp-trace-r6-20261213-1` | single-pass, trace v2 (cmdQ traced, level) | passed through to gameplay |
| `m04-sp-trace-r7-20261213-1` | single-pass, trace v3 (ring buffer) | **STALL** — `D_80152EBC=65534`; trace dump empty (v3 defect) |
| `m04-sp-trace-r8-full-20261213-1` | **full renderer**, trace v3 | passed (control arm) |
| `m04-sp-trace-r9-20261213-1` | single-pass, trace v4 (message identity) | **STALL** — `D_80152EBC=65535` |
| `m04-sp-trace-r10-20261213-1` | single-pass, trace v5 (interrupt queue) | **STALL** — `D_80152EBC=65535` |
| `m04-sp-drain-r11b-20261213-1` | single-pass, gate-armed trace, baseline accounting | **STALL** — wrap at 79692; no level; `dl_n=0` to the watchdog |
| `m04-sp-drain-r12-fix-20261213-1` | same, local guest accounting correction | **PASS through the title exit**; overlay0 at 80300, level 1 at 90005, `imode=0`, healthy DL/s to 200 s |

Every run: on-card NRO hash match, netloader restored, input cleared, idle work
on. `title_gate_summary.json`'s verdict covers launch, identity, clean exit and
input cleanup only; it is **not** a progression predicate.

## 4. Verified failing edge (baseline r11b, gate-armed window)

Generation identity in this build: `gFrameContext` base `0x80162658`, stride
`0x3BBF0`. fc0 = `0x80162658` (task slot, DL `0x80162B38`, done message
`&unk3BBC8` = `0x8019E220`); fc1 = `0x8019E248` (DL `0x8019E728`, done
`0x801D9E10`). The two display-list addresses therefore **repeat** every second
frame; a repeated `TASK_ENQ` data pointer is not a duplicate generation.

The gate-armed run shows the reset directly:

| t_ms | Event |
|---|---|
| 78204 | title gate open; trace armed (`intro=3 count=0 spin=0`) |
| 78357 | thread 6 dispatches thread 7 for the title frame; thread 7 enters `func_8012A400` and blocks on the client queue |
| 78364, 78381, 78397, 78414 | thread 7 receives **four retrace messages** (`801603D0`, type 1) and **zero type-2 done messages** |
| 78414–78415 | the loop bound (`i<4`) is reached; the generated `0x8012A484 sh $zero,0x2EBC($at)` executes and `D_80152EBC` becomes 0. Thread 7 acknowledges the frame |
| 78357 / 78417 | the fc0 frame task (DL `80162B38`) was started at 78357 and its DP completes at 78417. Its increment was **discarded by the zeroing**; the done is a legitimate completion no longer represented in the counter |
| 78415 / 78417 | thread 6 posts the next fc1 task (`8019E248`, +1) and then consumes the fc0 done (−1). Result: `D_80152EBC=0` with one frame still in flight |
| 78423 | `GSTATE`: `intro=10 count=32`, `D_80152EBC=0` — the counter is one low |
| 78473 | the gate (`lhu < 2`) admits a post of fc1 (`8019E248`) while the fc1 generation posted at 78415 is still in flight; its DL was already submitted at 78466 (`DL_IN`, DL `8019E728`) and does not finish until 78624 (`DL_OUT`, 158 ms). The live OSScTask slot **and** its display list are reused **during the render** |
| 79682 / 79690 | last start (DL `8019E728`) and DP |
| 79692 | `GSTATE`: `D_80152EBC=0xFFFF`; the frame path stays closed, no further `TASK_ENQ`, `dl_n=0` for the rest of the run |
| 79676→ | `GSTATE` shows `gOverlayState=2` and `current=0` (the overlay request), but no frame is submitted; the guest stops polling, so the app never logs `TITLE_OVERLAY` and never reaches level 1 |

The first incorrect event is therefore `func_8012A400`'s unconditional zero with
live work (four retraces consumed, no done). The first observable accounting
violation is `C=0` at 78423 with one accepted-but-uncompleted post. The fatal
decrement is the last legitimate done at 79692.

## 5. What is proven and what is not

**Proven**

1. The runtime is balanced: every `TASK_ENQ` has one `TASK_DEQ`, one `SP_GFX`
   and one `DP_GFX`. In the r10 window the four starts are one pre-window post
   plus three in-window posts; in r11b the window has 36 of each; in r12 it has
   73 of each. The starts alternate the two FrameContexts.
2. The stall is not a blocked call and not a duplicate scheduler start. Thread 6
   keeps servicing retrace messages; the frame gate is closed by the u16 wrap.
3. The title-exit drain `func_8012A400` consumes up to four retrace messages and
   **at most one** type-2 done (it breaks on the first type-2), then executes an
   unconditional `D_80152EBC = 0` without inspecting `curRSPTask`, `curRDPTask` or
   the gfx list. In both gate-armed runs it consumed four retraces and no done.
4. Zeroing with a live frame produces a persistent one-frame undercount; the
   gate then admits a third outstanding task. In the baseline the fc1 OSScTask
   and its display list are reused while the gfx thread is inside `send_dl`:
   `DL_IN` at 78466, the overwriting post at 78473, `DL_OUT` at 78624 (158 ms).
   That is a concurrent guest rewrite of the list the renderer is reading, not
   just a bookkeeping error. The corrected run has no such overlap: the only
   posts during its 78771→78831 `DL_IN`/`DL_OUT` window are audio.
5. The undercount is the direct cause of the wrap: with the counter one low, the
   last legitimate completion decrements 0 → 65535.

**Not proven / not claimed**

- The exact guest-internal ordering between the zero store and the 78415 post is
  not observable at 60 Hz; the trace proves the zero store's inputs (four
  retraces, zero dones) and the resulting one-low state, not the instruction
  interleaving.
- The correction is **not** committed or shippable: it is a change to generated
  game code, which this repository may not carry (no SSSV_Recomp/game code in
  the tree). It is verified only as a local diagnostic artifact.

## 6. Why the earlier duplicate-start reading was wrong

The previous record counted three client posts inside the r10 window and four
`TASK_ENQ`, and concluded that the scheduler started one task twice. The trace
shows that:

- the 79927 start (DL fc1 `8019E728`) belongs to a **post made before the arm**;
  its cmdQ message is drained at 79920, while the in-window fc1 post is drained
  at 79936 (r10 seq 78/80);
- the alternating `8019E728` / `80162B38` data pointers are the two
  double-buffered FrameContexts, not two generations of the same buffer;
- the runtime published exactly one SP and one DP per accepted task, so no
  duplicate start exists in the runtime path.

The earlier "next experiment 0007" was built on that miscount.

## 7. Disposition of patch 0007

**Rejected.** No 0007 patch file was ever materialised; the only definition is
the prose in the previous revision of this document. The evidence now rejects
the hypothesis:

- The duplicate start it was meant to remove does not exist; the start count
  equals the accepted-post count once the pre-window post is included.
- The runtime is balanced and publishes one SP and one DP per task.
- Moving the graphics SP publication after `send_dl` cannot affect the guest's
  unconditional `D_80152EBC = 0`; the wrap would remain.
- The reference design deliberately publishes the graphics SP before `send_dl`
  and the DP after it: the pinned `events.cpp` `gfx_thread_func` does exactly
  that (`sp_complete` at `TASK_DEQ`, `dp_complete` after `send_dl`), and the
  prior disposition also cites RaceWave46-Switch `d55ef4b` for the same order.
  Patch 0007 would remove the intended SP overlap without addressing the cause.

Patch 0007 is therefore **not run** as an A/B arm. The decisive A/B is the
accounting correction below.

## 8. Verified correction (local diagnostic)

Smallest correction at the source: subtract the type-2 completions the drain
actually consumed instead of zeroing the counter. The generated code is edited
locally (not committed; `RecompiledFuncs/` is gitignored in the pinned upstream
checkout):

```
-    MEM_H(0X2EBC, ctx->r1) = 0;
+    {
+        const int32_t drained = S32(SIGNED(ctx->r24) >> 16);
+        uint16_t outstanding = MEM_H(0X2EBC, ctx->r1);
+        if (drained >= 100) {
+            outstanding = (uint16_t)(outstanding - 1u);
+        }
+        MEM_H(0X2EBC, ctx->r1) = outstanding;
+    }
```

`r24` still holds `loop_counter << 16` from `0x8012A458` at this point; the loop
counter is 101 exactly when a type-2 done was consumed and 4 when four retraces
were consumed. The patch source is frozen as
`out/frozen/m04-sp-drain-20261213/host/func_8012A400-fix-local.patch`.

**Independent review (ECC `cpp-reviewer`).** Verdict: **CORRECT WITH CAVEAT**.
The review confirmed from the generated code that `r24` is written only at
`0x8012A458` and never clobbered before the store, that the exit values are
exclusively 4 (four non-type-2) or 101 (one type-2; the loop cannot consume a
second type-2), and that a queued type-2 implies `C >= 1`, so the subtract
cannot underflow on the reachable path. It also confirmed the change touches
only the one store and no message/SP/DP publication. For any production form it
recommended: use the unsigned `MEM_HU` accessor; write only when a completion
was drained; add an explicit underflow guard; tie the predicate to the pinned
generated body and re-derive it through the recomp patch table on every
regeneration. The verified artifact used the equivalent `MEM_H` read and an
unconditional store of the unchanged value when no done was drained; both are
bit-identical for the observed paths. The review also noted that the original
zeroing may be an intentional frame-abandonment at the title cut; if so, the
correct abandonment would also have to ignore the corresponding dones. The
verified fix instead keeps the frames counted, which is safe but changes that
downstream cadence by at most one frame.

**Matched A/B** (same save `2713D2A6…`, same isolated folder, same runtime
patches, same RT64 staged tree, same `--perf-single-pass=on
--perf-idle-work=on --trace-transition=on --seconds=200`; only the local
accounting edit and the build-ID string differ):

| Arm | Drain | Counter after drain | Wrap | Progression |
|---|---|---|---|---|
| baseline `7659E1FA…` | 4 retraces, 0 dones | 0 at `count=32` | `0xFFFF` at 79692 | none; `dl_n=0` to the watchdog |
| corrected `F738106C…` | 4 retraces, 0 dones | **1** at `count=32` | **none** | overlay 2 at 80300, level 1 at 90005, `imode=0`, `dl_n` 4–30 to 200 s |

Corrected run invariants: `RESULT: PASS`, `failures=0`, `forced=0`, `grace=0`,
`APP_EXIT=clean`, on-card hash match; **73 `TASK_ENQ` = 73 `TASK_DEQ` = 73
`SP_GFX` = 73 `DP_GFX`**, `GSTATE` never exceeds 2 and never reads `0xFFFF`
(the baseline window has 36 of each and two `0xFFFF` samples); `wlr_n=0`,
`wls_n>0`, `gpu_n=rs_n`, `prs_n=prd_n`, `scr_nz=1.000`, `fail=0`,
`rtram=1 sp=1 vr=1 idl=1`. The drain's four retraces are still visible at
78660/78676/78693/78710 and the counter reads 1 at 78720 — the correction
changes only the discarded increment.

**What remains open:** a shippable form of the correction needs an owner decision
on carrying a game-code `RECOMP_PATCH` (licensing/scope), or a renderer fast
enough that the guest's four-message drain assumption holds. Single-pass stays
**PARTIAL** and the full renderer stays the shippable baseline.

## 9. Acceptance and claim boundaries

| Item | Baseline r11b | Corrected r12 |
|---|---|---|
| Launch / on-card identity / clean exit | PASS / match / clean | PASS / match / clean |
| Explicit progression result | **FAIL** — overlay requested but never rendered; no level; `dl_n=0` from 79700 to the 200 s watchdog | **PASS** — game-select overlay at 80300, level 1 at 90005, `imode=0`, `m2d` toggles, `dl_n` 4–30 to 200 s |
| One completion per accepted generation | balanced (36/36/36/36) | balanced (73/73/73/73) |
| Outstanding count | wraps to `0xFFFF` | max 2, never wraps |
| Audio / non-graphics RSP path | running until the guest stops submitting | running (`ucode` counts non-zero, `fail=0`) |
| Native colour/depth writeback | not re-measured; `rtram=1` | `rtram=1`, native GPU `gpu_n=rs_n`, `ncopy` non-zero; **no GPU readback** |
| Zero secondary scene submissions | `wlr_n=0`, `wls_n>0` | `wlr_n=0`, `wls_n>0`, `prd_n=prs_n` |
| Visual / panel acceptance of this exact artifact | **NOT PERFORMED** | **NOT PERFORMED** — the HIL cannot capture a foreground application and the owner's panel was not used for this diagnostic |
| Physical-controller response | not tested | not tested; the menu/level taps were HIL-injected A presses consumed by the guest |
| Original speed | not achieved | not achieved (heavy level windows remain ~100 ms/DL) |
| M04-T01 post-input freeze | not tested; remains open | not tested; remains open |

The full-renderer control for this scenario remains the frozen r8 run
(`m04-sp-trace-r8-full-20261213-1`, passed); no new full-renderer regression was
run this session. The host build of both artifacts is clean (`-O2 -g`,
NDEBUG), and the baseline rebuild reproduces the frozen hashes exactly.

The baseline's "no level" result is established by the run's `[perf]` windows
(`dl_n=0` from 79700 to the watchdog) and the absence of a post-title
`TITLE_OVERLAY`/`level=1` marker, not by the trace dump alone: the ring filled
at 8192 records and ends at 84165.

## 10. Artifacts

| Item | Value |
|---|---|
| Baseline (gate-armed) NRO | `7659E1FA24FFC264F4E7D37783A1FC1929A9AA58AC38DE1CC6A98128F7B00692` |
| Baseline ELF / map | `94A4E54276E1DF54782F50584759AEDB3E44417ADEE2B87014BA58ED94E1B166` / `4058F7AD7A6437B9C3473DA795DE2FE9D87B8AEBF80F90013C317F9218A9073E` |
| Corrected NRO | `F738106C724734FF6DB28818565B152A5BE318E8DF90FBA6B3871BDFCE7B7254` |
| Corrected ELF / map | `24138F9138F817DD6C13BE4FA14E7AD9C54CD40773A64D3CFC943A9E39DA2464` / `71F021050DE0EEED514F6B0854DBF968F250FA920EDAC3CDA9618E673FC219CA` |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` |
| Runtime patch 0006 | `E1FE0DF2238801D1A61B689750BF0D5925596F663F572FD363F25C13ECBCD5FA` |
| RT64 patch 0004 (corrected identity) | `37DAB9899D2F682DCCB9E9E9CDB0175A1ACF8AF60C1A9F2649636602C67B6675` |
| Frozen evidence | `out/frozen/m04-sp-drain-20261213/` (`artifact/`, `artifact-fix1/`, `host/`, `runs/r11b-baseline`, `runs/r12-fix`, `SHA256SUMS.txt`) |
| Prior trace evidence | `out/frozen/m04-sp-trace-20261213/` (r5–r10, unchanged) |
