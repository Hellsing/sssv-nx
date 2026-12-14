# M04A N08 — Native startup diagnostics and logging lifecycle (2026-12-14)

**Status:** host implementation + diagnostic artifact built and reviewed. **Hardware
verification: NOT PERFORMED.** No NRO was deployed, launched or run on the console
in this iteration.

**Scope boundary.** This record covers the host-side localization work requested
by [`../PROGRESS.md`](../PROGRESS.md) after the black-screen run
`m04a-title-20261214-110509` in
[`native-source-route.md`](native-source-route.md) §15. It does not claim a
frame, title, input or gameplay result, does not change the production
architecture (ADR 0004 / D-73), does not enable overlay 2 or N07 audio, and does
not modify the frozen title artifact, the legacy Recompile/RT64 evidence or the
pinned dependency checkouts.

---

## 1. Authoritative state verified at start

- Repository HEAD `97edab86a356536515ebee46b93b53f38797f2d6`, clean tree before
  the pass; `main`; no remote change or push.
- Pins re-verified at configure and by `git rev-parse HEAD`:
  `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3` (CC0-1.0),
  `MintCarasique/libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`
  (MIT), `MintCarasique/Shipwright-NX` reference
  `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac` (out-of-tree reference), both
  dependency checkouts tracked-clean.
- Frozen title artifact (`out/native/build-m04a-sprite2d/`) re-hashed and
  unchanged (all three match §14.4/§15.1):

  | Artifact | SHA-256 | Bytes |
  |---|---|---:|
  | `sssvnx-native.nro` | `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE` | 12,312,632 |
  | `native/sssvnx-native.elf` | `CDBEFA39003E7AACBD369A227DF54A7DAA89CE7D1E1E00191EC80A3EAFDBC1FE` | 26,816,208 |
  | `sssvnx-native.map` | `9908BE5DF0AA0C9E95CDE7FE20045550C0E4EEE1EF78712359D1BA581153F62C` | 14,688,430 |

- M03 `DONE`; M04A `ACTIVE`; M04 legacy Recompile artifact `ACTIVE`/frozen;
  N03 host-complete; N04 asset/address closure complete with overlay 2 open;
  N05 Sprite2D host proof 200/200; N08 blocked by the missing first native
  hardware frame; HIL operational; the old 5.65 MB transfer-limit reading
  remains retired and was not reopened.
- The frozen ELF's embedded strings were checked: `SSSVNX_BUILD_ID` and the pin
  macros were **not defined for the native target** in the prior build, so the
  frozen artifact reports `build=m04a-native-bringup`, `sssv=unknown`,
  `lus=unknown`. This pass fixes the native target's compile definitions for the
  new artifact; the frozen artifact itself is not rebuilt or rewritten.

---

## 2. Verified startup call graph and blocking boundaries

The frozen ELF is ELF64 DYN AArch64 with 81 `.init_array` entries (0x288 bytes):
`globals_io.cc`, `frame_dummy`, project/libultraship/ControlDeck/Config/Gui
constructors, Mesa/NIR/uam global constructors and libstdc++ locale/exception/
fmt globals. Disassembly of the entries found only local table/string/refcount/
`getenv` construction, so a static-constructor deadlock is unlikely; it is not
impossible, so the new artifact records a pre-constructor marker.

### 2.1 Earliest application-controlled point (libnx v4.12.0 contract)

`switchbrew/libnx` tag `v4.12.0` (commit `7644c9b26099aa2d2145bc72a21ee24190e92085`,
installed `4.12.0-1`) `nx/source/runtime/init.c` `__libnx_init` and
`nx/source/runtime/argv.c` establish the exact order:

```text
crt0 -> __libnx_init
  envSetup -> newlibSetup -> virtmemSetup -> __libnx_initheap -> __libnx_init_thread
  argvSetup()                    # argv.c; calls nxlinkSetup() from runtime/nxlink.c
  __appInit()                    # init.c
    smInitialize -> setsys version -> appletInitialize
      (Application: waits until AppletFocusState_InFocus; no timeout)
    -> hidInitialize -> timeInitialize + __libnx_init_time
    -> fsInitialize -> fsdevMountSdmc()   # Result ignored by libnx
    -> __libnx_init_cwd()
    -> userAppInit()             # weak hook; before any .init_array constructor
  __libc_init_array()            # all static constructors
  main(argc, argv)
```

The diagnostic build implements `void userAppInit(void)` in
`switch/native/src/platform_switch.c`. It runs after `fsInitialize`,
`fsdevMountSdmc` and `argvSetup` (so `--run-id=` and `_NXLINK_` parsing are
already complete) and before all `.init_array` constructors. It uses only direct
libnx FS/tick APIs and the allocation-free `startup_diag` core: no
stdio/malloc/libstdc++/libultraship/SDL/graphics dependency. This is the earliest
safely supported application-controlled point; it avoids overriding `__appInit`
or injecting filesystem calls into an arbitrary constructor. The built ELF
confirms `__appInit` calls `fsInitialize` -> `fsdevMountSdmc` ->
`__libnx_init_cwd` -> `userAppInit`, and `userAppInit` is a strong `T` symbol.

### 2.2 Application call graph (main thread unless noted)

```text
main() [native_main.cpp]
  sssv_diag_record(MAIN_ENTER)
  sssv_run_state_reset()
  parse args/shared --run-id validation
  sssv_native_rom_set_path -> sssv_native_gfx_job_init
  sssv_native_platform_init [platform_switch.c]
    sssv_platform_log_init [platform_logging.c]
      appletSetAutoSleepDisabled(true)         # Result recorded
      socketInitializeDefault()                # Result recorded
      nxlinkStdio() == nxlinkConnectToHost(true,true)
        bounded poll <= 1 s only when connect returns EINPROGRESS
        redirects stdout/stderr via dup2 on success; returns fd or <0
    print SSSV_NATIVE_BOOT/PINS/LIMITS/LOGGING/DIAG
  appletGetAppletType / appletGetOperationMode (notes)
  sssv_native_lus_init [lus_platform.cpp]
    Ship::Context::CreateUninitializedInstance (owned immediately)
    Step InitLogging -> InitConfiguration -> InitConsoleVariables
         -> ControlDeck -> InitResourceManager -> InitConsole
         -> InitWindow -> InitAudio -> InitEventSystem
    (each Step records ENTER/RETURN with boolean result)
  sssv_native_game_boot [game_glue.cpp]
    token init/registry registration
    sssv_native_rom_load  (reads sdmc:/switch/sssv/rom.z64, 8 MiB, header/CRC/name/country)
    func_80125950(0) -> osInitialize(); clear_framebuffer(); init2()
      init2 starts thread1 -> thread1 creates thread6/thread7, starts thread6, idles
  run loop (deadline checked ONLY here, between run_frame calls)
    sssv_native_game_run_frame [game_glue.cpp]
      sssv_native_gfx_pump(2 ms) [gfx_submit.cpp]
        condvarWaitTimeout(2 ms) -> idle HandleEvents + input_pump, or
        RenderJob (main thread):
          Ship::Context / Fast3dWindow checks -> DrawAndRunGraphicsCommands
            Interpreter::StartFrame -> Run -> gui EndDraw -> Interpreter::EndFrame
              GfxRenderingAPIDeko3d::EndFrame: dkQueueSubmitCommands,
              dkQueuePresentImage, dkQueueSignalFence, dkQueueFlush
      gfx/scheduler/DMA/ROM/run-state checks
  shutdown: gfx_job_abort -> scheduler_shutdown -> threads_shutdown -> lus_shutdown
            -> final verdict/result output -> platform_shutdown
```

### 2.3 Indefinite blocking points found by source analysis

- **Deadline blind spots:** `--seconds` is evaluated only between
  `sssv_native_game_run_frame()` calls (`native_main.cpp`). The deadline is
  created after `platform_init`, `lus_init` and `game_boot`; a blocking call in
  any of those, or inside the first `RenderJob`, bypasses both the deadline and
  the stall watchdog (the stall check also only runs between calls and after
  `game_frames > 0`).
- **libnx startup:** `_appletInitialize` waits unbounded (`UINT64_MAX`) for
  Application focus before `userAppInit`; `__syscall_thread_create` waits for
  thread startup confirmation. Neither can be interrupted by the app.
- **Platform logging:** `socketInitializeDefault` performs service IPC and
  creates ~2.8 MiB of BSD transfer memory (`0xAF000 * sb_efficiency 4` for the
  default 3-session config in `nx/source/runtime/devices/socket.c`); normally
  bounded, failure was previously unchecked. `nxlinkConnectToHost`
  (`nx/source/runtime/nxlink_stdio.c`) is bounded to ~1 s on EINPROGRESS, but
  does not read `SO_ERROR`; on success libnx leaves `errno=EINPROGRESS`, and its
  immediate-failure branch calls `close(err)` with the errno value rather than
  the socket fd (upstream libnx v4.12.0 behavior; not patched here). Callers must
  close the returned fd (`nxlink.h` contract).
- **libultraship creation/window:** `Fast3dWindow::Init` calls
  `SDL_Init(SDL_INIT_VIDEO)` / `SDL_CreateWindow` (return values not checked
  upstream), `Ship::Switch::Init(PostInitPhase)` (which calls
  `appletInitializeGamePlayRecording()` allocating a **96 MiB** `tmemCreate`
  with ignored Result, `appletHook`, `clkrstInitialize`, `ApplyOverclock`),
  ImGui SDL2 init, `GfxRenderingAPIDeko3d::Impl::Init` (deko3d device/queue/
  command/memory blocks, shader compiler thread creation), then `CreateSwapchain`
  (`nwindowReleaseBuffers`, `nwindowSetDimensions`, `dkSwapchainCreate`).
- **ResourceManager:** `Context::InitResourceManager({}, {}, 2, true)` expands an
  empty archive list to `GetAppDirectoryPath()` (`.`, because `NON_PORTABLE` is
  not defined) and `./mods`; `FolderArchive::Open` uses recursive
  `Directory::ListFiles`. If the process cwd were SD root (e.g. argv[0] without
  a slash, which `__libnx_init_cwd` would not chdir), this scan could be large;
  normally cwd is the NRO directory.
- **Audio:** `InitAudio({})` uses `AudioSettings` defaults (44.1 kHz/1024/2480),
  selects SDL and opens a device (`SDL_Init(SDL_INIT_AUDIO)`,
  `SDL_OpenAudioDevice(..., allowed_changes=0)`) even though N07 audio is
  deferred; it also writes config.
- **First frame / deko3d:** `ShaderCompiler::Get` waits on an unbounded
  `std::condition_variable` for the single compiler thread (`uam::init(true)`
  then `uam::compile`); a stalled/died worker has no timeout. Later deko3d
  frames use `dkFenceWait(..., -1)`, blocking `dkQueueAcquireImage` and
  `dkQueueWaitIdle`; queue error path enters `PrintErrorMessageToScreen`, which
  loops until Plus.
- **Shutdown:** `sssv_native_gfx_job_abort`, scheduler (500 ms/thread) and guest
  thread joins (250 ms/thread) are bounded; `sssv_native_lus_shutdown` destroys
  the staged context/SDL/deko3d/logger with no internal bound, and previously
  ran before final VERDICT/RESULT markers. The new checkpoints bracket it.
- **Game threads:** thread6/7 handshakes, DMA completion queues and SI events
  block on message queues with no timeout; the scheduler worker can block on the
  renderer hand-off while the main thread is blocked in `RenderJob`. Only main
  thread blocks defeat the application deadline.

---

## 3. Upstream research record

| Source | Revision / installed | Path / function | Finding applicable to SSSV-NX |
|---|---|---|---|
| `switchbrew/libnx` | `v4.12.0`, commit `7644c9b26099aa2d2145bc72a21ee24190e92085`; installed `4.12.0-1` | `nx/source/runtime/init.c` `__libnx_init`, `__appInit`, `__appExit` | Service/fs mount order; `userAppInit` hook runs after `fsdevMountSdmc`/`__libnx_init_cwd` and before constructors; `fsdevMountSdmc` Result ignored. |
| libnx | same | `nx/source/runtime/argv.c` `argvSetup`; `nx/source/runtime/nxlink.c` `nxlinkSetup` | argv parsed before `__appInit`; `__nxlink_host` populated from a final 16-char `<hex>_NXLINK_` arg (Sphaira/NXLink). |
| libnx | same | `nx/source/runtime/nxlink_stdio.c` `nxlinkConnectToHost`; `nx/include/switch/runtime/nxlink.h` | -1/ENETUNREACH if host unset; nonblocking connect + <=1 s poll; dup2 stdout/stderr; returns fd; caller closes fd; poll does not check SO_ERROR; stale EINPROGRESS on success; error branch `close(err)` bug. |
| libnx | same | `nx/source/runtime/devices/socket.c` `socketInitialize`, `socketExit`; `nx/source/services/bsd.c` | `socketInitializeDefault` returns `Result`; default BSD transfer memory ~2.8 MiB; creates soc devoptab; `socketExit` should only follow successful init. |
| libnx | same | `nx/source/services/applet.c` `_appletInitialize`, `appletSetAutoSleepDisabled`, `appletInitializeGamePlayRecording` | Application focus wait is unbounded before main; auto-sleep returns `Result` (NotInitialized if inactive); gameplay recording allocates 96 MiB tmem and is invoked by libultraship PostInitPhase. |
| libnx | same | `nx/source/kernel/condvar.c`, `mutex.c`, `runtime/newlib.c` | `condvarWaitTimeout` relocks on timeout `0xEA01`; userspace mutex `INVALID_HANDLE=0`; std::thread uses libnx `threadCreate` and waits for start confirmation. |
| `switchbrew/switch-tools` | `v1.13.1-1` installed; `src/nxlink.c` | `sendNROFile`, main server | Sends compressed NRO blocks then args; final `%zu sent (%.2f%%), %zd blocks` prints compressed bytes / original file size **after the send loop**; `-s` listens on 28771; no host IP is sent in the upload protocol (Sphaira supplies the `_NXLINK_` argument from the TCP peer address). |
| `MintCarasique/libultraship-nx` | `90af8e5d52e0999048d5a24256c2d242e5a3a4bc` | `src/ship/Context.cpp`, `src/fast/Fast3dWindow.cpp`, `src/fast/backends/gfx_sdl2.cpp`, `src/fast/backends/gfx_deko3d.cpp`, `src/ship/audio/Audio.cpp`, `src/ship/port/switch/SwitchImpl.cpp` | See call graph above; `StartNetLog`/`DetectAppletMode` only run from `Switch::Init(PreInitPhase)` which this executable does not call, keeping `platform_switch.c` the single logging owner; `GetAppDirectoryPath()` returns "." on Switch; deko3d shader compiler wait unbounded; `FIRST_GRAPHICS_PRESENT` verified to follow real `dkQueuePresentImage` inside `Interpreter::EndFrame`. |
| `HarbourMasters/Shipwright` / `MintCarasique/Shipwright-NX` | reference `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac` | `soh/soh/OTRGlobals.cpp` `InitOTR`, `OTRGlobals` ctor | Reference init order (`CreateUninitializedInstance`, config, CVars, ControlDeck, ResourceManager, Console, Window). Shipwright calls `Switch::Init(PreInitPhase)` before context creation; SSSV deliberately delegates live logging to `platform_switch.c` instead of importing a second owner. |
| `switchbrew/switch-examples` | upstream API reference | NXLink stdio example | Confirms nxlink stdio stdout redirect pattern; primary contract is the libnx header note to `close()` the returned socket fd. |
| `mkst/sssv` | `1ed404c386dba09450502b96b631643e343b09e3` | `src.us/main_1050.c`, `core/thread1.c`, staged `core/thread6.c` | `func_80125950` calls `osInitialize`, `clear_framebuffer`, `init2` (starts thread1 and returns); thread6 does ROM header DMA, TV mode, scheduler, controllers, EEPROM, overlay load and loops; thread1 busy-waits at OS idle priority. |
| Local spdlog (libultraship dependency) | staged in build `_deps/spdlog-src` | `details/file_helper-inl.h`, `sinks/rotating_file_sink-inl.h` | `file_helper::open` creates the parent directory and retries 5x/10 ms, then throws; `Context::InitLogging` catches `spdlog_ex` and returns false; release default log level is `warn`. |

---

## 4. Ranked hypotheses (evidence, against, discriminating observation)

| Rank | Hypothesis | Evidence for | Evidence against / bounds | Diagnostic observation that confirms/eliminates |
|---|---|---|---|---|
| H1 | **nxlink stdout redirect failed**, so all markers were silently discarded while the app continued into a later hang. | `socketInitializeDefault()`/`nxlinkStdio()` returns unchecked in the frozen build; `SSSV_NATIVE_BOOT` printed only after them; no durable fallback; libnx needs Sphaira's `_NXLINK_` argument; success/failure paths have stale-errno/no-SO_ERROR quirks. | Single-attempt native differs from legacy (12 retries + `boot.log`); if redirect worked, a hang before `SSSV_NATIVE_BOOT` would have to be in static init (unlikely per ELF), applet IPC, socket init or the <=1 s nxlink poll. | Durable `SOCKET_INIT_RETURN` Result, `NXLINK_CONNECT_SKIPPED` or `NXLINK_CONNECT_RETURN fd/errno`; later checkpoints prove whether startup continued. |
| H2 | **Hang inside `sssv_native_lus_init` before the game loop**, most likely `InitWindow` (SDL video/window, PostInitPhase 96 MiB tmem/ImGui, deko3d device/queue/heaps, shader thread start, swapchain) or `InitAudio`. | Native libultraship init has never been executed on the console (N03 console run NOT PERFORMED); `lus_platform` had no per-step markers; InitWindow chains unchecked SDL/deko3d calls; `InitAudio` opens SDL audio despite N07 deferred; no deadline during LUS init. | Most sub-calls are normally fast; SDL/deko3d are used by the reference port; without H1, BOOT/RUN_ID markers would have appeared before a LUS hang. | Last checkpoint among `LUS_LOG_*`, `LUS_CONFIG_*`, `LUS_CVARS_*`, `LUS_CONTROLDECK_*`, `LUS_RESOURCE_*`, `LUS_CONSOLE_*`, `LUS_WINDOW_*`, `LUS_AUDIO_*`, `LUS_EVENTS_*`; a returned `value=0` identifies a failed Init* result. |
| H3 | **`InitResourceManager` recursive FolderArchive(".") scan** hangs or is slow, especially if cwd is SD root. | Context expands empty archive list to `.`/`./mods`; `FolderArchive::Open` uses recursive directory iteration; `__libnx_init_cwd` only chdirs when argv[0] has a slash; no deadline around it. | Normally argv[0] is `/switch/sssvnx-game/...`, so `.` is small; no direct evidence of a huge directory scan. | Last checkpoint `LUS_RESOURCE_ENTER` with no `LUS_RESOURCE_RETURN`; `ARGV0` note shows whether argv[0] is a full path. |
| H4 | **First `RenderJob` blocks forever and bypasses the deadline** (unbounded `ShaderCompiler::Get` wait on `uam` worker, or deko3d acquire/present/fence wait / GPU-error static screen loop). | `ShaderCompiler::Get` condvar has no timeout; worker runs `uam::init(true)`/`uam::compile` after an 8 MiB-stack thread start; first shader creations occur inside `DrawAndRunGraphicsCommands` (`Interpreter::Run`/ImGui); no deadline check inside `run_frame`. | Requires H1 as well if no nxlink markers arrived; cached shaders may skip compile; deko3d first acquire/present normally quick. | Durable `FIRST_GAME_FRAME_ENTER` -> `FIRST_GFX_PUMP_ENTER` -> `FIRST_GFX_JOB_DEQUEUED` -> `FIRST_GRAPHICS_DRAW_ENTER` then absence of `FIRST_GRAPHICS_PRESENT` (hang inside draw/deko3d), or `FIRST_GRAPHICS_REJECT`/`DRAW_FAILED` numeric codes. |
| H5 | **Game boot failure (e.g. missing ROM at `sdmc:/switch/sssv/rom.z64`) followed by shutdown hang before final RESULT** (or liveness observation inconsistent with fast exit). | Native expects `/switch/sssv/rom.z64`; older HIL upload helper used `/switch/sssvnx-game/rom.z64`; `.sav`/ROM path not validated on console; LUS shutdown runs before final verdict markers and destroys SDL/deko3d/logger unbounded; game boot failure path previously printed no verdict until after teardown. | If teardown completed, app would exit quickly; owner observed app still active after 300 s. | `GAME_ROM_RETURN` value/extra and `ROM_PROBLEM` note (`open`/`size`/`crc`...); `SHUTDOWN_ENTER`/`LUS_SHUTDOWN_ENTER` without return identifies teardown hang. |
| H6 | **Game thread/input/DMA/scheduler issue** (thread6/7 handshake, DMA completion, `transition_drain` blocking receive, ControlDeck init vs main pump race). | Guest threads block on message queues; main pump calls `input_pump` right after game_boot while thread6 later calls `init_controllers`; worker/retrace 16 KiB stacks; failures call `appletExit()` early. | A worker-only hang does not stop main deadline; only main-side RenderJob block or shutdown matters; DMA posts exactly one completion. | Checkpoints through `GAME_ENTRY_RETURN`, `GAME_BOOT_RETURN`, first frame/pump/dequeued/present; absence/presence of `FIRST_GRAPHICS_PRESENT`. Deeper thread markers would require further instrumentation. |
| H7 | **Pre-main blocker:** libnx `__appInit` focus wait or a static-constructor deadlock (or applet-mode launch). | `userAppInit` is after libnx focus wait; `.init_array` has 81 constructors; no pre-main marker existed; `Ship::Switch::Init(PreInitPhase)`/`DetectAppletMode` is not called, so applet mode gives no warning. | ELF constructor disassembly is simple; legacy launches succeeded in Application mode; Sphaira NXLink path proved Application mode before. | Durable file with expected `RUN=` + `PREMAIN` but no `MAIN_ENTER` => post-`userAppInit` constructor hang; no file/fresh header at all => failure before `userAppInit` (libnx `__appInit` focus/service) or diagnostic FS unavailable; `APPLET_TYPE`/`OP_MODE` notes after main. |
| H8 | **Lower-level logging/config/audio side effect** (spdlog file open retries, config save, SDL audio open, filesystem contention). | spdlog creates `./logs` and opens `SSSV native.log` relative to cwd; `InitAudio({})` defaults open audio and save config; SDL_Init return values unchecked. | Bounded timeouts/retries in spdlog (5×10 ms) and config; not known to hang indefinitely. | Per-step `LUS_LOG_*`, `LUS_CONFIG_*`, `LUS_WINDOW_*`, `LUS_AUDIO_*` checkpoints and return values; `NATIVE_ENGINE context=ready` only after all steps. |

---

## 5. Diagnostic mechanism implemented

### 5.1 Path and lifecycle

- Fixed SD path: **`/switch/sssvnx-game/native-diag.log`** (libnx fs path,
  direct `fsOpenSdCardFileSystem` + `fsFs*` calls; no stdio, `fsdev`, nxlink,
  libultraship, SDL, graphics or heap dependency).
- Opened/truncated in `userAppInit()` at the earliest safe application hook;
  build ID from compile definition (now actually defined for the native target);
  run ID parsed from libnx `__system_argv` with the same validator used by
  `main` (`[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}`, no leading `.`/`=`).
- Header written as one bounded block:
  ```text
  SSSV-DIAG v1
  BUILD=m04a-diag-20261214
  RUN=<run-id or unset>
  PATH=/switch/sssvnx-game/native-diag.log
  ```
- Every record is one bounded line (`<=256` bytes; header `<=512`), written in
  one `fsFileWrite(..., FsWriteOption_Flush)` call and flushed again on close;
  sequence starts at 0 and increments once per successful record/note; records
  are capped at **256 records / 65,536 bytes** (fail closed
  `diag-limit-exceeded`). No unbounded retries; the first open/write/limit
  failure is sticky, stops further writes, and is surfaced to the run verdict.
- Values are exact signed/unsigned numerics (BSD `Result` recorded as its
  unsigned 32-bit value; `nxlink` fd and errno as a signed pair; `INT64_MIN`
  formatted without overflow). Notes and IDs are printable-ASCII sanitized
  (newlines, spaces, control bytes and `=` become `_`), preventing log-line
  injection.
- Stale evidence: each run truncates/recreates the file and writes its own
  `RUN=` ID. The hardware procedure uses a unique run ID; a stale/missing ID is
  rejected by the operator classification, and HIL cannot write the file
  (read-only exact allowlist entry). If the app fails before `userAppInit`, the
  previous file (or no file) remains and does not match the current run ID.
- Single writer invariant: all diagnostic calls are on the pre-main/main thread
  (`RenderJob`/`gfx_pump` run on the renderer-owner main thread); the guest
  scheduler worker has no diagnostic calls.
- Diagnostic failure semantics: `sssv_diag_unavailable()` is true for a sticky
  failure **or** if initialization was never successfully completed. The final
  verdict is recomputed after all fallible diagnostic writes (including the
  final `VERDICT` record) and **before** any `RESULT`/`APP_EXIT` line; no
  diagnostic writes occur after result output. A diagnostic failure can
  therefore never produce `PASS` or `PLATFORM_ONLY`.

### 5.2 Record format

```text
SSSV-DIAG v1
BUILD=m04a-diag-20261214
RUN=m04a-diag-20261214-example
PATH=/switch/sssvnx-game/native-diag.log
#0 PREMAIN value=0 extra=0 tick=123456
#1 MAIN_ENTER value=0 extra=0 tick=123999
#2 NOTE ARGV0=/switch/sssvnx-game/sssvnx-native-diag.nro tick=124001
#3 NOTE RUN_ID=m04a-diag-20261214-example tick=124002
...
#N VERDICT value=1 extra=0 tick=...
#N+1 NOTE VERDICT_NAME=PASS tick=...
#N+2 NOTE FIRST_FAILURE=ok tick=...
```

`value` is the primary signed numeric result/value; `extra` is a second number
(errno for nxlink, failure count for ROM, sequence for present, etc.); `tick`
is `armGetSystemTick()` (19.2 MHz CNTVCT). Header lines and `#<seq>` lines are
monotonic; notes use `#<seq> NOTE <KEY>=<sanitized-value> tick=<n>`.

### 5.3 Complete ordered checkpoint list and interpretation

| # | Checkpoint | Meaning / host interpretation |
|---:|---|---|
| 0 | `PREMAIN` | `userAppInit()` ran after libnx fs mount and before static constructors. Fresh `RUN=` + this line but no `MAIN_ENTER` = hang in constructors before main. |
| 1 | `MAIN_ENTER` | `main()` entered. |
| 2-3 | `RUN_STATE_RESET_ENTER/RETURN` | First-failure record reset. |
| 4 | `ROM_PATH_SET` | ROM path stored (note `ROM_PATH`). |
| 5-6 | `GFX_JOB_INIT_ENTER/RETURN` | Renderer handoff mutex/condvar init (pure userspace). |
| 7 | `PLATFORM_INIT_ENTER` | Platform lifecycle starts. |
| 8-9 | `AUTO_SLEEP_ENTER/RETURN` | `appletSetAutoSleepDisabled(true)`; `value` = raw Result (0 ok). |
| 10-11 | `SOCKET_INIT_ENTER/RETURN` | `socketInitializeDefault()`; `value` = raw Result. |
| 12 | `NXLINK_CONNECT_ENTER` | Socket init succeeded; about to call `nxlinkStdio()`. |
| 13 | `NXLINK_CONNECT_SKIPPED` | Socket init failed; nxlink was deliberately not called; `value` = socket Result. |
| 14 | `NXLINK_CONNECT_RETURN` | `value` = fd (>=0 success) or negative; `extra` = errno normalized to 0 on success. |
| 15 | `PLATFORM_INIT_RETURN` | Platform init returned; `value=0` success. |
| 16 | `LUS_INIT_ENTER` | `sssv_native_lus_init()` starts. |
| 17 | `LUS_CONTEXT_RETURN` | `CreateUninitializedInstance` result (1 ok/0 fail). |
| 18-19 | `LUS_LOG_ENTER/RETURN` | `InitLogging()` (spdlog thread pools + `./logs` file sink). |
| 20-21 | `LUS_CONFIG_ENTER/RETURN` | `InitConfiguration()` (`./sssv-native.json`). |
| 22-23 | `LUS_CVARS_ENTER/RETURN` | `InitConsoleVariables()`. |
| 24-25 | `LUS_CONTROLDECK_ENTER/RETURN` | ControlDeck creation + `SDL_Init(SDL_INIT_GAMECONTROLLER)`/mapping. |
| 26-27 | `LUS_RESOURCE_ENTER/RETURN` | `InitResourceManager` (`.`/`./mods` folder archive scan + 1-thread pool). |
| 28-29 | `LUS_CONSOLE_ENTER/RETURN` | `InitConsole()`. |
| 30-31 | `LUS_WINDOW_ENTER/RETURN` | `Fast3dWindow` + `InitWindow` (SDL video/window, PostInitPhase/gameplay recording tmem, ImGui, deko3d init/swapchain, shader compiler thread start). |
| 32-33 | `LUS_AUDIO_ENTER/RETURN` | `InitAudio({})` (SDL audio device open, config save). |
| 34-35 | `LUS_EVENTS_ENTER/RETURN` | `InitEventSystem()`. |
| 36 | `LUS_INIT_RETURN` | `value=0` success, `value=1` failure (the preceding step's RETURN identifies which). |
| 37 | `GAME_BOOT_ENTER` | `sssv_native_game_boot()` starts. |
| 38-39 | `GAME_ROM_ENTER/RETURN` | ROM open/read/validate; `value` = rc (0 ok, -1 reject), `extra` = ROM failure count; `ROM_PROBLEM` note gives `open/size/read/pi-header/crc/image-name/country`. |
| 40-41 | `GAME_ENTRY_ENTER/RETURN` | `func_80125950(0)` (osInitialize/clear_framebuffer/init2 starts thread1 and returns). |
| 42 | `GAME_BOOT_RETURN` | `sssv_native_game_boot()` result. |
| 43 | `FIRST_GAME_FRAME_ENTER` | First `sssv_native_game_run_frame()` call begins. |
| 44-45 | `FIRST_GFX_PUMP_ENTER/RETURN` | First `sssv_native_gfx_pump(2 ms)` call; missing RETURN = blocked inside pump (idle event/input or RenderJob). |
| 46 | `FIRST_GAME_FRAME_RETURN` | First run_frame result (`value` 0/1). |
| 47 | `FIRST_GFX_JOB_DEQUEUED` | Renderer owner received the first job; `value` = sequence, `extra` = words. |
| 48 | `FIRST_GRAPHICS_DRAW_ENTER` | About to call `window->DrawAndRunGraphicsCommands(...)`; actual queue submit/present occurs inside this call. |
| 49 | `FIRST_GRAPHICS_REJECT` | First RenderJob early rejection: `1=no-context`, `2=no-window`, `3=frame-not-ready`. |
| 50 | `FIRST_GRAPHICS_DRAW_FAILED` | `DrawAndRunGraphicsCommands` returned false (dropped/not executed); `value` = sequence. |
| 51 | `FIRST_GRAPHICS_PRESENT` | `DrawAndRunGraphicsCommands` returned true, i.e. `Interpreter::EndFrame()` → deko3d `dkQueueSubmitCommands` + `dkQueuePresentImage` + `dkQueueFlush` executed; `value` = game frame count (1), `extra` = sequence. This is a real present operation, not merely translation/submission. |
| 52 | `PRECHECK` | Pre-shutdown verdict enum (0 FAIL, 1 PASS, 2 PLATFORM_ONLY); note `PRECHECK_REASON`. |
| 53 | `SHUTDOWN_ENTER` | Producer/renderer shutdown begins (gfx abort, scheduler, threads, LUS). |
| 54-55 | `LUS_SHUTDOWN_ENTER/RETURN` | Context/renderer/logger teardown; missing RETURN = teardown hang. |
| 56 | `VERDICT` | Final verdict enum recorded after all fallible diagnostic writes (last diagnostic record before result output); if this write fails, `diag_failed` becomes true and the printed verdict is FAIL. |
| 57 | `SHUTDOWN_RETURN` | All fault-prone teardown/verdict diagnostic recording completed before final `RESULT` output; platform logging close follows with no diagnostic writes. |
| — | `VERDICT_NAME`, `FIRST_FAILURE`, `ARGV0`, `RUN_ID`, `ROM_PATH`, `APPLET_TYPE`, `OP_MODE`, `ROM_PROBLEM`, `EXIT_PATH` | Bounded notes for operator classification. |

If the log stops after `LUS_WINDOW_ENTER`/`LUS_AUDIO_ENTER` etc., the last
RETURN/ENTER identifies the phase; deeper subdivision inside libultraship
(`Fast3dWindow::Init`, deko3d `Impl::Init`, `ShaderCompiler`) was not added
because the pinned checkout must stay clean. `APPLET_TYPE` must be `0`
(Application); `OP_MODE` 0 handheld / 1 docked.

---

## 6. Logging lifecycle correction (`platform_logging.c` + `platform_switch.c`)

- **One owner:** `platform_switch.c` implements only ops callbacks for
  `appletSetAutoSleepDisabled`, `socketInitializeDefault`, `nxlinkStdio`,
  `close`, `socketExit`. `sssv_native_lus_init` never calls
  `Ship::Switch::Init(PreInitPhase)`; only `PostInitPhase` runs from
  `GfxWindowBackendSDL2::Init`, so libultraship's `StartNetLog` remains
  NotStarted and cannot double-initialize socket/nxlink.
- **Recorded results:** all three libnx calls' raw numeric results are written
  to the durable log (`AUTO_SLEEP_RETURN`, `SOCKET_INIT_RETURN`,
  `NXLINK_CONNECT_RETURN`/`SKIPPED`) and printed on
  `SSSV_NATIVE_LOGGING status=... socket_rc=... nxlink_fd=... errno=...`.
- **Decision — continue without nxlink:** a socket-init or nxlink-connect
  failure is recorded but **does not abort startup or mark a game-rendering
  failure**. Durable diagnostics and the game verdict continue independently;
  the host procedure classifies missing live markers separately. Only invalid
  ops (`sssv_platform_log_init` returning -1) takes the old `platform-init`
  failure path.
- **Ownership/cleanup:**
  - auto-sleep restore only if `appletSetAutoSleepDisabled(true)` returned 0;
  - `socketExit()` only if `socketInitializeDefault()` returned 0; if nxlink
    fails after socket success, the socket is released immediately and shutdown
    does not release it again;
  - successful nxlink fd stored and closed with `close(fd)` (libnx `nxlink.h`
    contract) **before** `socketExit()`; an unowned negative fd is never closed;
  - repeated init on a live state returns 0 without callbacks and **does not
    wipe ownership**; malformed repeat calls are ignored;
  - shutdown is idempotent, and `sssv_native_platform_shutdown()` emits no
    diagnostic writes (so teardown cannot invalidate a printed PASS); it flushes
    stdout/stderr, closes the logging resources, and restores auto-sleep.
  - `nxlink_errno` is normalized to 0 when fd >= 0 (libnx nonblocking connect
    leaves `EINPROGRESS` in errno on success); on failure the captured errno is
    recorded (0 if libnx left it unchanged).
- The original unchecked calls, unconditional `socketExit()` on failed socket
  init, and missing nxlink fd close are removed.

---

## 7. Watchdog analysis

**Unchanged structural limitation:** the application `--seconds` deadline is
checked only between `sssv_native_game_run_frame()` calls; the stall watchdog is
checked only there and only after `game_frames > 0`. A blocking call in
platform init, libultraship init (especially window/deko3d/shader compile),
game boot or a frame RenderJob can prevent both from ever firing. There is no
safe way to interrupt those calls without forced thread/GPU cancellation or a
new watchdog subsystem; per the task and repository constraints, none was
added. The bounded host-side HIL runner (300 s) remains the external safety
boundary. The new artifact makes the last completed checkpoint durable before
any such block, and brackets `LUS_SHUTDOWN` so teardown hangs are also visible.
The app still prints final verdict/result only after producer/LUS shutdown; if
the log lacks `VERDICT`/`RESULT`, the last checkpoint localizes the block.

---

## 8. Host tests and TDD evidence

**RED (commit `bec4097`):** tests added with stub contracts:
- `startup_diag_test`: `RESULT: FAIL checks=66 failures=41`
- `platform_logging_test`: `RESULT: FAIL checks=54 failures=33`
- `run_verdict_test`: `RESULT: FAIL checks=26 failures=5`

**GREEN (final code):** all tests compile with MSVC x64 (documented commands in
`switch/native/tests/README.md`):
- `gfx_translate_test`: `PASS checks=68 failures=0`
- `sprite2d_path_test`: `PASS checks=200 failures=0`
- `sched_core_test`: `PASS checks=38 failures=0`
- `run_verdict_test`: `PASS checks=35 failures=0`
- `dma_contract_test`: `PASS checks=32 failures=0`
- `overlay_dispatch_test`: `PASS checks=4 failures=0`
- `f3dex_accept_test`: `PASS checks=22 failures=0`
- `startup_diag_test`: `PASS checks=91 failures=0`
- `platform_logging_test`: `PASS checks=61 failures=0`
- HIL unittest: `python -m unittest discover -s tools/hil -p "test_*.py"` → 48 tests OK.
- HIL self-check: `python tools/hil/switch_hil.py self-check` → 30/30 PASS.

New guarantees include checkpoint order/names/values, run/build ID association,
stale truncation, unavailable/failed/invalid diagnostic failure with no false
PASS (including a failure on the final `VERDICT` write and never-initialized
state), sanitization, bounded limits, failure hook once, socket/nxlink failure
simulation, partial-init cleanup, repeated init without state loss, errno
normalization, first-failure chronology ordering, and HIL exact-file read-only
policy. The Switch-only `FsFileSystem` sink and `userAppInit` hook are verified
in the ELF (symbols + `__appInit` call order + fixed path string) but are not
executable on the host; actual SD behavior remains a hardware gate.

---

## 9. Diagnostic build and artifact identity

Build command (fresh directory, `out/native/build-m04a-diag`):

```powershell
pwsh switch/native/tools/build_native.ps1 `
  -BuildDir out/native/build-m04a-diag -LinkGame -Diagnostic `
  -BuildId m04a-diag-20261214 -Jobs 8
```

Configuration (`CMakeCache.txt`): `SSSVNX_BUILD_NATIVE=ON`,
`SSSVNX_NATIVE_LUS=ON`, `SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
`SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`, `SSSVNX_NATIVE_DIAGNOSTIC=ON`,
`SSSVNX_NATIVE_BUILD_ID=m04a-diag-20261214`; pins verified clean
(`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`); toolchain
devkitA64 GCC 16.1.0, CMake 4.3.1-msvc1, Ninja 1.13.2, Git 2.56.1;
`switch-tools 1.13.1-1`; full configure/build log
`out/native/m04a-diag-build2.log`, final incremental review-fix rebuild log
`out/native/m04a-diag-build3.log`; evidence
`out/native/build-m04a-diag/evidence/`.

- `AUDIT phase=native result=PASS map=sssvnx-native.map bytes=14541717`
- `nm -u` = 0; ELF64 DYN AArch64; `userAppInit`, `sssv_diag_*`,
  `sssv_platform_log_*`, `sssv_run_state_mark_diag_failure` present;
  `__appInit` disassembly shows `fsInitialize` → `fsdevMountSdmc` →
  `__libnx_init_cwd` → `userAppInit`.
- Embedded identity verified in NRO: `m04a-diag-20261214`, both pinned
  revisions, `SSSV-DIAG v1`, `native-diag.log`,
  `FIRST_GRAPHICS_DRAW_ENTER`, `FIRST_GRAPHICS_PRESENT`,
  `diag-uninitialized`.
- NACP: title `SSSV-NX (native diag)`, short `SSSV-NX diag`, version
  `0.1.0-m04a-diag` (distinct from frozen `SSSV-NX (native game)`).
- Map forbidden-token scan: no `recompiledfuncs`, `recompiledpatches`,
  `librecomp`, `ultramodern`, `n64modernruntime`, `libultra_rom`, `libnvk`,
  `gliden64`, `libvulkan`; required game/Fast3D/deko3d/libultraship symbols
  present. No Recompile game code, N64ModernRuntime, RT64, plume, NVK, Vulkan,
  MIPS `libultra_rom.a` or GLideN64 is linked.

| Diagnostic artifact | SHA-256 | Bytes |
|---|---|---:|
| `out/native/build-m04a-diag/sssvnx-native.nro` | `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF` | 12,324,920 |
| `out/native/build-m04a-diag/native/sssvnx-native.elf` | `CD8A8A510ED98A77E933828BB7A3629A518DAD5251BC7C2E4E64EF8EE9E6A366` | 26,896,864 |
| `out/native/build-m04a-diag/sssvnx-native.map` | `B6CB40DDE181A0576AB388FAFE085A809198013C4AB8F9E28E1034CD1872B63A` | 14,705,997 |
| `out/native/build-m04a-diag/sssvnx-native.nacp` | `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242` | 16,384 |

Manifest: `out/native/build-m04a-diag/DIAGNOSTIC_MANIFEST.txt` (local,
gitignored with `out/`). Frozen `build-m04a-sprite2d` NRO/ELF/map hashes remain
exactly `300EDE65...5EBE` / `CDBEFA39...C1FE` / `9908BE5D...F62C`.

### Independent reviews

Three fresh-context ECC reviewers (`cpp-reviewer`, `security-reviewer`,
`code-reviewer`) reviewed the first implementation. Material findings fixed:
- **HIGH (false PASS):** final diagnostic writes after verdict snapshot could
  fail while `RESULT: PASS` was already decided/printed; fixed by moving all
  fallible writes before output, recomputing after notes and the final
  `VERDICT` record, and removing diagnostic writes from platform shutdown.
- **HIGH (build input injection/stale cache):** `BuildId` validation in script
  and CMake (`[A-Za-z0-9._-]{1,64}`), 40-hex pin validation, effective build ID
  computed per configure, fixed non-macro diagnostic path with runtime exact
  check, sanitized stdout/path/run-id/log arguments, shared validated run-ID
  parser.
- **MEDIUM:** invalid diagnostics configuration now sticky fail-closed;
  never-initialized channel unavailable; stale `EINPROGRESS` normalized;
  malformed repeat logging init preserves ownership; chronological
  `diag_first` ordering across diagnostic and runtime failures; LUS partial
  context cleanup; diagnostic NACP applied to platform-only build; tests/README
  updated and assertions strengthened.
- **LOW:** `=` sanitized in notes; `FIRST_GRAPHICS_SUBMISSION` renamed to
  `FIRST_GRAPHICS_DRAW_ENTER` with honest semantics; `diag_reason` alias-safe in
  verdict; early platform failure emits verdict/shutdown records;
  `request_exit` closes diagnostics; HIL exact-file read-only policy + denial
  tests; protected path checks are case-folded and ignore trailing dots/spaces
  (FAT/exFAT case-insensitivity), with case-variant ROM/save/log write-denial
  tests.

Fresh-context follow-up reviews on the fixes confirmed all HIGH findings
resolved. One remaining MEDIUM (diagnostic-failure chronology could be lost
between pre-reset records and `sssv_run_state_reset`, fixed by re-checking
`sssv_diag_unavailable()` after reset), one LOW (LUS retry after a failed init
reported success, fixed with `g_init_ok`), one LOW (early platform-failure
records written after result output, moved before it) and the header comment
mismatch were fixed; the affected tests, HIL checks and diagnostic artifact
were rebuilt and re-hashed. No blocking findings remain.

---

## 10. Future bounded hardware diagnostic run procedure (NOT PERFORMED)

This procedure is prepared for a later authorized session. Do not run it in the
host-only iteration.

### 10.1 Preflight (host + console)

```powershell
python tools/hil/switch_hil.py self-check
python -m unittest discover -s tools/hil -p "test_*.py"
python tools/hil/switch_hil.py auth-check          # expect 401 then 200
python tools/hil/switch_hil.py ready --timeout 180 # if canTransfer, proceed; else recovery state machine
```

- Verify local artifact identity before launch:
  `sssvnx-native.nro` SHA-256
  `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF`
  (12,324,920 B); matching ELF `CD8A8A51...A366`, map `B6CB40DD...2B63A`.
- Verify `/switch/sssvnx-game/native-diag.log` is not writable via HIL (policy
  enforced); no canary seeding is needed. Choose a fresh unique run ID, e.g.
  `m04a-diag-<YYYYMMDD>-<HHMMSS>-<rand>` matching
  `^[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}$`.
- Console must be at HOME/Sphaira or `ready` state with netloader ready; device
  lock absent; host log port 28771 free. No save path/input plan; title-only,
  overlay 2 disabled, no gameplay.

### 10.2 Bounded launch

```powershell
python tools/hil/switch_hil.py nxlink-run `
  out/native/build-m04a-diag/sssvnx-native.nro `
  --remote /switch/sssvnx-game/sssvnx-native-diag.nro `
  --sha256 1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF `
  --run-id <UNIQUE_RUN_ID> `
  --args "--seconds=240 --stall-seconds=30" `
  --log-path /switch/sssvnx-game/native-diag.log `
  --timeout 300 --ensure
```

- Runner uses native `nxlink`/Sphaira receiver, binds the exclusive device lock,
  appends `--run-id=<UNIQUE_RUN_ID>` to args, records live stdout/stderr in
  `out/hil/runs/<UNIQUE_RUN_ID>/`, kills only its owned nxlink process at the
  300 s host bound, clears input, and automatically restores Sphaira/netloader
  under the same lock.
- Application arguments: `--seconds=240 --stall-seconds=30 --run-id=<ID>`
  (default ROM `sdmc:/switch/sssv/rom.z64`; do not upload or expose ROM data).
- Expected live markers when nxlink works: `SSSV_NATIVE_BOOT route=native-source
  build=m04a-diag-20261214`, `SSSV_NATIVE_PINS sssv=1ed404c... lus=90af8e5...`,
  `SSSV_NATIVE_LOGGING status=...`, `SSSV_NATIVE_DIAG status=ok path=...`,
  `RUN_ID=<ID>`, `SSSV_NATIVE_ENGINE context=ready backend=deko3d`,
  `SSSV_NATIVE_GAME linked=yes`, `HOLD_START=<ID>`, optional
  `SSSV_NATIVE_GFX_*`, `SSSV_NATIVE_PRECHECK ...`, `SSSV_NATIVE_VERDICT ...`,
  `SSSV_NATIVE_RESULT ...`, `RESULT: ...`, `APP_EXIT=clean` (if clean) and
  `SSSV_NATIVE_APP_EXIT status=clean`.
- Expected durable path: `/switch/sssvnx-game/native-diag.log` on SD; header
  `RUN=<UNIQUE_RUN_ID>` confirms current run.

### 10.3 Retrieval and classification (after run)

```powershell
python -c "import sys; sys.path.insert(0,'tools/hil'); import hil_switch as h; from pathlib import Path; run=h.RUNS_DIR/'<UNIQUE_RUN_ID>'; run.mkdir(parents=True, exist_ok=True); (run/'native-diag.log').write_bytes(h.SwitchClient().read_file('/switch/sssvnx-game/native-diag.log', max_bytes=65536))"
python tools/hil/switch_hil.py log /switch/sssvnx-game/native-diag.log --bytes 65536
python tools/hil/switch_hil.py crash --kind crash
python tools/hil/switch_hil.py clear
```

Check `out/hil/runs/<UNIQUE_RUN_ID>/result.json` for
`deploymentMethod=nxlink`, on-card SHA identity, `inputCleared`,
`netloaderRestored`, `postExitScreenshot` (capture `0xe0ce` is recorded as
capture unavailable, not proof of sleep), and live logs. Then classify by the
last completed durable checkpoint and notes:

| Last durable evidence | Classification / next hypothesis |
|---|---|
| No file, or file lacking `BUILD=m04a-diag-20261214` / `RUN=<ID>` | App did not reach `userAppInit` (pre-main libnx `__appInit` focus/service failure or early crash) OR diagnostic FS unavailable; cross-check live nxlink if any and `SSSV_NATIVE_DIAG status=diag-open-failed`. |
| Header + `RUN=<ID>` + `PREMAIN`, no `MAIN_ENTER` | Hung in static constructors between `userAppInit` and main (unlikely per ELF; isolate `.init_array`). |
| `MAIN_ENTER` but no `RUN_STATE_RESET_RETURN` | Hang/edge in arg/note handling (unlikely). |
| `PLATFORM_INIT_ENTER` + `AUTO_SLEEP_ENTER` without return | `appletSetAutoSleepDisabled` IPC hang. |
| `AUTO_SLEEP_RETURN` nonzero | Auto-sleep failed (recorded, nonfatal). |
| `SOCKET_INIT_ENTER` without return | `socketInitializeDefault` IPC/BSD init hang. |
| `SOCKET_INIT_RETURN` nonzero + `NXLINK_CONNECT_SKIPPED` | Logging unavailable due to socket init failure; app continues durable diagnostics; not a game-rendering failure. |
| `NXLINK_CONNECT_RETURN` negative | Logging unavailable due to nxlink connect failure (bounded ≤1 s; `extra` errno); app continues; not a game-rendering failure. |
| `LUS_INIT_ENTER`/`LUS_LOG_ENTER` without return, or `LUS_*_RETURN value=0` | Localize specific libultraship Init* step; `LOG`=spdlog pools/file sink, `CONTROLDECK`=SDL gamecontroller, `RESOURCE`=recursive `.` archive scan/pool, `WINDOW`=SDL video/PostInitPhase/ImGui/deko3d/swapchain/shader thread, `AUDIO`=SDL audio open. |
| `LUS_INIT_RETURN value=1` | The immediately preceding `LUS_*_RETURN value=0` names the failed stage; `libultraship-init` verdict. |
| `GAME_ROM_RETURN value=-1` + `ROM_PROBLEM=...` | ROM rejected at the exact path/CRC/header reason (e.g. expected `sdmc:/switch/sssv/rom.z64`). |
| `GAME_ROM_RETURN 0`, `GAME_ENTRY_ENTER` without return | `func_80125950` hang (osInitialize/clear/thread creation). |
| `GAME_ENTRY_RETURN`/`GAME_BOOT_RETURN`, then `FIRST_GAME_FRAME_ENTER` / `FIRST_GFX_PUMP_ENTER` without return | Blocked inside first pump (idle `HandleEvents`/input_pump or RenderJob). |
| `FIRST_GFX_JOB_DEQUEUED` present, no `FIRST_GRAPHICS_DRAW_ENTER` | Blocked in RenderJob before draw (context/window lookup, HandleEvents, input_pump, frame-ready retry). |
| `FIRST_GRAPHICS_DRAW_ENTER` without `FIRST_GRAPHICS_PRESENT` | Blocked inside `DrawAndRunGraphicsCommands` (ImGui/Fast3D/interpreter/shader compiler wait/deko3d acquire-submit-present). Strong H4 indicator. |
| `FIRST_GRAPHICS_REJECT value=1/2/3` or `FIRST_GRAPHICS_DRAW_FAILED` | Renderer rejected first job; see live `SSSV_NATIVE_GFX_REJECT` detail and verdict reason. |
| `FIRST_GRAPHICS_PRESENT` present | Actual deko3d submit/present was executed for frame 1; any subsequent black screen is a later rendering/content or run-loop issue, not pre-first-frame init. |
| `VERDICT`/`FIRST_FAILURE` notes present, no `RESULT` | Output/shutdown phase issue; inspect live log and platform teardown. |
| `RESULT: PASS` and `APP_EXIT=clean` + `VERDICT_NAME=PASS` | Bounded run reached its deadline with real presented frames and diagnostics healthy (still does not prove visual title content; capture/pixel proof remains separate). |

Timing: host bound 300 s; application `--seconds=240 --stall-seconds=30`. A
blocked main-thread call can still exceed 240 s; the host runner timeout is the
external stop. After the run, verify Sphaira/netloader restored and input
cleared from `result.json`; do not repeat the frozen title run.

---

## 11. Residual risks / limitations

- Hardware execution of `userAppInit`/direct `FsFileSystem` sink and the
  checkpoint sequence is unverified until the future run; hardware tests require
  a named human/evidence record.
- `LUS_WINDOW_ENTER` groups several upstream calls; deeper split would require
  an instrumented libultraship copy (not done; pin stays clean). The durable
  log still localizes the window step and its return; libultraship's own
  `./logs/SSSV native.log` is at default `warn` level and not exposed by HIL.
- `InitResourceManager` still scans `.`/`./mods` (not changed to avoid a
  speculative behavior change); if it hangs, it is localized but not bypassed.
- `InitAudio` still initializes SDL audio despite N07 deferred; localized only.
- libnx v4.12's `nxlinkConnectToHost` leaves `EINPROGRESS` on success (normalized
  in our record) and has the `close(err)` error-path bug; not patched.
- Watchdog blind spots remain for blocking calls; no forced termination, GPU
  cancellation or heartbeat sysmodule was added. The host runner is the bound.
- `userAppInit` pre-main file writes add synchronous SD flushes (~tens of lines
  max); startup timing is perturbed slightly for diagnostic evidence.
- Old stale log from a prior run remains if a launch fails before `userAppInit`;
  the hardware procedure classifies by expected `RUN=<ID>` and never accepts a
  stale file as current evidence.
- No framebuffer/GPU readback is claimed; `FIRST_GRAPHICS_PRESENT` marks the
  actual deko3d present call, not verified pixel content. No title/input/
  gameplay/audio result is claimed.
- Legacy Recompile/RT64 artifact and frozen title artifact remain unchanged and
  preserved.

---

## 12. Reusable engineering lessons (ECC growth-log)

### Fail-closed verdicts require ordering, not just sticky flags

**Context:** a diagnostic failure that occurs while writing the final `VERDICT`
record or notes after the verdict snapshot could still allow `RESULT: PASS` even
though the diagnostic flag became sticky.  
**Root cause:** checking a mutable failure flag before the last fallible side
effect, then printing an irreversible result, leaves a time-of-check/time-of-use
window.  
**Pattern:** next time a diagnostic/evidence channel can fail and must gate a
verdict, perform every fallible write and re-sample the failure state **after**
the last write and **before** emitting any result/exit marker; make teardown
writes non-fallible or move them into the pre-output phase; add a host test that
fails the final verdict write and proves no PASS can be produced.  
**Signal:** a sticky error flag is sampled, followed later by logging/file I/O,
then a printed `PASS`/success line.

### Use libnx `userAppInit` for pre-constructor diagnostics, not ad-hoc constructors

**Context:** needing a durable marker before C++ static constructors and main on
Horizon while avoiding unsafe early filesystem calls.  
**Root cause:** the exact libnx v4.12.0 startup contract runs `__appInit`
(`fsInitialize`, `fsdevMountSdmc`, `__libnx_init_cwd`) before
`__libc_init_array`, and provides the weak `userAppInit()` hook at that boundary.  
**Pattern:** next time an early Horizon checkpoint is required, hook
`userAppInit()` and use direct libnx `fs*` calls plus allocation-free code; do
not call stdio/malloc/libultraship from constructors or override `__appInit`
unless service initialization itself is the subject.  
**Signal:** "we need a log before main" on Switch/libnx.

### Evidence-path policies must match the console filesystem semantics

**Context:** HIL write-deny for `/switch/sssvnx-game/native-diag.log` and the
production save was bypassable with uppercase or trailing-dot variants because
FAT/exFAT is case-insensitive.  
**Root cause:** policy comparisons used exact case on a case-insensitive SD
filesystem.  
**Pattern:** next time a host tool denies a path that lives on the console SD
card, compare case-folded paths and ignore trailing dots/spaces, and test case
and trailing-character variants alongside normal `..`/suffix/save denies.  
**Signal:** an allow/deny list for device filesystem paths with string equality
on a Windows-hosted FAT/exFAT card.
