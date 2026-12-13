# Host proofs for N04/N05/N06

These tests are built with the host C++ compiler, not devkitAArch64. They exist
so the address model and scheduler ordering can be proven before any console
run.

## Build and run

From the repository root, in a Visual Studio developer environment:

```powershell
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
$out = 'out/native/tests'
New-Item -ItemType Directory -Force $out | Out-Null

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/gfx_translate.cpp switch/native/tests/gfx_translate_test.cpp ^
  /Fe:$out\gfx_translate_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/sched_core.c switch/native/tests/sched_core_test.cpp ^
  /Fe:$out\sched_core_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/run_state.c switch/native/src/run_verdict.c ^
  switch/native/tests/run_verdict_test.cpp ^
  /Fe:$out\run_verdict_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/dma_contract.c switch/native/tests/dma_contract_test.cpp ^
  /Fe:$out\dma_contract_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/tests/overlay_dispatch_test.cpp ^
  /Fe:$out\overlay_dispatch_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src /I ..\sssv-native\libultraship-nx\include ^
  switch/native/tests/f3dex_accept_test.cpp ^
  /Fe:$out\f3dex_accept_test.exe /Fo:$out\\"

.\out\native\tests\gfx_translate_test.exe
.\out\native\tests\sched_core_test.exe
.\out\native\tests\run_verdict_test.exe
.\out\native\tests\dma_contract_test.exe
.\out\native\tests\overlay_dispatch_test.exe
```

Expected results (2026-12-13 corrective pass):

```
RESULT: PASS checks=61 failures=0     # gfx_translate_test
RESULT: PASS checks=38 failures=0     # sched_core_test
RESULT: PASS checks=19 failures=0     # run_verdict_test
RESULT: PASS checks=32 failures=0     # dma_contract_test
RESULT: PASS checks=4  failures=0     # overlay_dispatch_test
RESULT: PASS checks=22 failures=0     # f3dex_accept_test
```

The ABI contract is not an MSVC test. `switch/native/src/abi_game_contract.c` is
compiled by devkitA64 with each target's real include order and fails the build
if `Gfx != 8`, `TexRect != 16`, `Mtx != 64`, `OSContPad != 6`, or the OSScTask
slot is not exactly 160 bytes. See `docs/m04a/native-source-route.md` §13.

## What is covered

`gfx_translate_test`:

| # | Guarantee |
|---|---|
| 1 | A static nested list in a segment bank resolves through its segment base; the nested `G_MTX` operand is in the same bank |
| 2 | The same segmented token in a second bank resolves to the second host buffer, not the first |
| 3 | A segment rebind inside one list changes only the later operands |
| 4 | Absolute `0x80xxxxxx` tokens resolve through the static range resolver |
| 5 | Scalar `w0`/`w1` are copied exactly (no byte swap) |
| 6 | A dynamic token preserves a full 64-bit host pointer |
| 7 | An unbound segment fails with the opcode and packet offset in the diagnostic |
| 8 | An unclassified `G_LOAD_UCODE` fails closed |
| 9 | An S2DEX switch is reported and its address operand resolves |
| 10 | A nested cycle fails closed |
| 11 | A child's segment rebind persists into the caller (RSP state semantics) |
| 12 | The optional F3DEX handler header selects `ucode_f3dex`, includes the command libultraship skips, and leaves the first real command intact |
| 13 | A ROM-backed (big-endian) `E7 ... B8` list translates to exactly `E7 B8`; scalar words are swapped once |
| 14 | A big-endian Vtx operand is copied into the arena and swapped; a host operand is passed unchanged |
| 15 | A host list that references a big-endian operand still gets a correct host copy |
| 16 | An unsupported opcode in a nested list fails at the child's source offset, not silently |
| 17 | Sprite2D and S2DEX switches fail closed with distinct microcode names |

`sched_core_test` is the N06 oracle:

| # | Guarantee |
|---|---|
| 1 | fc0 is outstanding after submit; `D_80152EBC` is 1 |
| 2 | Four retraces with zero done leave fc0 outstanding and the counter at 1 |
| 3 | `func_8012A400`'s drain consumes four retraces, zero dones, and does not zero a live frame |
| 4 | The delayed completion retires fc0 once; receipt decrements the counter once |
| 5 | A duplicate done is recorded and never wraps the counter |
| 6 | Two overlapping frames retire once each in order |
| 7 | A done behind two retraces is consumed in FIFO order and subtracts exactly one |
| 8 | The production `u16` counter helpers clamp and record underflow/overflow instead of wrapping |
| 9 | A drain at zero done messages keeps a live frame; a consumed done subtracts exactly one |

`run_verdict_test`:

| # | Guarantee |
|---|---|
| 1 | One good frame followed by an error produces FAIL, not PASS |
| 2 | The first failure reason is sticky and survives later reports |
| 3 | Zero run frames, a stall after one frame, and an early exit all FAIL with distinct reasons |
| 4 | `--platform-checkpoint` produces `PLATFORM_ONLY`, never a game PASS |

`dma_contract_test`:

| # | Guarantee |
|---|---|
| 1 | Every request posts exactly one completion, including a rejection |
| 2 | A rejected read zeroes the destination and increments an observable failure counter |
| 3 | Offset+length overflow, a null destination and a missing ROM are rejected |

`overlay_dispatch_test`:

| # | Guarantee |
|---|---|
| 1 | Overlay ID 1 selects overlay 1 and ID 0 selects overlay 2 |
| 2 | The mapping is stable across 1 -> 0 -> 1 |

`f3dex_accept_test`:

| # | Guarantee |
|---|---|
| 1 | The static worker table accepts the GBI1 F3DEX and RDP commands the game emits |
| 2 | Sprite2D, reserved and unassigned opcodes are rejected; `G_LOAD_UCODE` is consumed before the table |

## Staging and data compile

```powershell
python switch/native/tools/stage_game_sources.py `
  --sssv <pinned mkst/sssv> `
  --stage out/native/staged/sssv `
  --pin 1ed404c386dba09450502b96b631643e343b09e3 `
  --repo .
```

Expected: `data_files=637 replacements=2181 include_files=75`.

The AArch64 syntax check for all 637 staged data files and the patched code is
recorded in `docs/m04a/native-source-route.md` §12. It is not a committed
script because it needs the devkitAArch64 toolchain and the out-of-tree pin.
