# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as N06 regression oracle), **M04A `ACTIVE`** (native source route, production path
since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting runs, canonical
`/switch/sssv-game/sssv-nx.nro`, isolated `--save-id` saves, production observer, intro profile,
Session 54 native audio hardware validation `docs/HIL.md` 11.28; **D-79 console restart prohibited
without fresh explicit owner instruction**).

**Session 54 (2026-12-18)** started at clean `main` HEAD `f3bf278` with pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` clean/untouched and SDK fork
`Hellsing/libultraship-nx` `8a9928f666ac3870a3ac85aac17803d6c5d91188` clean/unchanged.
Session 54 implements **opt-in original game audio** behind `SSSVNX_NATIVE_AUDIO=ON`
(`build_native.ps1 -NativeAudio`); the default build remains audio-disabled with the same
`SSSVNX_NATIVE audio=disabled reason=n07-deferred` staging marker, `al_stubs.c` boundary and
`raw->InitAudio({})` path. Pins were not changed. Legacy target, real saves, aspect policy,
global config and unrelated rendering were not changed. No console restart occurred (D-79).

## What Session 54 implemented (Candidate C, clean-room original code)

- **Native 2.0I AL runtime (`switch/native/src/audio_al_*.c`, `audio_mixer.c`):**
  bank/sequence-file parsing into a static 384 KiB native arena while preserving the original
  278,000 B game audio heap; bounded CSeq parser (relative multi-track deltas, loops, tempo,
  running status, note duration); original pinned `csplayer.c` ALCSPlayer; clean-room AlsndPlayer;
  VADPCM (9 B/16-sample 2.0I frames, orders 1..8) and raw16 decoding; pitch/volume/pan/envelope
  ramps; equal-power pan; voice allocation/stealing; loop restart using loop state.
  `alAudioFrame` mixes directly into the 32000 Hz stereo signed 16-bit output buffer and emits
  one `A_SPNOOP` Acmd marker, preserving the game's `M_AUDTASK` reply/double-buffer contract.
  Recursive AL lock protects public AL APIs and `alAudioFrame`.
- **AI timing model (`audio_ai.c`) and PCM bridge (`audio_bridge.cpp`):**
  `osAiSetFrequency` 8-96 kHz (game requests 32000 Hz), bounded 8-buffer FIFO, monotonic clock
  hook, `osAiGetLength` remaining bytes, synchronous submit hook. Bridge reuses unmodified SDK
  `AudioPlayerPlayFrame`/`AudioPlayerBuffered`/`AudioPlayerGetDesiredBuffered`/
  `GetNumAudioChannels`, rejects at the SDK 6000-frame silent-drop gate, is mutex-protected,
  fails closed on channel mismatch/queue-full/oversized submit, and unbinds AI hooks before
  context teardown. `lus_platform.cpp` requests 32000 Hz/1024/3200/stereo only when audio is ON.
- **Scheduler and game integration:** `libultra_compat.c` routes `M_AUDTASK` from
  `g_schedulerCmdQ` to a dedicated audio worker queue; `audio_task.c` validates exactly one
  8-byte `A_SPNOOP` marker; worker posts the game completion message once and joins on bounded
  shutdown. `game_glue.cpp` wires ROM/output resolver/failure hook/report and fails the run if
  `sssv_audio_failed()`. `libultra_native_extra.c` guards its old `osAiSetFrequency` stub when
  audio is ON; CMake renames SDK's TODO AI symbols (`lus_osAiGetLength`/`lus_osAiSetNextBuffer`).
- **Staging (`stage_game_sources.py --native-audio`):** retains original thread-6
  `initialise_audio((s32 *)&D_80286328)` (marker `SSSV_NATIVE audio=enabled engine=native-2.0i`)
  and applies only unique-anchor LP64/big-endian seqfile adaptations (`sssvnx_audio_seqfile_size`,
  `sssvnx_audio_seqfile_dma_bytes`, offset width cast, `sssv_audio_register_sequence`); malformed
  seq lengths >0x7FFF rejected, failure paths install safe native empty ALSeqFile/ALBankFile
  headers, registration bounded to tracked allocation.
- **CMake/build:** `SSSVNX_NATIVE_AUDIO` defaults OFF and requires `SSSVNX_NATIVE_LINK_GAME=ON`
  and `SSSVNX_NATIVE_LUS=ON`; audio runtime/task/bridge sources added only in guarded branches;
  `m` linked only when audio ON; `build_native.ps1 -NativeAudio` validates `-LinkGame`.

## TDD, host verification and reviews

- Commits pushed to existing `origin/main` (fast-forward `f3bf278..057ba9c`): `009e01b` RED mixer/AI -> `6ce4d9a` GREEN (mixer **85/0**, AI
  **36064/0**); `7128bfe` GREEN AL runtime (**148/0**); `24eef45` integration +
  review/security hardening (final AL **182/0**; original staged `audiomgr.c` + pinned
  `csplayer.c` + local owner ROM integration **1374/0**; scheduler route/validation **18/0**;
  probe/staging **15 OK**; native Python discovery **232 OK**; `057ba9c` docs record + wording follow-up pushed).
- CSeq multi-track positive-delta regression RED `out/native/evidence/session54/host-checks/cycle2-cseq-red.txt`
  (`checks=169 failures=3`) -> GREEN `cycle2-cseq-green.txt` `169/0`; cause was absolute-tick
  subtraction clamping relative deltas to 0, fixed to relative per-track deltas.
- Original game host integration (`cycle3-game-host.txt`, WSL GCC ASan+UBSan): 2 bank files,
  2 banks, 318 instruments, 381 sounds, 110 loops, 381 books, 30 sequences, heap 250000/278000,
  arena 101632/393216; title track 19 -> seq 18 produced 128,208 stereo frames (256,197 nonzero,
  peak 4312, RMS 1153.9 milli, 0 clipped, voices 10/6); SFX 143 produced 64,000 frames (peak
  4216); AI 240,208 submitted=accepted, 0 rejected/underrun/overrun/errors; local-only WAVs
  `out/native/evidence/session54/audio/title_music_host.wav` and `sfx_143_host.wav`.
- Audio contract probe `ok=true` (`native_audio_enabled.ok=true`, 32000 Hz/2ch):
  `out/native/evidence/session54/audio-contract-probe.json`.
- Independent ECC reviews (`cpp-reviewer`, `code-reviewer`, `python-reviewer`,
  `security-reviewer`) recorded in `out/native/evidence/session54/reviews.md`; all findings
  addressed before final hardware validation (LUS disabled guard, CMake flag validation,
  bridge mutex/shutdown/unbind, failure lock/hook-once, volatile flags, single-marker validation,
  eventCount/gain/CSeq fixes, malformed seq length/registration bounds, bridge frame cap,
  sub-sample delta handling; tests/probe hardening).
- **Hardware-only bug found and fixed:** r1 failed at intro frame 610 with
  `player-zero-delta` (536,064 audio frames generated, 535,520 accepted). A positive csplayer
  ALMicroTime delta shorter than one 32000 Hz sample rounded to 0 and was treated fatal.
  `audio_al_synth.c` now fails only on `delta <= 0` (`player-nonpositive-delta`) and advances a
  positive sub-sample delta by one output sample; regression `test_subsample_player_delta` passes
  (AL **182/0**). r2/r3 PASS.

## Candidate, audits and bounded hardware validation

`out/native/build-m04a-s54-audio` (build `m04a-s54-audio-20261218`, fresh stage
`out/native/build-m04a-s54-audio/stage`, `SSSVNX_NATIVE_AUDIO=ON`, DIAGNOSTIC=OFF,
LINK_GAME/OVERLAY2_LINKED ON, pinned `1ed404c` / `8a9928f6`):

- NRO `DF709DB700E91286A9ADD8B42BA61C5A5C1B332FB9A0DCDE5458B180C660EF3C` (13,651,211 B)
- ELF `E70A365C82671A441E25D4F5653DA97565A0ACD68082A0BC13DE3A331C4244DD` (34,908,408 B)
- map `2BAB7D2B68FE5CD501370E3FBE838DD6A3CFEB2430F176A276960682BF0309DF` (16,573,967 B)
- NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88` (16,384 B)
- Link audit PASS bytes=16,382,648; UAM isolation 13/0 trace absent.

Bounded non-restarting canonical `/switch/sssv-game/sssv-nx.nro` runs (agent-observed only):

- `nxlink-20261218-s54-audio-r2` (`--seconds=150 --stall-seconds=30 --save-id=m04-s54-audio-r2`,
  timeout 220 s): **PASS**, elapsed 155,640.91 ms, on-card SHA matched, `RESULT: PASS`,
  `APP_EXIT=clean`; audio failures=0, AI/bridge 4,799,408/4,799,408 accepted, rejects/drops/
  underruns=0, queue_max=1856 desired=3200 channels=2; GFX 8,169/0 presented; restore
  netloader-ready/home uptime 374,503 -> 374,661 s (+158 s continuous).
- `nxlink-20261218-s54-audio-r3` (`--seconds=180 --stall-seconds=30 --save-id=m04-s54-audio-r3`,
  timeout 250 s): **PASS**, elapsed 185,806.78 ms, on-card SHA matched, `SSSV_NATIVE_RESULT PASS`,
  `RESULT: PASS`, `APP_EXIT=clean`, isolated save reads=4/read_fail=4/writes=6/write_fail=0/
  io_failed=0, no audio/fatal errors in 11,493 lines. Markers:
  `SSSV_NATIVE_AUDIO_INIT engine=native-2.0i rate=32000 pvoices=20 vvoices=24 banks=2
  instruments=318 sounds=381 loops=110 books=381 seqs=30 fx=6`, `SSSV_NATIVE audio=enabled
  engine=native-2.0i`, `SSSV_NATIVE_AUDIO_CONFIG requested_rate=32000 sample_length=1024
  desired_buffered=3200 channels=2`, bridge enabled `rate=32000 channels=2 format=s16 desired=3200`.
  Final audio report: frames=5,759,872 (179.996 s @32 kHz), samples=11,519,744, nonzero=9,849,814,
  peak=9848, rms_milli=834930, clipped=0, voices_started=2334, stolen=0, freed=2325, arena
  101632/393216, heap 250000/278000, failures=0, ai_sub=ai_acc=5,759,328, ai_rej/drop/under/over/
  err=0, peak_q=2. Bridge: submit_calls=10,779, submit_frames=accepted_frames=5,759,328,
  rejected/skipped/errors=0, queue_min/max/last=0/1904/1328, desired=3200, channels=2.
  GFX accepted/translated=9974, executed/presented=9973, dropped/rejected/failed=0,
  sprite_frames=5400, sprite_draws=8224, sprite_rects=238732. Scene states 0,1,2,3,5,6,9;
  title state 3 at frames 4149 and 9159 (`tcnt=0 pwin=1 pdrawn=1`), 388 intro-presented lines;
  audio PROGRESS across title window grew nonzero 3,676,075 -> 8,982,883 and voices 1211 -> 2265
  with zero failures. Restore netloader-ready/home, inputCleared=true, restartAuthorized=false,
  uptime 374,689 -> 374,877 s (**+188 s continuous; console restarted NO**).
- Raw runs: `out/hil/runs/nxlink-20261218-s54-audio-{r1,r2,r3}/`; hardware summary/extracts:
  `out/native/evidence/session54/hardware/` (`hardware-summary.md`,
  `audio-hardware-extract-r3.txt`, `r3-log-summary.json`, `r3-timeline-audio-summary.json`).

## Evidence levels and known limitations

- **VERIFIED:** backend initialized (LUS InitAudio 32000 Hz stereo S16 + bridge state enabled;
  original audio manager banks/seqs parsed); PCM generated (5,759,872 stereo frames, nonzero
  9,849,814, peak 9848, 0 clipped, 2334 voices); PCM submitted/accepted (5,759,328 frames AI and
  bridge accepted, 0 rejected/skipped/errors); original game content on host (title seq 18 +
  SFX 143 WAVs) and hardware path; graphics preserved (9,973/0 presented, no drops/rejects/
  failures, title states observed); isolated save; D-79 no restart.
- **VERIFIED INDIRECTLY:** device queue consumption — SDL queued-audio depth bounded 0..1904
  frames (last 1328) across 10,779 submissions without approaching the 6000-frame silent-drop
  gate, while AI underrun/overrun=0; no direct speaker capture.
- **NOT VERIFIED:** named-human audible confirmation; named-human N08 visual/audio acceptance;
  SysDVR capture (deferred); coverage instrumentation; MSVC refresh for unrelated suites.
- **Limitations (R81):** AL reverb/fxmix (`AL_FX_*`) ignored (dry pass-through); clean-room mixer
  approximate VADPCM/raw16/resampling, not bit-exact RSP aspMain; ADPCM loop-boundary
  interpolation holds previous sample instead of wrapping neighbor; no dedicated AI mutex
  (single-owner game-audio-thread writes, metrics reported near quiescence); LUS persisted
  channel config could override stereo and bridge fails closed on `GetNumAudioChannels()!=2`;
  queue-full/oversized submit sticky fail-closed; WSL GCC/ASan host builders and local ROM
  required for game integration test (returns 77 without ROM); local WAVs under ignored `out/`.

## Not performed / residuals / exact next action

- No console restart (D-79); no firmware/bootloader/NAND/sysmodule/clock/voltage changes; no
  ROM-derived data committed; pins unchanged and clean; no binary release/milestone closure.
- Named-human audible/N08 review NOT PERFORMED; external/N64 audio comparison NOT PERFORMED;
  reverb/aspMain bit-exactness NOT IMPLEMENTED; SysDVR capture deferred.
- **Exact next action (single, in `docs/PROGRESS.md`):** Owner/named-human audible/visual
  review of Session 54 bounded non-restarting hardware validation evidence
  (`out/native/evidence/session54/hardware/hardware-summary.md`,
  `out/native/evidence/session54/audio/title_music_host.wav`, `sfx_143_host.wav`, raw
  `out/hil/runs/nxlink-20261218-s54-audio-r3/`) to confirm actual speakers/audio content on the
  Switch, keeping R65 output-aspect policy deferred and the audio-disabled build as fallback;
  do not claim audible/N08 acceptance, milestone closure, or binary release before that review.
  D-79 no-restart remains binding.
