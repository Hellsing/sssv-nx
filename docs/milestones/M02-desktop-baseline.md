# M02 — Desktop baseline

- **State:** `ACTIVE` — opened 2026-12-10 after ROM verification and owner approval of the dependency package
- **Gate type:** host build + ROM validation + desktop first run + **human visual confirmation**
- **Owner:** agent for T01–T09, T11–T13; user for T10 visual confirmation and for any installer UAC prompt

---

## Why this milestone exists

M01 proved that this machine can produce and run a Switch binary. M02 proves that the upstream
`SSSV_Recomp` tree can be pinned, generated, compiled and run **on this host with the user's own
ROM**, producing the only trustworthy desktop control for M03 and later renderer work.

Secondary purpose: discharge the open M00-T03 bootstrap decision with a recorded topology, without
rewriting M00.

M02 touches **no Switch runtime code**. It builds the upstream desktop target and records the
generation inputs that M03 will consume.

---

## Starting state — measured 2026-12-10

At `HEAD = fa300dde1ed16b9e2f8cbe5a23c192315701ed74`, branch `main`, working tree clean, no remote.

| Item | Value | How |
|---|---|---|
| M00 / M01 | `DONE` / `DONE` | `docs/milestones/index.md` |
| ROM | `rom/SpaceStation Silicon Valley (USA).z64`, 8,388,608 bytes, z64 `80 37 12 40` | `Get-ChildItem`; first 4 bytes |
| ROM XXH3-64 | `912a068aadb0d0c5` — **matches** `main.cpp:660` | `xxhsum.exe -H3` (below) |
| ROM ignore state | file ignored by `*.z64`; `rom/` folder **not** ignored | `git check-ignore -v` → `.gitignore:2:*.z64` |
| Upstream pin | `a4dbfe4` (2026-04-26) | `deps.lock.md` §1 |
| N64Recomp pin | `81213c18` | `deps.lock.md` §4 |
| ADR | 0001 accepted — RT64 `9166076` on `plume`/`plume_deko3d` | `docs/adr/0001-target-architecture.md` |
| VS Build Tools | VS **18** BuildTools at `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools` | `vswhere -latest` |
| CMake | `4.3.1-msvc1`, bundled with VS 18, **off PATH** | absolute `--version` |
| Ninja | `1.13.2`, bundled with VS 18, **off PATH** | absolute `--version` |
| `clang-cl` | **installed 2026-12-10** — 22.1.3, x64 LLVM under VS 18 | `vswhere -requires`; `clang-cl --version` |
| Global `make` | **Embarcadero 37.0** — must not be used for `PatchesBin` | `Get-Command make` |
| OneDrive client | **not running**: 0 processes, 0 services; owner states it is never run on this PC | `Get-Process` / `Get-Service` |
| Disk free | 136,230,125,568 bytes (~126.9 GiB) of 510,588,350,464 | `Get-Volume -DriveLetter C` |
| Frozen M01 NRO | `out/smoke/sssvnx-smoke.nro`, SHA-256 `dc28e399…4cd1` | `Get-FileHash` re-run |

`xxhsum` evidence:

```powershell
& 'C:\tools\sssv-m02\xxhsum\xxhsum.exe' -H3 'C:\Users\laris\OneDrive\Dokumente\SSSV\rom\SpaceStation Silicon Valley (USA).z64'
```

```text
\XXH3_912a068aadb0d0c5  C:\\Users\\laris\\OneDrive\\Dokumente\\SSSV\\rom\\SpaceStation Silicon Valley (USA).z64
exit=0
```

**ROM gate: PASS.** The ROM is already a normalized big-endian `.z64`, size divisible by 4, so no
byteswap or padding was needed. The header name at `0x20` reads `Silicon Valley` (mixed case); the
runtime constant is `SILICON VALLEY`, but that comparison only runs when the hash **fails**
(`recomp.cpp:393–400`), so it is not a gate.

---

## Decisions that opened this milestone

| ID | Decision | Date |
|---|---|---|
| D-9 | **Upstream bootstrap = sibling pinned checkout** at `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream`. It supersedes M00-T03. The governance repo keeps **no remote**; the sibling's `origin` gets a `no_push` push URL | 2026-12-10 |
| D-10 | **ROM verified local-only.** `rom/` is tracked by a README; ROM files stay ignored by extension. No ROM bytes are logged, committed or uploaded | 2026-12-10 |
| D-11 | **Dependency package approved:** clang-cl (VS 18 component), libdragon MIPS64 prebuilt, xxhsum 0.8.4 (already fetched) | 2026-12-10 |
| D-12 | **R8 re-scoped on this host.** The OneDrive client is not running and the owner states it never will be. R8 remains a procedural check, not an active sync risk; re-verify `Get-Process OneDrive` each session | 2026-12-10 |

---

## Tasks

Dependencies are listed explicitly; the sequence is **not** linear where parallelism is safe.

| ID | Task | Depends on | ROM? | State |
|---|---|---|---|---|
| T01 | Upstream sibling checkout + pin record | D-9 | no | **done** |
| T02 | Host inventory and build-shell contract | — | no | **done** |
| T03 | Approved dependency acquisition | T02 | no | **done** (SDL2 hash at T09) |
| T04 | ROM byte-order + XXH3 validation | ROM path (D-10) | yes | **done** |
| T05 | N64Recomp / RSPRecomp build | T03 | no | **done** |
| T06 | MIPS patches ELF | T03 | no | **done** |
| T07 | ROM-dependent codegen | T01, T04, T05 | yes | **done** |
| T11 | Opcode histogram + coverage | T07 | yes | **done** |
| T08 | Patch recompilation + `file_to_c` | T06, T07 | no | in progress (via T09) |
| T09 | Desktop CMake configure/build | T07, T08 | no | in progress |
| T10 | Desktop first run | T09 | yes | pending |
| T12 | Reproducibility evidence | T07, T09 | yes | pending |
| T13 | Docs, corrections, closure | all | — | pending |

Parallel lanes: `T01 ∥ T02 ∥ T03`, then `T05 ∥ T06`, then `T07 → T11 ∥ T08 → T09 → T10`.

---

### T01 — Upstream sibling checkout

**Scope.** Create the disposable pinned checkout; keep the governance repo untouched.

```powershell
$up = 'C:\Users\laris\OneDrive\Dokumente\SSSV-upstream'
git clone https://github.com/Cellenseres/SSSV_Recomp.git $up
git -C $up checkout a4dbfe40e205bd804c76db62227e94f6d5858a9b
git -C $up submodule init
git -C $up config submodule.lib/rt64.url https://github.com/Cellenseres/rt64
git -C $up submodule update --init --recursive
git -C $up remote set-url --push origin no_push
```

**Acceptance.** `HEAD = a4dbfe4`; recursive submodule SHAs match `deps.lock.md` §2; the local
`rt64` override is in `.git/config`, **not** in `.gitmodules`; push URL is `no_push`; governance
`git status` is clean.

**Local hygiene (not committed).** Add to `$up\.git\info\exclude`:

```text
*.z64
*.n64
*.v64
/RecompiledFuncs/
/RecompiledPatches/
/patches/patches.elf
/patches/patches.bin
/patches_bin.c
/build*/
```

**Stop.** `9166076` cannot be fetched; any governance file changes.

---

### T02 — Host inventory

**Scope.** Record CMake, Ninja, MSVC toolset, Windows SDK, clang-cl, GNU make resolution, GCC,
disk and the PowerShell/MSYS quoting contract.

**Acceptance.** Every version has a pasted command; no installs; the Embarcadero `make` hazard is
recorded; PATH is not mutated.

**State.** Done at opening — see the starting-state table. `clang-cl` is the only missing compiler.

---

### T03 — Approved dependency acquisition

**Scope.** Install only what is missing and hash-pin each asset.

| Item | Source / command | Pin |
|---|---|---|
| clang-cl | VS 18 BuildTools component `Microsoft.VisualStudio.Component.VC.Llvm.Clang` (+ `…ClangToolset`) | component version recorded after install |
| libdragon MIPS64 | `gcc-toolchain-mips64-win64.zip` (prebuilt, no MSYS2 needed) | 103,193,777 bytes; SHA-256 `bd201c35afee4aceb9d2a80c6dc9d25eb2a4d426b1b26ef38e33881641b4d1d0` |
| xxhsum | `xxhsum_win64_v0_8_4.zip` | 180,231 bytes; SHA-256 `58e3dcb7063eb3829418453702556cdb2b52e7c9082215fcd4e9135fabbd4ed9` |
| SDL2 (configure-time) | CMake `FetchContent`, `SDL2_VERSION=2.30.3` | record URL + SHA-256 before first configure; prefetch if the download is flaky |

**Build-shell contract (do not mutate the global PATH):**

1. `C:\tools\sssv-m02\n64-toolchain\bin` first for MIPS builds.
2. A one-line wrapper directory providing GNU `make` **only**; never prepend all of
   `C:\devkitPro\msys2\usr\bin` (it shadows MSVC `link.exe`).
3. VS `clang-cl` and the VS-bundled CMake/Ninja by absolute path or a Developer PowerShell.

**Acceptance — met (SDL2 hash deferred to T09).** `clang-cl 22.1.3` (x64 LLVM under VS 18);
`mips64-elf-gcc` from the libdragon prebuilt; `xxhsum 0.8.4`; both archive SHA-256 values match the
pins; assets live under `C:\tools\sssv-m02`; the global PATH is unchanged — the toolchain and GNU
make wrapper are prepended per build shell only.

**Approval.** Granted 2026-12-10 (D-11). UAC is the user's action.

**Stop.** Checksum mismatch; unknown provenance; any required global PATH change.

---

### T04 — ROM validation (DONE)

**Scope.** Confirm byte order, padding, XXH3-64 and internal name; no codegen input is accepted
without this.

**Acceptance — met.**

- Magic `80 37 12 40` at offset 0 → z64, no swap.
- Size `8,388,608`, `% 4 == 0` → no padding.
- `xxhsum -H3` → `912a068aadb0d0c5`.
- Header name at `0x20`: `Silicon Valley` (informational only).

**Stop (if re-run on a different file).** Hash mismatch; a `.v64`/`.n64` renamed to `.z64`;
non-multiple-of-4 size.

---

### T05 — N64Recomp / RSPRecomp build

**Scope.** Build the tools from the **dedicated** `81213c18` clone at
`C:\tools\sssv-m02\n64recomp`. Never use the nested `lib/N64ModernRuntime/N64Recomp` @ `2b6f0568`.

```powershell
cmake -S C:\tools\sssv-m02\n64recomp -B C:\tools\sssv-m02\n64recomp\build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build C:\tools\sssv-m02\n64recomp\build --target N64RecompCLI RSPRecomp
```

**Acceptance — met.** `HEAD = 81213c18`; five recorded submodules; `N64Recomp.exe` 886,784 bytes
and `RSPRecomp.exe` 479,232 bytes build with clang-cl 22.1.3 + Ninja (58/58 steps, exit 0); both
print usage; log at `C:\tools\sssv-m02\logs\t05-build.log`; no source edits.

**Autonomy.** Bounded: max 3 fix iterations per failure class. **Stop.** Repeated configure
failure; any required upstream patch.

---

### T06 — MIPS patches ELF

**Scope.** Compile `patches/*.c` with the libdragon ABI from `patches/Makefile`, using GNU make
from the wrapper path — not Embarcadero.

**Acceptance — met.** `patches/patches.elf` 158,032 bytes; `readelf -h` reports ELF32, big-endian,
MIPS, flags `0x20001101` (`noreorder, 32bitmode, o32, mips3`); flags match the Makefile; zero
errors. GNU make's built-in `CC=cc` must be overridden (`CC=mips64-elf-gcc LD=mips64-elf-ld`), as
CI does through `PATCHES_C_COMPILER`/`PATCHES_LD`.

**Stop.** ABI mismatch; any attempt to substitute devkitPro's MIPS compiler.

---

### T07 — ROM-dependent codegen

**Scope.** Generate game code, overlays, RSP code and the analysis dump from the **T04-verified**
ROM.

```powershell
# working directory: the sibling checkout root
\path\to\N64Recomp.exe sssv.us.toml
\path\to\RSPRecomp.exe aspMain.toml
```

**Acceptance — met.** `N64Recomp sssv.us.toml` exit 0, **1812 functions**; 37 files in
`RecompiledFuncs/` (31,201,669 bytes); `RecompiledFuncs/recomp_overlays.inl` (145,303 bytes);
`RSPRecomp aspMain.toml` exit 0 and the regenerated `rsp/aspMain.cpp` is **identical** to the
checked-in reference (`git status` clean). One ambiguity is logged: `jal 0x80294E50` in `thread7`
falls back to function lookup. `--dump-context` is rejected when a symbols file is used, so no
`dump.toml` is produced; T11 reads the ROM and `SSSVRecompSyms/sssv.us.syms.toml` sections
directly. No ROM-derived file is staged or synced.

**Stop.** ROM rejection; unsupported opcode halt; missing symbols.

---

### T11 — Opcode histogram and coverage

Moved ahead of T10: it is cheap, deterministic and part of the M02 definition of done.

**Scope.** A small project tool (`tools/m02/opcode_histogram.py`) reads the normalized ROM and the
section descriptors in `SSSVRecompSyms/sssv.us.syms.toml` and counts 6-bit primary opcodes with
SPECIAL/SPECIAL2/SPECIAL3 breakdown. `--dump-context` is not available for this configuration, so
the ROM is the source of truth.

**Acceptance — met.** `docs/m02/opcode-histogram.md` and `.csv`: 3 sections, **1,812 functions**
(matching codegen), **315,861 instruction words**; 42 primary opcodes and 34 SPECIAL functs, all
mapped; **0 SPECIAL2**, 0 unknown. Two runs produced byte-identical Markdown
(SHA-256 `3eabf439…3497`). No unsupported instruction was encountered — codegen would have
failed otherwise.

**Stop.** An unsupported instruction is required by the game → escalate, do not patch around it.

---

### T08 — Patch recompilation and `file_to_c`

**Scope.** Build `GeneratePatchesArtifacts`: `N64Recomp patches.toml`, then the RT64 `file_to_c`
target. Configure once; Expect `build/patches/patches.bin` and `RecompiledPatches/patches_bin.c`.

**Acceptance.** Strict patch mode passes; artifact sizes and hashes recorded; no source edits.

**Stop.** Unresolved symbols; strict-patch failure.

---

### T09 — Desktop build

**Scope.** Configure and build `SSSVRecompiled` with clang-cl + Ninja, using the wrapper `make`.

```powershell
cmake -S $up -B $up\build-m02 -G Ninja `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
  -DPATCHES_C_COMPILER=<mips64-elf-gcc> -DPATCHES_LD=<mips64-elf-ld>
cmake --build $up\build-m02
```

**Acceptance.** `SSSVRecompiled.exe` produced; warning count recorded; `dumpbin /dependents`
captured; DLLs present; no upstream source edits. If CMake 4.3.1 rejects an old vendored
subproject, record the fallback (`CMAKE_POLICY_VERSION_MINIMUM=3.5` or CMake 3.31) instead of
improvising.

**Autonomy.** Bounded: max 3 fix iterations per failure class. **Stop.** The 3rd failure; any
required upstream patch.

---

### T10 — Desktop first run

**Scope.** Launch, select the ROM, boot past `recomp_entrypoint`, capture startup log and one
screenshot.

**Acceptance.** ROM accepted; window opens; game boots past the entrypoint; clean exit; log and
screenshot stored **outside** the repository; `baseline-desktop.md` §9 filled in.

**Owner.** User confirms the screen; the agent captures logs.

**Stop.** ROM rejection; crash; black screen.

---

### T12 — Reproducibility evidence

**Scope.** Two clean codegen runs; recursive SHA-256 manifests of generated trees; artifact
identity block.

**Acceptance.** Identical generated sources, or every difference explained. `patches_bin.c` and
`patches.elf` byte-identical across the two runs. Desktop binaries are expected to differ
(PDB/timestamps) — record config + hash instead of claiming binary identity.

**Second machine.** `baseline-desktop.md` §10 requires a clean-clone build on a second machine.
If none is available, record `NOT PERFORMED` with that blocker and an explicit owner waiver —
never claim reproducibility from one host.

---

### T13 — Docs and closure

**Scope.** Correct `baseline-desktop.md`, `deps.lock.md`, `env-setup.md`; resolve every `VERIFY`;
update `index.md`, `PROGRESS.md`, `HANDOFF.md`; write the retrospective.

**Acceptance.** All exit criteria proven with pasted output; `git status` clean; user accepts.

---

## Exit criteria

Definition of done, quoted from `MASTER_PLAN.md:72`:

> Clean-clone desktop build with ROM, first run captured, every `VERIFY` marker resolved, opcode histogram taken.

- [x] Sibling checkout pinned; submodule SHAs and no-push guard recorded (T01)
- [x] Host inventory complete, including clang-cl (T02/T03)
- [x] Approved dependencies hash-verified; global PATH unchanged (T03; SDL2 asset at T09)
- [x] ROM XXH3-64 and byte order verified (T04)
- [x] N64Recomp/RSPRecomp built at `81213c18`; nested `2b6f0568` not used (T05)
- [x] `patches.elf` built with the libdragon ABI (T06)
- [x] Codegen outputs and RSP diff recorded (T07)
- [x] Opcode histogram committed (T11)
- [ ] Patch artifacts generated (T08)
- [ ] `SSSVRecompiled.exe` built; dependents captured (T09)
- [ ] First run evidenced with log + screenshot (T10)
- [ ] Reproducibility recorded, or `NOT PERFORMED` with a waiver (T12)
- [ ] Every `VERIFY` marker resolved; docs corrected (T13)
- [ ] Governance repo clean; no ROM/ROM-derived file tracked or synced
- [ ] User accepts M02

---

## Assumptions to verify during execution

| Assumption | Verified by | Fallback |
|---|---|---|
| CMake 4.3.1 configures every vendored subproject | T05/T09 configure | `CMAKE_POLICY_VERSION_MINIMUM=3.5`; CMake 3.31 with approval |
| VS 18 clang-cl + MSVC 14.52 headers link RT64 | T09 | VS 2022 toolset 14.44 |
| `xxhsum -H3` agrees with the runtime `select_rom` | T10 startup | Trust the runtime; investigate the tool |
| libdragon prebuilt runs without MSYS2 | T06 | install MSYS2 (needs approval) |
| SDL2 2.30.3 can be fetched at configure time | T09 | prefetch the zip and point `FetchContent` at it |
| No ROM-derived file is synced | each task | D-12: OneDrive client not running |

---

## Evidence log

| Date | Task | Command | Result |
|---|---|---|---|
| 2026-12-10 | T04 | `xxhsum.exe -H3 rom\SpaceStation Silicon Valley (USA).z64` | `\XXH3_912a068aadb0d0c5`, exit 0 |
| 2026-12-10 | T04 | first 4 bytes, `Get-Item.Length` | `80 37 12 40`; 8,388,608; `%4=0` |
| 2026-12-10 | T02 | `cmake --version`, `ninja --version` | `4.3.1-msvc1`, `1.13.2` |
| 2026-12-10 | T02 | `Get-Command clang-cl`, `Get-Command make` | absent; `Embarcadero\...\make.exe` |
| 2026-12-10 | T02 | `Get-Volume -DriveLetter C` | 136,230,125,568 free |
| 2026-12-10 | T04 | `Get-FileHash out\smoke\sssvnx-smoke.nro` | `DC28E399…F4CD1` |
| 2026-12-10 | T01 | `git -C SSSV-upstream rev-parse HEAD`; `submodule status --recursive` | `a4dbfe40…`; rt64 `9166076`, runtime `ca568b6`, frontend `b3b7ebb`, syms `4334fb5` |
| 2026-12-10 | T03 | `vswhere -requires ...VC.Llvm.Clang`; `clang-cl --version` | VS 18 path; `clang version 22.1.3` |
| 2026-12-10 | T03 | libdragon zip SHA-256 / size | `bd201c35…d1d0` / 103,193,777 |
| 2026-12-10 | T03 | xxhsum zip SHA-256 / size | `58e3dcb7…4ed9` / 180,231 |
| 2026-12-10 | T05 | `cmake --build ... --target N64RecompCLI RSPRecomp` | 58/58, exit 0; both `.exe` run |
| 2026-12-10 | T06 | `make ... CC=mips64-elf-gcc LD=mips64-elf-ld`; `readelf -h` | ELF32 BE MIPS; 158,032 bytes; flags `0x20001101` |
| 2026-12-10 | T07 | `N64Recomp sssv.us.toml`; `RSPRecomp aspMain.toml` | 1812 functions; 37 files; RSP identical (no diff) |
| 2026-12-10 | T11 | `python tools/m02/opcode_histogram.py ...` | 315,861 words; 42 primary / 34 SPECIAL; 0 unknown; two-run hash identical |

Logs: `C:\tools\sssv-m02\logs\` (outside the repository).
