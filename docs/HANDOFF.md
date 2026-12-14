# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - the production path since ADR 0004 /
D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete with
overlay 2 open, N05 Sprite2D host proof 200/200, N06 host oracle, N07 deferred
by owner, **N08 blocked by the missing first native hardware frame**.

**Session 10 (2026-12-14)** executed the **one** authorized bounded hardware
diagnostic run of the reviewed diagnostic artifact
`out/native/build-m04a-diag/sssvnx-native.nro`
(build `m04a-diag-20261214`, SHA-256
`1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF`).
No durable startup file was created; the exact mechanism before successful
durable file creation in `userAppInit()` is now the localized open interval.
No NRO was rebuilt, no second application launch was made, and the frozen
title/legacy artifacts were untouched.

## Session 10 result

- **Preflight:** `switch_hil.py self-check` **30/30 PASS**, HIL unittest **48
  tests OK**, `auth-check` **401/200**, `ready --timeout 180` **61 ms** with
  `canTransfer=true`/`netloader-ready` (FW 22.5.0 / AMS 1.12.2, battery 62 %,
  charging). Lock absent, no nxlink process, port 28771 free. Nine native host
  suites re-run: all PASS, **551 checks total** (68/200/38/35/32/4/22/91/61);
  the previous 1,181 aggregate was an arithmetic/reference error (the unrelated
  legacy M03/T06 VI-present count is 1181/1181), not omitted suites. Docs
  corrected; diagnostic executable unchanged.
- **Artifact identity (verified):** NRO `1CA4790D...FC2BF` 12,324,920 B; ELF
  `CD8A8A51...A366` 26,896,864 B; map `B6CB40DD...2B63A` 14,705,997 B; NACP
  `A35F1E24...40242` 16,384 B. Configuration all required options ON/OFF as
  specified; embedded build/pins/path verified; frozen title artifact unchanged
  (`300EDE65...5EBE` / `CDBEFA39...C1FE` / `9908BE5D...F62C`). Local manifest
  has correct SHA-256 fields but stale ELF/map/audit byte-count metadata; use
  actual file sizes/hashes.
- **HIL one-shot discovery finding:** after `ready` got a positive UDP `bootnx`
  reply, `nxlink-run ... --ensure` started a fresh recovery flow that re-probed
  the consumed one-shot receiver, got `silent`, captured `unknown` screens and
  failed `no_netloader`/`screen-unverified` in 1.464 s **without transfer or
  launch** (preserved run `m04a-diag-20261214-143821-j0z1`). Not the app run.
  Correction in `docs/HIL.md` §11.2/§11.3: after `ready` reports
  `canTransfer=true`, run `nxlink-run` **without** `--ensure`.
- **The single bounded run:** `m04a-diag-20261214-143846-l2wk` on the reviewed
  NRO, remote `/switch/sssvnx-game/sssvnx-native-diag.nro`, args
  `--seconds=240 --stall-seconds=30 --run-id=m04a-diag-20261214-143846-l2wk`,
  host timeout 300 s, no input plan. Complete send `5669484 B (46.00%), 482
  blocks`, `starting server`/`server active ...`; stderr empty; on-card SHA-256
  matched local. No live `RUN_ID`/`RESULT`/`APP_EXIT`; timeout 300,773.57 ms,
  nxlink exit 1, PID 19612 terminated, `processLeaked=false`, verdict FAIL.
  `result.json` SHA-256 `EA6800CF...1D2C`.
- **Durable diagnostic:** `/switch/sssvnx-game/native-diag.log` **never existed**
  (HTTP 404 `no such file or directory` pre-run, twice immediately post-run and
  in the archived 13:58:57Z recheck; the locally built sys-autopilot 1.6.0
  source `out/hil/build/sys-autopilot-1.6.0/source/common/files.c:312-315`
  returns that only on `stat()` failure). No header, schema, build/run ID,
  checkpoints, notes, partial record or verdict exists. Some intermediate
  read attempts returned `ConnectionResetError`; no file bytes were ever returned.
- **Recovery:** during post-timeout recovery every screenshot returned `0xe0ce`
  (`HTTP 500 capture failed`). `0xe0ce` means capture unavailable; it does not
  identify the foreground app, prove a black display, or prove sleep. HOME tap
  recorded a transport error; after ~6 s unavailable, bounded recovery used
  authorized `POST /power/restart` (`acknowledged=true`, `bootPolls=97`,
  `unlockDispatchMs=58981`), unlocked HOME, relaunched Sphaira and restored
  `netloader-ready`/`canTransfer=true` in 69.7 s (`restore.json` SHA-256
  `FFFDA5FA...63FD`; its `at=13:43:51Z` is recovery start time; screenshot at
  13:44:57Z). Final `inputCleared=true`; post-run CLI `clear` -> `{"ok": true}`;
  status healthy (FW 22.5.0 / AMS 1.12.2, battery 66 % charging at recheck);
  device lock absent, no nxlink process, port 28771 free; archived
  `post-run-checks.txt` 7,235 B SHA-256 `BE424ED6...39ED3`. Application did not
  clean-exit; it was terminated by the reboot.
- **Crash/fatal:** crash dir 44 entries, fatal dir 1 entry, fatal_errors 0; newest
  entry mtime `1796973392` = 2026-12-11T07:16:32Z. **No new report for this run**
  (absence of a report is not proof no crash occurred).
- **Graphics/title:** none. No in-app screenshot (`0xe0ce`), no owner observation
  this session; post-reboot unlock images only. No graphics job, draw, present,
  frame, title, input or gameplay claim.

## Boundary and source corrections

The ELF disassembly confirms libnx `__appInit` calls strong **`__nx_win_init`**
(from `libnx.a(default_window.o)`, pulled in by `nwindowGetDefault`; GOT
`0xba17e8 -> 0x5f19f0`) **before** strong **`userAppInit`** (GOT
`0xba1d90 -> 0x18ef0`), after `fsInitialize`/`fsdevMountSdmc`/
`__libnx_init_cwd`. The previous call graph omitted `__nx_win_init`.

`userAppInit()` calls `sssv_diag_init()` -> `diag_sink_open()`:
`fsOpenSdCardFileSystem` -> `fsFsDeleteFile` (ignored) -> `fsFsCreateFile` ->
`fsFsOpenFile`, then header `fsFileWrite(Flush)`. `fsFsCreateFile` creates the
file before open/write, so a successful create followed by any `fsFsOpenFile`/
`fsFileWrite`/flush failure would leave an existing (empty/partial) file; the
console `stat` 404 proves creation never completed. The 404 is not a
reader-truncation artifact (same API hashed the NRO and listed crash/fatal
dirs). The direct sink opens `fsOpenSdCardFileSystem` itself and does not need
the `sdmc:` devoptab that `fsdevMountSdmc` mounts.

**Narrowest defensible boundary:** before successful durable diagnostic file
creation in `userAppInit()` — either libnx `__appInit` did not reach
`userAppInit` (including the unbounded `_appletInitialize` Application
focus/AM-busy wait or `__nx_win_init`/service startup), or
`fsOpenSdCardFileSystem`/`fsFsCreateFile` failed or blocked inside
`userAppInit` (`fsFsDeleteFile` could only matter by blocking before create).
H2–H6 are **NOT TESTABLE** (no durable checkpoint). H1 is **WEAKENED** as sole
explanation (possible co-factor); H7 is strongly supported for the pre-header
interval (constructor hang eliminated if diagnostics work); new H9
(diagnostic FS open/create failure), H10 (applet focus wait), H11
(`__nx_win_init`) and H12 (launch/chainload failure, weakly possible) are
classified in `docs/m04a/startup-diagnostics.md` §13.6.

**Upstream research** (full table in startup-diagnostics §13.7): libnx v4.12.0
(`7644c9b...`) `__appInit`/`_appletInitialize`/`default_window.c`/`fs.c`;
Sphaira 1.1.0 (`5beb09c...`, contemporaneous HATS; `nxlink`/`nro_launch`/
`envSetNextLoad`/hbl chainload); nx-hbloader 2.4.5 (`82b9512...`) applet type
passing; no public report found of the libnx focus wait hanging on FW
22.x/AMS 1.12.2; libnx master has no applet/focus fix. Parent directory
`/switch/sssvnx-game/` existed (Sphaira wrote the hashed NRO there). Fresh-context
ECC `code-reviewer` verified artifact/run evidence and required the wording
corrections applied here (H9 excludes create-success/open-write failure,
`fsdevMountSdmc` is not needed by the direct sink, `0xe0ce` headline softened,
distinct non-truncated stage file required for next markers, post-run checks
archived). No material disagreement remains.

## Immediate next action (one)

**Prepare and review a new diagnostic artifact** (new build ID; existing
session-10 artifact/evidence preserved) with a project-owned strong `__appInit`
override preserving libnx v4.12.0 order and **earlier durable markers** in a
**distinct bounded stage file** (e.g. `/switch/sssvnx-game/native-boot.log`,
with exact read-only HIL allowlist + write-deny tests), not the existing
`native-diag.log` which `userAppInit()` truncates on init (or alter init to
append/merge without truncation). At the earliest legal filesystem point record
raw init `Result`s, write a stage marker before `appletInitialize` (to separate
the unbounded focus/AM-busy wait), bracket `__nx_win_init` and `userAppInit`,
and record individual `diag_sink_open` Results with a devoptab `sdmc:` fallback
(verify duplicate-guard behavior of early fs init/mount), then run **one**
bounded title-only hardware diagnostic run and classify the first missing
stage. Do not rebuild or retry the session-10 NRO, do not repeat the frozen
title run, do not attempt gameplay/overlay2/audio, and keep the legacy
Recompile/RT64 artifact frozen. See `docs/m04a/startup-diagnostics.md` §13.8
and `docs/m04a/native-source-route.md` §17.

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native
  nxlink, bounded watchdog, isolated save, netloader restore. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change. A new explicit
  owner stop is obeyed immediately.
- After a positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure` (see `docs/HIL.md` §11.2/§11.3).
- Owner-authorized recovery/restart/unlock/close/restore is performed by the
  harness without human confirmation. Only report a physical blocker after
  bounded recovery with the exact reason.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not proof of sleep or foreground identity. Always clear input after failures.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
