# RT64 production patch set (game build)

This directory is the **production RT64 patch set** used by the native SSSV game
target. It is deliberately separate from `../patches/`, which is the historical
T05b/T05c probe set. The probe set injects `t05b_probe.h` calls under
`__SWITCH__` and is not a valid input for the game build.

Stage it with:

```
python tools/m03/t05b/stage_rt64.py \
    --rt64  ../SSSV-upstream/lib/rt64 \
    --out   out/rt64-frame-dl1/src \
    --patches switch/experiments/rt64-frame/patches-production \
    --interface switch/thirdparty/plume
```

The script verifies the pinned RT64 revision
`9166076c81de25c45b6f87eda32c83a4e627d0b2` before applying any patch.

## Patches

| Patch | SHA-256 | Purpose |
|---|---|---|
| `0001-rt64-switch-platform.patch` | `c640ba59b97e8bb022bd8cfc83b62a564b50b5415ecc3d0b95ee236e2f78b8b5` | Switch platform port (Horizon/NVK/VI), originally derived from the T05b probe patch with the probe calls removed |
| `0002-rt64-switch-queue-wait-counters.patch` | `e66d9e837c1cbdab7306b2377162bb4f20fd391b3c7c7ed70a3b3f4d382d8901` | Workload/present barrier spin counters; measurement only; byte-identical to the legacy `../patches/0002-...` |
| `0003-rt64-nested-timing.patch` | `11187d8342c2f2a90d4191cf38e21aefee7b84ae72957439b31b34cc7e1dae3f` | Nested `send_dl`/`checkRDRAM`/`fullSync`/`renderAndSynchronize` timing slots and synchronous framebuffer GPU timestamps; measurement only, plus one semantically identical local extraction at the colour/depth copy call (same clamped extent) |
| `0004-rt64-single-pass-candidate.patch` | `37DAB9899D2F682DCCB9E9E9CDB0175A1ACF8AF60C1A9F2649636602C67B6675` | Makes the pinned `ENABLE_HIGH_RESOLUTION_RENDERER` macro overridable (default still `1`), adds a one-shot run-time selection of the same removal that is only accepted before the render threads start, guards the RDRAM present path against an empty storage buffer, and adds measurement-only counters (secondary renders, idle submissions, presents, screen-copy content, shader selection) |

`0004` is inert unless the application selects the single-pass mode before
`Application::setup()`. It does not change desktop behaviour, does not remove
the native framebuffer render, the RDRAM copies or the present queue, and does
not introduce a new renderer. See [`../../../docs/m04/single-pass.md`](../../../../docs/m04/single-pass.md).

## Provenance of 0001

The 2026-12-12 performance artifact (`A7F2568D...`, frozen under
`out/frozen/m04-perf-20261212/`) was staged with a **clean** 0001 that was not
committed. Its manifest recorded `d42ed0a4...`, but that file no longer exists;
the repository only contained the probe-enabled 0001. That probe patch cannot
stage the game build because its `t05b_probe.h` includes are outside
`SSSVNX_T05B_PROBE` guards.

`0001-rt64-switch-platform.patch` here is a reconstruction produced by diffing
the saved staged tree `out/rt64-frame-final/src` against the pinned RT64 source.
Evidence:

- re-staging the pin with only this patch reproduced
  `out/rt64-frame-final/src` **byte for byte** (all files except the manifest);
- adding the byte-identical 0002 reproduces `out/rt64-frame-perf/src`
  byte for byte;
- the staged tree from 0001+0002+0003 was also reproduced byte for byte by
  re-running `stage_rt64.py` (2026-12-13).

The reconstruction's file SHA is therefore **not** `d42ed0a4...`. The frozen
manifest hash identifies the old file, not this reconstruction. Equality is
established at the staged-tree level, which is what the compiler consumes.
Additional anchors:

- `out/rt64-frame-cleancheck/src/.sssvnx-stage.json` records the first
  reconstruction (`0001-clean.patch`, SHA `6a42acc6...`) and its tree is
  byte-identical to `out/rt64-frame-final/src`. The header added to 0001 later
  changed the patch-file SHA but not the staged output.
- `docs/m03/t05b/final-report.md` records `D42ED0A4...` as the platform patch
  used by the T05b final artifact, so the clean patch's identity predates the
  M04 performance campaign.
- `out/frozen/m04-perf-20261212/host/rt64-stage.json` identifies the tested
  `A7F2568D...` tree as 0001 `d42ed0a4...` + 0002 `e66d9e83...`. The production
  set reproduces that content and adds only 0003.

## Cost of the instrumentation

0003 adds 48 read-and-reset atomic slots, roughly 60 monotonic-clock reads per
display list, two `vkCmdWriteTimestamp` calls per synchronous framebuffer batch
and one 2-query pool created at renderer setup. There is no lock, allocation or
logging in the hot path. The `[r64]`/`[r64fb]` averages are measured under this
instrumentation; they are not byte-for-byte comparable to the uninstrumented
`A7F2568D...` baseline without allowing for that overhead.

