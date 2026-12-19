# HANDOFF - session resume brief (RETIRED / ARCHIVAL ONLY)

> **RETIRED 2026-12-19.** The owner permanently withdrew the special session-handoff workflow:
> this document is no longer read at session startup, is no longer generated or updated, and is
> not an active state source. The historical Session 55 brief below is preserved as archived
> evidence only. Authoritative current state and the single next action live in
> [`PROGRESS.md`](PROGRESS.md); session startup follows [`AGENTS.md`](../AGENTS.md). Do not create a
> replacement handoff file, template or next-session prompt.

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as N06 regression oracle), **M04A `ACTIVE`** (native source route, production path
since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded non-restarting runs, canonical
`/switch/sssv-game/sssv-nx.nro`, isolated `--save-id` saves, production observer, intro profile,
Session 55 newscaster/SFX fix hardware validation `docs/HIL.md` 11.29; **D-79 console restart
prohibited without fresh explicit owner instruction**).

**Session 55 (2026-12-19)** started at clean `main` HEAD
`d0bb6347234f817a91e5092bb4b691b3e1bed222` with pinned `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` clean/untouched and SDK fork
`Hellsing/libultraship-nx` `8a9928f666ac3870a3ac85aac17803d6c5d91188` clean/unchanged. Session 55
fixes the owner-reported **intro newscaster silence** generically in the native 2.0I AL runtime
(no newscaster-specific workaround), preserves Session 54 music/audio infrastructure and the
opt-in `SSSVNX_NATIVE_AUDIO=ON` default-OFF policy. Pins, legacy target, real saves, aspect
policy and global config were not changed. No console restart occurred (D-79). No ROM-derived
audio is committed (all evidence/WAVs are local under gitignored `out/`).

## Root cause and generic fix (commits `6943f7b`, `526a5cc`, `3e26450`)

- **Proven root cause:** `switch/native/src/audio_al_synth.c:pv_push_event()` coalesced
  same-timestamp same-type voice events (last wins). `ALSndPlayer` PLAY emits `START, SET_PAN,
  SET_VOL(attack=0), SET_PITCH, SET_FXMIX` at timestamp T, then the same-callback
  `AL_SNDP_DECAY_EVT` calls `alSynSetVol(decayVolume, decayTime/pitch)` at the same T. Coalescing
  replaced the immediate attack `SET_VOL` with the decay ramp starting from `floor_gain=1e-4`
  over decay time (0.4-0.92 s for newscaster IDs 288-298), leaving them near-silent; IDs 157/158
  were fully silent. Upstream 2.0I AL parameter order is append-only FIFO (research verified).
  Music was unaffected because its same-timestamp updates were already equivalent ramps.
- **Fix:** `pv_push_event()` preserves FIFO order; only consecutive same-type same-timestamp
  scalar updates collapse when provably equivalent (both immediate or both ramp for volume), so
  immediate-vs-ramp ordering (the root cause) is preserved while bursts stay bounded (queue
  capacity 64; traced game bursts ~10-16). `AL_SNDP_DECAY_EVT` now acts only when
  `state->state == AL_PLAYING`. `sndp_purge_state` purges queued events and the event latched
  ahead in `sndp->nextEvent` on allocate/deallocate. Staged schedule diagnostic moved after
  `alSndpPlay` so it cannot perturb start timing.
- **Bounded read-only diagnostics/staging:** SFX/music voice tagging, per-source pre-summation
  PCM taps/counters, capped `SSSV_NATIVE_SFX_REQUEST/SCHED/REJECT/EXPIRE` markers (512/512/256/
  256), `SSSV_NATIVE_AUDIO_SOURCES` and `SSSV_NATIVE_AUDIO_SFX_IDS` report lines; six read-only
  insertions in staged `audiomgr.c`. `func_80132F70` request hook logs actual `D_801546E8[id]`
  pitch and adds `pitch-range` rejection. `*_preclip` means per-source pre-summation range
  crossings, not final output clipping. No mixing, volume, pitch, pan, queue-order or gameplay
  change.

## TDD, host verification and reviews

- Final host on committed tree `3e26450` (`out/native/evidence/session55/host-checks/cycle14-*`):
  - AL runtime host (WSL GCC ASan+UBSan): **281/0** (`cycle14-al.txt`) — includes same-time
    immediate/ramp volume, immediate->ramp->immediate, repeated same-type burst + alternating
    ramp/immediate pairs, nonzero-ramp negative control, SNDP preplay semantics, DECAY-after-stop,
    queued+latched purge, 8 slots, repeated/alternating, scalar pan/pitch FIFO + SNDP pitch,
    empty/sentinel/7-tick cases.
  - Original game manager host (`build_audio_game_host_test.py`, staged `audiomgr.c` + pinned
    `csplayer.c` + local ROM + timeline generated from pinned overlay1): base **10961/0**,
    news_sfx **9737/0** (55 events, 56 voices started/freed), news_music **9735/0**,
    news_combined **9737/0**; `HOST_NEWS_MIX compare_samples=2816000 mismatches=0`; zero voice
    steals, zero isolated output clipping.
  - Raw SFX bank coverage (`build_audio_sfx_coverage_host_test.py`): **662/0**,
    `valid_ids=262 empty_ids=37 decode_failures=0 silent_valid_ids=0 multi_sound_ids=0
    loop_ids=46`; empty slots are IDs 188-219 and 283-287; aliases 288-298 vs 32-42 are distinct
    bases/lengths/hashes; bank2 345 slots (308 nonempty) + bank1 10 = 318 instruments/381
    sounds/110 loops.
  - Mixed production-path coverage (`build_audio_sfx_mixed_coverage_host_test.py`): **38/0**;
    `valid=262 empty=37 alloc_fail=0 start_fail=0 cleanup_fail=0 silent=0 forced_stops=45
    natural_stops=217 blocks=10560 failed=0`.
  - Staging/contract **15 OK**; native Python discovery **232 OK**; audio contract probe
    `ok=true` (`native_audio_enabled.ok=true`, 32000 Hz/2ch).
  - Baseline RED comparison retained: `cycle1-red-al.txt` 196/3, `cycle6-red-vol-seq.txt`
    258/1, `cycle5-red-sndp-lifetime.txt` 256/10 (release-decay/stale-play genuine; 7 recycle-ID
    lines documented as harness artifact), `before-fix-game-host.txt` base 9733/12 and news_sfx
    9735/1.
- **ECC reviews** (`out/native/evidence/session55/reviews.md`): python-reviewer APPROVE WITH
  WARNINGS, code-reviewer APPROVE WITH WARNINGS, security-reviewer PASS LOW, cpp-reviewer
  approve with follow-ups + delta review (no memory-safety/lock-ordering/UAF defects; all
  MEDIUM findings fixed in `526a5cc`/`3e26450`: hook ordering, queue/coalescing, latched event
  purge, isolated zero-clip mix premise), tdd-guide evidence audit (aggregate coverage/mixed
  assertions, stronger alternating/pan/pitch/empty/sentinel/7-tick tests, scope clarifications,
  stale log removal, cycle5 note). Residuals recorded in `docs/RISKS.md` R82 and
  `voice-lifetime-audit.md`: original `audiomgr.c` latent defects (`stop_all_sounds` target,
  16-tick expiry wrap, allocation retry starvation, no ID range guard, dead u8 wrappers), native
  ADPCM loop-boundary/loop-state approximation, ramp floor `1e-4` vs unity, attack/pitch
  inconsistency, `VOL_EVT` decayVolume during attack, latent heartbeat/steal sync divergence,
  metrics failure-lock scope; interleaved distinct same-timestamp scalar events beyond 64 still
  fail-closed `voice-event-queue-full`.
- **Before/after host WAVs (local-only, `out/native/evidence/session55/audio/`):**
  `before/newscaster_sfx_only.wav` peak 1677/RMS 70509 -> `newscaster_sfx_only.wav` peak
  5423/RMS 679659; newscaster IDs 288-298 peak 123-2610 -> 5348-8474; `sfx_087_control.wav`
  peak 64 -> 1823; `sfx_143_control.wav` 4216 -> 5397; `title_music_host.wav` unchanged
  4312/RMS 1153920/256197 nonzero; combined equals clamped isolated sum (0 mismatches over
  2,816,000 samples). Required owner WAVs: `audio/newscaster_combined.wav`,
  `audio/newscaster_sfx_only.wav`, `audio/sfx_288.wav` (+ `before/` counterparts and
  `raw/raw_sfx_*.wav` raw decode references; 47 WAVs total, manifest `audio-comparison.json`).

## Candidate, audits and bounded hardware validation

`out/native/build-m04a-s55-audio` (build `m04a-s55-audio-20261219`, fresh stage
`out/native/build-m04a-s55-audio/stage`, `SSSVNX_NATIVE_AUDIO=ON`, DIAGNOSTIC=OFF,
LINK_GAME/OVERLAY2_LINKED ON, pinned `1ed404c` / `8a9928f6`):

- NRO `64C863842EFEC606FAD78C5CE753D59932989FED236B5AA06407D025C06859BF` (13,655,307 B)
- ELF `45356FDF190C048BB4E5F6CB845A4A6F1389AD585868DD056B07409A9CCC953D` (34,916,416 B)
- map `AE89CABBDC2323C0136955A6B4CEC0EF6B8917C6B1940B91733331724D03754C` (16,579,376 B)
- NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88` (16,384 B)
- Build audits: native link PASS bytes=16,388,013; UAM isolation PASS 13/0; public API/UAM
  checks PASS; diagnostic trace markers absent (`build-audio-candidate.txt`).

Bounded non-restarting canonical `/switch/sssv-game/sssv-nx.nro` run (agent-observed only):

- Preflight `recovery-20261218-235517-3jyk`: `ok=true canTransfer=true` screen sphaira, FW
  22.5.0 / Atmosphère 1.12.2 / sys-autopilot 1.6.0, authEnforced true, battery 87%, uptime
  378,948 s, `restartAuthorized=false`.
- **`nxlink-20261219-s55-audio-r1`** (`production_run.py --profile intro`, args
  `--seconds=110 --stall-seconds=30 --save-id=m04-s55-audio-r1`, timeout 150 s, empty input,
  fresh isolated save): **PASS**, elapsed 123,151.79 ms, nxlink exit 0, local/on-card SHA
  matched, `RESULT: PASS`, `APP_EXIT=clean`, `SSSV_NATIVE_RESULT PASS`, deployment nxlink,
  observerComplete=true 20/20 stages, finalLogIdentityValid=true, final title state frame 4149
  `state=3 overlay_state=1 level=0 tcnt=0 pwin=1 pdrawn=1`, isolated save reads=4/read_fail=4/
  writes=6/write_fail=0/io_failed=0, inputCleared=true.
- Audio markers: `SSSV_NATIVE_AUDIO_CONFIG requested_rate=32000 sample_length=1024
  desired_buffered=3200 channels=2`; `SSSV_NATIVE_AUDIO_INIT engine=native-2.0i rate=32000
  pvoices=20 vvoices=24 banks=2 instruments=318 sounds=381 loops=110 books=381 seqs=30 fx=6`;
  `SSSV_NATIVE audio=enabled engine=native-2.0i`; final report frames=3,519,600 samples=7,039,200
  nonzero=5,811,895 peak=12,528 rms_milli=961,129 clipped=0 voices=1,424 stolen=0 freed=1,415
  failures=0 ai_sub=ai_acc=3,519,072 ai_rej/drop/under/over/err=0 q=700 peak_q=2; SOURCES
  REPORT sfx_req=226 sfx_req_invalid=0 sfx_sched=229 sfx_alloc=229 sfx_start=229 sfx_stop=229
  sfx_done=229 sfx_reject=0 sfx_expire=0 sfx_voices=229 sfx_voices_freed=229
  sfx_frames_nz=1,514,433 sfx_peak_l=12,373 sfx_peak_r=12,528 sfx_preclip=0 music_voices=1,195
  music_voices_freed=1,186 music_frames_nz=2,343,136 music_peak_l=9,729 music_peak_r=9,848
  music_preclip=0 last_req_id=86 last_req_vol=20,480 last_req_pitch_milli=1,000.
- All 37 newscaster high-ID requests matched the host timeline counts and order
  (288:5 289:2 290:3 291:2 292:3 293:2 294:3 295:6 296:4 297:3 298:4), vol 21,760, request
  pitch 1,200, pan 0; scheduled effective pitch 900 milli / vol 17,408; reward 86 at last
  request logged actual pitch 1,000; ID 87 18 requests/18 scheduled; 0 reject/expire markers,
  no audio/fatal errors. GFX accepted/translated/executed/presented=5,774, dropped/rejected/
  failed=0, sprite_frames=3,093, 375 intro lines, scene states 0,1,2,3,5,6,9.
- Restore: first `ready` attempt (`recovery-20261218-235745-7hx2`) hit transient transport
  errors and ended `screen-unverified` (HOME screenshot shows Sphaira active/suspended; no
  restart, input cleared); non-restarting retry `recovery-20261218-235819-mmi0` returned `ok=true`,
  `state=netloader-ready`, `screen=home`, `canTransfer=true`, `inputCleared=true`,
  `restartAuthorized=false`, uptime 379,130 s (**+182 s continuous; console restarted NO**).
- Raw run `out/hil/runs/nxlink-20261219-s55-audio-r1/`; evidence
  `out/native/evidence/session55/hardware/` (`hardware-summary.md`, `hardware-metrics.json`,
  `audio-hardware-extract.txt`, `production-run-r1.json`, preflight/post-run restore files).

## Evidence levels and known limitations

- **VERIFIED (hardware markers):** audio backend initialized 32000 Hz stereo; original game
  manager requested/scheduled all 37 newscaster high-ID events + reward 86 in the intro; SFX
  source produced 1,514,433 nonzero frames (peaks 12,373/12,528) with 0 preclip; music source
  produced 2,343,136 nonzero frames (peaks 9,729/9,848); AI accepted all 3,519,072 frames;
  clean exit; isolated save; no console restart (D-79).
- **VERIFIED (host):** root cause, before/after WAVs (`audio/`, `audio/before/`),
  `raw/` decode references, full 262-ID bank/mixed coverage, exact mix sum, original game-manager
  timeline, control IDs 143/87/reward 86/empty 188/sentinel 10000.
- **NOT VERIFIED:** human audible/listening confirmation and named-human N08 acceptance; no
  speaker/PCM capture (SysDVR deferred); ID 143 was not requested in the intro-only hardware
  window (host/raw verified); raw/mixed coverage are production-path audits, not bit-exact
  original-RSP oracle; legacy Recompile target/save data/aspect policy untouched.
- **Evidence docs:** `out/native/evidence/session55/` (`README.md`, `baseline-investigation.md`,
  `newscaster-timeline.json/.csv/.md`, `full-width-id-alias-trace.md`,
  `first-divergence-matrix.md` (19 rows), `voice-lifetime-audit.md`, `TDD.md`, `reviews.md`,
  `final-regression-results.md`, `audio/`, `hardware/`, `host-checks/`).

## Commit and push state

- Code commits on `main`: `6943f7b` (root-cause fix + lifetime + diagnostics/tests),
  `526a5cc` (coalescing/queue + diagnostics correctness), `3e26450` (latched purge + hook order +
  oracle hardening). Pins unchanged/clean; no binary/ROM/ROM-derived audio committed.
- Docs commit records Session 55 evidence, `docs/PROGRESS.md`, `docs/HANDOFF.md`, `docs/HIL.md`
  11.29, `docs/RISKS.md` R82, `docs/milestones/M04A-native-source-route.md`,
  `switch/native/tests/README.md`; pushed to existing `origin/main`.
- Test-only follow-up `8f48f9a`: final code-reviewer delta review returned APPROVE (no
  critical/high/medium findings); two LOW notes addressed (29 ramp/immediate pairs = 63 events
  pin 64-entry capacity; combined-mode clip-gate comment). AL cycle15 281/0, game host 4 modes
  PASS + mix 0 mismatches, staging 15 OK; production source/hardware candidate unchanged.

## Not performed / residuals / exact next action

- No console restart (D-79); no firmware/bootloader/NAND/sysmodule/clock/voltage changes; no
  ROM-derived data committed; no milestone closure/binary release.
- Named-human listening/audible review NOT PERFORMED; SysDVR speaker capture deferred; R81
  residuals preserved (dry pass-through ignores fxmix/reverb, clean-room mixer not bit-exact,
  no AI mutex, bridge fail-closed, local ignored WAVs/host builders need WSL+ROM, default
  audio-disabled fallback); R82 records Session 55 residuals.
- **Exact next action (single, in `docs/PROGRESS.md`):** Owner/named-human listening review of
  the Session 55 local audio evidence and hardware summary
  (`out/native/evidence/session55/audio/newscaster_combined.wav`,
  `newscaster_sfx_only.wav`, `sfx_288.wav`, their `before/` counterparts, and
  `out/native/evidence/session55/hardware/hardware-summary.md`) to confirm the original
  newscaster/newscaster SFX are audible on hardware, keeping D-79 no-restart binding,
  audio-disabled as fallback and R65 deferred; do not claim audible/N08 acceptance, milestone
  closure or binary release before that review.
