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

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src ^
  switch/native/src/gfx_translate.cpp switch/native/tests/gfx_translate_test.cpp ^
  /Fe:$out\gfx_translate_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src ^
  switch/native/src/sched_core.c switch/native/tests/sched_core_test.cpp ^
  /Fe:$out\sched_core_test.exe /Fo:$out\\"

.\out\native\tests\gfx_translate_test.exe
.\out\native\tests\sched_core_test.exe
```

Expected results:

```
RESULT: PASS checks=44 failures=0     # gfx_translate_test
RESULT: PASS checks=26 failures=0     # sched_core_test
```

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

`sched_core_test` is the N06 oracle:

| # | Guarantee |
|---|---|
| 1 | fc0 is outstanding after submit; `D_80152EBC` is 1 |
| 2 | Four retraces with zero done leave fc0 outstanding and the counter at 1 |
| 3 | `func_8012A400`'s drain consumes four retraces, zero dones, and does not zero a live frame |
| 4 | The delayed completion retires fc0 once; receipt decrements the counter once |
| 5 | A duplicate done is recorded and never wraps the counter |
| 6 | Two overlapping frames retire once each in order |\n| 7 | A done behind two retraces is consumed in FIFO order and subtracts exactly one |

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
