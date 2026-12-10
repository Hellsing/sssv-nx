# SSSVRecomp-NX — M0 documentation set

A native Nintendo Switch port of Silicon Valley, built by recompiling the N64 game to ARM64 and reusing `SSSV_Recomp`'s output, symbols, patches and `N64ModernRuntime`.

**This phase is planning only.** No port code exists. No repository has been modified.

---

## Documents

| Document | Task | What it establishes |
|---|---|---|
| [adr/0001-target-architecture.md](adr/0001-target-architecture.md) | M0-1 | The renderer decision: RT64 (`9166076`) on `plume` / `plume_deko3d`, with alternatives and revisit triggers |
| [deps.lock.md](deps.lock.md) | M0-2 | Every pinned commit, the `.gitmodules` correction, and a verification recipe |
| [licensing/position.md](licensing/position.md) | M0-3 | The "no license" finding, the GPL-2/GPL-3 conflict, distribution policy, and the permission request draft |
| [baseline-desktop.md](baseline-desktop.md) | M0-4 | Reproducible desktop build procedure — requires your ROM |
| [renderer/audit.md](renderer/audit.md) | M0-5 | What SSSV needs from a renderer, and how to measure it |
| [renderer/shader-variants.md](renderer/shader-variants.md) | M0-6 | The HLSL→SPIR-V→GLSL→DKSH problem and its go/no-go gate |
| [env-setup.md](env-setup.md) | M0-7, M0-8 | Windows host setup and why the build tree must leave OneDrive |

---

## The three findings that shape the project

1. **`SSSV_Recomp` has no license.** No rights granted. Nothing may be published or distributed until the maintainer replies. M0–M7 can proceed; M8 cannot.
2. **GLideN64 is GPL-2.0-only** and cannot share a binary with the GPL-3.0 runtime. The DK64 and Mega Man 64 Switch ports are therefore themselves undistributable, and are not legal precedent.
3. **`RaceWave46-Switch` contains no source** — it is a README pointing at releases. The reusable deko3d work is the MIT `plume_deko3d` from `sa2-nx`.

## Two corrections to the original brief

- The pinned RT64 is a **fork** (`Cellenseres/rt64` @ `9166076`), five commits ahead of its base and not on upstream `main`. Upstream carries a *different* S2DEX implementation. `.gitmodules` names the wrong repository.
- `RECOMP_FUNC_WEAK` does **not** exist at SSSV's runtime pin (`ca568b6`). DK64 uses a fork that adds it, so the Switch link will hit a patch-override problem that the desktop build masks.

---

## M0 task status

| ID | Task | Artifact | Status |
|---|---|---|---|
| M0-1 | Evidence base / ADR | `adr/0001-target-architecture.md` | ✅ written, **awaiting acceptance** |
| M0-2 | Dependency lock | `deps.lock.md` | ✅ written, **re-run §6 to sign off** |
| M0-3 | License memo | `licensing/position.md` | ✅ written, **permission request not yet sent** |
| M0-4 | Desktop baseline | `baseline-desktop.md` | 📋 procedure ready — **needs your ROM + toolchain** |
| M0-5 | Renderer command audit | `renderer/audit.md` | 📋 procedure ready — **needs a working desktop build** |
| M0-6 | Shader variant enumeration | `renderer/shader-variants.md` | 📋 procedure ready — **not started, 3-day time box** |
| M0-7 | Environment readiness | `env-setup.md` | 📋 plan ready — **CMake and Ninja are not installed** |
| M0-8 | Relocate work tree | `env-setup.md` §2 | 📋 recommended `C:\dev\SSSVRecomp-NX` |

Legend: ✅ done · 📋 documented, needs an external input to complete

---

## M0 exit criteria

- [ ] ADR accepted
- [ ] `deps.lock.md` §6 verification passes and `.gitmodules` repointed in our fork
- [ ] License memo filed; permission request sent; reply recorded
- [ ] Desktop baseline reproduced **with your ROM**
- [ ] S2DEX opcode histogram captured with tagging on and off
- [ ] RT64 shader variant count measured, go/no-go recorded
- [ ] Explicit approval to spend M1

---

## Blocking inputs

| Input | Needed by | Owner |
|---|---|---|
| SSSV US 1.0 ROM (`0x912A068AADB0D0C5`) | M0-4 | you |
| CMake ≥ 3.24, Ninja, MSYS2, devkitPro, libdragon MIPS64 | M0-4 | you |
| Reply from `Cellenseres` on licensing | M8 (not M0–M7) | you + maintainer |
| A physical Switch | M2+ | you |

---

## Non-negotiable constraints

- Not an emulator, not RetroArch, not a Linux/Android port, not a recompilation rewrite.
- No proprietary SDK.
- The `.nro` must never contain ROM data, extracted assets, or ROM-derived artifacts.
- A milestone is not passed because it compiles. M2–M7 each require a named hardware test executed by a human, with logs attached. Everything hardware-side is currently `NOT PERFORMED`.
