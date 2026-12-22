# Project — scope, non-goals, constraints

## Goal

Produce a native Nintendo Switch `.nro` that runs *Space Station Silicon Valley* (N64, US 1.0)
from the original game C compiled for ARM64 Horizon OS (ADR 0004), hosted on
the `Hellsing/libultraship-nx` SDK fork (descended from `MintCarasique/libultraship-nx`) with Fast3D/deko3d presentation. The user supplies their own US
1.0 ROM at runtime. No game code or ROM-derived data is committed in this tree.

## In scope

- The `switch/native/` build root: staged compilation of the pinned `mkst/sssv` source and the
  pinned `Hellsing/libultraship-nx` SDK fork, plus the native platform/compat layer under
  `switch/native/src` and `switch/native/compat`.
- Entrypoint/lifecycle, guest threads and scheduler, input, ROM loading/verification, save
  handling, rendering submission and durable diagnostics on Horizon OS.
- F3DEX and Sprite2D translation to the production graphics path, scene observation and
  deterministic artifact/build audits.
- The curated optional Mods menu (startup/title/detail/fast-forward and validated HD texture
  categories), with validated user-supplied HD packs under `/switch/sssv-game/Textures/` and
  strict stock fallback when absent/invalid.
- Save compatibility where practical, with the native save kept separate from legacy owner data.
- The frozen legacy Recompile target (`switch/game/`, `switch/experiments/`, `tools/m02-m04/`)
  only as an ADR-0004 regression oracle and evidence record; it is not the production route.

## Non-goals

| Not this | Why it matters |
|---|---|
| An emulator or RetroArch core | Defeats the purpose; different performance profile |
| A Linux/Android port | Different OS surface entirely |
| A new recompilation framework or rewrite of the game | Production route compiles the original game C; legacy recompile output is frozen |
| Anything requiring a proprietary SDK | Constraint from the brief |
| Arbitrary external mods (`.rtz`, sljit JIT, arbitrary code/shader packs) | Requires runtime codegen/RT64-specific hooks; unsupported on Horizon. The curated built-in Mods rows and validated data-only HD texture packs are supported; PC-specific general fixes/pack transforms are not claimed complete (see `docs/m04a/pcport-build-7.2-audit.md`) |
| Distribution outside the scoped native releases | Public source under D-14; the only authorized binary distributions are the owner-confirmed v1.0.0 GitHub release (`licensing/position.md` §11, 2026-12-20), the v1.0.1 release with the same scope (`licensing/position.md` §12, 2026-12-21) and the v1.1.0 release with the same scope after owner hardware acceptance (`licensing/position.md` §13, 2026-12-22). ROMs, extracted assets, HD artwork and converted texture packs, SDK sources, personal files and the legacy target remain excluded |

## Hard constraints

1. **No ROM in any artifact.** The user supplies their own copy at runtime at
   `sdmc:/switch/sssv-game/rom.z64`.
2. **No GPU API that cannot ship.** GLideN64 is GPL-2.0-only and is excluded from distributed builds.
3. **60 Hz VI cadence is fixed** by the platform/runtime (`ultramodern/src/events.cpp:193` in the
   legacy route). Do not attempt to retune it.
4. **RDRAM is 8 MB** (`librecomp/src/recomp.cpp:523`, `osMemSize = 8*1024*1024`).
5. **No model overrides.** DeepSeek stays the model.
6. **Scoped binary/artifact publication only.** The owner-confirmed clearance of 2026-12-20
   authorizes the public `sssv-nx` v1.0.0 GitHub release from `Hellsing/sssv-nx` (NRO, SD-ready
   ZIP, `THIRD_PARTY_NOTICES.txt`, `SHA256SUMS`; `licensing/position.md` §11); the owner
   authorization of 2026-12-21 extends the same scope to v1.0.1 with updated artwork and
   presentation changes (`licensing/position.md` §12); the owner authorization of 2026-12-22
   extends the same scope to v1.1.0 after owner hardware acceptance of the enhanced HD
   textures/fonts, widescreen, DMA intro, terrain rendering and Mods behavior
   (`licensing/position.md` §13). No other release, binary or ROM-derived artifact may be
   published; pushing source commits to existing remotes is pre-authorized by owner standing
   instruction (2026-12-17).
7. **D-79:** never restart the console without a fresh explicit owner instruction. Automatic
   readiness/recovery/restoration paths fail closed.
8. **One canonical game NRO path:** `/switch/sssv-game/sssv-nx.nro`, overwritten by every test and
   production deployment. ROM, logs and native save live in `/switch/sssv-game/`; legacy owner
   saves are never migrated or deleted automatically.

## Definition of done (project level)

- Full playthrough on retail hardware: all levels, abilities, cutscenes.
- Save/load survives a power cycle.
- Suspend/resume, dock/undock, controller reconnect all clean.
- Performance documented with real frame-time data, not impressions.
- Every milestone gate has human-executed hardware evidence attached.
- Owner-confirmed clearance and complete third-party notices on file before any artifact leaves
  the machine; no legal clearance beyond the scoped v1.0.0/v1.0.1/v1.1.0 decisions is claimed.

## Architecture summary

```
libnx entry (switch/native/src/native_main.cpp + platform_switch.c)
  ├── sssvnx_paths.h : /switch/sssv-game/ (NRO, ROM, logs, native save)
  ├── compat layer : scheduler, input, ROM loader, F3DEX/Sprite2D → Fast3D
  ├── staged game  : pinned mkst/sssv C compiled for AArch64
  └── libultraship-nx
        ├── Fast3D → deko3d (Horizon presentation)
        ├── ControlDeck / input / audio / config
        └── durable diagnostics (native-diag.log, native-boot.log, native-snapshot.log)
```

The frozen legacy route used N64ModernRuntime/recompiled code and RT64 HLE through
`plume`/`plume_deko3d`; it is retained only for the N06 regression oracle and historical evidence.
See `docs/adr/0004-native-source-port.md` and `docs/m04a/native-source-route.md`.

## Key facts quick reference

| Fact | Value |
|---|---|
| ROM hash (XXH3-64) | `912a068aadb0d0c5` |
| Internal name | `SILICON VALLEY` |
| Game id | `sssv.n64.us.1.0` |
| Save type | `Eep4k` |
| RDRAM | 8 MB |
| VI rate | 60 Hz, fixed |
| Native game pin | `mkst/sssv` `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` (PR #170) |
| Native host pin | `Hellsing/libultraship-nx` `switch` fork at exact pin in `switch/native/pins.cmake` (`7ec3ebdde486037a7c5e8429ad6c47e37f6a8279`; upstream base `90af8e5`) |
| Legacy upstream pin | `a4dbfe4` |
| Legacy RT64 pin | `9166076` (Cellenseres fork, **not** upstream; frozen) |
