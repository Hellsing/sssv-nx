# Project — scope, non-goals, constraints

## Goal

Produce a native Nintendo Switch `.nro` that runs *Silicon Valley* (N64, US 1.0) from statically recompiled ARM64 code, reusing the existing `SSSV_Recomp` project's recompilation output, symbol tables, game patches and `N64ModernRuntime`.

## In scope

- A separate `switch/` build root that does not modify upstream's build.
- A platform layer: entrypoint, threads, filesystem, audio, input, crash reporting.
- A renderer backend presenting RT64 through `deko3d`.
- Preservation of S2DEX and RT64-extended GBI rendering semantics.
- Preservation of the `aspMain` RSP audio path.
- Preservation of the upstream trophy-collision patch.
- Save compatibility with the desktop build where practical.

## Non-goals

| Not this | Why it matters |
|---|---|
| An emulator or RetroArch core | Defeats the purpose; different performance profile |
| A Linux/Android port | Different OS surface entirely |
| A new recompilation framework | Reuses `N64Recomp` and `SSSV_Recomp` output |
| A rewrite of the game | The whole point is reusing recompiled code |
| Anything requiring a proprietary SDK | Constraint from the brief |
| Mod support (`.rtz`, sljit JIT) | Requires runtime codegen; unsupported on Horizon. Disabled with a visible message |
| Distribution of any kind | Upstream has no license. See `licensing/position.md` |

## Hard constraints

1. **No ROM in any artifact.** User supplies their own copy at runtime.
2. **No GPU API that cannot ship.** GLideN64 is GPL-2.0-only and is excluded from distributed builds.
3. **60 Hz VI cadence is fixed** by the runtime (`ultramodern/src/events.cpp:193`). Do not attempt to retune it.
4. **SSSV issues no graphics RSP tasks.** Only `M_AUDTASK` is mapped (`main.cpp:643–652`); all F3DEX/S2DEX display lists are interpreted by RT64's GBI HLE. Consequence: there is no microcode task to switch.
5. **RDRAM is 8 MB** (`librecomp/src/recomp.cpp:523`, `osMemSize = 8*1024*1024`).
6. **No model overrides.** DeepSeek stays the model.
7. **No network publication** until the license question is resolved.

## Definition of done (project level)

- Full playthrough on retail hardware: all levels, abilities, cutscenes.
- Save/load survives a power cycle.
- Suspend/resume, dock/undock, controller reconnect all clean.
- Performance documented with real frame-time data, not impressions.
- Every milestone gate has human-executed hardware evidence attached.
- License cleared before any artifact leaves the machine.

## Architecture summary

```
libnx entry (main_switch.cpp)
  ├── nx_fs     : sdmc:/switch/SSSVRecomp/  (ROM, saves, config, logs, cache)
  ├── nx_input  : libnx pad     → ultramodern::input::callbacks_t
  ├── nx_audio  : audout 48kHz  → audio callbacks (keep desktop resampler)
  └── ultramodern
        ├── VI thread (60 Hz)
        ├── gfx thread → RendererContext::send_dl
        │                  └── RT64::Application (F3DEX + S2DEX HLE)
        │                        └── plume → plume_deko3d → deko3d
        └── task thread → aspMain (RSP VU interpreted via sse2neon)
```

The only renderer seam is `ultramodern::renderer::RendererContext`. See `adr/0001-target-architecture.md`.

## Key facts quick reference

| Fact | Value |
|---|---|
| ROM hash | `0x912A068AADB0D0C5` |
| Internal name | `SILICON VALLEY` |
| Game id | `sssv.n64.us.1.0` |
| Save type | `Eep4k` |
| RDRAM | 8 MB |
| VI rate | 60 Hz, fixed |
| Upstream pin | `a4dbfe4` |
| RT64 pin | `9166076` (Cellenseres fork, **not** upstream) |
