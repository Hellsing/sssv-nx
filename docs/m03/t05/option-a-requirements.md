# Option A — consolidated prerequisite approval request

Status: **BLOCKED ON APPROVAL.** Source is pinned and inspected; nothing has been installed and no
Mesa build has been attempted. This is the one consolidated request required by the owner
instruction ("If Option A requires Docker, Rust, Meson, Ninja or another unavailable prerequisite,
provide one consolidated approval request with the exact requirements").

## 1. Verified host state (2026-12-11)

| Item | State |
|---|---|
| Source | `C:\tools\sssv-m03\nvk-research\mesa-switch-4a04094` at `4a04094393d9e0521cf30c377086e339767c3a0f` |
| MSYS2 bundled with devkitPro | `C:\devkitPro\msys2` — **173 packages**, repos only `msys`, `dkp-libs`, `dkp-windows` |
| MSYS2 build tools | `meson`, `ninja`, `flex`, `bison`, `python` — **absent** |
| MSYS2 `clang64` host toolchain | directory exists but **empty**; `clang64`/`ucrt64` pacman repositories are **not configured** |
| Host LLVM/Clang | **absent** (no `clang`, no `llvm-config`) |
| Rust | `rustc 1.90.0`, installed target **only** `x86_64-pc-windows-msvc`; `bindgen-cli` and `cbindgen` are **not installed** |
| Switch portlibs | `C:\devkitPro\portlibs\switch` contains only `bin`; **no zlib, expat or zstd** |
| devkitA64 | present (`C:\devkitPro\devkitA64`, GCC 16.1.0) |
| CMake / Ninja | VS 18 BuildTools bundles CMake 4.3.1 and Ninja 1.13.2; usable directly |
| Disk free on C: | **122.8 GB** (measured) |
| Network | GitHub and `pkg.devkitpro.org` reachable |

**Conclusion:** the exact `build-unified.sh` host recipe cannot run on the current machine. Docker is
**not** required, but a complete MSYS2 `clang64` host toolchain and the Switch portlibs are.

## 2. What the pinned build requires (from the repository itself)

`build-unified.sh` requires:

1. An **MSYS2 shell** (`MSYSTEM` set) and `meson`, `ninja`, `python`, `sed`, `git`.
2. A **native Windows x64 host build** of `mesa_clc.exe` and `vtn_bindgen2.exe` using
   `windows_x64_host_cross_file_msys2.txt`: `clang64/bin/clang`, `clang++`, `llvm-ar`,
   `llvm-strip`, `llvm-nm`, `llvm-config`, `pkg-config`, `cmake` — i.e. **LLVM/Clang**.
3. A **cross build** using `switch_cross_file_msys2.txt`: devkitA64 GCC, `flex`, `bison`,
   Rust with `aarch64-unknown-linux-gnu`, `bindgen`.
4. `switch_native_tools_msys2.txt`: `cbindgen`, plus the host `mesa_clc`/`vtn_bindgen2`.
5. Switch portlibs for `zlib`, `expat` and `zstd` (`-Dxmlconfig=enabled -Dexpat=enabled`,
   `-Dshader-cache=enabled`, OpenGL/zink path).
6. All three cross files hardcode `C:/msys64`. The scripts also assume the devkitPro tree lives
   under `C:/msys64/opt/devkitpro`. **The build can be adapted without modifying the pinned source**
   by supplying project-local copies of the three files through `CROSS_FILE`, `NATIVE_FILE` and
   `HOST_CROSS_FILE`, and by pointing `MESON`/`NINJA`/`PYTHON`/`MESA_SWITCH_RUSTC` at the actual
   paths.

## 3. Requested actions (one approval, four bounded items)

### R1 — project-local MSYS2 (recommended over modifying devkitPro)

- Download the official MSYS2 base archive and extract to `C:\tools\sssv-m03\msys64\`.
- Run its `pacman` only inside that prefix. No service, no registry, no global PATH change.
- Packages:
  - `msys`: `meson`, `ninja`, `flex`, `bison`, `python` (resolved versions: meson 1.12.1,
    ninja 1.13.2, flex 2.6.4, bison 3.8.2, python 3.15.2).
  - `clang64`: `mingw-w64-clang-x86_64-clang`, `mingw-w64-clang-x86_64-llvm`,
    `mingw-w64-clang-x86_64-lld`, `mingw-w64-clang-x86_64-cmake`,
    `mingw-w64-clang-x86_64-pkgconf`. The resolver may pull their dependencies; no other
    package is requested.
- Approximate footprint: 1.5 GB installed.
- **Why not reuse `C:\devkitPro\msys2`?** It has no `clang64`/`ucrt64` repositories enabled and its
  `clang64` tree is empty. Enabling the MSYS2 repositories inside the devkitPro prefix is a larger
  change to a working toolchain than a separate prefix.

### R2 — Rust target and bindgen/cbindgen

- `rustup target add aarch64-unknown-linux-gnu` for the existing
  `stable-x86_64-pc-windows-msvc` toolchain (downloads the target std; no compiler replacement).
- `cargo install --locked bindgen-cli cbindgen` into `C:\Users\laris\.cargo\bin` (user-level; no
  system change). `LIBCLANG_PATH` will point at the clang64 `libclang`.
- **Why not MSYS2's Rust packages?** The Mesa build needs the `aarch64-unknown-linux-gnu` target,
  and the existing rustup toolchain already provides a working MSVC host compiler. Adding one target
  and two cargo binaries is smaller than a second Rust installation.

### R3 — Switch portlibs (project-local extraction recommended)

- Needed: `switch-zlib 1.3.1-1`, `switch-libexpat 2.2.5-3`, `switch-libzstd 1.5.7-1`.
- Recommended: download the three `.pkg.tar.xz` files from `pkg.devkitpro.org` and extract them to
  `C:\tools\sssv-m03\portlibs\switch\` (project-local), then point the adapted cross file at that
  prefix. **This does not touch `C:\devkitPro\portlibs`.**
- Alternative if project-local extraction is rejected: `dkp-pacman -S switch-zlib switch-libexpat
  switch-libzstd` into the devkitPro prefix. These are additive packages; no existing file is
  overwritten, but it does modify the global devkitPro installation.

### R4 — build tree location

- The unified build tree is estimated at **6-10 GB** and the SDK stage at a few hundred MB.
- Proposed: `C:\tools\sssv-m03\mesa-build\` (outside OneDrive). This deviates from D-1's "build tree
  stays in OneDrive"; D-1 was written for the project build tree, and syncing a 10 GB Mesa tree
  through OneDrive is the specific risk R8 warned about. **Owner confirmation requested.** If D-1 is
  literal, the tree goes to `out/m03/mesa-build/` instead and the 20 GB free-space guardrail still
  holds (122.8 GB free).

## 4. Not requested

- No Docker installation.
- No global PATH change.
- No overwrite of an existing devkitPro portlib.
- No change to the devkitPro MSYS2 prefix under R1/R3-recommended.
- No Mesa source modification; only project-local copies of the three cross files.
- No dependency pin change and no production renderer integration.

## 5. Exact post-approval command sequence

1. Extract MSYS2 to `C:\tools\sssv-m03\msys64`; `pacman -Syu`; install R1 packages.
2. `rustup target add aarch64-unknown-linux-gnu`; `cargo install --locked bindgen-cli cbindgen`.
3. Extract R3 portlibs to `C:\tools\sssv-m03\portlibs\switch`.
4. Create `C:\tools\sssv-m03\mesa-switch-4a04094\build-config\` with the three cross files rewritten
   to `C:/tools/sssv-m03/msys64`, `C:/devkitPro`, and `C:/tools/sssv-m03/portlibs/switch`.
5. From `C:\tools\sssv-m03\msys64\usr\bin\bash.exe -lc`:

   ```bash
   cd /c/tools/sssv-m03/nvk-research/mesa-switch-4a04094
   export CROSS_FILE=$PWD/build-config/switch_cross_file_msys2.txt
   export NATIVE_FILE=$PWD/build-config/switch_native_tools_msys2.txt
   export HOST_CROSS_FILE=$PWD/build-config/windows_x64_host_cross_file_msys2.txt
   export MESON=/c/tools/sssv-m03/msys64/usr/bin/meson.exe
   export NINJA=/c/tools/sssv-m03/msys64/usr/bin/ninja.exe
   export PYTHON=/c/tools/sssv-m03/msys64/usr/bin/python.exe
   export MESA_SWITCH_RUSTC=$HOME/.cargo/bin/rustc.exe
   export MESA_SWITCH_NATIVE_RUSTC=$HOME/.cargo/bin/rustc.exe
   export MESA_SWITCH_RUST_TARGET=aarch64-unknown-linux-gnu
   export BUILD_DIR=/c/tools/sssv-m03/mesa-build/builddir-unified
   export HOST_BUILD_DIR=/c/tools/sssv-m03/mesa-build/builddir-native-x64-host
   export DESTDIR=/c/tools/sssv-m03/mesa-build/mesa-unified-install
   export DIST_DIR=/c/tools/sssv-m03/mesa-build/dist
   ALLOW_DIRTY=1 bash build-unified.sh
   ```

   `ALLOW_DIRTY=1` is required because the project-local cross files live inside the checkout; the
   alternative is to place them outside the source tree. The build script refuses a dirty checkout
   otherwise.

6. Verification (the approved Option A validation):

   ```powershell
   & C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe --defined-only `
       C:\tools\sssv-m03\mesa-build\mesa-unified-install\opt\devkitpro\portlibs\switch\lib\libvulkan.a |
       Select-String 'vkGetInstanceProcAddr|vkCreateInstance'
   Get-FileHash <archive> -Algorithm SHA256
   ```

   Then build `switch/experiments/nvk-smoke` with
   `-DSSSVNX_NVK_SDK=<...>/mesa-unified-install/opt/devkitpro/portlibs/switch` and record the NRO.

## 6. Risks recorded

- **Time:** a full Mesa unified build is likely 1-3 hours on this host; it is not a background task.
- **Disk:** 10-12 GB total. The 122.8 GB free measurement leaves ample margin.
- **Toolchain age:** Mesa 26.3.1 is new relative to the host LLVM; the repository's own MSYS2 recipe
  is the compatibility target, so the requested packages follow it rather than a newer guess.
- **Rust ABI:** `aarch64-unknown-linux-gnu` produces ELF objects; the devkitA64 linker consumes
  them. This is the repository's documented path, not an invention.
- **No conformance claim:** a successful Option A build is not a hardware pass and does not
  authorize production integration.
