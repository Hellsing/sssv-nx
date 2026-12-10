# Desktop baseline — reproducible build procedure

- **Status:** M0-4. **Requires a legitimate SSSV US 1.0 ROM.**
- **Date:** 2026-12-10

Purpose: produce a working **desktop** SSSV_Recomp build from a clean clone, so that (a) the renderer audit can be measured against a known-good reference, and (b) the Switch port has a control to compare against.

> **Why this document is reconstructed, not transcribed.** Upstream `README.md` links to `BUILDING.md`, which does not exist in the tree. The procedure below is assembled from `.github/workflows/validate.yml`, `patches/Makefile`, and `CMakeLists.txt`. Where a detail could not be confirmed from source it is marked **VERIFY**.

---

## 0. Prerequisites

| Requirement | Version | Notes |
|---|---|---|
| Git | any recent | ✅ installed (2.56.1) |
| Git LFS | any recent | ✅ installed (3.8.1) — check whether the repo needs it |
| CMake | ≥ **3.20** | ✅ VS 18 BuildTools bundles `4.3.1-msvc1` (off PATH) |
| Ninja | current | ✅ VS 18 bundles `1.13.2` (off PATH) |
| clang-cl | VS 18 component | ⬜ install approved 2026-12-10; upstream CI's Windows compiler |
| MSYS2 / MinGW-w64 shell | — | **Not needed** for the libdragon win64 prebuilt |
| libdragon `gcc-toolchain-mips64-win64` | prebuilt | Builds `patches/*.c` → `patches.elf`. **Not** devkitPro. SHA-256 pinned in [`deps.lock.md`](deps.lock.md) §4 |
| N64Recomp | `81213c18` | Built from a dedicated clone, MIT |
| Visual Studio Build Tools | VS 18 (MSVC 14.52) | Headers/libs; build with **clang-cl**, not `cl` |
| Your SSSV US 1.0 ROM | — | `.z64`, big-endian, **XXH3-64** `0x912A068AADB0D0C5` |

See [env-setup.md](env-setup.md) for the install steps.

---

## 1. Legal note before you start

The generated directories (`RecompiledFuncs/`, `RecompiledPatches/`, `patches/patches.bin`) are ROM-derived. They stay **out** of version control and **out** of any shared archive. See [licensing/position.md](licensing/position.md) §3.

---

## 2. Clone and pin

```bash
git clone https://github.com/Cellenseres/SSSV_Recomp.git SSSV_Recomp
cd SSSV_Recomp
git checkout a4dbfe40e205bd804c76db62227e94f6d5858a9b
git submodule init
git config submodule.lib/rt64.url https://github.com/Cellenseres/rt64
git submodule update --init --recursive
git remote set-url --push origin no_push
```

**Expected submodule SHAs** (from [deps.lock.md](deps.lock.md) §2):

```
lib/N64ModernRuntime   ca568b6ad79b9029d14077f0c3ffa757727c5559
lib/RecompFrontend     b3b7ebb4ec1a8a763c0191486f1b3329f9499a48
lib/rt64               9166076c81de25c45b6f87eda32c83a4e627d0b2
SSSVRecompSyms         4334fb5bf4e3f1d7ce40cbd0e94f7753c2b9fc93
```

Verify with:

```bash
git submodule status --recursive
```

If `lib/rt64` does not check out as `9166076`, see [deps.lock.md §3](deps.lock.md) — the fork-network fallback may have failed. Clone `Cellenseres/rt64` explicitly and check out the SHA.

---

## 3. Place the ROM

Confirmed: `sssv.us.toml:8` sets `rom_file_path = "sssv.us.z64"` relative to the TOML directory, and `N64Recomp/src/config.cpp` resolves it there. Place the ROM at:

```
<repo>/sssv.us.z64
```

The hash is **XXH3-64**, not SHA-256. Confirm with `xxhsum`:

```powershell
C:\tools\sssv-m02\xxhsum\xxhsum.exe -H3 .\sssv.us.z64
# expect: \XXH3_912a068aadb0d0c5
```

The runtime re-checks the same value in `select_rom` (`librecomp/src/recomp.cpp:360–411`) and stores a normalized copy as `sssv.n64.us.1.0.z64`. The header name at `0x20` reads `Silicon Valley`; it is compared only when the hash fails, so the uppercase constant is not a second gate. **N64Recomp does not normalize byte order** — codegen must receive a real `.z64`, not a renamed `.v64`/`.n64`.

> **CI cannot be reproduced by third parties.** Upstream CI fetches the ROM from the private repo `Cellenseres/SSSV_Recomp_PrivateContent` using a `PRIVATE_CONTENT_TOKEN` secret, and gates external PRs behind an `environment: external` approval. This is a deliberate design choice by the maintainer, not a bug. A local build supplies its own ROM.

---

## 4. Build the MIPS patch toolchain

```bash
# inside MSYS2, from the libdragon toolchain install
export PATH="/opt/libdragon/toolchain/bin:$PATH"
mips64-elf-gcc --version
```

`patches/Makefile` sets the ABI that must not change:

```
-mabi=32 -mips3 -fno-pic -ffreestanding -march=vr4300 -G0 -mno-abicalls -mlong-calls
-D_LANGUAGE_C -DMIPS -DRT64_EXTENDED_OPCODE=0x64
-I lib/rt64/include -I lib/N64ModernRuntime/ultramodern/include
```

`-DRT64_EXTENDED_OPCODE=0x64` is load-bearing: the patches emit RT64-extended GBI. Changing it changes the renderer contract.

---

## 5. Build N64Recomp

Use a **dedicated clone** (e.g. `C:\tools\sssv-m02\n64recomp`), outside the upstream tree:

```bash
git clone https://github.com/N64Recomp/N64Recomp.git
cd N64Recomp
git checkout 81213c1831fab2521a6a5459c67b63437d67e253
# build per its own README (CMake + Ninja + clang-cl)
```

Note the two distinct pins that are easy to confuse:

| Pin | What it is |
|---|---|
| `81213c18` | the **N64Recomp tool** used to generate code — build this one |
| `2b6f0568` | a **nested N64Recomp gitlink inside `N64ModernRuntime`** (`lib/N64ModernRuntime/N64Recomp`), not a submodule of the tool. Never build it |

---

## 6. Generate code (host-only)

From the SSSV_Recomp root. Run these in order; each depends on the previous.

```bash
# 6a. Recompiled game functions  -> RecompiledFuncs/*.c   (gitignored)
N64Recomp sssv.us.toml

# 6b. RSP microcode -> rsp/aspMain.cpp   -- RSPRecomp is MANDATORY, not optional
RSPRecomp aspMain.toml

# 6c. Patches: MIPS ELF -> recompiled C -> embedded binary
make -C patches
```

Facts confirmed from CI:

- `RSPRecomp aspMain.toml` is a required step. `rsp/aspMain.cpp` is checked in, but regenerating it is part of a clean build.
- The patch pipeline is: `patches/*.c` → `mips64-elf-gcc` → `patches/patches.elf` → `N64Recomp patches.toml` → `RecompiledPatches/*.c`, plus `patches/patches.bin` → `file_to_c` → `patches_bin.c`.
- Dead targets exist (`verify_sssv_hook_callsites`, `analyze_sssv_hook_clusters`) referencing a `tools/` directory that is not present. If CMake fails on them, that is expected — exclude those targets rather than inventing the scripts.

---

## 7. Configure and build the desktop app

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

CI defaults for reference:

- `SDL2_VERSION` = `2.30.3`
- macOS builds universal `x86_64;arm64`
- Linux links X11 and Freetype

On Windows, use **clang-cl + Ninja** (upstream CI's tested path), not `cl`. The link graph is:

```
SSSVRecompiled = PatchesLib + RecompiledFuncs + cellenseres_sdk
                 + recompui + recompinput + librecomp + ultramodern
                 + rt64 + nfd + SDL2
```

---

## 8. First run — what to record

| Observation | Where |
|---|---|
| ROM accepted, hash matches | startup log |
| `FEATURE_RT64_TAGGING` default state | config / feature flag inspection |
| RDRAM size reported | startup log — **this resolves open item §8.3** |
| Save file location created | filesystem |
| Window opens, launcher renders | visual |
| Game boots past `recomp_entrypoint` | log |
| Audio device opened, sample rate | log |
| Frame rate at native settings | overlay / log |

---

## 9. Baseline results (fill in)

```
Date:                 
Machine:              
CPU / GPU:            
OS:                   
ROM XXH3-64:
ROM hash check:       PASS / FAIL
Build config:         
Build time:           
Binary size:          
RDRAM size:           
Renderer default:     
First-run result:     
Notes:                
```

Attach: full build log, startup log, one reference screenshot. **Do not commit ROM-derived artifacts.**

---

## 10. Acceptance for M0-4

- [ ] Clean clone builds with the commands above on a second machine, without undocumented steps
- [ ] ROM hash check passes
- [ ] Game boots to a controllable state
- [ ] Logs captured and stored outside the repository
- [ ] Every `VERIFY` marker in this document is resolved to a real value

If a step required improvisation, **edit this document** with the actual command. That is the whole deliverable: a procedure that a second person can follow.
