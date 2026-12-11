# M03 runtime-memory probe (isolated)

This probe tests the **design hypothesis** behind the M04 RDRAM plan on real hardware. It does
not implement the production M04 memory subsystem and links none of the game, RT64 or NVK.

Hypothesis under test:

| Item | Value |
|---|---|
| Guest address space | sign-extended 32-bit; KSEG0 base `0xFFFFFFFF80000000` |
| Backing allocation | **64 MiB**, 4096-byte aligned |
| Runtime-reserved region | 8 MiB (`0x80800000`) to 16 MiB (`0x81000000`) |
| o1heap arena | **48 MiB** starting at guest `0x81000000` |
| Fallback | 128 MiB, one configuration change; **512 MiB is not carried forward** |

All data is synthetic. No ROM content, game asset or game-derived address is present.

## Status

**BUILT — AWAITING_HARDWARE.** The host reference passes all 78 checks. The NRO has not been run
on a console.

| Field | Value |
|---|---|
| Source revision | `7d16294` plus the probe changes in this working tree |
| Build | devkitA64 GCC 16.1.0, C++17, RelWithDebInfo |
| NRO | `out/mem-probe/mem-probe.nro` — 241,720 B |
| NRO SHA-256 | `1BD755304C3FECF3EBFA09BC802A71BF323CA5B1D33FFF4D430E5B0CB21C4BD2` |
| Reproducibility | A clean rebuild in the **same** build directory reproduces the hash. A different directory changes the linker build-id at NRO offset `0x40`; use the recorded `out/mem-probe` path |
| Host binary | `out/mem-probe-host/mem_probe_host.exe` |
| Host reference log | `out/mem-probe-host/host-reference.log` (78 checks, 0 failures) |
| Launch mode | **Title override (application)** — a 64 MiB allocation does not fit the applet heap |

## What is exercised

| ID | Test | Pass criterion |
|---|---|---|
| T0 | Backing allocation | 64 MiB, 4096-aligned, zeroed |
| T1 | Guest translation | KSEG0 base → 0; patch base → 8 MiB + 4 KiB; heap base → 16 MiB; last byte and one-past-end exact |
| T2 | Sign extension | `0x81000000` sign-extends to `0xFFFFFFFF81000000` and maps to 16 MiB; zero-extension maps to 4 GiB + 16 MiB and is rejected |
| T3 | Endianness | Word-swapped buffer; `MEM_W/HU/BU` reproduce guest big-endian values; halfword and byte stores land correctly |
| T4 | Doubleword | `load_doubleword` / `store_doubleword` round trip |
| T5 | Reserved region | Synthetic 64 KiB pattern at `0x80801000` round-trips; arena ends exactly at 64 MiB |
| T6 | Bounds policy | Checked translation accepts the last byte and rejects one-past-end, oversized ranges and zero-extended addresses |
| T7 | o1heap | Init over 48 MiB, invariants, alignment, capacity by request size, 1000 alloc/free cycles |

## Host reference result (baseline for the hardware run)

Measured on the same portable core:

```text
[PASS] 78 checks, 0 failures
reported arena capacity: 50331488 bytes (48.00 MiB)
request=65536 B -> 383 blocks, payload=23.94 MiB, arena=47.88 MiB
request=1048576 B -> 23 blocks, payload=23.00 MiB, arena=46.00 MiB
reported arena capacity: 50331616 bytes (48.00 MiB)
```

**Two properties that matter for M04:**

1. **o1heap rounds each request up to a power of two.** A 64 KiB request consumes a 128 KiB
   fragment, so a 48 MiB arena yields about 24 MiB of simultaneous payload at that size. A 1 MiB
   request consumes 2 MiB and yields about 23 MiB of payload. The arena is 48 MiB; the *payload*
   is workload-dependent.
2. **The production `MEM_*` accessors have no bounds check.** A 64 MiB backing is safe only if
   every generated access is statically proven below 64 MiB. The probe's checked translator is a
   test aid, not a proposed production change.

3. **KSEG1/KSEG2 aliases are outside a 64 MiB backing by construction** (512 MiB and 1 GiB
   offsets). The completed static analysis found no such access in SSSV's generated code; the
   probe records the arithmetic and marks the aliases unsupported, not silently truncated.

## Build

```powershell
$env:DEVKITPRO = 'C:/devkitPro'
$cmake = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninja = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'

& $cmake -S switch/experiments/mem-probe -B out/mem-probe -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$PWD/switch/toolchain.cmake" `
  -DCMAKE_BUILD_TYPE=RelWithDebInfo `
  -DCMAKE_MAKE_PROGRAM="$ninja"
& $cmake --build out/mem-probe
```

Host reference (MSVC, from a `vcvars64` shell):

```text
cl /nologo /std:c11 /O2 /DNDEBUG /c switch\experiments\mem-probe\vendor\o1heap\o1heap.c /Fo:out\mem-probe-host\o1heap.obj
cl /nologo /std:c++17 /O2 /DNDEBUG /EHsc /W4 /I switch\experiments\mem-probe /I switch\experiments\mem-probe\vendor\o1heap /c switch\experiments\mem-probe\mem_probe_core.cpp /Fo:out\mem-probe-host\mem_probe_core.obj
cl /nologo /std:c++17 /O2 /DNDEBUG /EHsc /W4 /I switch\experiments\mem-probe /I switch\experiments\mem-probe\vendor\o1heap /c switch\experiments\mem-probe\mem_probe_host.cpp /Fo:out\mem-probe-host\mem_probe_host.obj
link /nologo /OUT:out\mem-probe-host\mem_probe_host.exe out\mem-probe-host\mem_probe_host.obj out\mem-probe-host\mem_probe_core.obj out\mem-probe-host\o1heap.obj
```

`/DNDEBUG` matches the Switch `RelWithDebInfo` build, so the o1heap assert configuration is the
same on both sides.

## SD card layout and launch

```text
sdmc:/switch/sssvnx-mem-probe/mem-probe.nro
```

Launch in **title override** mode. The report appears on the console and is written to
`sdmc:/mem_probe.log`. Press `+` to exit.

## Comparison protocol

1. Copy `mem_probe.log` off the SD card.
2. Compare the `checks=`/`failures=` summary and the two capacity lines with
   `out/mem-probe-host/host-reference.log`.
3. Any difference in a `[FAIL]` line, the reported arena capacity, or the capacity-by-request
   lines is a finding. Attach the full log.
4. `svcGetInfo total_memory` / `used_memory` and the applet type are recorded at the top of the log
   so the available application memory is known for the 64 MiB decision.

**A hardware PASS does not close M04.** It confirms allocation, translation and allocator
behaviour for the tested sizes. The gameplay pointer trace in the reassessment §9 remains the
separate requirement for the 64 MiB ceiling.
