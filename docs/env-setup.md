# Environment setup — Windows build host

- **Status:** M0-7 / M0-8 record; §1 and §6 updated at M01 (2026-12-10)
- **Date:** 2026-12-10

Target: a Windows host that can build both the desktop baseline and the Switch `.nro` from the same tree. The build tree stays inside OneDrive by decision D-1, with the R8 mitigations.

---

## 1. Current machine state (verified 2026-12-10)

| Tool | State |
|---|---|
| Git | ✅ `2.56.1.windows.2` |
| Git LFS | ✅ `3.8.1` |
| CMake | ⚠️ Windows CMake not installed; MSYS2 carries 4.5.1 inside `C:\devkitPro` |
| Ninja | ❌ **not installed** |
| MSYS2 | ✅ bundled with devkitPro at `C:\devkitPro\msys2` |
| devkitPro / devkitA64 | ✅ installed 2026-12-10 — GCC 16.1.0 |
| libdragon MIPS toolchain | ❌ **not installed** |

§6 is now a verified record for the Switch toolchain; the remaining sections are still install plans.

---

## 2. Work tree location (M0-8) — ⚠️ SUPERSEDED by D-1

> **This section is historical.** The owner chose to keep the build tree **inside OneDrive** (decision D-1, accepted as risk R8 in [RISKS.md](RISKS.md)). The recommendation below — a tree at `C:\dev\SSSVRecomp-NX` — was **not** adopted. Read it for the hazards, not for the plan.
>
> The hazards still apply under D-1: OneDrive can upload `RecompiledFuncs/` or `patches.bin` (a licensing breach, not a nuisance), path length grows, and build I/O is slower. R8's mitigations are procedural habits, not safeguards.

**Do not build in `C:\Users\laris\OneDrive\Dokumente\SSSV`.**

Three concrete reasons:

1. **OneDrive sync churn.** Codegen writes thousands of generated files. Sync will fight the build, upload ROM-derived artifacts to cloud storage (a licensing problem — see [licensing/position.md](licensing/position.md) §3), and can lock files mid-write.
2. **Path length.** The recompiler emits deeply nested paths. Windows `MAX_PATH` failures are common with tools that still use the ANSI API, and OneDrive adds prefix length.
3. **Build I/O.** Object and intermediate files on a sync provider are measurably slower.

**Recommended:** `C:\dev\SSSVRecomp-NX` on a local NTFS volume, excluded from any sync or backup tool that might upload generated code.

The current documentation tree may stay where it is — it contains no ROM-derived content. Only the build tree must move.

---

## 3. CMake + Ninja

```powershell
winget install --id Kitware.CMake -e
winget install --id Ninja-build.Ninja -e
```

Verify in a **new** shell (PATH changes need a fresh process):

```powershell
cmake --version    # expect >= 3.24
ninja --version
```

If `winget` is unavailable, use the MSI from cmake.org and the Ninja release zip, placing `ninja.exe` somewhere on `PATH`.

---

## 4. MSYS2

> **Note (2026-12-10):** the devkitPro installer (D1) already provides a customised MSYS2 at `C:\devkitPro\msys2`, and that is the shell M01 uses. **Do not install a second MSYS2 for Switch work.** Whether M02's libdragon MIPS toolchain needs its own MSYS2 is unverified — resolve it at M02, before installing anything here.

Required for the MIPS cross-toolchain and for POSIX-y build steps.

```powershell
winget install --id MSYS2.MSYS2 -e
```

Then, in the **MSYS2 UCRT64** shell:

```bash
pacman -Syu          # may require closing and reopening the shell
pacman -S --needed base-devel git make
```

Verify:

```bash
gcc --version
make --version
```

---

## 5. Visual Studio Build Tools

Needed for the desktop baseline (MSVC) and for DXC.

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools -e `
  --override "--quiet --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```

Verify: `cl` is on `PATH` inside a **Developer PowerShell** prompt.

---

## 6. devkitPro / devkitA64

Installs the AArch64 GCC, `libnx`, `deko3d`, `elf2nro`, `nacptool`, `nxlink`.

> **M01 scope (2026-12-10):** `switch-dev` + `switch-tools` only. `switch-deko3d` is not a separate package — `deko3d` ships inside the `switch-dev` group and is therefore already installed. The verified Windows install route, commands and the seven acceptance checks are recorded in [milestones/M01-toolchain-smoke.md](milestones/M01-toolchain-smoke.md) §T03 — use that, do not duplicate it here.
>
> **Tool names (2026-12-10):** use `pacman` inside the devkitPro MSYS shell — there is no `dkp-pacman` wrapper in this install. Use `elf2nro`, not the retired `nx_create_nro`. The installer's machine-PATH entry was removed; run tools from the devkitPro MSYS shell or by absolute path under `C:\devkitPro`.

1. Install devkitPro 3.0.3 from the official installer. It bundles a customised MSYS2 with devkitPro pacman at `C:\devkitPro\msys2`.
2. The installer sets machine `DEVKITPRO=/opt/devkitpro` (an MSYS path) plus `DEVKITARM`/`DEVKITPPC`, and prepends `C:\devkitPro\msys2\usr\bin` to the machine PATH. M01 **removed that PATH entry** so global `make`/`link` are not shadowed (see `milestones/M01-toolchain-smoke.md`, T03 deviation 2). `DEVKITA64` is not set by any official component and is not needed — `devkitA64/base_tools` injects `$DEVKITPRO/devkitA64/bin` into the build PATH.
3. Install packages from the devkitPro MSYS shell:

```bash
pacman -Syu --noconfirm
pacman -S --needed switch-dev switch-tools
```

`deko3d`, `uam`, `switch-cmake` and `switch-examples` arrive as `switch-dev` group members; there is no separate `switch-deko3d` package.

Optional — **only if a Strategy-A diagnostic build is attempted**:

```bash
pacman -S --needed switch-sdl2 switch-mesa
# expected: switch-sdl2 2.28.5, switch-mesa 20.1.0
```

Record the exact installed set:

```bash
pacman -Q | sort > dkp-packages.txt
```

The 2026-12-10 archive (173 packages) is reflected in [deps.lock.md](deps.lock.md) §4.

> `switch-mesa` is **not** on the critical path for Strategy B. Installing it is harmless but not required, and its 20.1.0 version is old enough that it should never become a dependency by accident.

---

## 7. libdragon MIPS64 toolchain

Required to compile `patches/*.c` to `patches/patches.elf`. This is **not** devkitPro — devkitPro's MIPS toolchain targets the wrong ABI.

1. Install libdragon's `gcc-toolchain-mips64` build for the host per its documentation.
2. Put its `bin/` on `PATH` (the top-level `tools/bin` directory of the libdragon toolchain install).

Verify the ABI the patches require actually works:

```bash
mips64-elf-gcc --version
echo 'int main(void){return 0;}' > /tmp/t.c
mips64-elf-gcc -mabi=32 -mips3 -fno-pic -ffreestanding -march=vr4300 -G0 -mno-abicalls -mlong-calls -c /tmp/t.c -o /tmp/t.o
```

If that compiles, the toolchain matches `patches/Makefile`.

---

## 8. N64Recomp

```bash
git clone https://github.com/N64Recomp/N64Recomp.git
cd N64Recomp
git checkout 81213c1831fab2521a6a5459c67b63437d67e253
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Add the resulting binary directory to `PATH`. Verify `N64Recomp` and `RSPRecomp` both run.

---

## 9. uam / shader tooling (Strategy B)

| Tool | Purpose |
|---|---|
| DXC | HLSL → SPIR-V |
| SPIRV-Cross | SPIR-V → GLSL |
| `uam` | GLSL → DKSH |
| deko3d headers | pipeline wiring |

exact versions are pinned once [shader-variants.md](renderer/shader-variants.md) Step 4 proves the chain. Do not guess at versions before that measurement.

---

## 10. Verification checklist

Run in a fresh shell and record output.

- [ ] `git --version`
- [ ] `cmake --version` ≥ 3.24
- [ ] `ninja --version`
- [ ] `cl` available (Developer PowerShell)
- [ ] `mips64-elf-gcc --version`
- [ ] `mips64-elf-gcc` compiles the ABI test in §7
- [ ] `N64Recomp` runs
- [ ] `RSPRecomp` runs
- [ ] `aarch64-none-elf-gcc --version` (devkitA64; use the absolute path or a devkitPro MSYS build shell)
- [ ] `elf2nro` prints usage (`nx_create_nro` is retired)
- [ ] `pacman -Q` archived to `dkp-packages.txt`
- [ ] Disk space ≥ 20 GB free on the install/build volume (guardrail, D-5 — the 30 GB target is retired)
- [ ] Build tree inside OneDrive per D-1, with the R8 mitigations applied; ROM-derived directories excluded from sync

---

## 11. Open items

- [ ] Resolve every `VERIFY` marker in [baseline-desktop.md](baseline-desktop.md) using the installed toolchain
- [ ] Pin the shader tool versions after the M0-6 Step 4 proof
- [ ] Confirm whether `SSSV_Recomp` requires Git LFS objects
- [ ] Record the exact libdragon toolchain release used
