# M04A N08 — Native startup diagnostics and logging lifecycle (2026-12-14)

**Status:** host implementation + diagnostic artifacts built and reviewed
(sessions 9–12; §§1–14 preserved as the historical record). **Hardware
observations: session 10 and session 11 each performed one bounded native
diagnostic run; neither established any accessible application-authored
diagnostic file or live marker.** Session 10: `/switch/sssvnx-game/native-diag.log`
HTTP 404 pre/post, `0xe0ce`, 300 s timeout, no new crash/fatal. Session 11:
`/switch/sssvnx-game/native-boot.log` and `native-diag.log` HTTP 404, `0xe0ce`,
300 s timeout, no new crash/fatal, no recovery. The historical "before durable
file creation" wording was an inference assuming the observer was reached; the
session-12 host binary audit established a concrete earlier defect (game
`string.c` providers overriding libc `strncpy`/`strcmp`/etc., corrupting argv in
libnx `argvSetup()` before `__appInit`/`main`, including the strong observer's
`sssv_diag_parse_run_id()` and the frozen title's argv loop). Missing files
therefore do **not** localize the failure to loader/chainload or FS open; no
hardware run of the correction was performed in session 12. See §15 and
[`startup-isolation.md`](startup-isolation.md). N08 remains open; no frame/title
claim.**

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
| 48 | `FIRST_GRAPHICS_DRAW_ENTER` | About to call `window->DrawAndRunGraphicsCommands(...)` (diagnostic builds call the project-owned six-stage mirror instead); actual queue submit/present occurs inside this call. |
| 49 | `FIRST_GRAPHICS_STAGE` | Diagnostic-build first-draw stage mirror marker: `value` = `DrawStage` enum 0..11 (`mouse_start_enter`, `mouse_start_return`, `gui_start_enter`, `gui_start_return`, `interp_start_enter`, `interp_start_return`, `interp_run_enter`, `interp_run_return`, `gui_end_enter`, `gui_end_return`, `interp_end_enter`, `interp_end_return`; one-shot first draw only), `extra` = job sequence. |
| 50 | `FIRST_GRAPHICS_REJECT` | First RenderJob early rejection: `1=no-context`, `2=no-window`, `3=frame-not-ready`. |
| 51 | `FIRST_GRAPHICS_DRAW_FAILED` | `DrawAndRunGraphicsCommands` returned false (dropped/not executed); `value` = sequence. |
| 52 | `FIRST_GRAPHICS_PRESENT` | `DrawAndRunGraphicsCommands` returned true, i.e. `Interpreter::EndFrame()` → deko3d `dkQueueSubmitCommands` + `dkQueuePresentImage` + `dkQueueFlush` executed; `value` = game frame count (1), `extra` = sequence. This is a real present operation, not merely translation/submission. |
| 53 | `PRECHECK` | Pre-shutdown verdict enum (0 FAIL, 1 PASS, 2 PLATFORM_ONLY); note `PRECHECK_REASON`. |
| 54 | `SHUTDOWN_ENTER` | Producer/renderer shutdown begins (gfx abort, scheduler, threads, LUS). |
| 55-56 | `LUS_SHUTDOWN_ENTER/RETURN` | Context/renderer/logger teardown; missing RETURN = teardown hang. |
| 57 | `VERDICT` | Final verdict enum recorded after all fallible diagnostic writes (last diagnostic record before result output); if this write fails, `diag_failed` becomes true and the printed verdict is FAIL. |
| 58 | `SHUTDOWN_RETURN` | All fault-prone teardown/verdict diagnostic recording completed before final `RESULT` output; platform logging close follows with no diagnostic writes. |
| — | `VERDICT_NAME`, `FIRST_FAILURE`, `ARGV0`, `RUN_ID`, `ROM_PATH`, `APPLET_TYPE`, `OP_MODE`, `ROM_PROBLEM`, `EXIT_PATH` | Bounded notes for operator classification. |

If the log stops after `LUS_WINDOW_ENTER`/`LUS_AUDIO_ENTER` etc., the last
RETURN/ENTER identifies the phase; deeper subdivision inside libultraship
(`Fast3dWindow::Init`, deko3d `Impl::Init`, `ShaderCompiler`) was not added
because the pinned checkout must stay clean. Diagnostic builds since session
17 mirror the six public `DrawAndRunGraphicsCommands` stages in project code
(`FIRST_GRAPHICS_STAGE` / `SSSV_NATIVE_GFX_STAGE`) without editing the pin. `APPLET_TYPE` must be `0`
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

### One-shot UDP discovery must not be re-probed between ready and transfer

**Context:** after `ready --timeout 180` returned `canTransfer=true` from a
positive Sphaira UDP discovery reply, `nxlink-run ... --ensure` was invoked as
the reviewed §10 procedure specified. `--ensure` starts a fresh recovery flow;
its second UDP probe got `silent` (the one-shot reply had been consumed), the
forced screenshot classified `unknown`, and the runner returned
`no_netloader`/`screen-unverified` in 1.464 s with no transfer or launch. The
next invocation without `--ensure` transferred normally.
**Root cause:** Sphaira's discovery responder answers once and then stays in
`acceptall()`; recovery treats a silent probe as needing a screenshot, while an
unknown screen without a receiver proof is a fail-closed `no_netloader`.
**Pattern:** next time `ready`/`switch_ready` returns a positive receiver
confirmation, go directly to the bounded native nxlink transfer and omit
`--ensure` (do not probe again). **Signal:** a positive UDP `bootnx` reply has
already been observed in this operation, followed by an `--ensure` flow that
reports `silent`/`screen-unverified` before `Sending ...`.

### Earliest durable-header absence localizes to pre-header startup, not merely "not launched"

**Context:** the session 10 diagnostic run transferred and hash-matched the NRO;
capture remained unavailable (`0xe0ce`) for 300 s and no exit/result marker
arrived, but the durable file `/switch/sssvnx-game/native-diag.log` never existed
(HTTP 404 on stat before and after the run). Durable file creation happens in
`userAppInit()`; therefore the failure is before that create completed, not in
the later game, renderer or shutdown checkpoints. Binary inspection also showed
that libnx's strong `__nx_win_init` (from `default_window.o`, pulled in by
`nwindowGetDefault`) runs immediately before `userAppInit`, and
`_appletInitialize` can wait unbounded for Application focus earlier in
`__appInit`.
**Root cause:** absence of the earliest checkpoint cannot distinguish failure
before the hook, a framework call before the hook, or an open/create failure
inside the hook; the reviewed call graph had omitted `__nx_win_init`.
**Pattern:** next time the earliest durable marker is absent while no exit/
result marker arrives, enumerate every framework hook before it (including
strong libnx hooks linked by transitive objects) and add an earlier marker using
the first legal filesystem point, recording libnx `Result` values. Do not
attribute the hang to a later subsystem. **Signal:** no fresh file at the
earliest hook, capture unavailable (`0xe0ce`), and no crash/fatal report.

### Recompute test aggregates from per-suite output

**Context:** the session 9 handoff quoted “nine suites, 1,181 checks” while its
enumerated counts were 68/200/38/35/32/4/22/91/61; session 10 re-ran all nine
executables and confirmed **551** total checks, with no omitted suite. The 1,181
number matches the unrelated legacy M03/T06 VI-present counter.
**Root cause:** an aggregate was copied or conflated rather than summed from
the executed outputs. **Pattern:** next time a test total appears in a handoff,
compute it directly from the per-suite `RESULT: ... checks=N` lines and re-run
if raw logs are absent; never propagate an unverified aggregate. **Signal:** an
aggregate that cannot be reproduced by adding the listed suite counts.

### Decode Horizon Result codes before changing code; check the process's actual priority mask

**Context:** after ROM load, `SSSV_NATIVE_FATAL threadCreate id=1 rc=0xe001`
and `threadStart rc=0xe401` appeared. The raw hex `0xe001` is not a generic
libnx failure: it is `MAKERESULT(Module_Kernel, 112 InvalidPriority)`; the
following `0xe401` is `InvalidHandle` because the failed create left no valid
handle. `map_priority` had put game priority 10 at `0x3E`, but nx-hbloader's
NPDM grants only `0x1C..0x3B` (`main_thread_priority=44=0x2C`,
`highest_thread_priority=59=0x3B`, `lowest_thread_priority=28=0x1C`), and
Atmosphere rejects a priority outside the process mask with `InvalidPriority`.
**Pattern:** next time a Switch syscall/libnx call returns a non-zero `Result`,
decode module and description (`MAKERESULT`), identify the exact kernel check,
and verify the process capability/mask from the actual loader NPDM reference
rather than assuming the full `0x00..0x3F` API range is permitted. Keep the
mapping strictly inside the observed mask and add a host test enumerating all
input values. **Signal:** a thread/process/syscall failure whose raw `Result`
is being treated as one generic "failed" value.

### Absence of a diagnostic file is time-scoped; re-read delayed SD writes under lock

**Context:** session 13's runner capture, immediate post-run re-read, and
follow-up reported `native-boot.log` HTTP 404; session 14 preflight later read
the full session-13 boot trace (`2,740 B`, `SD_MOUNT_RETURN value=0`,
`DIAG_FLUSH_RETURN extra=3126`). Session 14 repeated the pattern: immediate
runner capture got 404, a later locked read recovered the 2,737 B boot trace
for the new run (`RUN=m04a-rompath-20261214-1727-1`, `DIAG_FLUSH_RETURN
extra=3491`). **Root cause/pattern:** the file becomes visible after the
console's filesystem/flush timing window; a single 404 at capture time is not
proof the sink never existed. Re-check the exact approved path read-only under
the device lock before declaring the trace lost, and record both observations
and timestamps. **Signal:** the early boot log is missing at immediate capture
while `native-diag.log` and live output prove the same run reached `main` and
clean teardown.

### Keep single-owner libultraship state off guest threads; preemption turns races into hangs

**Context:** session 15's validated run reached original thread6 startup,
EEPROM reset and overlay-1 load, then stopped after the main thread's first
pump returned; no crash/fatal report and the bounded host timeout fired. The
last live LUS line was `Could not open "./sssv-native.json.tmp" to save
config` from `Controller::AddDefaultMappings` inside `ControlDeck::Init`,
which ran on guest thread6 via `osContInit`. **Root cause/pattern:**
libultraship's `ControlDeck::Init`, Controller mapping containers and
`ConsoleVariables` map have no mutex; the main pump concurrently calls
`WriteToOSContPad`/`GetInteger` every frame. All game threads and scheduler
threads are created with libnx `cpuid=-2` (Atmosphere resolves to ideal core
0), and the higher-priority main thread preempts thread6 at arbitrary
instructions, so an unordered_map mutation/read or libc-lock priority
inversion can crash or deadlock the main loop with no crash report. **Pattern:**
initialize/mutate each libultraship subsystem exactly once on the main
renderer-owner thread before spawning guest threads; guest-facing compat
functions should copy cached values only; do not call LUS/SDL/stdio-heavy
mutation from game threads. **Signal:** live output stops in the first ~1 s
while the main loop has no progress marker; `native-diag.log` ends at a
completed first pump; LUS logs an error from a guest-thread init path.

### libnx `appletExit()` is a service-guard cleanup, not process termination

**Context:** the task-table/priority/scheduler failure paths called
`appletExit()` as if it were `exit()`. **Root cause:** libnx 4.12.0
`appletExit()` is generated by `NX_GENERATE_SERVICE_GUARD(applet)`; it
decrements the applet service reference count, runs `_appletCleanup()` when
it reaches zero, and returns. ELF disassembly at `0x27260` confirms the
return. Several missing-`return` paths could therefore fall through into a
null dereference or out-of-bounds access (and mid-run cleanup can disturb
applet services). **Pattern:** never assume an API is noreturn—disassemble or
read the generated unit; add explicit returns and sticky failure records after
failure cleanup, and reserve real process exit for the main return path.
**Signal:** a failure helper is followed by normal continuation code or a
segfault after a failed create/lookup.

### Unclosed diagnostic files can be invisible until the app exits; 404 is not proof of absence

**Context:** session 15's immediate runner capture and three early delayed
reads returned HTTP 404 for both `native-diag.log` and `native-boot.log`
while the hung app still owned them; a much later delayed read (after the
failed `close-app` attempt and further status checks) returned complete,
run-correlated files (3,021 B and 2,624 B). In session 13/14 only
`native-boot.log` showed this lag. **Root cause/pattern:** FAT/FS directory
visibility for files opened by the app can lag or require close; an app that
never exits never reaches `sssv_diag_shutdown`/flush records. Re-read the
exact approved paths under `hil.device_lock` more than once before declaring
a diagnostic channel lost, preserve initial 404 evidence, and do not treat a
missing final `DIAG_FLUSH_RETURN` as proof that earlier records were never
written. **Signal:** live `SSSV_NATIVE_DIAG status=ok`/`open_rc=0` with HTTP
404 on the exact file until the file becomes visible later.

### Decode N64 big-endian data at the load boundary; never inherit raw pointer casts

**Context:** session 16 traced the overlay-1 title init to
`load_level_text_data`, whose pinned code uses `((s32*)src2)[language]` on the
RNC-decompressed `langXX.dat` header and reads s16 counts/lengths/messages
natively. On AArch64 little-endian, language 2's big-endian bytes
`00 00 04 28` become `0x28040000` instead of `1064`, producing a wild
12,000-byte source copy; stale `font_init` DMA bytes in `messages[]` then feed
`COPY_MESSAGE`. **Pattern:** treat every ROM/RNC-decompressed structured
block as big-endian until explicitly decoded; decode BE32 offsets and BE16
words at the load boundary, validate offsets/counts/lengths/EOM before any
pointer arithmetic, and fail closed with a safe empty state so later game
loops cannot follow stale indices. Keep the decoder portable and host-tested
with synthetic fixtures (no committed ROM bytes). **Signal:** a big-endian
asset buffer read through native `s32`/`s16` casts in code compiled for a
little-endian host, especially when the computed offset jumps out of the
static buffer.

### A verified non-restarting close-app may be required before delayed logs become visible

**Context:** session 16's runner capture and four delayed reads returned HTTP
404 for both `native-diag.log` and `native-boot.log` while the hung app
remained foreground; after verified non-restarting `close-app` succeeded
(`state=closed`, verified HOME frame, input clear), a lock-protected delayed
read recovered both complete files with exact BUILD/RUN. **Pattern:** for an
identified hung project NRO on the approved non-restarting path, close it with
the verified `close-app` flow (never restart), then re-read the exact approved
paths under `hil.device_lock`; preserve every earlier 404 attempt and do not
infer save contents or foreground from `0xe0ce`.

### An opaque renderer call needs a project-owned diagnostic mirror, not pin edits

**Context:** session 17's hardware run completed the title/overlay-1 path and
handed off the first F3DEX task, then stopped inside
`Fast3dWindow::DrawAndRunGraphicsCommands` after the live `ImportTexture` and
deko3d default-template warnings; `FIRST_GRAPHICS_DRAW_ENTER` was the last
durable record and no `FIRST_GRAPHICS_PRESENT` followed. Release libultraship
logging defaults to `warn`, hiding pinned `SPDLOG_INFO` shader-compiler
milestones, and the six stages inside that call had no boundaries.
**Root cause:** the pinned method ran mouse setup, ImGui StartDraw,
Interpreter::StartFrame, Interpreter::Run, ImGui EndDraw and
Interpreter::EndFrame in one function, while the diagnostic artifact inherited
a warn-only logger and had no stage markers. **Pattern:** when a hang is
bounded to one pinned library call, do not edit the pinned checkout; add a
diagnostic-only project-owned mirror that calls the same public operations in
the exact pinned order and records bounded one-shot entry/return markers, and
raise the logger to the minimum level that exposes the library's existing
milestones. Keep the production call path untouched and host-test the stage
order/names. **Signal:** live output ends after a warning inside a library
callback with no present marker and no crash report.

---

## 13. Hardware diagnostic run: no durable startup header persisted (2026-12-14, session 10)

**Outcome.** The reviewed diagnostic artifact was deployed once and transferred
completely with a matching on-card SHA-256, but **no durable diagnostic file or
header was created** (`/switch/sssvnx-game/native-diag.log` returned HTTP 404
before the run and on immediate and archived post-run checks). Capture remained
unavailable (`0xe0ce` on every screenshot attempt during the timeout/recovery
window), no live `RUN_ID`/`RESULT`/`APP_EXIT` arrived, and no new crash, fatal
or fatal_error report was found. Automatic recovery performed the authorized
HTTP power restart, unlocked HOME, relaunched Sphaira and restored the
netloader. The narrowest defensible boundary is **before successful durable
file creation in `userAppInit()`**: either libnx `__appInit` did not reach or
complete a pre-hook service/`__nx_win_init`, or
`fsOpenSdCardFileSystem`/`fsFsCreateFile` failed or blocked inside
`userAppInit()` before any file existed. A successful `fsFsCreateFile` leaves
an existing (possibly empty) file even if later `fsFsOpenFile`/`fsFileWrite`/
flush fails, so the console `stat` 404 rules those later steps out as the cause
of a completely absent file. N08 remains open; no frame, title, gameplay or
audio claim is made.

### 13.1 Baseline, artifact identity and preflight

- Starting HEAD `72240cddf9845856b19c8786e0832bc592432d81`, working tree clean;
  pins verified clean at `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
  `libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, reference
  `Shipwright-NX` `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`. ADR 0004 route,
  overlay 2 OFF, N07 deferred and frozen legacy Recompile/RT64 oracles remain
  unchanged.
- Diagnostic artifact hashes and sizes verified from disk:
  - `out/native/build-m04a-diag/sssvnx-native.nro`
    `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF`,
    12,324,920 B;
  - `native/sssvnx-native.elf`
    `CD8A8A510ED98A77E933828BB7A3629A518DAD5251BC7C2E4E64EF8EE9E6A366`,
    26,896,864 B;
  - `sssvnx-native.map`
    `B6CB40DDE181A0576AB388FAFE085A809198013C4AB8F9E28E1034CD1872B63A`,
    14,705,997 B;
  - `sssvnx-native.nacp`
    `A35F1E2435A538BF62F6A003DBAAC9B4247366FC615E2BFB98B6081744940242`,
    16,384 B.
  CMake cache confirmed `SSSVNX_BUILD_NATIVE=ON`, `SSSVNX_NATIVE_LUS=ON`,
  `SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
  `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`, `SSSVNX_NATIVE_DIAGNOSTIC=ON`,
  `SSSVNX_NATIVE_BUILD_ID=m04a-diag-20261214`. Embedded build ID, both pins,
  `SSSV-DIAG v1` and the fixed path are present in the ELF/NRO; ELF symbols
  match the linker map (`main` `0x78e0`, `userAppInit` `0x18ef0`,
  `sssv_diag_init` `0x19730`, `sssv_native_platform_init` `0x18f90`). Frozen
  title artifact hashes unchanged (`300EDE65...5EBE` / `CDBEFA39...C1FE` /
  `9908BE5D...F62C`). Local manifest note: its SHA-256 fields match, but its
  ELF/map/audit `bytes=` metadata is stale (26,896,760/14,705,804/14,541,717 vs
  actual 26,896,864/14,705,997; do not use those bytes fields for identity).
- Preflight (actual results): `python tools/hil/switch_hil.py self-check` →
  **30/30 PASS**, exit 0; `python -m unittest discover -s tools/hil -p
  "test_*.py"` → **Ran 48 tests, OK**, exit 0; `auth-check` → 401 unauthorised +
  200 authenticated, `authEnforced=true`, `authenticatedOk=true`, version
  `1.6.0`, exit 0; `ready --timeout 180` → exit 0 in **61 ms**,
  `alreadyReady=true`, `canTransfer=true`, `ready=true`,
  `state=netloader-ready`, UDP `bootnx` reply `sourceOk=true`, uptime 9,809 s,
  FW 22.5.0 / AMS 1.12.2, battery 62 %, charging. `device.lock` absent, no
  `nxlink` process, host TCP 28771 free. Remote write path
  `/switch/sssvnx-game/sssvnx-native-diag.nro` and exact read-only
  `/switch/sssvnx-game/native-diag.log` policy verified (write denied).
- **Test-count correction:** the nine enumerated native suites sum to **551
  checks**, not 1,181: `gfx_translate 68`, `sprite2d_path 200`, `sched_core 38`,
  `run_verdict 35`, `dma_contract 32`, `overlay_dispatch 4`, `f3dex_accept 22`,
  `startup_diag 91`, `platform_logging 61`. All nine executables were re-run on
  2026-12-14 and each printed `RESULT: PASS checks=<n> failures=0` (total
  551/0); no omitted suite was found and no saved original test logs were
  present under `out/native/tests`. The prior 1,181 aggregate was an arithmetic/
  reference error (the number 1181/1181 belongs to the unrelated legacy M03/T06
  VI-present counter). `switch/native/tests/README.md` and related records
  corrected; the reviewed executable was not rebuilt.

### 13.2 Pre-deployment HIL sequencing finding (not the application run)

After `ready` returned a positive one-shot UDP discovery reply, the procedure
was attempted with `nxlink-run ... --ensure`. Because `--ensure` starts a fresh
recovery flow, it re-probed the already-consumed receiver, received `silent`,
captured two screenshots classified `unknown`, and failed in 1.464 s with
`failureCategory=no_netloader`, `state=screen-unverified`, error `cannot
establish receiver from unknown` (run `m04a-diag-20261214-143821-j0z1`,
`out/hil/runs/m04a-diag-20261214-143821-j0z1/result.json`, 2,390 B, SHA-256
`E41DBB0981848B92375C644B95C7098F6E3CDB8DC7AD56A4BE61E15D137C0C4A`). No
device-lock contention was observed; `result.json` records `nxlink: {}` (no
transfer), no NRO was sent, no nxlink transfer was invoked and no input was
injected. This preserves the failed attempt as pre-deployment evidence and is
**not** the application launch. The verified correction (`docs/HIL.md`
§11.2/§11.3): once `ready` reports `canTransfer=true`, invoke `nxlink-run`
without `--ensure` and go straight to the bounded transfer.

### 13.3 The single bounded diagnostic application run

- **RUN_ID:** `m04a-diag-20261214-143846-l2wk`; **BUILD_ID:**
  `m04a-diag-20261214`; **local NRO:** `out/native/build-m04a-diag/sssvnx-native.nro`
  (`1CA4790D...FC2BF`); **remote:**
  `/switch/sssvnx-game/sssvnx-native-diag.nro`; **args:**
  `--seconds=240 --stall-seconds=30 --run-id=m04a-diag-20261214-143846-l2wk`;
  `--log-path /switch/sssvnx-game/native-diag.log`; host timeout **300 s**,
  native nxlink, exclusive lock, no input plan, `--ensure` omitted after
  `canTransfer=true`.
- **Transfer:** complete. Raw `nxlink.stdout.log` (139 B, SHA-256
  `9F69DB3BA338ABA26A48383D905B980A73D9B43A4EF485143D334D4B654B15F0`):
  ```text
  Sending /switch/sssvnx-game/sssvnx-native-diag.nro, 12324920 bytes
  5669484 sent (46.00%), 482 blocks
  starting server
  server active ...
  ```
  `nxlink.stderr.log` empty (SHA-256
  `E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855`).
  `onCardSha256` after timeout =
  `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF` =
  local. Pre-launch log baseline read failed with HTTP 404 (`no such file or
  directory`), so no stale marker was present.
- **Execution:** `startedUtc=2026-12-14T13:38:49Z`, nxlink elapsed
  **300,773.57 ms**, timeout, nxlink exit 1, owned PID 19612 terminated,
  `processLeaked=false`, `failureCategory=timeout`, verdict FAIL. No live
  application output: `run_marker_seen=false`, `app_result_pass=false`,
  `app_exit_clean=false`, `resultLine=null`, `selfSha256=""`; no
  `SSSV_NATIVE_BOOT`/`RUN_ID`/`RESULT`/`APP_EXIT`. Host wrapper total elapsed
  **371,670 ms** (13:38:49Z–13:45:01Z). At timeout the top-level runner
  `inputCleared` was `false` (`clear_input failed`), then automatic recovery
  cleared successfully (below).
- **Automatic recovery (`restore.json`, 3,849 B, SHA-256
  `FFFDA5FA31E1B92B563D5BA0B9E28B0EE14E73BADB8163855D25312F69A063FD`):**
  discovery silent at 646 ms; every `/screenshot` attempt before and after the
  HOME tap returned `0xe0ce` (`TransientError` in `restore.json`; sys-autopilot
  log shows `screen: capture failed rc=0xe0ce`); the HOME tap itself recorded
  `tapTransportError=TransientError`; after 6 s of unavailable frames, bounded
  recovery called `verified_status()`, then authorized `POST /power/restart`
  (`acknowledged=true`, `previousUptimeSeconds=10194`, `bootPolls=97`,
  `unlockDispatchMs=58981`), tapped ZR on the new boot, saw `home`, tapped A,
  probed silent three times then `ready` at 69,707 ms. Final restore:
  `ok=true`, `state=netloader-ready`, `canTransfer=true`, `ready=true`,
  `inputCleared=true`, `method=http-power-restart`, `elapsedMs=69729`,
  `screen=home`, screenshot `unlock-134457-938099.jpg` (154,364 B, SHA-256
  `55126C4B4FD82BA52E7056DCE786D33B9297C79BE1916C993D15CD1B3724DC51`), other
  screenshot `unlock-134457-337668.jpg` (55,938 B, SHA-256
  `0440DF80530435C2781DE392AED2D6977154830E4F13B3AAD4DEE8580EFFE948`).
  `restore.json` `at=2026-12-14T13:43:51Z` is the recovery operation's start
  timestamp; its steps run for 69,729 ms and the final screenshot was captured
  at 13:44:57Z. The application did not exit cleanly; it was terminated by the
  authorized reboot.
- **Final host/console state:** post-run `switch_hil.py clear` returned
  `{"ok": true}`; `status` returned FW 22.5.0, AMS 1.12.2, sys-autopilot 1.6.0,
  battery 64 %, charging, uptime 403 s, SD free 13,071,187,968 B,
  `controllerAttached=true`. A recheck archived in
  `out/hil/runs/m04a-diag-20261214-143846-l2wk/post-run-checks.txt` (7,235 B,
  SHA-256 `BE424ED69B698DE1FDDF80CA19907C0CF06883C1BDDD5D948F8685E7B9C39ED3`,
  captured 2026-12-14T13:58:57Z) recorded `clear {"ok": true}`, status uptime
  856 s / battery 66 % charging, unchanged crash/fatal listings, empty
  `fatal_errors`, `device_lock_present=False`, no nxlink process, no TCP 28771
  listener, and another HTTP 404 for `native-diag.log`. Checked on the host:
  `device.lock` absent, no `nxlink` process, port 28771 free. No input plan or
  save/ROM transfer was used.
- **Crash/fatal evidence:** `/atmosphere/crash_reports/` 44 entries, max mtime
  `1796973392` (2026-12-11T07:16:32Z); `/atmosphere/fatal_reports/` 1 old entry
  (same mtime); `/atmosphere/fatal_errors/` 0 entries. First crash listing
  attempt returned `ConnectionResetError`; retry succeeded. **No new report for
  the 2026-12-14 run.** Absence of a report is not proof that no crash occurred.
- **Other preserved evidence:** `result.json` 7,984 B SHA-256
  `EA6800CF01D5A83F7B14BF0BA01EA976C035A01E3F3299D22C242B8E87811D2C`;
  `sys-autopilot-log-tail.txt` 8,192 B SHA-256
  `0DE531B2F857AE5920B29D1FE4D9F3AF6079E2B18C00415F6263997CCDC36CD6`
  (raw tail saved from the approved read-only path; contains the `0xe0ce`
  lines, first clear attempts, on-card hash, power-restart and post-run reads).
  Pre-transfer `ready`/`--ensure` screenshots remain under
  `out/hil/runs/recovery-20261214-133830-6i33/`.

### 13.4 Durable diagnostic retrieval

- **Retrieval status: FAILED — file did not exist.** Pre-run baseline read:
  HTTP 404 `{"error":"no such file or directory"}`. Post-run exact-file read via
  `SwitchClient.read_file('/switch/sssvnx-game/native-diag.log', max_bytes=65536)`
  and CLI `switch_hil.py log ... --bytes 65536` both returned HTTP 404 `no such
  file or directory`; the archived 13:58:57Z recheck also returned HTTP 404.
  Some intermediate checks intermittently returned
  `TransportError ConnectionResetError` from the console service, but never
  returned file bytes. The locally built sys-autopilot 1.6.0 source at
  `out/hil/build/sys-autopilot-1.6.0/source/common/files.c:312-315` returns
  that 404 only when `stat()` fails, ruling out client-side tail truncation or
  an empty-but-existing file.
- `out/hil/runs/m04a-diag-20261214-143846-l2wk/native-diag.log` does not exist;
  no header, schema, build ID, run ID, sequence, records, notes or partial
  trailing record exists to validate. **No raw trace can be pasted without
  fabricating it.**
- **Last persisted record:** none. **Last completed meaningful execution
  boundary:** execution did not complete durable diagnostic file creation
  (`fsOpenSdCardFileSystem`/`fsFsCreateFile`) in `userAppInit()`; therefore no
  later checkpoint (platform, libultraship, ROM/game, frame, graphics,
  shutdown, verdict) can be attributed from durable evidence.
- **Graphics/title evidence:** graphics job dequeued: none observed; draw
  entered: none observed; draw completed: none observed; present recorded: none
  observed; physical game content observed: none; title confirmed: no;
  in-app screenshot available: no (`0xe0ce` on every attempt while capture
  remained unavailable); owner observation: none supplied for this run.
  Post-reboot screenshots show HOME/Entrance and Sphaira relaunch only. `0xe0ce`
  is capture unavailable, not proof of sleep, of black display content, or of
  which foreground app is running.

### 13.5 Source-localized boundary (updated from compiled ELF and pinned sources)

The reviewed binary's libnx v4.12.0 startup order is confirmed in the actual
ELF disassembly at `__appInit` (`0x2c040`):

```text
smInitialize -> setsys version block -> appletInitialize -> hidInitialize (type != None)
-> timeInitialize -> __libnx_init_time -> fsInitialize -> fsdevMountSdmc -> __libnx_init_cwd
-> __nx_win_init (strong from libnx default_window.o; GOT slot 0xba17e8 = 0x5f19f0)
-> userAppInit (strong in platform_switch.c; GOT slot 0xba1d90 = 0x18ef0)
-> __libc_init_array -> main
```

`__nx_win_init` is linked because `nwindowGetDefault` pulls in
`libnx.a(default_window.o)`. It calls `viInitialize(ViServiceType_Default)`,
`viOpenDefaultDisplay`, `viCreateLayer`, `viSetLayerScalingMode`,
`nwindowCreateFromLayer` and `nwindowSetDimensions`; any failure calls
`diagAbortWithResult` (`svcBreak` panic, which would normally leave a
crash/fatal report). `_appletInitialize` for an Application can also wait
unbounded in `eventWait(&g_appletMessageEvent, UINT64_MAX)` until
`AppletFocusState_InFocus`. Either call runs **before** `userAppInit`.

In `switch/native/src/platform_switch.c:174-186`, `userAppInit()` parses the
run ID, sets the failure hook, calls `sssv_diag_init()` and records `PREMAIN`.
`sssv_diag_init()` calls `diag_sink_open()` (`platform_switch.c:93-122`):
`fsOpenSdCardFileSystem` → `fsFsDeleteFile` (result ignored) → `fsFsCreateFile`
→ `fsFsOpenFile`, then writes the header with `fsFileWrite(...,
FsWriteOption_Flush)`. The fixed path is verified embedded in the ELF/NRO and
matches HIL; libnx `fs_dev.c` passes leading-slash paths directly to `fsFs*`,
matching this path. If `fsFsCreateFile` succeeds, an existing (possibly empty)
file would remain even if `fsFsOpenFile` or `fsFileWrite(Flush)` fails;
`out/hil/build/sys-autopilot-1.6.0/source/common/files.c:312-315` proves `stat`
failed, so those later steps are ruled out as the cause of a completely absent
file. Thus the boundary is before or at `diag_sink_open()`'s
`fsOpenSdCardFileSystem`/`fsFsCreateFile` step (including a pre-`__appInit`
block, or `fsFsDeleteFile` blocking before create); a later `fsFileWrite`
failure, game, renderer, shutdown or diagnostic-reader truncation cannot be
the cause of the completely absent file. The durable sink uses a direct
`fsOpenSdCardFileSystem` handle and absolute `/switch/...` paths; it does not
use the `sdmc:` devoptab that `fsdevMountSdmc` mounts (a failed mount would
affect stdio/devoptab fallback, not direct header creation). Retrieval failure
is independently ruled out (`stat` 404 from the console API that successfully
hashed the NRO and listed crash/fatal directories).

**Return-value analysis:** no durable `Result`, `errno`, fd, checkpoint value
or tick exists; none can be decoded. The pre-existing implementation conventions
remain as documented in §5.3/§6 for a future successful checkpoint run (LUS
`Step()` `value=1` success/0 failure; `LUS_INIT_RETURN` `0` success/`1` failure;
libnx `Result` `0` success; `NXLINK_CONNECT_RETURN value=fd`).

### 13.6 Hypothesis reassessment (H1–H8 and new candidates)

| Hypothesis | Classification | Evidence / bounds |
|---|---|---|
| H1 nxlink logging failure concealed later execution | **WEAKENED as sole explanation; possible co-factor** | Live output is absent and cannot prove `socketInitializeDefault`/`nxlinkStdio` success, but the independent durable file is also absent, so a later execution hidden only by nxlink failure is not sufficient. If `diag_sink_open` failed and the app later hung, nxlink failure could still be a co-factor; not demonstrated. |
| H2 libultraship init failure or hang | **NOT TESTABLE FROM CURRENT EVIDENCE** | No header or checkpoint exists; main is not proven reached. A post-diagnostic-failure hang in LUS cannot be excluded but has zero positive evidence; no LUS step marker. |
| H3 ResourceManager recursive archive scan | **NOT TESTABLE FROM CURRENT EVIDENCE** | No `LUS_RESOURCE_*` record; app did not reach a persisted pre-main header. |
| H4 First RenderJob / Fast3D / shader / deko3d block | **NOT TESTABLE FROM CURRENT EVIDENCE** | No `FIRST_GFX_JOB_DEQUEUED`/`DRAW_ENTER`/`PRESENT`; no frame or present evidence. |
| H5 ROM/game boot failure followed by shutdown failure | **NOT TESTABLE FROM CURRENT EVIDENCE** | No `GAME_ROM_*`/`ROM_PROBLEM`/shutdown record; ROM path/CRC not evaluated observably. |
| H6 Game thread, scheduler, input or DMA issue | **NOT TESTABLE FROM CURRENT EVIDENCE** | No game-start or first-frame checkpoint; no input plan. |
| H7 Pre-main initialization or constructor failure | **STRONGLY SUPPORTED for the pre-header interval; refined** | Missing file places the stop before/at `fsOpenSdCardFileSystem`/`fsFsCreateFile` in `userAppInit()`. Static-constructor hang is **ELIMINATED** as the explanation when diagnostics work (constructors run after `userAppInit` and would have left header+`PREMAIN`); a constructor hang after a failed diagnostic create is not observable. Leading concrete pre-hook candidates are `_appletInitialize` focus/AM-busy wait and `__nx_win_init`/service startup, newly identified in the ELF call graph. |
| H8 Lower-level logging/config/audio/filesystem side effects | **WEAKENED / partly superseded** | Config/audio/logging spdlog effects are post-main and unobservable; SD filesystem failure inside `userAppInit` is now a leading alternative (H9). No evidence for other lower-level side effects. |
| **H9 (new) Diagnostic sink open/create failed or blocked inside `userAppInit` before a file existed** | **STRONGLY SUPPORTED ALTERNATIVE** | `fsOpenSdCardFileSystem` or `fsFsCreateFile` could fail (or block), or `fsFsDeleteFile` could block before create; app continues with no durable channel if open returns failure. Path/API semantics look valid in source, the parent directory existed (Sphaira wrote the hashed NRO there), and legacy/libnx write to sdmc normally, so the failure mechanism is unproven. A failure after `fsFsCreateFile` succeeded (`fsFsOpenFile`/header write/flush) is ruled out because the file would still exist (empty/partial). Falsifiable prediction: an earlier marker written after `fsdevMountSdmc` plus recorded Result codes, and/or a devoptab `sdmc:` fallback write, will distinguish this from H7/H10/H11. |
| **H10 (new) libnx `_appletInitialize` unbounded Application-focus wait** | **STRONGLY SUPPORTED CANDIDATE within H7** | Fits no file + no crash/fatal + capture-unavailable (`0xe0ce`) window; libnx v4.12.0 applet.c:272-300 waits with no timeout until `AppletFocusState_InFocus`. Legacy NROs on the same Sphaira path normally focus, no public report of this wait hanging on FW 22.x/AMS 1.12.2 was found, so why this artifact would differ is unknown. Falsifiable prediction: a durable marker written before `appletInitialize` (or moving the first legal FS/diag open before that wait) shows pre-applet but no return if this is the block. |
| **H11 (new) libnx default-window `__nx_win_init` blocks/fails before `userAppInit`** | **STILL POSSIBLE** | Verified called before `userAppInit` via strong default_window.o; failure path panics (no new crash/fatal report, so a pure failure is not supported), while an IPC hang would fit. Legacy artifacts also contain/call it successfully, so weaker. Falsifiable prediction: markers before/after `__nx_win_init`. |
| **H12 (new) launch/chainload failure (app never actually executed)** | **STILL POSSIBLE / WEAKENED** | Transfer + on-card match + `starting server`; pre-transfer screenshot succeeded (content classified `unknown`), post-transfer screenshots failed with `0xe0ce` and no new crash report; Sphaira's `nro_launch` calls `envSetNextLoad` and exits on success. No owner visual observation or in-app screenshot proves which process owned the foreground; `0xe0ce` does not identify the app or prove black content, so launch is consistent/strongly suggested but not directly confirmed. Falsifiable prediction: an early on-card marker requires execution; owner observation or a launch-status witness would independently confirm. |

The reviewed session-10 artifact and all frozen title/legacy Recompile/RT64
artifacts remain unchanged, and no second launch was made.

### 13.7 Post-run upstream research (boundary-focused)

| Repository | Revision | Source path / function | Relevant behavior | Applicability / remaining uncertainty |
|---|---|---|---|---|
| `switchbrew/libnx` | tag `v4.12.0` = `7644c9b26099aa2d2145bc72a21ee24190e92085`; installed `4.12.0-1` | `nx/source/runtime/init.c` `__libnx_init`, `__appInit` | `argvSetup` runs before `__appInit`; `__appInit` performs sm/setsys/applet/hid/time/fs init, `fsdevMountSdmc`, `__libnx_init_cwd`, then conditionally calls strong `__nx_win_init` and `userAppInit`; `fsdevMountSdmc` Result is ignored; service-init failures call `diagAbortWithResult`. | Exact call order confirmed in the reviewed ELF; `__nx_win_init` is a newly documented pre-`userAppInit` boundary. `fsdevMountSdmc` failure would be silent and break the `sdmc:` devoptab/stdio fallback, but the current durable sink opens `fsOpenSdCardFileSystem` directly and does not depend on that mount for header creation. |
| `switchbrew/libnx` | same | `nx/source/runtime/argv.c`, `runtime/nxlink.c` | argv and trailing 16-char `<hex>_NXLINK_` host arg are parsed before `__appInit`. | Args are available to `userAppInit`; no evidence of argv failure. Host `nxlink` still received no connection; `nxlink` fd/errno unknown. |
| `switchbrew/libnx` | same | `nx/source/display/default_window.c` `__nx_win_init` | Opens default VI display/layer/default `NWindow`; on any failed Result calls `diagAbortWithResult(LibnxError_BadGfxInit)`. Pulled into the executable by `nwindowGetDefault` from `libnx.a(default_window.o)`. | Runs before `userAppInit`; a failure should generate a crash/fatal report (none new), so a hang is the only fit. Legacy artifacts also link it and run, weakening this as the cause. |
| `switchbrew/libnx` | same | `nx/source/services/applet.c` `_appletInitialize` | For `AppletType_Application` (`__nx_applet_type`), retries `AM_BUSY_ERROR` in a 100 ms loop without a timeout and waits on `g_appletMessageEvent` with `UINT64_MAX` until `AppletFocusState_InFocus` before acquiring foreground rights. | Unbounded pre-`userAppInit` wait capable of producing no file/no crash/foreground active; focus normally arrives for Application launches, so difference between this artifact and legacy runs is unresolved. |
| `switchbrew/libnx` | same | `nx/source/services/fs.c`, `nx/source/runtime/devices/fs_dev.c` | `fsOpenSdCardFileSystem` opens an SD filesystem session; `fsFsCreateFile`/`fsFsOpenFile` pass leading-slash paths; `fsdev_open` uses the same path convention. | The fixed `/switch/sssvnx-game/native-diag.log` path and `FsOpenMode_Write` sequence are semantically valid; no source-level path/flag defect found. A FS Result failure in `userAppInit` remains possible and is not logged if the file cannot be opened. |
| `switchbrew/libnx` | same | `nx/source/runtime/diag.c` `diagAbortWithResult` | Calls `svcBreak(BreakReason_Panic, &res, sizeof(res))`. | A service/VI init failure should panic/fatal; no new crash/fatal/fatal_error report exists, so a clean service-init abort is not supported (a hang remains). |
| `NaGaa95/sphaira` | tag `1.1.0` = `5beb09cde782064c76b00884aa824b35dfbe0f32` (contemporaneous with the HATS 2026-11-17 card; exact on-card version not independently read; `nxlink.cpp`/`launch_internal` identical to master `0672508...`) | `sphaira/source/nxlink.cpp`, `nro.cpp`, `app.cpp`; `hbl/source/main.c` | NXLink receiver writes compressed upload to temp, renames, sends `ERR_OK`, calls `nro_verify` (magic/size) and reads args (≤255 B, NUL→space), appends `<hex>_NXLINK_`, calls `nro_launch`: prepends `sdmc:`, builds argv, checks 32-bit, calls `envSetNextLoad`; on success pushes `LaunchNroEventData`; app sets `__nx_applet_exit_mode=0` and `m_quit=true`; Sphaira exits without IPC process-exit and its hbl reloads the next NRO, passing `Argv` and `AppletType` (always `SystemApplication+ApplicationOverride` → Application). Invalid NRO/load errors abort (would produce a crash). | Consistent with successful upload/hash and with the foreground changing from capturable Sphaira to uncapturable `0xe0ce`; not direct proof the diagnostic NRO executed or reached libnx init. If no crash report exists, “never launched” would require Sphaira/hbl stalling before the trampoline; exact installed build not directly verified. |
| `switchbrew/nx-hbloader` / `libnx` env | `nx-hbloader` `v2.4.5` `82b95122c5ae8dc059bf23893ba7623c72c86773`; libnx v4.12.0 `nx/source/runtime/env.c:envSetup` | `loadNro`; `EntryType_AppletType` | Loader environment sets `__nx_applet_type`. Standard hbl passes LibraryApplet unless the hbl process is `InfoType_IsApplication`; Sphaira's hbl fork passes `SystemApplication+ApplicationOverride` → Application, activating libnx's `_appletInitialize` focus wait. | Supports that the launch path through Sphaira should use the Application branch (focus wait active). No public libnx/Atmosphere/Sphaira report found of this focus wait hanging on FW 22.x/AMS 1.12.2; libnx master after v4.12.0 has no applet/focus fix, so H10 remains an unproven theoretical candidate rather than a known defect. |
| `switchbrew/switch-tools` (installed `1.13.1-1`) / master source cross-check | installed package; source `src/nxlink.c` | `sendNROFile` | Sends name/size/compressed chunks, receives ack, sends command-line args, then prints `starting server` and binds host TCP 28771 (`server active`). 46.00 % is compressed bytes / original size after complete send. | Confirms transfer/args path; not the cause of missing app output or missing SD file. |

Parent-directory evidence: Sphaira created the temp/final NRO in
`/switch/sssvnx-game/` and the on-card hash matched, so the parent directory
existed before launch; the robust next instrumentation should still verify the
directory/stat and record raw `Result` values if `fsFsCreateFile` fails.

The smallest source-backed next experiment is therefore **earlier durable
instrumentation before `__nx_win_init`/`userAppInit` completion**, not a fix in
libultraship, Fast3D, deko3d, ROM loading or game code. See §13.8.

### 13.8 Remaining uncertainty and next action

- **Root cause status:** localized interval, not confirmed single cause:
  pre-header startup (libnx `__appInit`, including `appletInitialize` focus/AM-busy
  wait and `__nx_win_init`) versus `userAppInit` diagnostic open/create failure
  (`fsOpenSdCardFileSystem`/`fsFsCreateFile`); launch/chainload failure remains
  a weaker unproven alternative. No durable record exists to narrow further,
  and no second launch of the reviewed artifact was made.
- **Risks/limitations:** no owner visual observation or in-app screenshot;
  `0xe0ce` cannot identify the foreground app, prove a black screen, or prove
  sleep; absence of a crash report is not proof of no crash; recovery rebooted
  the console and terminated the app; HIL `--ensure` re-probe behavior required
  the documented correction; manifest byte metadata stale; no GDB used; no
  checkpoints, graphics, title, frame or gameplay evidence; N04 overlay 2
  remains open and N07 audio deferred.
- **One next action:** prepare and review a new instrumented diagnostic artifact
  (new build ID; diagnostic-only build definition; production code otherwise
  unchanged) with a project-owned strong `__appInit` override preserving libnx
  v4.12.0 service order. **Use a distinct bounded stage file** such as
  `/switch/sssvnx-game/native-boot.log` (add the exact read-only HIL allowlist
  entry and write-deny tests) rather than the existing
  `/switch/sssvnx-game/native-diag.log`: `userAppInit()` →
  `sssv_diag_init()` calls `diag_sink_open(..., truncate_existing=1)`, which
  would delete pre-`__appInit` markers when startup reaches `userAppInit`.
  Alternatively change initialization to append/merge without truncation. At
  the earliest legal filesystem point write stage markers and record raw
  `Result` values, bracket `appletInitialize`/`hidInitialize`/`timeInitialize`/
  `fsInitialize`/`fsdevMountSdmc`/`__libnx_init_cwd`/`__nx_win_init`/
  `userAppInit`, and record `diag_sink_open` Results with a `sdmc:` devoptab
  fallback. To split the Application focus wait in one run, initialize/mount FS
  and write a pre-`appletInitialize` stage marker first (verify and preserve the
  duplicate-guard behavior of the original fs init/mount calls in the override),
  then run the original sequence. Expected outcomes: no marker and no crash →
  pre-`__appInit`/launch failure; marker before applet only → hang inside
  `_appletInitialize` (focus or AM busy); marker after applet but none after
  `__nx_win_init` → default-window VI setup hang; early markers present but
  `diag_sink_open` fails → diagnostic FS failure (raw Result); header present →
  later stages become observable. Falsifiable hypothesis: the first missing
  stage is the single startup operation that blocks before successful durable
  file creation. Required tests: host tests for new portable formatter/note/
  failure behavior and schema bounds, HIL read-only allowlist/denial tests,
  build/link audit, review with no pin changes. Run exactly one bounded
  title-only hardware run; do not retry or rebuild the session-10 artifact.

---

## 14. Session 11 — corrected Horizon append contract, early `__appInit` observer and boot-stage experiment (2026-12-14)

**Starting state.** HEAD `1c6ba255d9bdcbba16258850e97a6eec7974ab82` (`1c6ba25`), clean
worktree; pins verified clean at `mkst/sssv`
`1ed404c386dba09450502b96b631643e343b09e3` and `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`; `Shipwright-NX` reference
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`; libnx v4.12.0 installed as
`4.12.0-1` and inspected at commit
`7644c9b26099aa2d2145bc72a21ee24190e92085`. M03 `DONE`, M04 legacy oracle
`ACTIVE`/frozen, M04A `ACTIVE`, N08 open, HIL operational. Frozen session-10
diagnostic artifact hashes and frozen title artifact hashes were re-verified
unchanged before work.

### 14.1 Confirmed filesystem defect: missing Horizon append permission

The session-10 diagnostic backend in `platform_switch.c` opened the
zero-length diagnostic file with `FsOpenMode_Write` only and wrote the header
at offset 0 with `fsFileWrite(..., FsWriteOption_Flush)`. Horizon does not
merely treat append as a positioning hint: the append permission bit controls
whether a write may extend a file beyond its current end. Without
`FsOpenMode_Append`, a write that grows the zero-length file fails with
`0x307202` (`nn::fs::ResultFileExtensionWithoutOpenModeAllowAppend`).

Verified primary references:

- `switchbrew/libnx` v4.12.0 `7644c9b...`,
  `nx/include/switch/services/fs.h`: `FsOpenMode_Read = BIT(0)`,
  `FsOpenMode_Write = BIT(1)`, `FsOpenMode_Append = BIT(2)`.
- Same pin, `nx/source/runtime/devices/fs_dev.c` `fsdev_open()`: `O_WRONLY`
  maps to `FsOpenMode_Write | FsOpenMode_Append`; `O_RDWR` adds Read too.
- `reswitched/SwIPC` `ipcdefs/fspsrv.id` `IFileSystem::OpenFile`: "unless this
  bit is set, you will not be able to write beyond the end of a file (such
  writes will result in an error 0x307202)".
- `switchbrew.org/wiki/Filesystem_services#OpenFile` records the same bit
  contract.

The defect was reproduced before correction with the host-compiled direct
store seam and a fake Horizon filesystem that rejects extension writes without
append permission with `0x307202`. The initial RED run of
`platform_diag_store_test` reported `RESULT: FAIL checks=66 failures=14`,
including failed Write|Append mode checks, header extension, offset/content
preservation, stale-replacement write, and open-flag observation. Correcting
the backend to `FsOpenMode_Write | FsOpenMode_Append` (mode value `0x6`, asserted
against libnx in `platform_diag_store_switch.c`) produced
`RESULT: PASS checks=66 failures=0`. The compiled ELF independently shows
`mov w3, #0x6` before `fsFsOpenFile` in the store open path.

**Status:** SOURCE-LEVEL DEFECT CONFIRMED and corrected; hardware manifestation
of the corrected path is tested separately in §14.9; it is **not** established
as the cause of the original application startup hang.

### 14.2 Session-10 HTTP 404 reassessment

Audit of the installed sys-autopilot 1.6.0 reader
`out/hil/build/sys-autopilot-1.6.0/source/common/files.c` shows:

- `files_handle_get()` maps **every** `stat(fspath, &st) != 0` to HTTP 404 with
  the fixed JSON body `{"error":"no such file or directory"}` (`files.c:312-316`);
  it does not inspect `errno`.
- `files_hash_sha256()` and `files_delete_path()` do the same for their stat
  failures (`files.c:204-208`, `184-189`, mapped by callers at `343-348`,
  `408-411`).
- `errno` is not saved; the subsequent socket response helpers can overwrite
  it. The HTTP 404 therefore proves a `stat()` failure, **not** specifically
  `ENOENT`.
- Session-10 retrieval was performed after the application timeout and around
  the authorized recovery reboot, not while the application was still the
  foreground process. Temporary filesystem/service access failures, concurrent
  state, and metadata/retrieval timing cannot be fully excluded from a 404
  result; the historical raw HTTP observations remain unchanged.

The corrected, weaker interpretation is: **no accessible diagnostic file was
established**. A 404 still argues against a successful create followed only by
an open/write failure, because a successful `fsFsCreateFile` leaves an existing
file (even zero-length if the extension write failed); the host composition
test explicitly demonstrates that create-success + `0x307202` header-write
failure leaves a zero-length file. However, the previous claim that the
backend had "no concrete source-level defect" was wrong, and the 404 cannot be
treated as a positive errno-level proof of never reaching `userAppInit()`.
The durable boundary statement is therefore based on the absence of any
accessible file, not on an assumed precise errno.

### 14.3 Corrected diagnostic backend and tests

New host-compilable backend seam:

- `switch/native/src/platform_diag_store.h/.c`: direct-Horizon file store
  decision logic. It validates the fixed path/ops, acquires
  `fsOpenSdCardFileSystem`, deletes stale content (accepting only path-not-found
  `0x202`; any other delete failure fails closed before create), creates a
  zero-length file, opens with `Write|Append`, queries initial size, writes with
  exact tracked offsets and `FsWriteOption_Flush`, advances offset only on
  success, flushes/queries size, and closes file then filesystem handles
  idempotently. Every raw 32-bit `Result` for fs-open/delete/create/open/write/
  flush is retained in `SssvDiagStore` (`last_*_rc`, `first_failure_rc`,
  `first_failure_op`) and forwarded to an optional observer before any caller
  collapses failure to `-1`.
- `switch/native/src/platform_diag_store_switch.c`: libnx-backed callbacks;
  compile-time static assertions verify mode bits, flush option and (in tests)
  the fake contract.
- `switch/native/src/platform_switch.c`: native diagnostic sink now routes
  through `sssv_diag_store_*`; in the early-diagnostic build the store observer
  records raw fs events into `native-boot.log` without recursive logging.
  `DIAG_OPEN/DELETE/CREATE/FILE_OPEN/HEADER_WRITE/FLUSH` entry/return events and
  `DIAG_BACKEND_READY/FAILED` are recorded; per-record writes are not mirrored
  to avoid exhausting the boot trace's bounded record budget (later write
  failures are reported once via `DIAG_BACKEND_FAILED` and native-diag itself).
- `platform_diag_store_test`: 66 checks covering create size 0, mode bits,
  extension, exact offsets/lengths/FsWriteOption_Flush, raw Result retention
  for every operation, delete/truncate failure, partial cleanup, repeated
  attempts, invalid config, idempotent close and zero-length-file behavior.
- `boot_store_integration_test`: 36 checks composing the real store with both
  `boot_diag` and `startup_diag` over a fake Horizon filesystem: separate
  handles/paths, non-truncation, raw `0x307202` retention, zero-length file on
  header failure, early open failure buffered and late retry.

Other project-owned direct FS API uses were searched with `git grep` and exist
only in the diagnostic backend; no unrelated `fsFileSetSize`/`fsFileFlush`
defect was found. The devoptab `sdmc:` fallback was evaluated and omitted:
it is not available before `fsdevMountSdmc()` (mounting early would duplicate
upstream ownership and break the second mount), it calls the same `fsp-srv`
and SD-card APIs (not an independent physical path), masks raw Results as
generic `EIO`, and does not provide stronger durability than the corrected
direct sink with `FsWriteOption_Flush`. The boot-stage channel logs failures of
the direct path independently.

### 14.4 Early observer design and initialization order

**Strategy selection.** Linker-level `--wrap` was rejected: libnx's internals
and same-object direct calls cannot be assumed to route through wrapped weak
symbols, and proving interception of all intended boundaries in the final ELF
is not robust. The implemented strategy is a diagnostic-only strong
`__appInit()` override in `switch/native/src/early_boot_diag.c`, compiled only
when `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=ON` (default OFF; requires
`SSSVNX_NATIVE_DIAGNOSTIC=ON`). The production target continues to link
libnx's upstream weak `__appInit()`.

Upstream sequence in libnx v4.12.0 `nx/source/runtime/init.c` is preserved
semantically:

```text
smInitialize
if hosversionGet()==0: setsysInitialize -> setsysGetFirmwareVersion ->
                         hosversionSet -> setsysExit (only if setsysInitialize succeeded)
[diagnostic-only: early fsInitialize -> direct boot-log open]
appletInitialize
if __nx_applet_type != AppletType_None: hidInitialize
timeInitialize -> __libnx_init_time
normal fsInitialize -> [diagnostic-only: one balancing fsExit if early fs init succeeded]
fsdevMountSdmc (Result ignored, as upstream)
[diagnostic-only: one bounded late boot-log retry if not already ready]
__libnx_init_cwd
if &__nx_win_init: __nx_win_init()
if &userAppInit: userAppInit()
APPINIT_RETURN
```

All upstream-fatal service failures call `diagAbortWithResult()` with the
same `LibnxError_InitFail_*` / `LibnxError_BadGfxInit` result codes; setsys
discovery failure remains nonfatal and does not call `setsysExit()` when
`setsysInitialize` failed; `fsdevMountSdmc` failure is recorded but ignored;
HID skip condition is evaluated after `appletInitialize()` may rewrite
`AppletType_Default` to `Application`. `appletInitialize()` Application
focus/AM-busy behavior is unchanged; `__nx_applet_init_timeout` is not used to
bound the Application focus wait (it only bounds the LibraryApplet AM-busy loop
in libnx v4.12.0). No applet type or focus handling was changed.

**Intentional initialization-order differences (diagnostic-only):**

| Upstream operation | Diagnostic operation | Ordering difference | Ownership difference | Reason | Behavioral risk | Verification |
|---|---|---|---|---|---|---|
| `smInitialize` | logged `smInitialize` | none | none | observe | tiny tick/log overhead | host order test + ELF |
| `appletInitialize` | logs, then calls upstream `appletInitialize` | none before it except early FS probe | none | observe focus boundary | early FS IPC before focus might perturb AM/FS scheduling | ELF + host order test |
| `fsInitialize` only after time init | early `fsInitialize()` before applet; normal `fsInitialize()` still called at original point | additive extra guard ref | service guard ref 0->1 early; normal call 1->2 returns 0; one `fsExit()` 2->1 balances; upstream `__appExit` `fsExit()` 1->0 cleans once | write durable early marker | early service acquisition before applet; if it hangs, new observability point | host fake guard test + libnx source |
| direct SD open only in `userAppInit` | early direct `fsOpenSdCardFileSystem` + delete/create/open/header write before applet | additive early SD IPC | boot log owns separate FsFileSystem/FsFile, closed in strong `userAppExit` before `fsExit` | earliest legal durable marker | early SD I/O could perturb timing; failure is observer-only/nonfatal | ELF symbols + host store/ordering tests |
| `fsdevMountSdmc` | unchanged position; result recorded | late boot-sink retry inserted after mount | no early mount; no devoptab use | recover if early sink open failed | one extra open only on failure | host test late retry after mount/before cwd |
| `__nx_win_init` | preserved strong libnx hook call | none | none | observe VI/default window | none added | ELF call target `default_window.o` |
| `userAppInit` | calls existing startup diagnostic backend under `USER_APP_INIT_ENTER/RETURN`; boot sink separate | none | boot log never truncated/replaced by `native-diag.log` | preserve both channels | more SD writes | host two-channel composition test |

The early observer fails nonfatally: if early `fsInitialize` fails, its guard
ref is already rolled back by libnx, normal `fsInitialize` later retries and
aborts on failure as upstream, and no balancing `fsExit` is called. If early
sink open fails, normal startup continues, one bounded retry occurs after SD
mount, and fs ownership is still balanced. A diagnostic backend failure is
therefore distinguishable from an observed service failure (recorded as
DIAG_BACKEND_* and buffered/late open result events while service returns are
separate events).

### 14.5 Boot-stage trace (`native-boot.log`)

`switch/native/src/boot_diag.h/.c` implements portable allocation-free
`SSSV-BOOT-DIAG v1` with fixed path
`/switch/sssvnx-game/native-boot.log`:

```text
SSSV-BOOT-DIAG v1
BUILD=<build-id>
RUN=<run-id or unset>
PATH=/switch/sssvnx-game/native-boot.log
#<seq> <EVENT> value=<i64> extra=<i64> tick=<u64>[ buffered=1]
```

- Limits: 256 records, 65,536 bytes, 256-byte records, 32 pending pre-sink
  records, 512-byte header; monotonic sequence; raw `armGetSystemTick()` ticks;
  sticky failure state; bounded two open attempts.
- Pre-sink events are held in RAM and flushed in order with `buffered=1` when
  the early sink opens (or on the single late retry). They are **not** durable
  and cannot be retrieved through HIL if no sink ever opens; the artifact does
  not claim otherwise.
- Stale-run handling: a new run opens with truncate/delete/create at the fixed
  path only on the first successful sink attach; repeat attach does not reopen
  or truncate; header BUILD/RUN/PATH identify the run.
- Events cover the proposed startup checkpoints (`APPINIT_ENTER`, SM,
  HOSVERSION, EARLY_FS, BOOT_SINK, APPLET, HID, TIME/LIBNX_TIME, NORMAL_FS,
  SD_MOUNT, CWD, DEFAULT_WINDOW, USER_APP, APPINIT_RETURN/ABORT, MAIN_ENTER)
  and native-diag observer events (`DIAG_FS_OPEN`, `FILE_DELETE/CREATE/OPEN`,
  `HEADER_WRITE`, `FLUSH`, `BACKEND_READY/FAILED`, `STICKY_FAILURE`).
- `MAIN_ENTER` is recorded at the first line of `native_main.cpp` only when the
  early-diagnostic compile option is enabled. `USER_APP_EXIT_ENTER` is recorded
  in strong `userAppExit` before closing the boot sink.
- `native-boot.log` and `native-diag.log` have separate stores, handles,
  sequence spaces, paths and close ownership. `userAppInit()` opens/truncates
  only `native-diag.log`; it cannot reset boot evidence. Boot trace loss does
  not manufacture a game PASS; native-diag remains the verdict-gating channel.

### 14.6 Upstream research (early initialization, libnx v4.12.0)

| Source revision | Path/function | Finding / applicability |
|---|---|---|
| `switchbrew/libnx` `7644c9b...` (`v4.12.0`) | `nx/source/runtime/init.c` `__libnx_init`, `__appInit`, `__appExit` | Exact order; `__appInit` weak, `userAppInit`/`__nx_win_init` weak conditionals; `__appExit` calls `userAppExit` before `fsdevUnmountAll`/`fsExit`. Strong override built only in diagnostic target. |
| same | `nx/source/services/service_guard.h` | `ServiceGuard` refcounts; Begin increments, failure cleanup decrements, Exit cleans only at 1->0. Extra early `fsInitialize` ref balanced by one `fsExit`; normal `__appExit` cleans final ref. |
| same | `nx/source/services/fs.c` `fsInitialize/fsExit`, `fsOpenSdCardFileSystem`, `fsFs*`/`fsFile*` | Uses `NX_GENERATE_SERVICE_GUARD(fs)`; direct SDK calls have no applet/time dependency; fsp-srv opened through sm. |
| same | `nx/source/runtime/devices/fs_dev.c` `fsdev_open`, `fsdevMountSdmc`, `fsdevUnmountAll`, `__libnx_init_cwd` | O_WRONLY/O_RDWR include `FsOpenMode_Append`; mount opens its own SD handle and installs devoptab, ignored Result; unmount closes it before fsExit. Direct sink does not need mount. |
| same | `nx/source/services/applet.c` `_appletInitialize` | Application path: `AM_BUSY_ERROR=0x19280` retry loop has no timeout; focus waits via `eventWait(..., UINT64_MAX)`. `__nx_applet_init_timeout` only checked in LibraryApplet branch. Application focus/AM-busy behavior preserved. |
| same | `nx/source/display/default_window.c` `__nx_win_init/__nx_win_exit` | `default_window.o` is pulled by `nwindowGetDefault`; VI open/layer/nwindow operations; failure calls `diagAbortWithResult(LibnxError_BadGfxInit)`. Preserved and bracketed. |
| same | `nx/source/runtime/env.c` `envSetup` | Loader `EntryType_AppletType` + `EnvAppletFlags_ApplicationOverride` converts SystemApplication to Application; no fake applet init or type override added. |
| same | `nx/source/runtime/diag.c` `diagAbortWithResult` | `svcBreak(BreakReason_Panic)`; exact abort results preserved after closing/flushing diagnostic log. |
| `switchbrew/nx-hbloader` v2.4.5 / `NaGaa95/sphaira` 1.1.0 | loader applet type/chainload | Sphaira's hbl path supplies Application/application override; nx-hbloader differs (often LibraryApplet) so its custom init is reference-only, not copied wholesale. |
| `MintCarasique/Shipwright-NX` ref `ac8b23a...`, `libultraship-nx` pin `90af8e5...` | platform startup | Reference ordering only; SSSV keeps single logging owner and diagnostic-only override. |

Early direct `fsInitialize` depends on `smInitialize` (completed first), and
on newlib/heap/TLS/threads/argv setup already performed by `__libnx_init`
before `__appInit`; it does not depend on applet or time services. Firmware
discovery remains before it in upstream order when needed.

### 14.7 HIL policy and host validation changes

- `READ_FILES` adds exact `/switch/sssvnx-game/native-boot.log`; existing exact
  `native-diag.log` remains. `/switch/sssvnx-game/` stays non-listable; ROM/save
  denies remain.
- Write denial covers both diagnostic logs including case/trailing-dot/space
  FAT/exFAT aliases. Security review found and fixed two additional
  FAT-alias gaps in shared policy: ROM `.z64` read denial now canonicalizes
  per-component trailing dots/spaces, and production-save protection rejects
  parent-component aliases (`saves.`/`saves `) and restricts writes under
  `/switch/sssvnx-game/saves/` to isolated `m04-*` / `save-diag-*` folders.
- `--seconds` validation now rejects `0`, `00`, `+0`, `-0`, signs, trailing
  junk, missing values, duplicates with any invalid token and values outside
  60..600; native parsing is strict unsigned decimal 0..3600. `--stall-seconds`
  remains native-bounded/clamped, not HIL-range-validated.
- `nxlink-run` captures raw byte-exact copies of both approved diagnostic logs
  into `out/hil/runs/<run-id>/` under the device lock **before** recovery
  restore; missing/HTTP-error captures are recorded without overwriting prior
  evidence; files are written atomically and hashed. Stale/corrupt evidence is
  preserved and must be validated by `BUILD=`/`RUN=`/sequence; helper requires
  a recognised schema first line and unique non-empty BUILD/RUN lines.
- After a positive `ready` with `canTransfer=true`, deployment omits `--ensure`
  (one-shot discovery must not be re-probed).
- Offline tests: `python -m unittest discover -s tools/hil -p "test_*.py"` →
  **56 tests OK**; `python tools/hil/switch_hil.py self-check` → **31/31 PASS**.

### 14.8 Host tests and build/ELF proof

Native host suites (recomputed from actual final outputs): **14 suites, 850
checks, 0 failures** — `gfx_translate_test` 68, `sprite2d_path_test` 200,
`sched_core_test` 38, `run_verdict_test` 35, `dma_contract_test` 32,
`overlay_dispatch_test` 4, `f3dex_accept_test` 22, `startup_diag_test` 91,
`platform_logging_test` 61, `platform_diag_store_test` 66 (initial RED 66/14,
13 append defects after the local-validation test assertion was corrected),
`boot_diag_test` 104, `early_boot_sequence_test` 76, `native_args_test` 17,
`boot_store_integration_test` 36.

The compiled early-diagnostic ELF has strong `__appInit` from
`early_boot_diag.c.obj`, strong `userAppExit`, strong `userAppInit` from
`platform_switch.c.obj`, and strong `__nx_win_init` from
`libnx.a(default_window.o)`; `__libnx_init` calls the project `__appInit`;
`__appExit` calls project `userAppExit` before `fsdevUnmountAll`/`fsExit`.
The compiled store open path passes mode `6` to `fsFsOpenFile`. `nm -u` = 0,
ELF64 AArch64 DYN, `AUDIT phase=native result=PASS`, forbidden-token map scan
has no RecompiledFuncs/RecompiledPatches/librecomp/ultramodern/
N64ModernRuntime/RT64/plume/libnvk/libvulkan/libultra_rom/GLideN64. The
normal non-early build control is recorded in §14.8.1. Full artifact identity,
manifest and hardware outcome are recorded in §14.9–§14.10.

Independent pre-hardware review completed with no blocking code findings:
`security-reviewer` (two High HIL policy findings fixed: per-component FAT
case/trailing-dot/space ROM-read canonicalization and save parent-component
write aliasing; helper path allowlist and strict `--seconds` validation),
`cpp-reviewer` (blocking: none; latent null-close/ready-state, pending-overflow
status, pre-init record, header truncation and test gaps fixed), and
`code-reviewer` (blocking: none; observer write-flood already fixed by
header-only observation; raw backend status surfaced, ISC notice added for
derived `early_boot_sequence.c/.h`, HIL capture error handling hardened).
Post-fix host rerun before the hardware attempt: 14 native suites, **850 checks,
0 failures**; HIL **56 tests OK**; self-check **31/31 PASS**.

### 14.8.1 Normal (non-early) build control

`out/native/build-m04a-bootdiag-offcheck` was configured with
`SSSVNX_NATIVE_DIAGNOSTIC=OFF`, `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=OFF`,
`SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`, build ID
`m04a-native-bringup`. Final rebuild after commit `d7093ed` reported `ninja: no
work to do`; `AUDIT phase=native result=PASS`, `nm -u` = 0. The ELF has only
weak `__appInit` (`W 0x2c7f0`, from `libnx.a(init.o)`) and weak `__appExit`
(`W 0x2c8e0`), strong `__nx_win_init` (`T 0x5f2190`) and `userAppInit`
(`T 0x18e20`); no `sssv_early_boot_sequence_run`, `sssv_boot_diag_*` or
`sssv_boot_diag_attach` symbols exist, and the NRO contains neither
`SSSV-BOOT-DIAG v1` nor `native-boot.log`. Default production build keeps libnx
upstream initialization.

### 14.9 Final artifact identity and manifest

Committed source tree: `d7093ed865dde5a0b5d1c214543b76c73dee4c2b`.
Final artifact built from that tree in `out/native/build-m04a-bootdiag` with
`-LinkGame -Diagnostic -EarlyBootDiagnostic -BuildId m04a-bootdiag-20261214`
(`SSSVNX_NATIVE_DIAGNOSTIC=ON`, `SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=ON`,
`SSSVNX_NATIVE_LINK_GAME=ON`, `SSSVNX_BUILD_GAME=OFF`,
`SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`):

| Artifact | SHA-256 | Bytes |
|---|---|---:|
| NRO (`sssvnx-native.nro`) | `59108D5F9722068C36DD4F9DC2C36E46675F6D8814A7ACFAA571762BB775E987` | 12,337,208 |
| ELF (`native/sssvnx-native.elf`) | `44232F1B7AFFE69FB5BC60BFAD42CB7840FA5F66C9DBA243EF9733E7326FE704` | 26,990,576 |
| map (`sssvnx-native.map`) | `273EA2FC673B571ACA1834B09A438A1DFE7CFCAB8CDB25B70DAE2A749C12169F` | 14,735,764 |
| NACP (`sssvnx-native.nacp`) | `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378` | 16,384 |

`out/native/build-m04a-bootdiag/DIAGNOSTIC_MANIFEST.txt` (4,320 B, SHA-256
`740DBC109223CC584F86701FD633A47F317A3A3405B11E8C1787CB6973BB9FC5`) records
source commit, build flags/IDs, pins, toolchain, link audit, ELF symbols/strings
and frozen session-10/title artifact hashes. Build log:
`out/native/m04a-bootdiag-build4.log`. Frozen session-10 diagnostic
(`1CA4790D...FC2BF` NRO / `CD8A8A51...A366` ELF) and frozen title
(`300EDE65...5EBE` NRO / `CDBEFA39...C1FE` ELF) sets were verified unchanged
before work and were not rebuilt.

### 14.10 Hardware experiment and owner no-restart incident (2026-12-14)

**Preflight incident and owner stop.** At 14:38:33Z, `switch_hil.py ready
--timeout 180` returned in 1,489 ms with `ok=false`, `canTransfer=false`,
`state=screen-unverified`, `screen=unknown`, `probe=silent` (service reachable,
battery 73 %, charging, uptime 3,231 s; captures returned unknown frames).
Without fresh owner authorization for a restart, the agent incorrectly
escalated that ambiguous screenshot state to `switch_hil.py reboot --confirm`.
The restart succeeded (`recovery-20261214-143840-5uqe`, 58,127 ms,
`http-power-restart`, HOME unlocked, Sphaira relaunched, `state=netloader-ready`,
`canTransfer=true`, `inputCleared=true`, screenshot `77890BFC...F9FF`). The
owner immediately and explicitly prohibited any further console restart ("never
restart the Switch again"), and the console has not been restarted since. This
was an agent judgment error: `screen-unverified` / `unknown` is **not**
authorization to restart, and an unreadable screenshot can occur while the
console is already usable. The incident is recorded in `docs/HIL.md` §11.2 and
`AGENTS.md`; automated restart is withdrawn pending fresh explicit owner
instruction for any future restart.

**Single bounded diagnostic launch (owner ordered after the incident).** The
owner then directed the agent to run the prepared test on the console. To obey
the no-restart order, the native nxlink runner was invoked with
`restore=False`/`post_capture=False` (no post-run recovery, no input, no
reboot), `ensure=False`, and no readiness re-probe. Run ID
`m04a-bootdiag-20261214-1441`, local NRO
`out/native/build-m04a-bootdiag/sssvnx-native.nro` (SHA-256 `59108D5F...E987`),
remote `/switch/sssvnx-game/sssvnx-native-bootdiag.nro`, args
`--seconds=240 --stall-seconds=30 --run-id=m04a-bootdiag-20261214-1441`, host
timeout 300 s, started 14:40:40Z and completed 14:45:41Z.

| Observation | Result |
|---|---|
| Deployment | native `nxlink -s`, on-card SHA-256 matched local `59108D5F...E987` exactly |
| Transfer | `5675550 sent (46.00%), 484 blocks`; `starting server`; `server active ...` |
| Live protocol | no `RUN_ID` marker, no `RESULT`, no `APP_EXIT`; timeout 300,046 ms, exit 1, PID 8320 not leaked; stderr empty |
| `native-boot.log` | baseline HTTP 404; post-run retrieval HTTP 404 (`no such file or directory`) |
| `native-diag.log` | post-run retrieval HTTP 404 (`no such file or directory`) |
| Crash/fatal | crash reports 44 entries, fatal_reports 1 entry, newest mtime `1796973392` (2026-12-11); fatal_errors 0; **no new report** |
| Display/post-run | post-run screenshot HTTP 500 `0xe0ce capture failed`; status at 14:46:11Z: FW 22.5.0, AMS 1.12.2, battery 74 % charging, controller attached, uptime 412 s (consistent with 14:39 restart, no further restart) |
| Recovery | **NOT PERFORMED** by design; no restart, no HOME/input, no netloader restore |

Preserved evidence in `out/hil/runs/m04a-bootdiag-20261214-1441/`:
`result.json` 4,209 B SHA-256
`9AEA049A3908938B7FD15C8850CE9F723E342453CC9B96FA9A46DF2189B817EE`;
`nxlink.stdout.log` 143 B SHA-256
`FF84192FD76FA6A7713DB46EB7DB4BC287D3C0B38DEE1975F4FFAD3C51BBECD1`;
`nxlink.stderr.log` 0 B SHA-256 `E3B0C442...B855`; `post-run-checks.json`
817 B SHA-256
`542C0A3683BB91D4FB271DCBBD5601B5C7ACDA50D26EC7E6C4627392138C8168`.
Verdict FAIL (`failureCategory=timeout`); `inputCleared=true` (no input was
injected).

**Interpretation (honest boundary, corrected in session 12).** No accessible
`native-boot.log` or `native-diag.log` was established. The synthetic 404 caveat
from §14.2 applies to errno precision; retrieval was followed by successful
authenticated status and crash/fatal listings, supporting absence of any
accessible diagnostic file at retrieval time. The paragraph originally written
here inferred that, because the early strong `__appInit` observer opens the boot
log before `appletInitialize`, no file meant the early observer did not achieve
a durable attach (pre-`__appInit` launch/loader failure, service failure/block,
or early SD open failure/block). **Session 12's binary audit shows that
inference was overconfident about the observer path:** the game archive supplied
`strncpy`/`strcmp`/`strcpy`/`strcat`/`rand` with IDO signatures that overrode
libc; libnx `argvSetup()` uses the standard `strncpy` return value and the game
implementation leaves `x0 = dst + len`, corrupting the argv array before
`__appInit`. In this artifact the strong `__appInit` calls
`sssv_diag_parse_run_id(__system_argc, __system_argv, ...)` before
`sssv_boot_diag_init`/`sssv_diag_store_open`, dereferencing corrupted
`argv[0]`; the frozen title's `main()` similarly dereferences corrupted
`argv[1]` before platform init. No hardware run of the corrected artifact was
performed in session 12, so the correction is a host-verified, falsifiable
explanation rather than a hardware PASS. The append-mode fix still has no
end-to-end hardware proof; H2–H6 remain untested; no frame/title/graphics/
input/gameplay claim is made. N08 remains open. Post-run recovery remained
intentionally disabled in session 11; session 12 was host-only and left the
console untouched.

### 14.11 Next action (superseded by session 12)

The session-11 next action (diagnose pre-`fsFsCreateFile` failure without
repeating the artifact) was executed host-only in session 12: full NRO/ELF/
relocation/symbol-provider audit, confirmed argv-corruption defect, narrow
CMAKE symbol-isolation correction, `audit_artifact.py` validator, HIL D-79
fail-closed enforcement, and minimal libnx-only C0 control artifact. See §15
and [`startup-isolation.md`](startup-isolation.md) for the single recommended
subsequent hardware experiment. The previous paragraph's "do not repeat this
artifact" still applies to the frozen session-10/11 hashes; do not rebuild or
overwrite them.

### 15. Session 12 host-only startup isolation and confirmed symbol defect (2026-12-14)

Session 12 was **host-only**: no console deployment, input, recovery, restart
or physical interaction occurred. It verified frozen hashes unchanged, audited
the session-11 NRO/ELF/map against pinned libnx v4.12.0 and nx-hbloader v2.4.5,
and established the concrete runtime-symbol-provider defect described above
(`libsssvnx_game.a(string.c.obj)` supplying `strncpy`/`strcmp`/`strcpy`/
`strcat`/`rand`; `argvSetup()` comparing standard ABI vs IDO). It:
- added the link-map regression gate in `switch/native/tools/audit_link.py`
  and renamed the game helpers to `sssvnx_game_*` in `switch/native/CMakeLists.txt`;
- built corrected artifact `out/native/build-m04a-symfix` (build ID
  `m04a-symfix-20261214`, NRO
  `9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`, ELF
  `58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`, map
  `32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`);
- added `switch/native/tools/audit_artifact.py` + synthetic tests validating
  NRO/ELF/MOD0/RELA/RELR/BSS/providers; `19` then `20` then `21` tests PASS;
- built minimal libnx-only control `out/native/build-m04a-control-c0`
  (`m04a-control-c0-20261214`, NRO `10E23A47...5490`, 182,469 B; weak libnx
  `__appInit`, no game/LUS/SDL/deko3d/Fast3D/Mesa/ROM data; 42-check host core
  tests; bounded 5-attempt nxlink retry window; return-to-loader protocol);
- enforced D-79 in HIL code with 71 offline tests and 31/31 self-check
  (`recovery.py`, `nxlink_runner.py`, `switch_hil.py`, `mcp_switch_server.py`);
- did not deploy or run either new artifact on hardware and did not mark N08
  complete. Full tables, reviewer findings and the one recommended next
  hardware experiment are in [`startup-isolation.md`](startup-isolation.md).

### 16. Session 13 hardware run - corrected artifact produces complete native-diag trace and localizes ROM-open failure (2026-12-14)

**Result.** One bounded hardware run of the reviewed corrected artifact
`out/native/build-m04a-symfix/sssvnx-native.nro` (build `m04a-symfix-20261214`,
NRO SHA-256 `9B64D9F4...0498BD`, on-card SHA matched; ELF/map/NACP/manifest
byte-identical to the session-12 manifest) was executed as run
`m04a-symfix-20261214-170952-1` (remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, effective args
`--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-170952-1`,
host timeout 90 s, `--no-restore`, no input plan). Preflight was non-restarting
(`auth-check` 401/200, uptime 5403 s, no device lock, host port 28771 free,
both diagnostic logs HTTP 404 baseline; `ready --no-reboot --timeout 180`
returned `ok=true`, `canTransfer=true`, `state=sphaira-visible`,
`screen=sphaira`, no input, `restartAuthorized=false`). The previous NRO was
not foreground; no close-app was used. D-79 was respected (no restart).

**Evidence.** nxlink stdout (1,787 B, SHA-256
`49B123178199FBAC4442A589A4F5F9517D02592EB878A0C206C95047B71AEC63`)
shows `5676072 sent (46.01%), 484 blocks`, `starting server`, `server active`,
complete application markers, and `exiting ...`; stderr `socket error 0x0 on
poll`; exit 0, 4,592.41 ms, not timed out, not leaked. The application printed
`SSSV_NATIVE_BOOT route=native-source build=m04a-symfix-20261214`,
`SSSV_NATIVE_PINS`, `SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssv/rom.z64
assets=sdmc:/switch/sssv/data`, `SSSV_NATIVE_LOGGING status=connected ...`,
`SSSV_NATIVE_DIAG status=ok path=/switch/sssvnx-game/native-diag.log`,
`SSSV_NATIVE_DIAG_BACKEND open_rc=0x00000000 ...`, `RUN_ID=...`,
`SSSV_NATIVE_ENGINE libultraship=on`,
`SSSV_NATIVE_ENGINE context=ready backend=deko3d`,
`SSSV_NATIVE_GAME linked=yes`,
`SSSV_NATIVE_ROM_REJECT reason=open path=sdmc:/switch/sssv/rom.z64`,
`SSSV_NATIVE_GAME boot=rom-rejected: open`, zero graphics counters,
`SSSV_NATIVE_VERDICT FAIL reason=rom-open ...`, `RESULT: FAIL`,
`SSSV_NATIVE_FIRST_FAILURE rom-open`, `SSSV_NATIVE_APP_EXIT status=clean`.
The host runner verdict is FAIL because the app verdict is FAIL and because
native_main prints the exact `APP_EXIT=clean` line only on its PASS path; the
application nevertheless exited cleanly (`SSSV_NATIVE_APP_EXIT status=clean`,
nxlink exit 0, `timedOut=false`).

**Validated durable `native-diag.log`.** Retrieved fresh into the run
directory: 3,126 B, SHA-256
`5DE4F91AE4B39097B095A13217FEB4DFC203EE8CDDAC6BE23847C06B190F0CA2`, exact
header/`BUILD`/`RUN`/`PATH`, 55 records `#0..#54` with monotonic sequence and
ticks (span 12,755,943), final newline, no trailing partial record. Raw trace:

```text
SSSV-DIAG v1
BUILD=m04a-symfix-20261214
RUN=m04a-symfix-20261214-170952-1
PATH=/switch/sssvnx-game/native-diag.log
#0 PREMAIN value=0 extra=0 tick=104999196585
#1 MAIN_ENTER value=0 extra=0 tick=104999583085
#2 NOTE ARGV0=sdmc:/switch/sssvnx-game/sssvnx-native-symfix.nro tick=104999678111
#3 RUN_STATE_RESET_ENTER value=0 extra=0 tick=104999777064
#4 RUN_STATE_RESET_RETURN value=0 extra=0 tick=104999870570
#5 NOTE RUN_ID=m04a-symfix-20261214-170952-1 tick=104999969553
#6 NOTE ROM_PATH=sdmc:/switch/sssv/rom.z64 tick=105000061883
#7 ROM_PATH_SET value=0 extra=0 tick=105000154738
#8 GFX_JOB_INIT_ENTER value=0 extra=0 tick=105000253858
#9 GFX_JOB_INIT_RETURN value=0 extra=0 tick=105000346830
#10 PLATFORM_INIT_ENTER value=0 extra=0 tick=105000439684
#11 AUTO_SLEEP_ENTER value=0 extra=0 tick=105000539483
#12 AUTO_SLEEP_RETURN value=0 extra=0 tick=105000632742
#13 SOCKET_INIT_ENTER value=0 extra=0 tick=105000731661
#14 SOCKET_INIT_RETURN value=0 extra=0 tick=105000919232
#15 NXLINK_CONNECT_ENTER value=0 extra=0 tick=105001021124
#16 NXLINK_CONNECT_RETURN value=3 extra=0 tick=105001208837
#17 PLATFORM_INIT_RETURN value=0 extra=0 tick=105001306820
#18 NOTE APPLET_TYPE=0 tick=105001400568
#19 NOTE OP_MODE=0 tick=105001499788
#20 LUS_INIT_ENTER value=0 extra=0 tick=105001613527
#21 LUS_CONTEXT_RETURN value=1 extra=0 tick=105001713258
#22 LUS_LOG_ENTER value=0 extra=0 tick=105001806334
#23 LUS_LOG_RETURN value=1 extra=0 tick=105002274745
#24 LUS_CONFIG_ENTER value=0 extra=0 tick=105002377191
#25 LUS_CONFIG_RETURN value=1 extra=0 tick=105002490762
#26 LUS_CVARS_ENTER value=0 extra=0 tick=105002590908
#27 LUS_CVARS_RETURN value=1 extra=0 tick=105002699675
#28 LUS_CONTROLDECK_ENTER value=0 extra=0 tick=105002806570
#29 LUS_CONTROLDECK_RETURN value=1 extra=0 tick=105002955979
#30 LUS_RESOURCE_ENTER value=0 extra=0 tick=105003063966
#31 LUS_RESOURCE_RETURN value=1 extra=0 tick=105003848494
#32 LUS_CONSOLE_ENTER value=0 extra=0 tick=105003966996
#33 LUS_CONSOLE_RETURN value=1 extra=0 tick=105004072456
#34 LUS_WINDOW_ENTER value=0 extra=0 tick=105004172011
#35 LUS_WINDOW_RETURN value=1 extra=0 tick=105007122580
#36 LUS_AUDIO_ENTER value=0 extra=0 tick=105007265198
#37 LUS_AUDIO_RETURN value=1 extra=0 tick=105007854228
#38 LUS_EVENTS_ENTER value=0 extra=0 tick=105007978229
#39 LUS_EVENTS_RETURN value=1 extra=0 tick=105008144648
#40 LUS_INIT_RETURN value=0 extra=0 tick=105008326167
#41 GAME_BOOT_ENTER value=0 extra=0 tick=105008441714
#42 GAME_ROM_ENTER value=0 extra=0 tick=105008546219
#43 GAME_ROM_RETURN value=-1 extra=1 tick=105008680564
#44 NOTE ROM_PROBLEM=open tick=105008766868
#45 GAME_BOOT_RETURN value=1 extra=0 tick=105008854489
#46 PRECHECK value=0 extra=0 tick=105008950370
#47 NOTE PRECHECK_REASON=rom-open tick=105009035352
#48 SHUTDOWN_ENTER value=0 extra=0 tick=105009137748
#49 LUS_SHUTDOWN_ENTER value=0 extra=0 tick=105009227948
#50 LUS_SHUTDOWN_RETURN value=0 extra=0 tick=105011554788
#51 SHUTDOWN_RETURN value=0 extra=0 tick=105011654465
#52 NOTE VERDICT_NAME=FAIL tick=105011743182
#53 NOTE FIRST_FAILURE=rom-open tick=105011832361
#54 VERDICT value=0 extra=0 tick=105011952528
```

**Decoding.** Every `LUS_*_RETURN value=1` is a `Step()` success and
`LUS_INIT_RETURN value=0` is outer success; `APPLET_TYPE=0` is
`AppletType_Application`; `NXLINK_CONNECT_RETURN=3` is the owned nxlink fd;
`GAME_ROM_RETURN value=-1 extra=1` is the ROM loader failure return and
failure count 1; `ROM_PROBLEM=open` is the `fopen()` failure; `GAME_BOOT_RETURN
value=1` is boot failure; `PRECHECK value=0` and `VERDICT value=0` are
`SSSV_RUN_FAIL`. `GAME_ENTRY_ENTER` and every first-frame/graphics checkpoint
are absent. The live `SSSV_NATIVE_ENGINE context=ready backend=deko3d` line is
a project marker printed after all `Init*` calls return success, not a runtime
backend query; the evidence is successful `InitWindow`/Fast3dWindow
initialization under the deko3d build configuration. Individual early libnx
service Results (notably `SD_MOUNT_RETURN`) are not durably observed because
`native-boot.log` did not persist; `native-diag.log` starts at `PREMAIN`
inside `userAppInit`.

**`native-boot.log` observation gap.** The early boot-stage file was HTTP 404
before the run, in runner capture, and on later manual read. The strong
`__appInit`, early-boot sequence and boot_diag symbols are linked and the
sequence ran (`PREMAIN` is recorded from `userAppInit`, called inside the
early sequence), but the boot sink did not attach/persist. Failure events
remain in the bounded RAM pending queue when no sink attaches, so the exact
sink-open Result is not observable from this run. The diagnostic gap is
separate from the proven live/native-diag execution and is recorded rather
than attributed.

**Boundary and interpretation.** The session-12 symbol-provider correction is
hardware-confirmed: an image previously producing neither live nor durable
evidence now completes libnx startup, platform initialization, all nine
libultraship `Init*` steps and game boot, with a valid run-correlated
`native-diag.log`. The first newly localized blocker is `sssv_native_rom_load`
`fopen("sdmc:/switch/sssv/rom.z64","rb") == NULL` (`ROM_PROBLEM=open`); no
ROM contents/CRC/name/country validation, original game entrypoint, graphics
task, draw, present, frame, title or gameplay occurred. Post-run listings
showed no new crash/fatal report (newest 2026-12-11), post-run screenshots
failed (`ConnectionResetError` then HTTP 500 `0xe0ce capture failed`), final
foreground is not screen-verified, device lock released, port 28771 free, no
nxlink process, `inputCleared=true`, uptime continuous 5403 -> 5452 -> 5794 s,
no restart, no close-app, `--no-restore` (netloader restoration not performed;
final UDP probe silent). Evidence directory:
`out/hil/runs/m04a-symfix-20261214-170952-1/` (result.json 4,327 B SHA
`50EF2864...1CB3F`).

### 17. Session 14 hardware run - ROM-path override loads verified ROM and reaches original game entry; next blocker is thread priority (2026-12-14)

**Result.** One bounded run of the unchanged reviewed symfix artifact with
`--rom=sdmc:/switch/sssvnx-game/rom.z64` (`m04a-rompath-20261214-1727-1`,
65,109.54 ms, nxlink exit 0, on-card SHA matched) proved the ROM-path hypothesis
and crossed into original game startup. The ROM loaded and passed all
validation; `GAME_ROM_RETURN=0`, `ROM_PROBLEM=ok`, `GAME_ENTRY_ENTER`,
`GAME_ENTRY_RETURN=0`, `GAME_BOOT_RETURN=0` (wrapper return markers are
unconditional; actual original-code execution is proven by live
`SSSV_NATIVE_LIBULTRA osInitialize` and the `init2` `threadCreate` failure
inside `func_80125950`); live
`SSSV_NATIVE_LIBULTRA osInitialize` then `threadCreate id=1 rc=0xe001`
(Kernel `InvalidPriority`) and `threadStart rc=0xe401` (`InvalidHandle`).
No game thread, ROM header DMA, scheduler, controllers/EEPROM, overlay or
graphics task ran; `game_frames=0`, FAIL `no-game-frame`, clean exit. Raw
hash response/recheck archived at
`out/hil/evidence/session14-preflight/rom-hash.json`; pinned hbl.json
priority excerpt at
`out/hil/evidence/session14-preflight/nx-hbloader-82b95122-hbl.json`
(SHA-256 `1EFEF8EDB477E36AC9D1F60F53D7EFCB03E0220276AAEB61CB67FA4C59EF4EBA`);
post-run status snapshot in the run directory `post-run-status.json`
(17:54:39Z, uptime 11,720 s).

**ROM metadata (read-only, under lock, 2026-12-14T17:26:34Z).** Local ROM
size 8,388,608 B, XXH3-64 `912a068aadb0d0c5`, SHA-256
`B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`.
`GET /files/hash?path=/switch/sssvnx-game/rom.z64` returned
`hash=b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473`,
`size=8388608` (response `hash` key; HTTP endpoint ignores `expected`; local
comparison only; no content read/upload). Exact match.

**Pre-run boot log capture correction.** `native-boot.log` was readable before
the session-14 run with the session-13 trace: 2,740 B SHA
`4EF3F11B287202E71F36CBE76519AA5158EBBC1C528F80BEB60CC19D471E4301`,
`BUILD=m04a-symfix-20261214`, `RUN=m04a-symfix-20261214-170952-1`, 44 records
`#0..#43` including `EARLY_FS_INIT_RETURN value=0`,
`BOOT_SINK_OPEN_RETURN value=0`, `SD_MOUNT_RETURN value=0`,
`DIAG_FLUSH_RETURN value=0 extra=3126`. Saved to
`out/hil/evidence/session14-preflight/`. Session 13's 404 was therefore a
capture-timing gap (the file became visible later), not proof that no boot
sink existed; session 13's raw records are now recovered. Pre-run
`native-diag.log` was the unchanged 3,126 B SHA `5DE4F91A...F0CA2`.

**Fresh `native-diag.log` (3,491 B, SHA-256
`89D8656060D512DEE82CAE489FD4AAC5713F256C39F129A7E775219FA5769031`).**
Header exact `SSSV-DIAG v1` / `BUILD=m04a-symfix-20261214` /
`RUN=m04a-rompath-20261214-1727-1` /
`PATH=/switch/sssvnx-game/native-diag.log`; 61 records `#0..#60` monotonic,
final newline, no partial. Raw trace:

```text
SSSV-DIAG v1
BUILD=m04a-symfix-20261214
RUN=m04a-rompath-20261214-1727-1
PATH=/switch/sssvnx-game/native-diag.log
#0 PREMAIN value=0 extra=0 tick=193795819838
#1 MAIN_ENTER value=0 extra=0 tick=193796214203
#2 NOTE ARGV0=sdmc:/switch/sssvnx-game/sssvnx-native-symfix.nro tick=193796322106
#3 RUN_STATE_RESET_ENTER value=0 extra=0 tick=193796419071
#4 RUN_STATE_RESET_RETURN value=0 extra=0 tick=193796526395
#5 NOTE RUN_ID=m04a-rompath-20261214-1727-1 tick=193796625684
#6 NOTE ROM_PATH=sdmc:/switch/sssvnx-game/rom.z64 tick=193796724492
#7 ROM_PATH_SET value=0 extra=0 tick=193796828193
#8 GFX_JOB_INIT_ENTER value=0 extra=0 tick=193796930032
#9 GFX_JOB_INIT_RETURN value=0 extra=0 tick=193797027341
#10 PLATFORM_INIT_ENTER value=0 extra=0 tick=193797132499
#11 AUTO_SLEEP_ENTER value=0 extra=0 tick=193797232897
#12 AUTO_SLEEP_RETURN value=0 extra=0 tick=193797402678
#13 SOCKET_INIT_ENTER value=0 extra=0 tick=193797503019
#14 SOCKET_INIT_RETURN value=0 extra=0 tick=193797699342
#15 NXLINK_CONNECT_ENTER value=0 extra=0 tick=193797807131
#16 NXLINK_CONNECT_RETURN value=3 extra=0 tick=193798048434
#17 PLATFORM_INIT_RETURN value=0 extra=0 tick=193798171138
#18 NOTE APPLET_TYPE=0 tick=193798278353
#19 NOTE OP_MODE=0 tick=193798376984
#20 LUS_INIT_ENTER value=0 extra=0 tick=193798488858
#21 LUS_CONTEXT_RETURN value=1 extra=0 tick=193798646996
#22 LUS_LOG_ENTER value=0 extra=0 tick=193798746890
#23 LUS_LOG_RETURN value=1 extra=0 tick=193799029411
#24 LUS_CONFIG_ENTER value=0 extra=0 tick=193799136871
#25 LUS_CONFIG_RETURN value=1 extra=0 tick=193799320712
#26 LUS_CVARS_ENTER value=0 extra=0 tick=193799427162
#27 LUS_CVARS_RETURN value=1 extra=0 tick=193799591013
#28 LUS_CONTROLDECK_ENTER value=0 extra=0 tick=193799697203
#29 LUS_CONTROLDECK_RETURN value=1 extra=0 tick=193799847720
#30 LUS_RESOURCE_ENTER value=0 extra=0 tick=193799950773
#31 LUS_RESOURCE_RETURN value=1 extra=0 tick=193800908411
#32 LUS_CONSOLE_ENTER value=0 extra=0 tick=193801047961
#33 LUS_CONSOLE_RETURN value=1 extra=0 tick=193801146597
#34 LUS_WINDOW_ENTER value=0 extra=0 tick=193801253160
#35 LUS_WINDOW_RETURN value=1 extra=0 tick=193803983686
#36 LUS_AUDIO_ENTER value=0 extra=0 tick=193804094932
#37 LUS_AUDIO_RETURN value=1 extra=0 tick=193804635398
#38 LUS_EVENTS_ENTER value=0 extra=0 tick=193804751151
#39 LUS_EVENTS_RETURN value=1 extra=0 tick=193804864475
#40 LUS_INIT_RETURN value=0 extra=0 tick=193805064201
#41 GAME_BOOT_ENTER value=0 extra=0 tick=193805187841
#42 GAME_ROM_ENTER value=0 extra=0 tick=193805292038
#43 GAME_ROM_RETURN value=0 extra=0 tick=193807589018
#44 NOTE ROM_PROBLEM=ok tick=193807682895
#45 GAME_ENTRY_ENTER value=0 extra=0 tick=193807769861
#46 GAME_ENTRY_RETURN value=0 extra=0 tick=193814844327
#47 GAME_BOOT_RETURN value=0 extra=0 tick=193814930499
#48 FIRST_GAME_FRAME_ENTER value=0 extra=0 tick=193815023676
#49 FIRST_GFX_PUMP_ENTER value=0 extra=0 tick=193815107134
#50 FIRST_GFX_PUMP_RETURN value=0 extra=0 tick=193815233769
#51 FIRST_GAME_FRAME_RETURN value=0 extra=0 tick=193815324584
#52 PRECHECK value=0 extra=0 tick=194967054239
#53 NOTE PRECHECK_REASON=no-game-frame tick=194967151295
#54 SHUTDOWN_ENTER value=0 extra=0 tick=194967269950
#55 LUS_SHUTDOWN_ENTER value=0 extra=0 tick=194967359662
#56 LUS_SHUTDOWN_RETURN value=0 extra=0 tick=194969626041
#57 SHUTDOWN_RETURN value=0 extra=0 tick=194969724449
#58 NOTE VERDICT_NAME=FAIL tick=194969820276
#59 NOTE FIRST_FAILURE=no-game-frame tick=194969910874
#60 VERDICT value=0 extra=0 tick=194970004659
```

**Delayed `native-boot.log` (now captured).** Runner capture got HTTP 404,
but a later read-only read under the lock succeeded: 2,737 B SHA
`97FDD5D75AF3672A27A3D14685089E5CA63CD864ACD09C6A0BCAF5453512EA79`,
`BUILD=m04a-symfix-20261214`, `RUN=m04a-rompath-20261214-1727-1`,
`#0..#43` including `EARLY_FS_INIT_RETURN value=0`,
`BOOT_SINK_OPEN_RETURN value=0`, `SD_MOUNT_RETURN value=0`,
`DIAG_FILE_DELETE_RETURN value=0`, `DIAG_FILE_CREATE_RETURN value=0`,
`DIAG_FILE_OPEN_RETURN value=0`, `DIAG_HEADER_WRITE_RETURN value=0
extra=114`, `DIAG_FS_OPEN...`, `MAIN_ENTER`,
`DIAG_FLUSH_RETURN value=0 extra=3491`. Saved to the run directory. Evidence
classification: `native-boot.log` visibility lags the runner's immediate
capture; both session 13 and session 14 traces are now recovered, and no
strict claim that the boot sink failed to exist should have been made from the
404 alone.

**Live stdout and verdicts.** `SSSV_NATIVE_ROM loaded bytes=8388608
name=Silicon Valley country=E crc=BFE23884/EF48EAAF`;
`SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native:
sdmc:/switch/sssvnx-game/rom.z64`; `SSSV_NATIVE_LIBULTRA osInitialize`;
`SSSV_NATIVE_FATAL threadCreate id=1 rc=0xe001`;
`SSSV_NATIVE_FATAL threadStart rc=0xe401`; `HOLD_START=...`; six progress
lines (frames 997..4989, game_frames=0); zero graphics counters;
`SSSV_NATIVE_GAME_REPORT failures=0 first=none dma=0 rom=0`;
`SSSV_NATIVE_PRECHECK/VERDICT FAIL reason=no-game-frame frames_run=5986
game_frames=0 dma=0 rom=0`; `RESULT: FAIL`;
`SSSV_NATIVE_APP_EXIT status=clean`. Application exit confirmed; exact
`APP_EXIT=clean` absent by design on FAIL path (host runner
`app_exit_clean=false` wording remains a known classification caveat).
`native-diag` PRECHECK `value=0` is `SSSV_RUN_FAIL`; `VERDICT` value=0 FAIL.

**Root cause and correction.** `threadCreate id=1` failed because
`map_priority(10)` returned `0x3E`, outside nx-hbloader's NPDM mask
`0x1C..0x3B` (Atmosphere `CheckThreadPriority` => `InvalidPriority`; old map
also collapsed idle 0 with priorities 8-10 to `0x3E`). Host TDD fix
`7596bb3` RED (281/12) -> `797e2d5` GREEN (537/0): bounded non-truncating
ROM path helper, shared default `sdmc:/switch/sssvnx-game/rom.z64`, invalid
override fails closed `rom-path-invalid`, `sssv_map_n64_priority` maps
0/8/9-10/20/255 to 0x3B/0x3A/0x39/0x38/0x1C, thread-create/start sticky
failure cleanup. Candidate `out/native/build-m04a-rompath`
(`m04a-rompath-20261214`, NRO `F83568B8...F41DF`, ELF `4CA4875A...66D338`,
map `3B932E04...16BFED`, manifest `84E5FF64...B3A0`) built/audited PASS
(16 suites 1,429/0, validator 21, HIL 71, self-check 31/31), NOT deployed.

**Post-run.** No new crash/fatal (newest 2026-12-11T07:16:32Z); uptime
10,026 -> 10,048 -> 10,143 -> 10,892 -> 10,908 s continuous (no restart); no
close-app; device lock released; port 28771 free; `inputCleared=true`;
`--no-restore`. Post-run screenshot succeeded
(`post-run-174111-318818.jpg` 156,536 B SHA
`FEC8B46DF89306F0FFD13523F87C409856133620017D7EA4F69DD414FD4C71D7`,
1280x720, HOME menu visible with Sphaira selected; visual evidence only, not
game content). Evidence directory
`out/hil/runs/m04a-rompath-20261214-1727-1/` (result.json 4,228 B
`0C9700BA...C689F5D5`; stdout 2,338 B `79B78295...B66B1E`; stderr 26 B
`B2CF22C8...607BFC`; native-diag 3,491 B `89D86560...69031`; native-boot
2,737 B `97FDD5D7...2EA79`; screenshot above). Next action: one bounded
hardware run of `out/native/build-m04a-rompath/sssvnx-native.nro`.

### 18. Session 15 hardware run - default ROM and priority fix validated through overlay 1; main loop hangs after first pump (2026-12-14)

**Result.** One bounded run of the unchanged reviewed candidate
`out/native/build-m04a-rompath` (build `m04a-rompath-20261214`, NRO
`F83568B8...F41DF`) **without `--rom=`** (`m04a-rompath-20261214-1836-1`,
remote `/switch/sssvnx-game/sssvnx-native-rompath.nro`, on-card SHA matched,
args `--seconds=60 --stall-seconds=30` + run ID once, timeout 90 s,
`--no-restore`, no input/ROM/save). Preflight `ready --no-reboot --timeout
180` returned `ok=true`, `canTransfer=true`, `state=netloader-ready`,
`restartAuthorized=false`, no input; metadata-only ROM hash matched local
`B125BF0D...BA473`/8,388,608. The compiled default ROM path loaded and
validated the ROM (`SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley
country=E crc=BFE23884/EF48EAAF`). **No `threadCreate`/`threadStart` fatal**
occurred; `osInitialize`/`func_80125950`/`init2` ran on the main thread and
original thread6 executed `SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32
name=Silicon Valley country=E region=US`, `osCreateScheduler cmdq=8
retrace=16.666ms`, `audio=disabled reason=n07-deferred`,
`SSSV_NATIVE_SCHED client=0 clients=1`, EEPROM reset (`reset all data -
3/2/1/0`), and the staged `SSSV_NATIVE_OVERLAY load=1 state=linked entry=1`
/ `SSSV_NATIVE overlay=1 linked=native` wrapper. Thread7/thread9 starts
produced no fatal but their execution and overlay-1 entry were not directly
observed in the deployed artifact. LUS logged `Could not
open "./sssv-native.json.tmp" to save config` during guest-thread
`ControlDeck::Init` (thread6 `osContInit`). Output then stopped; no
`SSSV_NATIVE_PROGRESS` (10 s cadence), no `SSSV_NATIVE_GFX`/`GFX_TASK`, no
RESULT/`APP_EXIT`; host timeout 90,193.94 ms (`timedOut=true`, nxlink exit 1,
`processLeaked=false`, `inputCleared=true`, `failureCategory=timeout`).

**Delayed traces recovered.** Immediate runner capture and early delayed
reads returned HTTP 404; a later delayed read succeeded and was preserved in
the run directory. `native-diag.log` 3,021 B SHA
`537238BC4FA89682064769E0B27834230814D0E5E0BA66B6499EB862E0769D84`,
`BUILD=m04a-rompath-20261214`, `RUN=m04a-rompath-20261214-1836-1`, 52 valid
records `#0..#51`, monotonic. Full raw trace:

```text
SSSV-DIAG v1
BUILD=m04a-rompath-20261214
RUN=m04a-rompath-20261214-1836-1
PATH=/switch/sssvnx-game/native-diag.log
#0 PREMAIN value=0 extra=0 tick=272933886976
#1 MAIN_ENTER value=0 extra=0 tick=272934273571
#2 NOTE ARGV0=sdmc:/switch/sssvnx-game/sssvnx-native-rompath.nro tick=272934368847
#3 RUN_STATE_RESET_ENTER value=0 extra=0 tick=272934469912
#4 RUN_STATE_RESET_RETURN value=0 extra=0 tick=272934564636
#5 NOTE RUN_ID=m04a-rompath-20261214-1836-1 tick=272934660421
#6 NOTE ROM_PATH=sdmc:/switch/sssvnx-game/rom.z64 tick=272934760160
#7 ROM_PATH_SET value=0 extra=0 tick=272934855844
#8 GFX_JOB_INIT_ENTER value=0 extra=0 tick=272934956436
#9 GFX_JOB_INIT_RETURN value=0 extra=0 tick=272935051401
#10 PLATFORM_INIT_ENTER value=0 extra=0 tick=272935147813
#11 AUTO_SLEEP_ENTER value=0 extra=0 tick=272935252625
#12 AUTO_SLEEP_RETURN value=0 extra=0 tick=272935348118
#13 SOCKET_INIT_ENTER value=0 extra=0 tick=272935445077
#14 SOCKET_INIT_RETURN value=0 extra=0 tick=272935641602
#15 NXLINK_CONNECT_ENTER value=0 extra=0 tick=272935742641
#16 NXLINK_CONNECT_RETURN value=3 extra=0 tick=272935918922
#17 PLATFORM_INIT_RETURN value=0 extra=0 tick=272936021775
#18 NOTE APPLET_TYPE=0 tick=272936119750
#19 NOTE OP_MODE=0 tick=272936221176
#20 LUS_INIT_ENTER value=0 extra=0 tick=272936332348
#21 LUS_CONTEXT_RETURN value=1 extra=0 tick=272936429630
#22 LUS_LOG_ENTER value=0 extra=0 tick=272936530280
#23 LUS_LOG_RETURN value=1 extra=0 tick=272936808733
#24 LUS_CONFIG_ENTER value=0 extra=0 tick=272936912087
#25 LUS_CONFIG_RETURN value=1 extra=0 tick=272937103465
#26 LUS_CVARS_ENTER value=0 extra=0 tick=272937199059
#27 LUS_CVARS_RETURN value=1 extra=0 tick=272937383755
#28 LUS_CONTROLDECK_ENTER value=0 extra=0 tick=272937478720
#29 LUS_CONTROLDECK_RETURN value=1 extra=0 tick=272937612480
#30 LUS_RESOURCE_ENTER value=0 extra=0 tick=272937721561
#31 LUS_RESOURCE_RETURN value=1 extra=0 tick=272938575566
#32 LUS_CONSOLE_ENTER value=0 extra=0 tick=272938782644
#33 LUS_CONSOLE_RETURN value=1 extra=0 tick=272938878688
#34 LUS_WINDOW_ENTER value=0 extra=0 tick=272938974719
#35 LUS_WINDOW_RETURN value=1 extra=0 tick=272941726582
#36 LUS_AUDIO_ENTER value=0 extra=0 tick=272941822239
#37 LUS_AUDIO_RETURN value=1 extra=0 tick=272942376778
#38 LUS_EVENTS_ENTER value=0 extra=0 tick=272942479170
#39 LUS_EVENTS_RETURN value=1 extra=0 tick=272942588375
#40 LUS_INIT_RETURN value=0 extra=0 tick=272942711437
#41 GAME_BOOT_ENTER value=0 extra=0 tick=272942826341
#42 GAME_ROM_ENTER value=0 extra=0 tick=272942937109
#43 GAME_ROM_RETURN value=0 extra=0 tick=272945242431
#44 NOTE ROM_PROBLEM=ok tick=272945336531
#45 GAME_ENTRY_ENTER value=0 extra=0 tick=272945515596
#46 GAME_ENTRY_RETURN value=0 extra=0 tick=272945604822
#47 GAME_BOOT_RETURN value=0 extra=0 tick=272945694275
#48 FIRST_GAME_FRAME_ENTER value=0 extra=0 tick=272945808418
#49 FIRST_GFX_PUMP_ENTER value=0 extra=0 tick=272945897543
#50 FIRST_GFX_PUMP_RETURN value=0 extra=0 tick=272947467043
#51 FIRST_GAME_FRAME_RETURN value=0 extra=0 tick=272948245646
```

`native-boot.log` 2,624 B SHA
`34FD7F5DA9514C678C82B467D3A7D2D9E5970A2449E49D4E6F0C6E9DB704240E`,
`BUILD`/`RUN` exact, 42 valid records `#0..#41`, ends `MAIN_ENTER` (no
shutdown flush because the app did not exit). Full raw trace:

```text
SSSV-BOOT-DIAG v1
BUILD=m04a-rompath-20261214
RUN=m04a-rompath-20261214-1836-1
PATH=/switch/sssvnx-game/native-boot.log
#0 APPINIT_ENTER value=0 extra=0 tick=272923791389 buffered=1
#1 SM_INIT_ENTER value=0 extra=0 tick=272923791390 buffered=1
#2 SM_INIT_RETURN value=0 extra=0 tick=272923793007 buffered=1
#3 HOSVERSION_DISCOVERY_SKIPPED value=1443072 extra=0 tick=272923793011 buffered=1
#4 EARLY_FS_INIT_ENTER value=0 extra=0 tick=272923793012 buffered=1
#5 EARLY_FS_INIT_RETURN value=0 extra=0 tick=272923805503 buffered=1
#6 BOOT_SINK_OPEN_RETURN value=0 extra=0 tick=272925602785
#7 EARLY_TRACE_READY value=0 extra=0 tick=272925698429
#8 APPLET_INIT_ENTER value=0 extra=0 tick=272925796207
#9 APPLET_INIT_RETURN value=0 extra=0 tick=272928202025
#10 HID_INIT_ENTER value=0 extra=0 tick=272928335261
#11 HID_INIT_RETURN value=0 extra=0 tick=272928440317
#12 TIME_INIT_ENTER value=0 extra=0 tick=272928546711
#13 TIME_INIT_RETURN value=0 extra=0 tick=272928658549
#14 LIBNX_TIME_INIT_ENTER value=0 extra=0 tick=272928789804
#15 LIBNX_TIME_INIT_RETURN value=0 extra=0 tick=272928896294
#16 NORMAL_FS_INIT_ENTER value=0 extra=0 tick=272929002168
#17 NORMAL_FS_INIT_RETURN value=0 extra=0 tick=272929129020
#18 NORMAL_FS_INIT_ALREADY_OWNED value=1 extra=0 tick=272929236242
#19 EARLY_FS_REF_RELEASE_ENTER value=0 extra=0 tick=272929351155
#20 EARLY_FS_REF_RELEASE_RETURN value=0 extra=0 tick=272929455082
#21 SD_MOUNT_ENTER value=0 extra=0 tick=272929560654
#22 SD_MOUNT_RETURN value=0 extra=0 tick=272929786687
#23 CWD_INIT_ENTER value=0 extra=0 tick=272929885626
#24 CWD_INIT_RETURN value=0 extra=0 tick=272930000688
#25 DEFAULT_WINDOW_ENTER value=0 extra=0 tick=272930098947
#26 DEFAULT_WINDOW_RETURN value=0 extra=0 tick=272932261331
#27 USER_APP_INIT_ENTER value=0 extra=0 tick=272932365294
#28 DIAG_FS_OPEN_ENTER value=0 extra=0 tick=272932472115
#29 DIAG_FS_OPEN_RETURN value=0 extra=0 tick=272932581008
#30 DIAG_FILE_DELETE_ENTER value=0 extra=0 tick=272932680690
#31 DIAG_FILE_DELETE_RETURN value=0 extra=0 tick=272932890925
#32 DIAG_FILE_CREATE_ENTER value=0 extra=0 tick=272932995476
#33 DIAG_FILE_CREATE_RETURN value=0 extra=0 tick=272933131651
#34 DIAG_FILE_OPEN_ENTER value=6 extra=0 tick=272933228268
#35 DIAG_FILE_OPEN_RETURN value=0 extra=0 tick=272933331053
#36 DIAG_HEADER_WRITE_ENTER value=0 extra=115 tick=272933428850
#37 DIAG_HEADER_WRITE_RETURN value=0 extra=115 tick=272933690656
#38 DIAG_BACKEND_READY value=0 extra=0 tick=272933790332
#39 USER_APP_INIT_RETURN value=0 extra=0 tick=272933986579
#40 APPINIT_RETURN value=0 extra=0 tick=272934082809
#41 MAIN_ENTER value=0 extra=0 tick=272934185556
```

**Analysis and correction.** Main returned from the first pump (`#50`,
`FIRST_GFX_PUMP_RETURN=0` means no job was consumed within the 2 ms wait, not
graphics execution; the tick delta 272,947,467,043 - 272,945,897,543 =
1,569,500 ticks at 19.2 MHz = 81.745 ms, and `#48`->`#51` = 2,437,228 ticks =
126.94 ms) and then stopped before the 10 s progress line/first graphics
task. The live LUS config-save error came from guest thread6's
`osContInit` -> `ControlDeck::Init` -> `AddDefaultMappings` while main reads
the same Controller/CVar state in `WriteToOSContPad`; all threads are on the
process ideal core 0 and main preempts thread6 at arbitrary points. Fixed by
TDD `012a6c2` -> `d40e7d3`: `sssv_native_input_preinit` on main before game
boot owns `ControlDeck::Init` and caches the connected mask; guest
`sssv_native_input_init` only consumes the cache and never calls LUS;
scheduler `threadStart` checks, missing `appletExit` returns/sticky failures
and partial scheduler cleanup (`8393c2c`) were added; targeted live markers
were added. The source race is confirmed on the executed path and is the
leading explanation for the main-loop hang; exclusive causality is not
hardware-proven (next markers will confirm or refute). New candidate
`out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`, source
`012a6c2` + `d40e7d3` + `8393c2c`, NRO `9345B401...222046`, ELF
`1BAFEB7A...1E16F4`, map `BE8AA554...1CD373`, manifest
`7DFAA3AA...A6C42C`) built/audited PASS (17 suites 1,454/0), **NOT
DEPLOYED**.

**Post-run.** No new crash/fatal (raw `final-crash-reports.json`/
`final-fatal-reports.json` newest mtime 1796973392 = `2026-12-11T07:16:32Z`);
screenshot `0xe0ce`; `close-app` attempt `recovery-20261214-183835-d1s2`
failed closed `screen-unverified` after one HOME escape/input clear; uptime
continuous raw 13,430 s (preflight) -> 14,174 (ready) -> 14,277 (post-run) ->
14,356 (close-app) -> 15,703 s at 19:01:05Z (`final-status.json`, battery
57 %, controllerAttached true virtual/HOME observation); `final-observation.json`
records lock absent/port free/no nxlink process; no restart; console left
untouched. Next action: verify console foreground non-restartingly; if safely
ready, one bounded run of `out/native/build-m04a-inputfix2/sssvnx-native.nro`.

### 19. Session 16 hardware run - main-thread input fix validated through overlay-1 frame entry; little-endian language-text defect fixed and next candidate built (2026-12-14)

**Result.** One bounded run of the unchanged reviewed candidate
`out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`, NRO
`9345B401...222046`) was made as `m04a-inputfix2-20261214-1934-1` (remote
`/switch/sssvnx-game/sssvnx-native-inputfix2.nro`, args
`--seconds=60 --stall-seconds=30` plus the runner's single run ID, timeout
90 s, `--no-restore`, no input/ROM/save transfer; on-card SHA matched). The
run **validated the session-15 main-thread input fix and explicit startup
markers**: `SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F` before
game boot, no thread/scheduler fatal, explicit THREAD create/start for
id=1/6/7/9, `setprio=0x3b`, scheduler retrace/worker entry,
`threads=started prio=0x38`, `osCreateScheduler cmdq=8 retrace=16.666ms`,
`audio=disabled reason=n07-deferred`, client registration `clients=1`,
`SSSV_NATIVE_OVERLAY load=1 state=linked entry=1`, `SSSV_NATIVE overlay=1
linked=native`, and **`SSSV_NATIVE_OVERLAY_FRAME enter id=1`**. The retrace
path to overlay-1 entry was therefore observed (the `retrace=first clients=0`
line is expected: scheduler threads start inside `osCreateScheduler` before
thread6 calls `osScAddClient`; later retrace delivery to the registered client
is proven by the overlay frame entry). Output then stopped: no
`OVERLAY_FRAME return id=1`, no thread6/thread7 handshake markers, no
graphics task/ucode/frame, no 10 s `SSSV_NATIVE_PROGRESS`, no RESULT/exit.
Host timeout 90,170.68 ms (`timedOut=true`, nxlink exit 1,
`processLeaked=false`, `inputCleared=true`, `failureCategory=timeout`). No new
crash/fatal report was created.

**Preflight and reconciliation.** Starting HEAD
`0f85fdbaf2df0601f5ce3eef7c017f57c615359f`, clean; pins clean
(`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`); reviewed
candidate hashes matched manifest exactly and frozen artifacts were
re-hashed unchanged. Host gates before run: 17 native suites 1,454/0,
`rom_identity_test` 11/0, validator 21 OK, HIL offline 71 OK, self-check
31/31 PASS. Preflight auth 401/200; status FW 22.5.0 / Atmosphère 1.12.2 /
sys-autopilot 1.6.0, battery 50 %; ready 17,637 s (19:33:17Z), status-before 17,643 s (19:33:23Z); read-only
`--force-sphaira` screenshot classified `sphaira`; device lock absent; port
28771 free. Metadata-only ROM hash under exclusive lock matched local
`/switch/sssvnx-game/rom.z64` SHA-256 `b125bf0d...ba473`, size 8,388,608;
baseline logs matched session-15 hashes (`native-diag.log` 3,021 B
`537238BC...769D84`, `native-boot.log` 2,624 B `34FD7F5D...240E`); newest
crash/fatal report mtime 1796973392 = `2026-12-11T07:16:32Z`. Non-restarting
`ready --no-reboot --timeout 180` at 19:33:17Z returned `ok=true`,
`canTransfer=true`, `state=netloader-ready`, probe reply `626f6f746e78`,
`restartAuthorized=false`, uptime 17,637 s, no input/navigation. The single
run then launched without `--ensure`/re-probe. Evidence saved under
`out/hil/evidence/session16-preflight/` and
`out/hil/runs/m04a-inputfix2-20261214-1934-1/`.

**Raw live output (`nxlink.stdout.log`, 2,226 B SHA
`EDD84AC22D57EE0C5972F4E62F6419E88E36EC48380B65AA633CD0AB78B15A75`;
stderr empty).**
```text
Sending /switch/sssvnx-game/sssvnx-native-inputfix2.nro, 12341304 bytes
5676665 sent (46.00%), 483 blocks
starting server
server active ...
SSSV_NATIVE_BOOT route=native-source build=m04a-inputfix2-20261214
SSSV_NATIVE_PINS sssv=1ed404c386dba09450502b96b631643e343b09e3 lus=90af8e5d52e0999048d5a24256c2d242e5a3a4bc
SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssvnx-game/rom.z64 assets=sdmc:/switch/sssv/data
SSSV_NATIVE_LOGGING status=connected socket_rc=0x00000000 nxlink_fd=3 errno=0 auto_sleep_rc=0x00000000
SSSV_NATIVE_DIAG status=ok path=/switch/sssvnx-game/native-diag.log
SSSV_NATIVE_DIAG_BACKEND open_rc=0x00000000 first_failure_rc=0x00000000 first_failure_op=0
RUN_ID=m04a-inputfix2-20261214-1934-1
SSSV_NATIVE_ENGINE libultraship=on
[2026-12-14 20:33:43.471] [C:/Users/laris/OneDrive/Dokumente/sssv-native/libultraship-nx/src/ship/Context.cpp:289] [warning] Failed to add SDL game controller mappings from "./gamecontrollerdb.txt" (Invalid RWops)
SSSV_NATIVE_ENGINE context=ready backend=deko3d
SSSV_NATIVE_GAME linked=yes
SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F
SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E crc=BFE23884/EF48EAAF
SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native: sdmc:/switch/sssvnx-game/rom.z64
SSSV_NATIVE_LIBULTRA osInitialize
SSSV_NATIVE_THREAD create id=1 prio=0x39
SSSV_NATIVE_THREAD start id=1
SSSV_NATIVE_THREAD create id=6 prio=0x39
SSSV_NATIVE_THREAD create id=7 prio=0x3a
HOLD_START=m04a-inputfix2-20261214-1934-1
SSSV_NATIVE_THREAD start id=6
SSSV_NATIVE_THREAD start id=7
SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32 name=Silicon Valley       country=E region=US
SSSV_NATIVE_THREAD setprio=0x3b
SSSV_NATIVE_SCHED retrace=enter
SSSV_NATIVE_SCHED worker=enter
SSSV_NATIVE_SCHED retrace=first clients=0
SSSV_NATIVE_SCHED threads=started prio=0x38
SSSV_NATIVE_LIBULTRA osCreateScheduler cmdq=8 retrace=16.666ms
SSSV_NATIVE audio=disabled reason=n07-deferred
SSSV_NATIVE_SCHED client=0 clients=1
SSSV_NATIVE_THREAD create id=9 prio=0x39
SSSV_NATIVE_THREAD start id=9
SSSV_NATIVE_OVERLAY load=1 state=linked entry=1
SSSV_NATIVE overlay=1 linked=native
SSSV_NATIVE_OVERLAY_FRAME enter id=1
SSSV_NATIVE_PUMP first_rc=0
```
No config-save error appeared this run (the session-15 LUS
`sssv-native.json.tmp` error was gone after main-thread preinit) and no
`reset all data` lines appeared; in pinned `core/eeprom.c`, absence of those
lines implies EEPROM reads succeeded and magic/checksums matched, consistent
with the session-15 native EEPROM write having created a readable
`default.sav` (inferred; the save file was not statted or read via HIL and no
save-persistence claim is made). `connected=0x0F` reflects libultraship
constructing four controller objects (configured/emulated ports), not proof
of four physical controllers.

**Recovered diagnostic traces.** Immediate runner capture and four delayed
reads (19:35:38, 19:35:44, 19:35:49, 19:40:03Z) returned HTTP 404 for both
logs while the hung app remained foreground. After the verified non-restarting
`close-app` (`recovery-20261214-194245-xk91`, state=closed, verified HOME
frame 156,726 B `D03B60FB...45BF5`, input cleared, no restart), a delayed
read under `hil.device_lock` at 19:42:56Z succeeded and preserved raw files:
`native-diag.log` 3,029 B SHA
`1D40D87ADF95FB339893E5C1911395F449401F5A16477D99A140C90B1A0DAB4C`
(52 records, BUILD/RUN exact, ends `FIRST_GAME_FRAME_RETURN value=0` after
`FIRST_GFX_PUMP_RETURN value=0`) and `native-boot.log` 2,628 B SHA
`E07AB92E652952C80EEEEC6B09A655C9AA6874CC518CD0B702FD76E7D9695CA9`
(42 records, exact BUILD/RUN, `EARLY_FS_INIT_RETURN=0`,
`SD_MOUNT_RETURN=0`, `CWD_INIT_RETURN=0`, `DIAG_HEADER_WRITE_RETURN=0
extra=119`, ends `MAIN_ENTER`). Full traces are in the run directory and in
`out/handoffs/session-16-supervisor-handoff.txt`.

**Analysis.**
- The session-15 source race (guest `ControlDeck::Init` vs main pump) is
  eliminated on hardware evidence: `INPUT preinit=ok owner=main` appears
  before game boot and the config-save error is absent. Main and guest threads
  progressed further: thread7 entered sssv_native_overlay_frame(1) and did not return.
- `native-diag.log` #49 `FIRST_GFX_PUMP_ENTER` tick 339,699,564,414 -> #50
  `FIRST_GFX_PUMP_RETURN` 339,701,520,983 = 1,956,569 ticks (101.9 ms at
  19.2 MHz; includes first idle `HandleEvents` + input pump), #48 -> #51
  span 2,184,174 ticks (113.8 ms). No records after #51 and no 10 s
  `SSSV_NATIVE_PROGRESS`. Main is priority 0x2C (higher than guest 0x38-0x3B),
  so simple starvation by guest threads is unlikely; the hang is either in the
  main loop's second/subsequent pump (e.g. HandleEvents/input pump/shared
  state) or stdout/shared-state interference. New markers log pump call=2..3
  enter/rc and idle=1..3 enter/events_done/input_done/return.
- Thread7 stopped inside overlay 1 (`OVERLAY_FRAME enter` printed, no
  `return`). `func_80294E50_6384F0` calls `render_intro_overlay_frame_63BF88`
  -> `render_title_screen_frame`; on first entry (static
  `D_80299FEC_63D68C == 0`) it calls `func_802950B8_638758`, which runs
  `font_init()`, decompresses 8 intro image RNC streams, then calls
  `load_level_text_data(gEepromGlobal.language, 33, ...)`. On the US build
  `language` is forced to `LANG_ENGLISH` (2).
- Confirmed source defect reachable from the entered overlay-1 frame path (title_init/font_init/language-load execution not directly observed in inputfix2): pinned
  `main_78F0.c::load_level_text_data` reads the RNC-decompressed big-endian
  header with `((s32*)src2)[language]`; on little-endian AArch64 language 2's
  bytes `00 00 04 28` read as `0x28040000` instead of `1064`, followed by a
  12,000-byte copy from a wild pointer. The decompressed message count,
  lengths and s16 message words are also big-endian; the pinned code reads them
  natively. `font_init()`'s 18,992-byte DMA into `LanguageData.scratch`
  (14,000 B union, stays inside the 28,700-byte `LanguageData`) leaves stale
  font RNC bytes in `messages[]`/`data[]`; after a failed load,
  `get_message_address_by_id`/`COPY_MESSAGE` can walk wild/stale offsets and
  corrupt BSS. This is the leading explanation for the thread7 stall and may
  contribute to the missing main heartbeat, but exact stalled instruction and
  exclusive causality are not hardware-proven (no crash/stack; app stayed
  foreground).
- Host RNC probe (`out/native/evidence/session16-analysis/`, pinned
  `core/rnc.c`, staged `pp.h`) completed fonts and all intro/lang streams
  result 0: lang34 compressed 3,088 B, uncompressed 8,000 B, header offsets
  `[48,56,1064,2040,3128,4136,5216,5832,6904]`, language 2 has 20 messages
  (928 bytes total, all ending EOM 30000; offsets[14]=666, offsets[16]=712);
  fonts compressed 18,992 B, uncompressed 51,200 B.
- Post-run host fix (TDD `5b98086` RED LNK2019/LNK1120 unresolved
  `sssv_native_decode_language` -> `bab8d86` GREEN 61/0): portable
  `text_compat.c` + `compat/sssvnx_text.h` decode BE32 header offset, swap
  BE16 12,000-byte block to host order, preserve original `dst+copied` layout,
  validate count/length/range/EOM, and install an EOM-only fallback on failure;
  staged `main_78F0.c` checks `UnpackRNC` and calls the helper, reporting
  sticky `text-*` failure via `game_glue.cpp`. A host probe on actual
  decompressed lang34 output returned 20 messages, offset14=666/offset16=712,
  data[666]=352/EOM, data[712]=339/EOM PASS. New markers cover overlay1 frame
  stages, title_init, font_init DMA/RNC, language decode, and main pump
  calls/idle stages. New candidate `out/native/build-m04a-textfix`
  (`m04a-textfix-20261214`, source `5b98086`+`bab8d86`, NRO
  `04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`
  12,345,400 B, ELF `EC17CFDB...E884D`, map `400EFC19...9A583`, manifest
  `57A4BDA2FB386AE0D72E779B656A2C9733E9884CD9775C091064D16B991AAA50`)
  built/audited PASS (18 suites 1,515/0), **NOT DEPLOYED**.

**Post-run console state.** Verified non-restarting `close-app`
(`recovery-20261214-194245-xk91`) succeeded (`state=closed`, `ok=true`,
`screen=home`, `inputCleared=true`, `restartAuthorized=false`, uptime
18,205 s). Final read-only snapshot at 19:46:45Z: uptime 18,445 s continuous
(ready 17,637 s (19:33:17Z) -> status-before 17,643 s (19:33:23Z) -> post-run
17,789 s -> close-app 18,205 s -> final 18,445 s), battery 47 %, controllerAttached true (virtual/
HOME observation), charging false; device lock absent, port 28771 free, nxlink
process gone; no new crash/fatal (newest 2026-12-11T07:16:32Z). No restart,
no ROM/save transfer, legacy save untouched. Next action is one bounded run of
`out/native/build-m04a-textfix/sssvnx-native.nro` after non-restarting
readiness (fresh-context review NON-BLOCKING; R47/R48/R49 recorded); final
console state is HOME with Sphaira not yet restored (netloader restoration
NOT PERFORMED).

### 20. Session 17 hardware run - language-text fix validated through title init and first F3DEX task; blocker localized inside first draw; diagnostic stage/logging candidate built (2026-12-14)

**Result.** One bounded run of the unchanged reviewed candidate
`out/native/build-m04a-textfix` (`m04a-textfix-20261214`, NRO
`04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`,
12,345,400 B; ELF `EC17CFDB...E884D`; map `400EFC19...9A583`; manifest
`57A4BDA2...AAA50`) was made as `m04a-textfix-20261214-2023-1` after
read-only preflight and positive non-restarting readiness. The run
**hardware-validated the session-16 language-text endian fix**: all
overlay-1/title-init/font/lang markers completed, including
`SSSV_NATIVE_TEXT language=2 messages=20`, `title_init done/return`,
`overlay1_frame done`, and **`SSSV_NATIVE_OVERLAY_FRAME return id=1`**. The
main pump returned `first_rc=0`, accepted/translated the first genuine
graphics task (`SSSV_NATIVE_GFX ucode=f3dex bytes=208 flags=0x63`,
`GFX_TASK seq=1 microcode=f3dex bytes=208 packets=28 used_words=98
sprite_draws=0 sprite_rects=0 arena_peak=98`), and entered the first
`DrawAndRunGraphicsCommands` from pump call=2. Inside that call the live log
showed two warnings and then stopped: `ImportTexture: null texture address for
tile 0 (both TMEM slots empty)` from `Interpreter::Run`, then `deko3d:
shaders/deko3d/default.shader.glsl not in the archives, using the built-in
template` from `GfxRenderingAPIDeko3d` shader creation (`BuildShader` ->
`LoadTemplate` inside the `LookupOrCreateShaderProgram` path). No
`PUMP call=2 rc`, `FIRST_GRAPHICS_PRESENT`, 10 s `SSSV_NATIVE_PROGRESS`,
`RESULT`, or `APP_EXIT` followed; nxlink timed out at 90,167.58 ms (exit 1,
`timedOut=true`, `processLeaked=false`, `inputCleared=true`,
`failureCategory=timeout`, `resultLine=null`). No new crash/fatal report was
created (newest mtime 1796973392 = 2026-12-11T07:16:32Z). The exact blocker
is inside the first draw before presentation: prism template processing, the
unbounded `ShaderCompiler::Get` wait for the single uam worker
(`uam::init(true)`/`uam::compile`), and later draw/EndDraw/EndFrame/present
cannot be distinguished with this artifact because release libultraship
logging is `warn` and there were no stage markers inside the call. No
frame/title rendered is claimed; the first task had `sprite_draws=0`, so
Sprite2D on-console execution remains unobserved.

**Preflight and reconciliation.** Starting HEAD
`77c9d18acf83710c256b825e9ea735da4e4438fd` clean; pins clean
(`mkst/sssv` `1ed404c...09e3`, `libultraship-nx` `90af8e5...a4bc`,
Shipwright reference `ac8b23a...80ac`); reviewed candidate hashes matched
manifest exactly and frozen artifacts were unchanged. Host gates before run:
18 native suites 1,515/0, `rom_identity_test` 11/0, validator 21 OK, HIL
offline 71 OK, self-check 31/31 PASS. Preflight auth 401/200; status FW
22.5.0 / Atmosphère 1.12.2 / sys-autopilot 1.6.0, battery 40 %, charging
false (true at ready), uptime 20,451 s (`auth-status.json` 20:20:11Z) and
20,458 s (`status-before.json`); device lock absent, port 28771 free.
Read-only preflight screenshot `session17-preflight-202011-288307.jpg`
(156,295 B SHA `804839F954E84DF92E0B4032B3085A1C02465D80BFF553288B169CF8FF141BE3`;
`out/hil/runs/shot-20261214-202011-9zp0/`). Metadata-only ROM hash under
exclusive lock matched local `/switch/sssvnx-game/rom.z64` SHA-256
`b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473`,
size 8,388,608; baseline logs matched session-16 hashes (`native-diag.log`
3,029 B `1D40D87A...AB4C`, `native-boot.log` 2,628 B `E07AB92E...5CA9`);
newest crash/fatal mtime 1796973392. `ready --no-reboot --timeout 180` at
20:20:43Z returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, probe reply `626f6f746e78`,
`restartAuthorized=false`, `inputCleared=true`, uptime 20,483 s, navigation
HOME->A; saved in `out/hil/evidence/session17-preflight/` (`ready.json` 1,703
B `39653102...CC0298`, `auth-status.json` 271 B `2C57403E...DF5B88A`,
`status-before.json` 271 B `2E82EE1A...F3CDC21`,
`preflight-screenshot.json` 2,132 B `B378D3B0...B0FD0C83`,
`rom-and-baseline.json` 8,020 B `D42CE4F7...D05518224`,
`nxlink-run-output.json` 4,203 B `A44F1358...B96526B696`). The single run
launched without re-probe/`--ensure`.

**Hardware run and raw live output.** Run `m04a-textfix-20261214-2023-1`,
remote `/switch/sssvnx-game/sssvnx-native-textfix.nro`, args
`--seconds=60 --stall-seconds=30 --run-id=m04a-textfix-20261214-2023-1`
(run ID once), timeout 90 s, `--no-restore`, no input plan, no ROM/save
transfer; on-card HTTP hash matched local; started 20:21:10Z, completed
20:22:41Z; elapsed 90,167.58 ms. `nxlink.stdout.log` 3,621 B SHA
`2998322D589AAFBEF65F9124472AFAB8BE30BFD2DC128BE6893CCFC4A380A1F6`;
`nxlink.stderr.log` 0 B SHA `E3B0...B855`; `result.json` 4,078 B SHA
`3033DDE5160B761FA700959D652CDF0E7011F801BE035F88634E1734EB233317`.
Full live output:
```text
Sending /switch/sssvnx-game/sssvnx-native-textfix.nro, 12345400 bytes
5677818 sent (45.99%), 484 blocks
starting server
server active ...
SSSV_NATIVE_BOOT route=native-source build=m04a-textfix-20261214
SSSV_NATIVE_PINS sssv=1ed404c386dba09450502b96b631643e343b09e3 lus=90af8e5d52e0999048d5a24256c2d242e5a3a4bc
SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssvnx-game/rom.z64 assets=sdmc:/switch/sssv/data
SSSV_NATIVE_LOGGING status=connected socket_rc=0x00000000 nxlink_fd=3 errno=0 auto_sleep_rc=0x00000000
SSSV_NATIVE_DIAG status=ok path=/switch/sssvnx-game/native-diag.log
SSSV_NATIVE_DIAG_BACKEND open_rc=0x00000000 first_failure_rc=0x00000000 first_failure_op=0
RUN_ID=m04a-textfix-20261214-2023-1
SSSV_NATIVE_ENGINE libultraship=on
[2026-12-14 21:21:19.467] [C:/Users/laris/OneDrive/Dokumente/sssv-native/libultraship-nx/src/ship/Context.cpp:289] [warning] Failed to add SDL game controller mappings from "./gamecontrollerdb.txt" (Invalid RWops)
SSSV_NATIVE_ENGINE context=ready backend=deko3d
SSSV_NATIVE_GAME linked=yes
SSSV_NATIVE_INPUT preinit=ok owner=main connected=0x0F
SSSV_NATIVE_ROM loaded bytes=8388608 name=Silicon Valley country=E crc=BFE23884/EF48EAAF
SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native: sdmc:/switch/sssvnx-game/rom.z64
SSSV_NATIVE_LIBULTRA osInitialize
SSSV_NATIVE_THREAD create id=1 prio=0x39
SSSV_NATIVE_THREAD start id=1
SSSV_NATIVE_THREAD create id=6 prio=0x39
HOLD_START=m04a-textfix-20261214-2023-1
SSSV_NATIVE_THREAD create id=7 prio=0x3a
SSSV_NATIVE_THREAD start id=6
SSSV_NATIVE_THREAD start id=7
SSSV_NATIVE_ROM_HEADER offset=0x20 bytes=32 name=Silicon Valley       country=E region=US
SSSV_NATIVE_THREAD setprio=0x3b
SSSV_NATIVE_SCHED retrace=enter
SSSV_NATIVE_SCHED worker=enter
SSSV_NATIVE_SCHED retrace=first clients=0
SSSV_NATIVE_SCHED threads=started prio=0x38
SSSV_NATIVE_LIBULTRA osCreateScheduler cmdq=8 retrace=16.666ms
SSSV_NATIVE audio=disabled reason=n07-deferred
SSSV_NATIVE_SCHED client=0 clients=1
SSSV_NATIVE_THREAD create id=9 prio=0x39
SSSV_NATIVE_THREAD start id=9
SSSV_NATIVE_PUMP idle=1 enter
SSSV_NATIVE_OVERLAY load=1 state=linked entry=1
SSSV_NATIVE overlay=1 linked=native
SSSV_NATIVE_OVERLAY_FRAME enter id=1
SSSV_NATIVE_TRACE overlay1_frame enter
SSSV_NATIVE_TRACE overlay1_frame pre_title
SSSV_NATIVE_TRACE title_init enter
SSSV_NATIVE_TRACE title_init font_enter
SSSV_NATIVE_TRACE font_init dma_enter
SSSV_NATIVE_TRACE font_init dma_done
SSSV_NATIVE_TRACE font_init rnc_rc=0
SSSV_NATIVE_TRACE title_init font_done
SSSV_NATIVE_TRACE title_init images_done
SSSV_NATIVE_TEXT language=2 messages=20
SSSV_NATIVE_TRACE title_init lang_done
SSSV_NATIVE_TRACE title_init copy_enter
SSSV_NATIVE_TRACE title_init done
SSSV_NATIVE_TRACE title_init return
SSSV_NATIVE_TRACE overlay1_frame done
SSSV_NATIVE_OVERLAY_FRAME return id=1
SSSV_NATIVE_GFX ucode=f3dex bytes=208 flags=0x63
SSSV_NATIVE_GFX_TASK seq=1 microcode=f3dex bytes=208 packets=28 used_words=98 sprite_draws=0 sprite_rects=0 arena_peak=98
SSSV_NATIVE_PUMP idle=1 events_done
SSSV_NATIVE_PUMP idle=1 input_done
SSSV_NATIVE_PUMP idle=1 return
SSSV_NATIVE_PUMP first_rc=0
SSSV_NATIVE_PUMP call=2 enter
[2026-12-14 21:21:20.245] [C:/Users/laris/OneDrive/Dokumente/sssv-native/libultraship-nx/src/fast/interpreter.cpp:1284] [warning] ImportTexture: null texture address for tile 0 (both TMEM slots empty)
[2026-12-14 21:21:20.245] [C:/Users/laris/OneDrive/Dokumente/sssv-native/libultraship-nx/src/fast/backends/gfx_deko3d.cpp:1517] [warning] deko3d: shaders/deko3d/default.shader.glsl not in the archives, using the built-in template
```
`ImportTexture: null texture address for tile 0` is emitted when a texture
import sees no loaded TMEM address; the first task is small (28 packets,
sprite_draws=0) and the known `D_801582C0` combiner uses
`G_CC_MODULATEIDECALA_PRIM` with `gsSPTexture(..., G_OFF)`, so a null
texture address is plausible and the importer returns without aborting.
The deko3d template warning is the built-in shader fallback when
`shaders/deko3d/default.shader.glsl` is not in the resource archives; it is
logged inside `LoadTemplate` during shader program creation. Neither warning
is a fatal error; the hang occurs after them inside `DrawAndRunGraphicsCommands`.

**Raw diagnostic traces.** Runner capture returned HTTP 404 for both
`native-diag.log` and `native-boot.log`. Pre-close delayed read under lock at
20:22:54Z also returned 404 (`delayed-read-attempts.txt` 741 B SHA
`60829168E6657A68A5569D826D1F7D75B98263C45796760B8956FD8BD9D7117D`).
After verified non-restarting `close-app`, a delayed read at 20:23:04Z
recovered both fresh files with exact BUILD/RUN:
`native-diag.log` 3,148 B SHA
`048C8ADBE54A118B76C8E1CA9ECB9BF2A3FDB3A5C1F09C957B0239F71991AC77`
(54 records `#0..#53`, ends `#53 FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56
tick=394534745644`; `#52 FIRST_GFX_JOB_DEQUEUED` tick 394534622113, delta
123,531 ticks = 6.43 ms at 19.2 MHz; #49->#50 first pump span 1,962,823 ticks
= 102.2 ms; #48->#51 = 2,142,203 ticks = 111.6 ms) and `native-boot.log`
2,624 B SHA
`BE623269ED78DAE935E7FEF62CD8A4C49E6313A1F00BBBE7978B1231BC342E89`
(42 records `#0..#41`, ends `MAIN_ENTER`). Full traces are preserved in
`out/hil/runs/m04a-textfix-20261214-2023-1/` and in the session-17 handoff.
```text
SSSV-DIAG v1
BUILD=m04a-textfix-20261214
RUN=m04a-textfix-20261214-2023-1
PATH=/switch/sssvnx-game/native-diag.log
#0 PREMAIN value=0 extra=0 tick=394516409788
#1 MAIN_ENTER value=0 extra=0 tick=394516805651
#2 NOTE ARGV0=sdmc:/switch/sssvnx-game/sssvnx-native-textfix.nro tick=394516905563
#3 RUN_STATE_RESET_ENTER value=0 extra=0 tick=394517003078
#4 RUN_STATE_RESET_RETURN value=0 extra=0 tick=394517108579
#5 NOTE RUN_ID=m04a-textfix-20261214-2023-1 tick=394517206098
#6 NOTE ROM_PATH=sdmc:/switch/sssvnx-game/rom.z64 tick=394517312292
#7 ROM_PATH_SET value=0 extra=0 tick=394517409935
#8 GFX_JOB_INIT_ENTER value=0 extra=0 tick=394517509396
#9 GFX_JOB_INIT_RETURN value=0 extra=0 tick=394517613422
#10 PLATFORM_INIT_ENTER value=0 extra=0 tick=394517712256
#11 AUTO_SLEEP_ENTER value=0 extra=0 tick=394517811458
#12 AUTO_SLEEP_RETURN value=0 extra=0 tick=394517921345
#13 SOCKET_INIT_ENTER value=0 extra=0 tick=394518019628
#14 SOCKET_INIT_RETURN value=0 extra=0 tick=394518219396
#15 NXLINK_CONNECT_ENTER value=0 extra=0 tick=394518319075
#16 NXLINK_CONNECT_RETURN value=3 extra=0 tick=394518475976
#17 PLATFORM_INIT_RETURN value=0 extra=0 tick=394518588778
#18 NOTE APPLET_TYPE=0 tick=394518688645
#19 NOTE OP_MODE=0 tick=394518786887
#20 LUS_INIT_ENTER value=0 extra=0 tick=394518908368
#21 LUS_CONTEXT_RETURN value=1 extra=0 tick=394519007445
#22 LUS_LOG_ENTER value=0 extra=0 tick=394519114153
#23 LUS_LOG_RETURN value=1 extra=0 tick=394519373057
#24 LUS_CONFIG_ENTER value=0 extra=0 tick=394519493027
#25 LUS_CONFIG_RETURN value=1 extra=0 tick=394519779024
#26 LUS_CVARS_ENTER value=0 extra=0 tick=394519878692
#27 LUS_CVARS_RETURN value=1 extra=0 tick=394520180552
#28 LUS_CONTROLDECK_ENTER value=0 extra=0 tick=394520291472
#29 LUS_CONTROLDECK_RETURN value=1 extra=0 tick=394520429917
#30 LUS_RESOURCE_ENTER value=0 extra=0 tick=394520537593
#31 LUS_RESOURCE_RETURN value=1 extra=0 tick=394521502939
#32 LUS_CONSOLE_ENTER value=0 extra=0 tick=394521630876
#33 LUS_CONSOLE_RETURN value=1 extra=0 tick=394521730074
#34 LUS_WINDOW_ENTER value=0 extra=0 tick=394521831936
#35 LUS_WINDOW_RETURN value=1 extra=0 tick=394524814803
#36 LUS_AUDIO_ENTER value=0 extra=0 tick=394524921733
#37 LUS_AUDIO_RETURN value=1 extra=0 tick=394525647690
#38 LUS_EVENTS_ENTER value=0 extra=0 tick=394525744583
#39 LUS_EVENTS_RETURN value=1 extra=0 tick=394525848608
#40 LUS_INIT_RETURN value=0 extra=0 tick=394525970496
#41 GAME_BOOT_ENTER value=0 extra=0 tick=394526069533
#42 GAME_ROM_ENTER value=0 extra=0 tick=394529401662
#43 GAME_ROM_RETURN value=0 extra=0 tick=394531763084
#44 NOTE ROM_PROBLEM=ok tick=394531850015
#45 GAME_ENTRY_ENTER value=0 extra=0 tick=394531945864
#46 GAME_ENTRY_RETURN value=0 extra=0 tick=394532040817
#47 GAME_BOOT_RETURN value=0 extra=0 tick=394532125698
#48 FIRST_GAME_FRAME_ENTER value=0 extra=0 tick=394532235643
#49 FIRST_GFX_PUMP_ENTER value=0 extra=0 tick=394532322173
#50 FIRST_GFX_PUMP_RETURN value=0 extra=0 tick=394534284996
#51 FIRST_GAME_FRAME_RETURN value=0 extra=0 tick=394534377846
#52 FIRST_GFX_JOB_DEQUEUED value=0 extra=56 tick=394534622113
#53 FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56 tick=394534745644
```
```text
SSSV-BOOT-DIAG v1
BUILD=m04a-textfix-20261214
RUN=m04a-textfix-20261214-2023-1
PATH=/switch/sssvnx-game/native-boot.log
#0 APPINIT_ENTER value=0 extra=0 tick=394506425641 buffered=1
#1 SM_INIT_ENTER value=0 extra=0 tick=394506425643 buffered=1
#2 SM_INIT_RETURN value=0 extra=0 tick=394506427289 buffered=1
#3 HOSVERSION_DISCOVERY_SKIPPED value=1443072 extra=0 tick=394506427293 buffered=1
#4 EARLY_FS_INIT_ENTER value=0 extra=0 tick=394506427294 buffered=1
#5 EARLY_FS_INIT_RETURN value=0 extra=0 tick=394506437986 buffered=1
#6 BOOT_SINK_OPEN_RETURN value=0 extra=0 tick=394508199997
#7 EARLY_TRACE_READY value=0 extra=0 tick=394508306168
#8 APPLET_INIT_ENTER value=0 extra=0 tick=394508401966
#9 APPLET_INIT_RETURN value=0 extra=0 tick=394510755374
#10 HID_INIT_ENTER value=0 extra=0 tick=394510871079
#11 HID_INIT_RETURN value=0 extra=0 tick=394510983514
#12 TIME_INIT_ENTER value=0 extra=0 tick=394511081252
#13 TIME_INIT_RETURN value=0 extra=0 tick=394511222319
#14 LIBNX_TIME_INIT_ENTER value=0 extra=0 tick=394511327559
#15 LIBNX_TIME_INIT_RETURN value=0 extra=0 tick=394511442008
#16 NORMAL_FS_INIT_ENTER value=0 extra=0 tick=394511543013
#17 NORMAL_FS_INIT_RETURN value=0 extra=0 tick=394511652442
#18 NORMAL_FS_INIT_ALREADY_OWNED value=1 extra=0 tick=394511749967
#19 EARLY_FS_REF_RELEASE_ENTER value=0 extra=0 tick=394511858607
#20 EARLY_FS_REF_RELEASE_RETURN value=0 extra=0 tick=394511959528
#21 SD_MOUNT_ENTER value=0 extra=0 tick=394512072553
#22 SD_MOUNT_RETURN value=0 extra=0 tick=394512183167
#23 CWD_INIT_ENTER value=0 extra=0 tick=394512286789
#24 CWD_INIT_RETURN value=0 extra=0 tick=394512472307
#25 DEFAULT_WINDOW_ENTER value=0 extra=0 tick=394512578648
#26 DEFAULT_WINDOW_RETURN value=0 extra=0 tick=394514724812
#27 USER_APP_INIT_ENTER value=0 extra=0 tick=394514856714
#28 DIAG_FS_OPEN_ENTER value=0 extra=0 tick=394514955040
#29 DIAG_FS_OPEN_RETURN value=0 extra=0 tick=394515065430
#30 DIAG_FILE_DELETE_ENTER value=0 extra=0 tick=394515165718
#31 DIAG_FILE_DELETE_RETURN value=0 extra=0 tick=394515370194
#32 DIAG_FILE_CREATE_ENTER value=0 extra=0 tick=394515468002
#33 DIAG_FILE_CREATE_RETURN value=0 extra=0 tick=394515609456
#34 DIAG_FILE_OPEN_ENTER value=6 extra=0 tick=394515716894
#35 DIAG_FILE_OPEN_RETURN value=0 extra=0 tick=394515818486
#36 DIAG_HEADER_WRITE_ENTER value=0 extra=115 tick=394515928822
#37 DIAG_HEADER_WRITE_RETURN value=0 extra=115 tick=394516202116
#38 DIAG_BACKEND_READY value=0 extra=0 tick=394516310038
#39 USER_APP_INIT_RETURN value=0 extra=0 tick=394516517181
#40 APPINIT_RETURN value=0 extra=0 tick=394516614478
#41 MAIN_ENTER value=0 extra=0 tick=394516711463
```

**Non-restarting close-app and final state.** The identified hung project
NRO was closed with the verified owner-permitted non-restarting `close-app`
path (`recovery-20261214-202257-lftl`; result 2,171 B SHA
`835E5EBBFAAE6CBBEB54AD48EC52A84E24B1C483AFEA57F4202F636179C43DC2`):
discovery silent 671 ms; two unavailable/`TransientError` frames at 726/1,159
ms; tap HOME at 1,159 ms; active frame `after-home-202259-325224.jpg`
164,707 B SHA `E4CED4D5130A7D241CC5FC3A96F4852B4C6A7EDBE2D26414964CD97F877C47E2`;
tap X; dialog frame `close-dialog-202259-999728.jpg` 89,174 B SHA
`9FFC47C0288AD8A016EDCAF93173A44F17592050E8F50E15D44A0BFA263D9656`;
tap A; verified HOME frame `close-after-202300-993250.jpg` 156,921 B
SHA `FA79050C40B854D351A83B5A014AD0559D3F720813C5C98F04A4561DC60F4A4F`;
`state=closed`, `ok=true`, `method=close`, `restartAuthorized=false`,
`inputCleared=true`, `canTransfer=false`, `lastTransportError=TransientError`,
uptime 20,617 s, battery 40 %, charging true. `close-app-output.json` in the
run directory is 2,173 B SHA
`6878525D4652D446E2FAC88DA13EBFC1557AA6D14EB0277F4B593A57AFEE2D71`.
Final read-only snapshot `final-status.json` recorded uptime **20,721 s**
continuous, battery 41 %, charging true, controllerAttached true (virtual/HOME
observation), FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0; lock absent, port
28771 free, nxlink gone (host-side post-run observation
`out/hil/evidence/session17-postrun/observation.json` 481 B SHA
`BD58EB73A5463FC622CCFDB7CEA2A46F4AFD9A587D17B226F3F271DB6EDEC5E6`);
`final-crash_reports.json` (6,205 B SHA
`A04A4F4CDC23098811E31CD11DBD3172A5E8413BE96BEDBA67BA3047D5AB0398`),
`final-fatal_reports.json` (261 B) and `final-fatal_errors.json` (60 B, empty
entries) show no new report (newest mtime 1796973392 = 2026-12-11T07:16:32Z).
Uptime chain continuous: 20,451 ->
20,458 -> 20,483 -> 20,617 -> 20,721 s; **no restart, no ROM/save transfer,
legacy save untouched**. Console left on HOME; Sphaira/netloader restoration
was NOT PERFORMED (`--no-restore`). No `reset all data` lines appeared,
consistent with readable prior native EEPROM state/magic (inferred; HIL did
not stat/read saves; R48 remains open).

**Post-run diagnostic instrumentation (TDD, production path unchanged).**
Because the exact stall is inside the one-call pinned draw path and release
LUS logging hid deko3d INFO milestones, session 17 added project-owned
diagnostic-only instrumentation:
- `switch/native/tests/startup_diag_test.cpp` expects the 59th checkpoint
  `FIRST_GRAPHICS_STAGE`; new `switch/native/tests/gfx_draw_stages_test.cpp`
  pins the 12 stage names and exact enter/return ordering. RED commit
  `563a55c`: `startup_diag_test` runs `RESULT: FAIL checks=91 failures=2`
  (`checkpoint enum count is 59` and ordered-name check), and
  `gfx_draw_stages_test` compile fails `C1083` missing
  `../src/gfx_draw_stages.h` (logs `out/native/tests/startup_diag_test.red.log`
  / `.red-run.log`, `gfx_draw_stages_test.red.log`).
- GREEN commit `92de3ef`: new header-only `switch/native/src/gfx_draw_stages.h`
  mirrors the pinned public order (mouse `StartFrame`, `Gui::StartDraw`,
  `Interpreter::StartFrame`, `Interpreter::Run`, `Gui::EndDraw`,
  `Interpreter::EndFrame`) with a trace callback on every stage entry/return.
  Diagnostic builds (`SSSVNX_NATIVE_DIAGNOSTIC=1`, now defined by
  `switch/native/CMakeLists.txt` when the option is ON) call this mirror in
  `gfx_submit.cpp` instead of `Fast3dWindow::DrawAndRunGraphicsCommands` and
  emit one-shot stdout lines `SSSV_NATIVE_GFX_STAGE <name>` plus durable
  `FIRST_GRAPHICS_STAGE value=<stage 0..11> extra=<job sequence>` records for
  the first draw only (12 stdout lines + 12 diag records; no per-frame logging after the first draw).
  Production builds still call the pinned method directly.
- `lus_platform.cpp` diagnostic builds call
  `Context::InitLogging(spdlog::level::info, spdlog::level::info)` instead of
  the pinned release default `warn` and print
  `SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`, exposing the already
  compiled pinned deko3d INFO lines (`deko3d: renderer initialized`,
  `deko3d: uam ready`, `deko3d: compiled vertex/fragment shader in ... ms`).
  Production builds keep the pinned default.
- Host final: 19 native suites **1,520 checks / 0 failures** (adds
  `gfx_draw_stages_test` 5; `startup_diag_test` 91/0),
  `rom_identity_test` 11/0, validator 21 OK, HIL offline 71 OK, self-check
  31/31 PASS.
New candidate **built/audited but NOT DEPLOYED**:
`out/native/build-m04a-drawtrace`, build `m04a-drawtrace-20261214`, source
commits `563a55c` + `92de3ef` on base `77c9d18`; build log 190,497,127 B SHA
`6C41017A84DB04BF5737509D23161F3B12A1901127CF76329AB81D244BED1B0F`.
Artifacts: NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`
12,345,400 B; ELF
`A3E540CED176C9E30063E29372B60B13AF23FFF417B9FD82758584CB749E36D3`
27,556,368 B; map
`D56CB0E0636402E7549623988FC520DD149B2139DFE7EF48EE9CB1F419EBEB5D`
14,750,172 B; NACP `A319F8C6...B378` 16,384 B; manifest
`BD8B27D9B62CA774DC8D60784120FD55C95D9292ACA9F5450CB8D20513B4BCEB`
8,564 B. `audit_artifact.py --profile full-native --expect-build-id
m04a-drawtrace-20261214` PASS errors=0 (`nro_bytes=12345400 mapped=0xf7b000
rela=74 relr_entries=805 relr_targets=30903`); `audit_link.py --phase native`
PASS bytes=14,585,325; `nm -u` 0; disassembly of `sssv_native_lus_init`
(`0x23e90`) shows `InitLogging(spdlog::level::level_enum,
spdlog::level::level_enum)` at `0x24054` with `w1=w2=2` (info) and the
`SSSV_NATIVE_LUS_LOGGING` puts; NRO/ELF strings contain the stage names and
diagnostic log line. A production-configuration regression check build
(`out/native/build-m04a-drawtrace-prodcheck`, `m04a-drawtrace-prodcheck-20261214`,
`SSSVNX_NATIVE_DIAGNOSTIC=OFF`) compiled, linked and passed `AUDIT phase=native
result=PASS` (`NRO 642B25C4...BFA3`, no `SSSV_NATIVE_LUS_LOGGING`/
`SSSV_NATIVE_GFX_STAGE` marker strings) and is not deployed/frozen. **No second
hardware launch in session 17.** N08 remains
**OPEN**; R47/R48/R49 remain open, payload-boundary limitation unchanged, R50
added for this first-draw stall.

**Next action (one).** Establish non-restarting readiness (console is on HOME
after verified close-app; D-79 forbids restart without fresh explicit owner
instruction; `ready --no-reboot --timeout 180`; stop/report if safe readiness
cannot be established). If positive (`canTransfer=true`; do not re-probe), run
exactly one bounded hardware experiment of the unchanged candidate
`out/native/build-m04a-drawtrace/sssvnx-native.nro`
(`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`,
build `m04a-drawtrace-20261214`) to remote
`/switch/sssvnx-game/sssvnx-native-drawtrace.nro`, fresh unique run ID,
`--sha256 591F161A...8072`, args `--seconds=60 --stall-seconds=30` (no
`--rom=`), `--log-path /switch/sssvnx-game/native-diag.log`, host timeout 90
s, `--no-restore`, no input plan, no ROM/save transfer, no retry. Expected:
`SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`, deko3d renderer/uam INFO
lines, `SSSV_NATIVE_GFX_STAGE ...` sequence around the first draw, and a
`FIRST_GRAPHICS_STAGE` durable trace; last stage/log line localizes the hang
to uam init/worker-wait or a later draw/GUI/EndFrame stage; then fix with a
reviewed source change. Preserve immediate/delayed logs (use verified
non-restarting close-app if hung, then delayed read); claim no frame/title
without hardware content evidence.

---

## 21. Session 18 - diagnostic draw-stage run localizes the stall inside `Interpreter::Run`; staged shader-worker trace candidate built (2026-12-14)

**Baseline.** Starting HEAD
`f721e8cc9eb1468e5695e1b5342bf72592897de8` clean; pins clean
(`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`, `libultraship-nx`
`90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright reference
`ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`). Reviewed unchanged
`out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`) matched its
manifest byte-for-byte: NRO
`591F161A9F3139B05796B31913C5413A014CDF590F23C6504EFA27CB8F248072`
(12,345,400 B), ELF
`A3E540CED176C9E30063E29372B60B13AF23FFF417B9FD82758584CB749E36D3`
(27,556,368 B), map
`D56CB0E0636402E7549623988FC520DD149B2139DFE7EF48EE9CB1F419EBEB5D`
(14,750,172 B), NACP `A319F8C6...B378`, manifest
`BD8B27D9B62CA774DC8D60784120FD55C95D9292ACA9F5450CB8D20513B4BCEB`
(8,564 B). `audit_artifact.py --profile full-native --expect-build-id
m04a-drawtrace-20261214` PASS errors=0 (`mapped=0xf7b000`, rela 74, relr 805,
targets 30,903); `audit_link.py --phase native` PASS bytes=14,585,325; `nm -u`
count 0. Frozen textfix/drawtrace/prodcheck/inputfix2/rompath/symfix/sprite2d/
diag/bootdiag and legacy oracle artifacts stayed unchanged.

**Preflight gates and save isolation.** Host baseline 19 C++ suites 1,520/0
(`gfx_draw_stages_test` 5, `startup_diag_test` 91), `rom_identity_test` 11/0,
validator 21 OK, HIL offline 71 OK, self-check 31/31. UAM linkage audit:
`uam_rename.txt` **3,578** renamed symbols; `uam_local.o` has 3,578
`uamp_*` globals plus exactly 3 public `uam::` definitions (`init`, `compile`,
`shutdown`), 101 undefined symbols with no Mesa/GLSL/`_debug` references; final
ELF `uam::init`/`uam::compile` call `uamp_*` internal symbols and libEGL's
`_mesa_*` providers remain separate. The initial global-symbol check passed,
but the deeper post-run audit found the local COMDAT signature defect
documented below (corrected in the staged candidate; the tested drawtrace
artifact retains it).

Native `os_eeprom.cpp` uses `GetPathRelativeToAppDirectory("default.sav")`,
which resolves to cwd-relative `./default.sav` (`GetAppDirectoryPath()` returns
`.` on Switch; `__libnx_init_cwd` sets cwd to the NRO directory). The existing
`/switch/sssvnx-game/default.sav` was not explicitly designated disposable and
R48 remains a policy gap. To keep it untouched without rebuilding the reviewed
artifact, the run deployed the unchanged NRO to the approved isolated directory
`/switch/sssvnx-hil/sssvnx-native-drawtrace.nro`; the fixed diagnostic logs
remained `/switch/sssvnx-game/native-{diag,boot}.log`. Live `ARGV0` and LUS
`Reading archive: sdmc:/switch/sssvnx-hil/.` confirmed the isolated cwd;
`reset all data - 3/2/0` lines reflected the new isolated save state. No save
contents were retrieved through HIL; legacy save untouched.

HIL auth-check 401/200 OK; status FW 22.5.0 / Atmosphere 1.12.2 /
sys-autopilot 1.6.0, battery 67 %, charging true, uptime 24,773 s; screenshot
156,910 B `3AA0F957...BE4B`; lock absent/port 28771 free/no nxlink; metadata-only
ROM hash under lock matched `/switch/sssvnx-game/rom.z64` SHA-256
`b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473` size
8,388,608; baseline logs matched session 17 (`048C8ADB...AC77`,
`BE623269...2E89`); newest crash/fatal mtime 1796973392. `ready --no-reboot
--timeout 180` at 21:32:47Z returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, reply `626f6f746e78`, `restartAuthorized=false`,
`inputCleared=true`, uptime 24,807 s.

**Single bounded hardware run.** Run
`m04a-drawtrace-20261214-2133-1` launched the unchanged NRO once (on-card SHA
matched local `591F161A...8072`; args `--seconds=60 --stall-seconds=30` + run
ID once; timeout 90 s; `--no-restore`; no input plan/ROM/save transfer). It
started 21:33:04Z and timed out at 21:34:35Z after 90,195.09 ms (`nxlink` exit
1, `timedOut=true`, `processLeaked=false`, `inputCleared=true`, failure
`timeout`, no RESULT/APP_EXIT). Live `nxlink.stdout.log` (6,583 B SHA
`C4C742496409D692CC5218D50B698C304D03A77B4456BDF34513D24E580B7D7B`) showed:
`SSSV_NATIVE_LUS_LOGGING level=info diagnostic=1`; `deko3d: renderer
initialized`; **`deko3d: uam ready`** (22:33:12.637, ~3.6 s before the draw);
`deko3d: swapchain 1280x720`; full title/language markers through
`SSSV_NATIVE_TEXT language=2 messages=20` and `OVERLAY_FRAME return id=1`;
`SSSV_NATIVE_GFX_TASK seq=1 ... bytes=208 packets=28 used_words=98
sprite_draws=0`; `PUMP call=2 enter`; stage markers
`mouse_start_enter/return`, `gui_start_enter/return`,
`interp_start_enter/return`, **`interp_run_enter`**; then
`ImportTexture: null texture address for tile 0 (both TMEM slots empty)` and
`deko3d: shaders/deko3d/default.shader.glsl not in the archives, using the
built-in template` at 22:33:16.221. No `deko3d: compiled vertex shader` or
`compiled fragment shader`, no `interp_run_return`, no later stage, no
`FIRST_GRAPHICS_PRESENT`, no `PUMP call=2 rc`, no progress/RESULT/APP_EXIT.
No new crash/fatal. The first task still has `sprite_draws=0`; Sprite2D remains
hardware-unobserved.

**Delayed logs and non-restarting cleanup.** Immediate runner capture and
pre-close delayed read (21:34:48Z) were HTTP 404 for both logs. Verified
non-restarting `close-app` (`recovery-20261214-213454-k4k6`) succeeded:
two unavailable/TransientError frames, HOME, active frame 164,929 B
`7A61C52D...34D2`, X, dialog frame 89,500 B `0058303F...E2DD`, A, verified
HOME frame 156,973 B `C8882329...B3BB`; state=closed, ok=true,
restartAuthorized=false, inputCleared=true, uptime 24,934 s. A lock-protected
post-close read at 21:35:02Z recovered `native-diag.log` 3,568 B SHA
`F058BFE4A515B36CD50C591441F152F7E9A2C6C21904BE8E4362E7236DD4CB57`
(61 records `#0..#60`, exact BUILD/RUN, final record
`#60 FIRST_GRAPHICS_STAGE value=6 extra=0 tick=477390586799` =
`interp_run_enter`) and `native-boot.log` 2,628 B SHA
`77934F903E5AE0803022F04D2FC5471C2131B942373ADD8EA9AE0FC7FFD9AE43`
(42 records, ends `MAIN_ENTER`). `delayed-read-attempts.txt` 639 B SHA
`AD883691...B145` preserves the pre-close 404s and post-close success. A
non-restarting `netloader --restore` (`recovery-20261214-213526-r3fu`) verified
HOME, tapped A and returned `state=netloader-ready`, `canTransfer=true`,
`restartAuthorized=false`, `inputCleared=true`, uptime 24,966 s. Final status
before restore: uptime 24,954 s, battery 68 %, charging true, lock absent, port
28771 free, nxlink gone; no new crash/fatal/fatal_errors (newest mtime
1796973392). No restart; uptime chain 24,773 -> 24,807 -> 24,934 -> 24,954 ->
24,966 s continuous.

**Interpretation / narrowed boundary.** Renderer init and `uam::init(true)`
completed and the worker logged `deko3d: uam ready`; therefore the unchecked
`threadStart` path was not the cause of this session's hang (the worker ran).
The first task entered `Interpreter::Run` and reached
`LookupOrCreateShaderProgram` -> `CreateProgram` -> `BuildShader` ->
`LoadTemplate` fallback. The stall lies between that template warning and the
first `deko3d: compiled vertex shader` result log: candidates are prism
`load`/`process`, shader cache lookup/scheduling in `ShaderCompiler::Get`,
worker wake/starvation on priority `0x3B`, `uam::compile`, or result
publication/receipt. Release INFO logging is confirmed active (renderer/uam
lines prove INFO is compiled in). The cache directory was under the isolated
new cwd (`/switch/sssvnx-hil/cache/dksh`) and no compile line appeared; the
absence of a line alone does not prove a compile hang.

**Focused implementation (new candidate, not deployed).** Added checked-in
patch `switch/native/patches/lus-native-shader-trace.patch` (LF, 15,018 B,
SHA-256 `C563EC38C0FB196B9CD968E788978A5DF513758529053F142D5F803E8C9E547D`)
plus build-owned staging tool `switch/native/tools/stage_lus.py` (local LF
clone at pinned `90af8e5`, exact patch hash/apply/reverse/tree verification,
never touches pinned checkout). The patch fixes the UAM COMDAT rename linkage and adds trace markers; the trace portion is observation-only, compiled only when
libultraship target receives `SSSVNX_NATIVE_SHADER_TRACE=1` (defined for
`SSSVNX_NATIVE_DIAGNOSTIC=ON` only), and emits bounded compile-time-gated stderr lines
`SSSV_NATIVE_SHADER_TRACE ...` without touching the durable diag sink or
adding timeouts/SD writes under locks. Markers cover worker create/start/entry,
uam init return, prism build/template/load/process, shader get/cache lookup/
hit/miss/job queue/wait/receive/cache write, worker job received, UAM compile
enter/return, result publish, DKSH load/program valid, first game draw, and
first-frame GPU acquire/submit/present. CMake stages libultraship only for
diagnostic builds; production remains the pinned clean checkout. TDD RED
commit `9f92533` (module/patch missing; 5 tests failing/erroring) -> GREEN
commit `fb046d0` (`test_lus_stage.py` 5 tests OK). **Confirmed linkage defect
found in the deeper UAM audit (post-run):** pinned `switch.cmake` generated
`uam_rename.txt` from `nm --defined-only -g`, omitting 52 local COMDAT group
signature symbols (`_ZN...D5Ev`). 39/52 collide with `libEGL.a` members loaded
in the link; the linker kept libEGL's group and dropped 123 UAM destructor
symbols, leaving 34 `uamp__ZTV*` vtables with zero virtual-destructor slots
(including `uamp__ZTVN7nv50_ir13DominatorTreeE`); a concrete zero-call exists
in `uamp__ZN7nv50_ir8FunctionD1Ev` (`delete domTree`) on the
`nv50_ir_generate_code` cleanup path. This is a legitimate preflight blocker
for the pinned rename pipeline; whether the drawtrace hang is caused by this
fault is not established (no crash was reported; the worker/compile path
needs tracing). TDD RED `86aec9a` -> GREEN `2477401` extends the checked-in
patch to `cmake/dependencies/switch.cmake`: `nm --defined-only` plus awk
filter for uppercase globals or `n` local COMDAT signatures (3,578 -> 3,630
renamed symbols; all 696 `.group` signatures prefixed `uamp_`); public
`uam::init/compile/shutdown` remain unrenamed; test_lus_stage 8 tests OK;
staged `switch.cmake` SHA `675acbee...97c`. New candidate
`out/native/build-m04a-shadertrace` (`m04a-shadertrace-20261214`) built and
audited: NRO `7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D` 12,357,688 B; ELF `254A9A45F37B007A9D9DC1A16459D615B2E05BED3E260A2FF30F319BB192A152` 27,575,248 B; map `A239B44B21DA765C24380F7A71A4B42671D243A995CF45685589C057BBC65210` 14,770,913 B; NACP `A319F8C6...B378`; manifest `1B8D9223903F5A056E340D02B2D0A28B082C32AFCF3F3F3076C9635124576A18` 5,931 B; build log SHA `8357934504EF9C93980BC2C5AABE76CE45023CFCA1172728B091CD79E245A7D5` 190,593,126 B; full-native artifact audit PASS errors=0 (`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805 relr_targets=30978`); link audit PASS bytes=14605873; `nm -u` 0; 42 `SSSV_NATIVE_SHADER_TRACE` format strings in NRO; UAM rename list 3,630 lines (52 `D5Ev`), 696/696 `.group` signatures prefixed `uamp_`, 3 public `uam::` symbols, new ELF 2 remaining zero vtable slots are pre-existing inline empty abstract base slots (`Value`/`CodeEmitter` in original `uam_all.o`), DominatorTree D1/D2/D0 and vtable slots restored; **no second hardware launch in session 18**.

**Next action (one).** Establish non-restarting readiness (`ready --no-reboot
--timeout 180`; console is verified netloader-ready; never restart under
D-79), then run exactly one bounded experiment of the unchanged
`out/native/build-m04a-shadertrace/sssvnx-native.nro` from the isolated
`/switch/sssvnx-hil/` directory (preserving `/switch/sssvnx-game/default.sav`
and legacy save), with `--seconds=60 --stall-seconds=30 --log-path
/switch/sssvnx-game/native-diag.log --timeout 90 --no-restore`; use the last
`SSSV_NATIVE_SHADER_TRACE` line to apply the smallest reviewed correction.

## 22. Session 19 - first task reaches valid draw/present; residual timeout after `PUMP idle=3`; production UAM isolation split and fixed (2026-12-15)

**Single bounded hardware run.** `ready --no-reboot --timeout 180` at
10:11:28Z returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, `restartAuthorized=false`, uptime 70,327 s. The
unchanged frozen `out/native/build-m04a-shadertrace/sssvnx-native.nro`
(NRO `7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D`)
ran once as `nxlink-20261215-101135-6sda` from isolated
`/switch/sssvnx-hil/`, exact args `--seconds=60 --stall-seconds=30` + run
ID, timeout 90 s, `--no-restore`, no input/ROM/save; on-card SHA matched.
Timeout at 90,294.55 ms, nxlink exit 1, `processLeaked=false`,
`inputCleared=true`, verdict FAIL `timeout`, no new crash/fatal. Live stdout
17,367 B SHA `F259A6A0...A2C8`, stderr 0 B. Ordered shader trace showed
worker create/start ok, `worker_entry`, `uam_init_return`, `deko3d: renderer
initialized`/`uam ready`, swapchain 1280x720; first task `GFX_TASK seq=1
microcode=f3dex bytes=208 packets=28 used_words=98 sprite_draws=0
sprite_rects=0 arena_peak=98`; stages through `interp_run_enter`;
`program_create_enter id0=0000000010000108 id1=fffffffffffe0320`; Prism
vertex/fragment (template 11,099 B; GLSL 1,319/2,704 B); cache misses for
`./cache/dksh/09951b75d302c1fc.dksh` and `ebd7882902d57461.dksh`; worker
received; `uam_compile_return stage=vertex ok=1 ms=55.3 dksh_bytes=768` and
`stage=fragment ok=1 ms=133.6 dksh_bytes=1536`; publish/receive/cache
writes; DKSH loads ok; `shader_program_valid ... valid=1 vs_bin=768
fs_bin=1536`; `first_game_draw_enter recording=1 have_prog=1 valid=1
tris=2` / `first_game_draw_return tris=2`; `interp_run_return`; ImGui
401/228 B shaders compiled 54.6/53.8 ms; `gpu_submit_enter/return`,
`gpu_present_enter slot=0`/`return`, `gpu_endframe_return`; `PUMP call=2
rc=1`; durable `#66 FIRST_GRAPHICS_PRESENT value=1 extra=0`. No
`SSSV_NATIVE_GFX_SPRITE_PRESENTED` (all logged tasks `sprite_draws=0`);
pre-close captures were uniform black (22,161 B SHA `711B4760...12529`,
mean RGB 0/0/0, distinctColors 1): no visible content/title claim. After
first present `GFX_TASK seq=2..8` logged (cap 8), 10 `ImportTexture`
warnings, `PUMP idle=2`/`idle=3`, last stdout
`SSSV_NATIVE_PUMP idle=3 return`; no 10 s PROGRESS/RESULT/APP_EXIT. The
first program is a valid draw and returned present; residual stall after
first presented frames is not localized.

**Cleanup/log recovery.** Immediate capture 404 both logs; verified
non-restarting `close-app` (`recovery-20261215-101317-n64z`) succeeded
(verified HOME 156,268 B `61CF1626...44981`, state=closed,
inputCleared=true, uptime 70,436 s); locked post-close read recovered
`native-diag.log` 3,991 B `E219EE23...D4E3` (67 records, ends
`FIRST_GRAPHICS_PRESENT`) and `native-boot.log` 2,669 B
`688A9D78...4828` (42 records, ends `MAIN_ENTER`); non-restarting
`netloader --restore` (`recovery-20261215-101347-qbsa`) verified HOME,
tapped A, `state=netloader-ready`, canTransfer=true,
restartAuthorized=false, inputCleared=true, uptime 70,466 s; final uptime
70,475 s, lock absent/port 28771 free/nxlink gone; no restart; isolated cwd
kept saves untouched (R48 open).

**Production isolation fix.** Baseline binary audit confirmed 52 local
COMDAT `D5Ev` signatures unprefixed in drawtrace/prodcheck, 39 collisions
with 485 linked libEGL members (20 members; archive 42/52 in 22), old UAM
DominatorTree vtable slots +0x10/+0x18 = 0 and `delete domTree` null virtual
deleting-destructor call; diagnostic-OFF `prodcheck` proved production
skipped staging because `SSSVNX_STAGE_LUS` defaulted OFF. Split patches into
mandatory `lus-native-uam-isolation.patch` (union of nm defined externals
incl lowercase GNU unique `u/v/w` and `n` plus readelf
`--section-groups` private signatures, public `_ZN3uam` preserved) and
diagnostic-only `lus-native-shader-trace.patch`; `stage_lus.py` profiles,
separate default stage dirs `lus-staged-prod`/`lus-staged-diag`, new
`audit_uam_isolation.py` POST_BUILD real-object gate. Tests 15 OK (audit
fails drawtrace/prodcheck baselines, passes shadertrace), full Python 36 OK,
HIL 71 OK, self-check 31/31, native C++ 19 suites 1,520/0 + rom_identity
11/0. Fresh production `out/native/build-m04a-uamiso-prod` (NRO `2BB30D...8955`,
ELF `9AB9F5...3103`, no trace markers, UAM audit PASS vtable slots
0x6b6820/0x6b6840, link 14,577,491, artifact PASS relr 804/30,893, `nm -u`
0) and diagnostic `out/native/build-m04a-uamiso-diag` (NRO `8D8EB5...7D88`,
ELF `772124...E50B`, trace 42 markers, UAM audit PASS vtable slots
0x6b9c60/0x6b9c80, link 14,605,873, artifact PASS relr 805/30,978,
`nm -u` 0) built/audited; frozen candidate and legacy Recompile/RT64
untouched; console verified netloader-ready.

**Next action (one).** Non-restarting readiness then one bounded run of the
fresh production isolation-only artifact
`out/native/build-m04a-uamiso-prod/sssvnx-native.nro` (`2BB30D...8955`) from
isolated `/switch/sssvnx-hil/` with `--seconds=60 --stall-seconds=30`,
timeout 90 s, `--no-restore`; prediction: reaches `FIRST_GRAPHICS_PRESENT`
without trace markers and clarifies whether the residual post-present
timeout is independent of tracing; falsified by stalling/crashing before
first present or exiting cleanly. Never restart; preserve logs and use
verified non-restarting close-app if hung.

## 23. Session 20 - Sprite2D BASE token/descriptor defect fixed; 238 title-sprite frames expand/present; clean overlay-2 failure (2026-12-15)

**Evidence and code path.** Starting HEAD `89ee11f82ffb8a16831cab81e262b543f2d04bd6` clean;
pins clean (`mkst/sssv` `1ed404c...`, `libultraship-nx` `90af8e5...`, Shipwright ref `ac8b23a...`).
Frozen shadertrace `compile_commands.json` (and prod/diag) compile `main_10DC0.c` from the pin with
`-DF3DEX_GBI` (not `_2`), force-included production `sssvnx_gbi_compat.h`, and staged
`PR/os.h:1005` `OS_K0_TO_PHYSICAL(x) -> (u32)sssvnx_gfx_token_from_ptr((const void *)(x))`; all
three builds use the same mutable shared game stage `out/native/staged/sssv/include` (verified header
hash; session 18/19 staged files changed only by later configure; current hashes recorded). `-E -dD -H`
of both calls expands `gSPSprite2DBase((*dl)++, ((u32)sssvnx_gfx_token_from_ptr(&sprites[...])))`
-> `gDma1p(..., sssvnx_sprite_stage(token), ...) -> SSSVNX_GFX_ADDR(...)` in one evaluated arm.
`aarch64-none-elf-objdump -drS` of the frozen shadertrace object and linked ELF (draw_sprite_with_prim_depth
0x12dc00: bl token_from_ptr 0xec, mov w0,w0 0xf0, bl sprite_stage 0xf4, bl token_from_ptr 0xf8,
str w1 0xfc; draw_sprite 0x12e250: 0xdc/e0/e4/e8/ec) proves the stage helper receives a zero-extended
u32 token (`0x2000xxxx`) as `const void*`; `gu_compat.c:315` then `memcpy` dereferences it.
Build logs show the demoted `-Wint-conversion` warning at main_10DC0.c:127,185; focused
`-Werror=int-conversion` probe rc=1/4 errors at both lines. Caller audit: main_10DC0.c:127,185
linked; `overlay2_7A0DA0.c:2385` and `sssv/ui_main_menu.c:1340` carry the same wrapper but are absent
from the linked prod ELF/map (overlay2 OFF), left unchanged under the narrow-fix scope.

**Fix and host proof.** `stage_game_sources.py` stages `main_10DC0.c` with only those two outer
`OS_K0_TO_PHYSICAL` wrappers removed (live descriptor to `sssvnx_sprite_stage`, stable copy pointer
encoded in w1), using per-function brace-depth exact-match checks plus no-`OS_K0_TO_PHYSICAL` and
exact-two-`gSPSprite2DBase` guards; `manifest.code_files` and CMake mandatory staged-source list
include it; global conversions unchanged. TDD RED `5c0c7ef` (`sprite2d_path_test` 207/2) -> GREEN
`45c22ae` (220/0), hardening `0119d6d`. The test compiles actual staged `main_10DC0.c` with production
header, real `gfx_token.c` registry and real `gu_compat.c` snapshot (renamed impl) behind a guarded
pointer-identity spy (no token dereference); verifies 64-bit pointers, packet/usedSprites increments,
w1 token resolution to a distinct snapshot, overwrite stability, and the isolated 320x240 RGBA16
stride-320/scale-1024/no-flip/scissor(8,8)-(312,232) 38-band fixture. Fresh prod
`out/native/build-m04a-sprite-prod` (`m04a-sprite-prod-20261215`, NRO
`3EEC125E46D78DCE78C0572D0D39518155AB5F1BBB34F0B278AF227EC8F603C4` 12,337,208 B, ELF
`660992EF...C593`, map `69C39285...18EA9`, build log `F1602009...5D61`; isolation only, UAM audit
PASS slots 0x6b6820/0x6b6840, link 14,577,444, artifact PASS relr 804/30,893, `nm -u` 0) and fresh
separate stage diag `out/native/build-m04a-sprite-diag` (`m04a-sprite-diag-20261215`, separate
`out/native/staged/sssv-diag`, NRO `B4507FF4F7543026CBA4CD295953716A5E28264B498EE541AEC02033005CC4DE`
12,357,688 B, ELF `8DDC100C...7766`, map `72A8A560...B4C`, build log `F431D6EA...EDA6`; trace
present, UAM audit PASS slots 0x6b9c60/0x6b9c80, link 14,606,046, artifact PASS relr 805/30,978,
`nm -u` 0); each compiles main_10DC0.c once from its respective stage with no main_10DC0 warnings.
Staged source hash `DE126D99BA25AEBBDD7E76129BCCE2DCABDF8408CBB97283FC2B62EDE1C25296` identical for
both.

**Hardware run (one bounded production launch, no restart).** `ready --no-reboot --timeout 180` at
11:33:43Z: ok=true, canTransfer=true, state=sphaira-visible, restartAuthorized=false, uptime 75,262 s.
One unchanged prod launch `nxlink-20261215-113348-ci5k` (remote
`/switch/sssvnx-hil/sssvnx-native-sprite.nro`, on-card SHA matched, args
`--seconds=60 --stall-seconds=30`, `--log-path /switch/sssvnx-game/native-diag.log`, timeout 90 s,
`--no-restore`, no input/ROM/save transfer): elapsed 9,827.52 ms, nxlink exit 0, `timedOut=false`,
`processLeaked=false`, `inputCleared=true`, verdict FAIL `overlay2-not-linked`, app teardown marker
`SSSV_NATIVE_APP_EXIT status=clean`, no crash/fatal/timeout. Live stdout 44,720 B SHA
`448CD74DCDF111C6ED77FD53E84DD65FFE9ACC6CB98952B68BEAD844819CCCAA`, stderr 26 B
`B2CF22C8B53F1D41222A72A5B608ED0EA0157162E85DFFF9698B5A5865607BFC`; fresh `native-diag.log` 3,757 B
SHA `BC341F1D8FDEBDA428B8FBF9C621866522B256665CD3A69C8D87BB783FE95601` ends `VERDICT value=0`
(FAIL, `overlay2-not-linked`); `native-boot.log` retrieved was stale session-19
`688A9D785B5904CB2290807A8D78E9619DC8D28415A61A64EAA4E389AF964828` because production early-boot
diagnostic is OFF. Ordered markers: language=2/messages=20, region=US, controller connected=0x0F,
overlay1 frame, first 8 logged `GFX_TASK` seq 1..8 all 208 B/28 packets/sprite_draws=0; 0
`GFX_TRANSLATE_FAIL`; first `GFX_SPRITE_LIST seq=11 draws=1 rects=38 arena_peak=784`; 238
`GFX_SPRITE_LIST` (seq 11..248) and 238 `GFX_SPRITE_PRESENTED` (frame 11..248, job seq 10..247,
draws=1 rects=38 arena_peak=784); `GFX_REPORT accepted=262 translated=262 executed=262 presented=262
dropped=0 rejected=0 frames=262 sprite_frames=238 sprite_draws=238 sprite_rects=9044 rects_max=38
arena_peak=784`; `TOKENS dynamic=9 static=60 symbols=267 big_endian=3 next=0x20090000
low_pointers=0`; 11 `ImportTexture` warnings (cannot establish frame count); overlay load=0 after the
238 sprite frames (counter skipped >260 to 761 and title transitioned) -> `failed=2
first=overlay2-not-linked`, no 10 s PROGRESS because process exited before cadence. Visible content
NOT OBSERVED: no in-run capture; returned presentation is not pixel proof; no title/frame visible
claim.

**Cleanup and final state.** Post-run read-only status uptime 75,296 s; crashes/fatals newest mtime
1796973392 unchanged. Non-restarting `netloader --restore` (`recovery-20261215-113423-cjgx`) failed
closed `state=screen-unverified` after HOME/active/dialog/home steps, `inputCleared=true`,
`restartAuthorized=false`, uptime 75,301 s; later read-only screenshot guard observed Sphaira netloader
active; final non-restarting `ready --no-reboot` (`recovery-20261215-113528-0dhb`) returned ok=true,
canTransfer=true, state=sphaira-visible, screenshot `F95BDB8574C2DA9A51F37672169349A00100799A46F1520971F85212CD0ECB76`,
restartAuthorized=false, uptime 75,367 s. Final status uptime 75,382 s, battery 78%, FW 22.5.0/AMS
1.12.2/sys-autopilot 1.6.0; lock absent, port 28771 free, nxlink gone; uptime continuous
75,262->75,382 s, no restart; isolated `/switch/sssvnx-hil/` cwd kept saves untouched (R48 open).
First missing observation: visible/pixel content of the presented title sprite (then N04 overlay-2
linkage for title transition/game entry). Next experiment: one bounded run of unchanged production
artifact with a named-owner panel observation of the title-sprite window; prediction visibly
non-uniform 320x240 title sprite during the 238 sprite frames (seq 11..248); falsified by a valid
observation/capture showing uniform black or absent title sprite despite presented frames; visible
content remains NOT OBSERVED until proven.

## 24. Session 33 - S31 observer snapshot recovered; overlay2 frame-562 localization; observer status report (2026-12-16)

After verified non-restarting `close-app --sssv-frame`
(`recovery-20261216-121837-jqd8`, `state=closed`, `screen=home`,
`inputCleared=true`, no restart), the approved Session-31 logs were read under
`hil.device_lock` in fresh dir `out/native/evidence/session33/attempt-1/`.
`native-snapshot.log` (first read) is 62,776 B SHA
`AFF0AA4EF9D2E3125EEC615FC23383500FAF1225387C6BFB7E24D9069CEB5B68` with exact
`SSSV-SNAP v1` / `BUILD=m04a-snapdiag-20261216-s31` /
`RUN=nxlink-20261216-104025-bjdi` / `PATH=/switch/sssvnx-game/native-snapshot.log`,
68 complete records (lines 5-72), 0 partial tail bytes, 27,222 ms span; caps
512 records / 262,144 bytes were not reached and no `stalled=1` or `stopped=1`
record exists. `native-diag.log` (second read) is 5,337 B SHA
`12AE580FBCD2673DABB5E94F90F9F73CF588E2FBE40057BD259B75D7AAD9F5DF` with exact
`SSSV-DIAG v1` S31 identity, 91 records `#0..#90`, ending
`OVERLAY2_GFX_PRESENT_SEQ=268`. The offline reader `--self-test`, `--run-dir`
and `--snapshot` all exited 0. Session-32's initial 404s were stat failures;
both startup store and observer file existed once the foreground closed.

Lines 68-72 show presentation flat at 822 (`sched_ok=822`, `sched_fail=0`)
while `main.sleep/enter` advances pgen 161,742->164,913 and loop
2,114->2,274; gfxw/schedw froze at tick 158522598818854/158522598824635,
guestf at tick 158522627450885 (frame 562, `v=[1,0,562,36,2,0,0,0,0,0,0,10,8]`)
and guestc at tick 158522610719322 (loop 2299, overlay_state=2, overlay_id=0,
c0426=0, c042a=0, input_mode=0 USER). Level 36 is DMA_INTRO; there is no
`gOverlayState=3`, no 3->5 transition and no `load_overlay(1)`. The observer
file ends at line 72 tick 158524354334687 without a stalled/stopped record
(not a cap); its stop cause is unresolved. The narrowest supported interval
is inside `func_80294E50_6A6500` frame 562 between the entry hook (staged
`overlay2_6A6500.c:46`; pinned `src.us/overlay2_6A6500.c:28`) and the next
hook (pinned 329/341/359 event 1 or frame end). No deko3d wait appears; the
last valid shader is not causal (`S30` printed `PROGRESS 30` afterwards).

Commits `9f998ed` + `e080328` implement the host-tested observer status report:
coherent lock-free `SssvSnapStatus` with raw store `first_failure_rc/op`,
final-flush rc captured at close, record/close counts, join timeout/busy
refusal, prompt first-record publication and main change-only
`SSSV_NATIVE_SNAPSHOT_STATUS` lines at a bounded 500 ms startup observation,
10 s progress and shutdown. Observer code still writes no stdout/startup_diag
and adds no socket/mutex/heap/per-frame I/O. Host evidence:
`native_snapshot_test` 114/0 (MSVC + WSL GCC ASan/UBSan), new adapter/status
test 86/0, contract 7/7, native Python 139 OK, supplied probe 13/13 before and
after, target syntax-only diag/OFF rc 0. Not deployed; no new target run.

## Session 42 (2026-12-17) - standalone launch, normal-mode exit and trademark fade diagnostics

Session 42 added durable/live launch-mode and exit semantics diagnostics:
`SSSV_NATIVE_MODE mode=normal|bounded|invalid seconds=... stall_seconds=...
run_id=...`, `SSSV_NATIVE_ARGS reject=<stable token>` (invalid path skips LUS),
`SSSV_NATIVE_EXIT_REQUEST reason=user-exit|platform-exit`, and verdict reasons
`ok` (bounded deadline), `user-exit`/`platform-exit` (normal), or failure tokens
(`run-ended-early`, `unexpected-deadline`, `run-ended-without-exit`). Strict
`native_args` parsing replaces the old permissive/default-5 s behavior; invalid
arguments clear every parsed field; diagnostic RUN identity uses the same
pre-main parser as the durable header. Native normal mode has no deadline/stall
window; bounded mode preserves the 60..600 HIL window and hard stall FAIL.
Host verification: native_args 386/0, native_exit 75/0, run_verdict 82/0,
startup_diag 93/0, native Python 191 OK, HIL 178 OK; fade host reference
`out/native/evidence/session42/trademark-fade-reference.json`; hardware manual/
bounded/fade/BANK SELECT evidence under
`out/native/evidence/session42/hardware-run-summary.md` and `launch-matrix.md`.
Residual risks R66-R69 and review dispositions in `reviews.md`.
