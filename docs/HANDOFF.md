# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `ACTIVE`**. **HIL is OPERATIONAL.**
**V01/V02 PASS** (driver + presentation), **V03/V04 PASS** (RT64 descriptor
feasibility and genuine shader execution), **V05 measured**. All on **Option P**
(NVK 25.0.7) on the physical console, FW 22.5.0 / Atmosphère 1.12.2.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`.

## The one thing to know

**RT64's declared Vulkan layouts and its real shaders execute on NVK.** The
66-range common set with 18 immutable samplers, the 21-range RSP set, the
8,192-entry variable texture set, and a 4-set raster pipeline binding 2×8,192
sampled images all create and run. The raster fixture produces exactly the
colour derived from its zero specialisation state, `(0,0,0,7)`, with
`(255,255,255,255)` in the coverage target.

**ADR 0003 is still proposed, not accepted.** deko3d's G1/G2/G3 are untouched.
Option P is a probe, not a production dependency.

## What changed

1. **New probe:** `switch/experiments/rt64-vk/` — V03/V04/V05 in one NRO, 12,337,208 B,
   SHA-256 `0C95B58A…18C57C9E` (run 2) and `D97F9838…65C35C7` (run 1).
2. **Results:** `docs/m03/t05/v03-v04-hardware-results.md` — 90 checks, 0 failures,
   twice. Raw logs in `out/hil/evidence/20261211-rt64-vk/`.
3. **Two driver-relevant findings:**
   - Pipeline creation dominates: **569.68 ms** for the largest raster pipeline,
     against **0.060 ms** submit+fence and **5.6 µs** per dispatch. There is no
     `VkPipelineCache` in the backend, so every process run recompiles every
     pipeline. A pipeline cache is required for usable first-frame behaviour.
   - **Teardown ordering defect:** destroying a descriptor pool before the
     buffers it referenced, then freeing them, hangs NVK. Destroy resources
     before the pool.
4. **HIL:** NXLink launch works (`nxlink -s` through Sphaira's receiver) — no
   controller navigation needed. `sssvnx-rt64-vk` is an allowed write path and
   `/rt64-vk.log` an allowed read.
5. Three probe defects were found and fixed (immutable-sampler indexing, one
   image-info for 8192 descriptors, an SPIR-V opcode decode). Both hangs were
   probe bugs, not driver bugs; the third hang is the teardown ordering above.

## What is not done

- **ADR 0003** — proposed, not accepted.
- **Descriptor-array dynamic indexing at draw time** — NOT TESTED; the all-zero
  spec-constant raster state never samples the 8,192-entry array.
- **Runtime raster specialisation** — the blobs carry `SpecId` 0–4 and are
  specializable; only the compiled default state was executed.
- **Full F3DEX/S2D/S2DEX rendering** — not inferred from these fixtures.
- **T06** (full stub link) and **M04** — not started.

## Immediate next action

Owner reviews `docs/m03/t05/v03-v04-hardware-results.md` and decides whether to
accept ADR 0003 with Option P as the experimental production candidate, or to
require a driver provenance/licensing review first.

## Non-negotiables

- Do not publish NROs, driver binaries, ROM data, console addresses or tokens.
- Do not update CFW, firmware or bootloader. Do not add boot-affecting
  sysmodules without the serialized process.
- Do not push. Local commits only.
- Option P is a probe until ADR 0003 is accepted.
- Public **source** only (D-14); `out/` is gitignored.

## Recovery if a probe hangs

`HOME` → `X` (Software beenden) → `A` (Beenden). That closes the stuck applet
without rebooting; Sphaira stays installed and the console stays healthy. Do not
power-cycle.
