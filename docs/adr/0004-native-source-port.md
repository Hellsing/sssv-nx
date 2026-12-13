# ADR 0004 - Native source port as the production route

- **Status:** **ACCEPTED - ROUTE (owner directive, 2026-12-13).** The owner
  directed: *"Migrate the existing Hellsing/sssv-nx project from the Recompile
  to a native source port. Implement the change in this repository. Make the
  regular SSSV-NX game build and launch path compile the original game C from
  mkst/sssv directly for ARM64 Horizon OS and use MintCarasique/libultraship-nx
  for every platform and rendering responsibility it correctly supports on
  Switch."* This ADR records that decision. It does not accept any milestone
  result; the migration is in progress.
- **Date:** 2026-12-13
- **Deciders:** project owner
- **Supersedes, route-only:** decision **D-18** ("stay on static
  recompilation") and the **Foundation** and **Graphics host** route rows of
  [ADR 0001](0001-target-architecture.md). ADR 0001's decision text, context
  and alternatives are not rewritten. [ADR 0002](0002-plume-interface-strategy.md)
  and [ADR 0003A](0003a-rt64-vulkan-route.md) remain valid records for the
  frozen Recompile artifact; they no longer describe the production path.
- **Related:** [deps.lock.md](../deps.lock.md) §10 · [licensing position](../licensing/position.md) §9 ·
  [M04A milestone](../milestones/M04A-native-source-route.md) ·
  [migration record](../m04a/native-source-route.md) ·
  [legacy M04 record](../milestones/M04-runtime-bringup.md)

---

## Context

M03 and M04 built a working static-recompilation port: the pinned
`Cellenseres/SSSV_Recomp` output linked against `N64ModernRuntime`, RT64, plume
and the NVK driver, reached the title screen, entered Level 1 and was accepted
for M03 (`7D754719...`). M04 then measured the limits of that foundation:

- the frame-ownership wrap is **guest code**: `func_8012A400` lives in
  generated code, and the verified correction cannot be carried in this
  repository (D-72);
- rendering performance is dominated by recompiled graphics-task handling and
  the RT64/plume/NVK path, with specialized shaders effectively unavailable
  (D-65/D-70);
- the Recompile route cannot compile "the original game C": it executes
  generated code derived from the ROM.

The owner directed a change of foundation. Two facts make the new route
reachable now that were not established earlier:

1. **The game code is small enough to compile natively.** The pinned
   `mkst/sssv` checkout has 785 C files, but only **146 are game code**. 637 are
   generated data segments and 2 are AL audio consumers. A compile sweep on the
   production toolchain shows **144 of the 146 code files compile for AArch64
   Horizon OS** with a single fixed-width `PR/ultratypes.h` shim and the
   decomp's own SDK headers (record §3).
2. **A maintained Switch host exists.** `MintCarasique/libultraship-nx` is an
   MIT-licensed Switch fork of libultraship with a native deko3d Fast3D backend,
   ControlDeck, config/CVars, audio, ImGui, uam-based shader compilation and a
   DKSH cache. `Shipwright-NX` is the pinned integration reference for its
   build, startup and teardown on Horizon.

The two remaining code files fail on 32-bit pointer-in-integer storage, which is
exactly the address-model work the route has to solve anyway (record §3.3).

## Decision

1. **The regular `SSSV-NX` game build and launch path is the native source
   route.** It compiles the original game C from the pinned `mkst/sssv`
   checkout for AArch64 Horizon OS. The Recompile artifact is retained as a
   frozen, reproducible reference; it is not the default build.
2. **Pins:** `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`
   (compared against the previous reference `e02cd903909083ad03d18253f7c7c4b37f4b7e4d`)
   and `MintCarasique/libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`.
   `Shipwright-NX` `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac` is the build/startup
   integration reference. `BM64Switch` `41ae3937...` is the display-list and
   GPU-framebuffer reference. Both are references, not dependencies.
3. **libultraship-nx owns the platform surface on Switch:** `Ship::Context`,
   Horizon lifecycle and window, Fast3D on the deko3d backend, ControlDeck,
   native PCM output, Config and CVars, the uam shader compiler and DKSH cache,
   file APIs, ImGui, and `ResourceManager` where its loading contract fits the
   game's assets. Each binding and each demonstrated gap is recorded in the
   migration record.
4. **Boundaries that do not change:**
   - the decomp checkout is **out-of-tree**, pinned and hash-verified at
     configure time; the repository carries only original platform, compat and
     build code;
   - ROM data, extracted assets, generated data segments, saves and builds stay
     local and gitignored;
   - the public-source scope of D-14 is unchanged;
   - no GLideN64, no binary release, no push.
5. **Legacy evidence stays valid for its own artifact.** M03 acceptance and the
   M04 records (title transition, input, performance, transition trace) are not
   withdrawn. They describe the Recompile artifact. They do **not** transfer to
   the native route, which needs its own acceptance evidence.
6. **The Recompile checkpoint is frozen, not deleted.** The pinned generated
   code, patch set, NRO/ELF/map identities and both frozen evidence sets under
   `out/frozen/m04-sp-trace-20261213/` and `out/frozen/m04-sp-drain-20261213/`
   remain the regression oracle for the frame-ownership design (D-72).

## Consequences

- `switch/CMakeLists.txt` gains `SSSVNX_BUILD_NATIVE` (default **ON**) and the
  legacy target is explicitly `SSSVNX_BUILD_GAME` (default **OFF**).
- A second toolchain file states `CMAKE_SYSTEM_NAME NintendoSwitch`. The
  previous `Generic` identity is kept only for the legacy target.
- A link-map guard (`switch/native/tools/audit_link.py`) fails the build if the
  native executable contains Recompile, RT64, plume, NVK or MIPS-libultra code.
- N64ModernRuntime, RT64, plume and NVK remain build inputs of the **legacy**
  target only. ADR 0003A/0003B are frozen with it.
- New milestone **M04A** (native source route) carries N01-N08. M04 stays
  `ACTIVE` for the legacy artifact and its open freeze; it does not gate the
  migration.
- The audio synthesis half of libaudio is only present as a MIPS
  `libultra_rom.a` in the pinned checkout. The native route needs its own
  source-backed synthesis layer for the original sequencer; this is recorded as
  a work item, not solved by a flag.
- **Owner gate:** libultraship-nx's Switch build requires `switch-sdl2`, which
  is not installed on this host. Installing devkitPro packages is an
  approval-gated action. The full platform target is blocked on that
  authorization; the game library and platform bring-up build without it.

## Alternatives considered

| Alternative | Rejected because |
|---|---|
| Stay on Recompile and land a guest patch for `func_8012A400` | Requires carrying generated game code (D-72); the owner directed the migration instead |
| Keep `N64ModernRuntime` and add a libultraship `RendererContext` (the BM64Switch pattern) | Still executes generated code; does not satisfy "compile the original game C" |
| Use `ThreeToucansInATrenchcoat/SpaceStationSiliconValley-PCPort` as the base | It is a fork of `SSSV_Recomp` (recompilation), not a source port; it carries no root licence, so it stays a behavior reference only |
| Port `mkst/sssv` to a desktop-first engine and bring Switch up later | The production target is Horizon OS; a second renderer/host would be an unvalidated duplicate platform |
| Rewrite the game logic against libultraship instead of compiling it | Outside the directive, and it discards the original behavior the project exists to preserve |

## Revisit triggers

1. The address-model work shows the original game cannot be hosted without
   rewriting pointer-bearing structs (not just their storage width).
2. libultraship-nx's deko3d Fast3D cannot consume SSSV's F3DEX command stream
   without a semantic change to the game's display lists.
3. The original audio synthesis cannot be sourced under a compatible licence.
4. The Switch build's memory or frame-time budget is not reachable on retail
   clocks.
