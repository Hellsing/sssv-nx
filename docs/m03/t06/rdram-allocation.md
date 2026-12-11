# T06a - Horizon native RDRAM allocation (2026-12-11)

- **Stage:** implementation and host-side verification record. Hardware
  execution is recorded separately in the T06 report.
- **Scope:** the runtime RDRAM backing store only. It does not change the
  renderer route, the driver, ADR 0003B or the M04 boundary.
- **Runtime pin:** `ca568b6ad79b9029d14077f0c3ffa757727c5559`.
- **Recorded patch:** [`../patches/0002-n64modernruntime-switch-rdram.patch`](../patches/0002-n64modernruntime-switch-rdram.patch)
  (also includes the Horizon thread-hook arm and the renderer-failure join
  guards; see section 7).

---

## 1. Problem

The pinned `recomp::start` reserves **4 GiB** of virtual address space
(`addresses.hpp:12`) and commits `mem_size` (`addresses.hpp:10`, 512 MiB on
desktop) with `mmap(PROT_NONE)` + `mprotect(PROT_READ|PROT_WRITE)`
(`recomp.cpp:855-863`). The project's `switch/compat/sys/mman.h` is a
compile-time shim that returns `MAP_FAILED`; the runtime therefore reports
"Failed to allocate memory!" and returns before any game code executes.

Horizon has no `mmap`/`mprotect` and cannot reserve a 4 GiB guard range. The
port needs a dedicated native branch, not a generic POSIX VM emulation layer.

## 2. Chosen configuration

| Item | Value | Basis |
|---|---|---|
| Physical backing | **64 MiB** | hardware-validated memory probe (78/78) |
| Alignment | **4096 B** | probe T0/T1 |
| Zero-initialised | **yes** | `MAP_ANON` / `MEM_COMMIT` semantics |
| Guest window covered | `0x80000000` - `0x84000000` | `rdram + (addr - 0xFFFFFFFF80000000)` |
| Runtime floor | **16 MiB** (`0x81000000`) | `recomp::mod_rdram_start` |
| PI handles / patch region | 8 MiB + 4 KiB (`0x80801000`) | `addresses.hpp:14-19` |
| o1heap arena | **~48 MiB** (`64 MiB - 16 MiB`) | `heap.cpp:38`, probe T7 |
| 128 MiB fallback | **not used** | no measured demand yet |

The desktop 512 MiB KSEG0 commit and the 4 GiB reservation are **not**
reproduced. `mem_size` is conditional in `addresses.hpp`:

```cpp
#ifdef __SWITCH__
    constexpr size_t mem_size = 64ULL * 1024ULL * 1024ULL;
#else
    constexpr size_t mem_size = 512ULL * 1024ULL * 1024ULL;
#endif
```

## 3. Call-site trace (actual pinned implementation)

> Line numbers below are the pinned pre-T06-patch numbers. After patch `0002`
> is applied, the patch file is authoritative for the changed regions; the
> unchanged call sites keep their meaning.

| Site | Behaviour | Consequence for the 64 MiB backing |
|---|---|---|
| `addresses.hpp:10` `mem_size` | committed size and heap bound | 64 MiB on Switch; heap = `mem_size - heap_offset` |
| `addresses.hpp:12` `allocation_size` | desktop VA reservation and `munmap` length | unused on the Switch branch |
| `recomp.cpp:841-864` | allocation and protection | replaced by `sssvnx_rdram_allocate(mem_size)` |
| `recomp.cpp:902-910` | release | replaced by `sssvnx_rdram_release(rdram)` |
| `recomp.cpp:494-524` `init()` | writes IPL3 globals; loads the first 1 MiB at the entrypoint; overlay load at `0x1000` | all within the first 8 MiB |
| `pi.cpp:64-85` `do_rom_read`/`do_rom_pio` | write ROM bytes through `MEM_B` | destinations are RDRAM addresses; the 1 MiB boot DMA is within 8 MiB |
| `heap.cpp:32-42` `init_heap` | heap at `0x81000000` (16 MiB), 48 MiB | exactly the probe configuration |
| `recomp.cpp:751` | `init_heap(mod_rdram_start + mod_ram_used)` | mods are fail-closed by the stub; `load_mods` returns `mod_ram_used = 0` |
| `addresses.hpp:20` `mod_rdram_start` | `0x81000000` | 16 MiB offset; first byte of the arena |
| `recomp.h:95-108` `MEM_*` | `rdram + (addr - 0xFFFFFFFF80000000)` | valid for sign-extended KSEG0 addresses below `0x84000000` |
| Generated code (`RecompiledFuncs/*.c`) | sign-extends 32-bit constants via `S32` and uses `MEM_*` | KSEG0 only in the analysed set; KSEG1/KSEG2 offsets are 512 MiB/1 GiB and unsupported |
| `run_thread_function` (`recomp.cpp:476-492`) | creates a `recomp_context`, calls `get_function(addr)` | stack and function table are host objects; only guest memory uses RDRAM |
| RT64 (`appCore.RDRAM = rdram`) | renderer reads framebuffers and display lists | game framebuffers live in the first 8 MiB |
| RSP (`librecomp/src/rsp.cpp`) | DMEM is a separate 4 KiB buffer; task data is RDRAM | no extra RDRAM requirement |
| o1heap (`heap.cpp:9-11`) | arena object at `&rdram[heap_offset]` | 48 MiB arena, power-of-two payload behaviour measured |

### 3.1 Address aliases

- `MEM_*` expects the **sign-extended** guest address
  (`0xFFFFFFFF8xxxxxxx`). A zero-extended `0x81000000` lands at 4 GiB + 16 MiB
  and is invalid under this backing; the probe records it as rejected.
- KSEG1 (`0xAxxxxxxx`) and KSEG2 (`0xCxxxxxxx`) aliases are outside a 64 MiB
  backing by construction. The T05a probe recorded the arithmetic and marked
  the aliases unsupported. **No automated whole-program alias analysis is
  recorded**: an earlier static reading found no such access in SSSV's generated
  code, but that claim is not backed by a reproducible tool/command and is
  therefore **NOT PERFORMED** as evidence. It remains an open hardware-diagnostic
  risk; the documented 128 MiB fallback moves the ceiling but does not fix the
  out-of-range class.
- The two guest mappings that matter for startup are the entrypoint region and
  the first 1 MiB DMA (both below 8 MiB), plus the 48 MiB heap at 16 MiB.

## 4. Allocator contract

`switch/source/nx_rdram.cpp`:

- exactly one allocation per process;
- rejects any size other than 64 MiB (a stale runtime patch fails closed);
- `aligned_alloc(4096, 64 MiB)` + `memset(0)`;
- `svcGetInfo` total/used memory logged at allocation time;
- `release` accepts only the pointer it returned;
- on failure returns `nullptr`; `recomp::start` calls its normal
  `error_handling::message_box` and returns before spawning threads.

This is the **previously hardware-validated** strategy: the T05a memory probe
allocated one 64 MiB `aligned_alloc` region in application mode and passed
78/78 checks on the console.

## 5. Guard-region limitation (explicit)

Desktop protects everything above `mem_size` with `PROT_NONE`, so an invalid
guest address faults. Horizon has no equivalent reservation here, and the port
does **not** silently mask or remap invalid addresses into the backing store.
The limitation is:

- an address inside `0x80000000..0x84000000` maps into the 64 MiB buffer;
- an address above `0x84000000` reads or writes beyond the buffer — it is
  undefined behaviour, not a catchable fault;
- the integration adds stage diagnostics and logs the first display-list
  address/ucode/data pointers, but **canaries alone do not prove arbitrary
  out-of-range accesses safe**.

The 64 MiB ceiling remains a supported hypothesis, not a proof of full gameplay
compatibility. The gameplay pointer trace in the reassessment remains a later
gate. If a real access above 64 MiB is measured, the documented fallback is
128 MiB with the same layout (one configuration change, no silent growth).

## 6. Invariants verified before hardware

| Invariant | Verification |
|---|---|
| 64 MiB, 4096-aligned, zeroed | allocator source; same primitive as the 78/78 probe |
| Guest base mapping | `MEM_*` arithmetic: `0x80000000 -> offset 0`, `0x81000000 -> 16 MiB`, last byte `0x83FFFFFF -> 64 MiB - 1` |
| Heap start/size | `init_heap(0x81000000)` -> `heap_offset = 16 MiB`, `heap_size = 48 MiB` |
| PI handles/patch region | `0x80800000` (8 MiB) and `0x80801000` (8 MiB + 4 KiB) inside the backing |
| Boot DMA | 1 MiB at entrypoint; within the first 8 MiB |
| Ownership | `recomp::start` allocates, passes to the game thread, renderer binds a non-owning pointer, release after all joins |
| Failure path | allocator returns null before any thread; `message_box` logs and returns |
| No size masking | the allocator rejects any size other than the compiled `mem_size` |

## 6.1 Hardware result - 78-check fixture through the real allocator

Run `t06-mem2-20261211-2105`, artifact
`7B0BE8759C389973C58A1951D47213D2FDD3E6442432E225A413AB102F0A6ACE`
(local and on-card SHA-256 match), mode `--mem-probe`:

```text
[rdram] allocated base=0x3efe7d000 size=0x4000000 align=4096 zeroed=1
        total_mem=3343908864 used_mem=3339763712
[mem-probe] SUMMARY checks=78 failures=0
[mem-probe] RESULT: PASS
[rdram] released
MEMFIXTURE: PASS checks=78 failures=0
RESULT: PASS stage=memfixture checks=78 failures=0
```

The app-level 78/78 result is real. The cited nxlink log ends at `exiting ...`
and does not contain an `APP_EXIT` marker; the HIL record therefore says
`app_exit_clean: false` and `verdict: FAIL`. `APP_EXIT` was added to the
mem-probe mode after this run, but no later mem-probe run was performed, so the
clean-exit marker is **NOT CAPTURED**. The 78/78 result is unaffected.

This exercises **the exact allocator** (`aligned_alloc` + `memset` + release)
and the exact T05a fixture (T0-T7, 383/23 capacity counts, 1000 alloc/free
cycles). The first fixture attempt (`t06-mem-20261211-2100`) also passed 78/78
but was reported with `checks=0` because the sink matched the line prefix
without the scanner's leading spaces; that reporting bug is fixed and the
second run is authoritative.

## 6.2 Real `recomp::start` allocation and timer-thread root cause

Run `t06-game6-20261211-2220` allocated `base=0x1278db000`, 64 MiB, zeroed,
then printed `Initializing recomp heap at offset 0x01000000 with size
0x03000000` (48 MiB arena). The first timer-fixed run had failed on the
game-start thread with `Function not implemented`: newlib's `pthread_detach` on
Horizon calls an unset `__syscall_thread_detach` and returns `ENOSYS` (0x58),
so `init_timers`'s `std::thread::detach()` threw. Patch `0002` now leaks one
joinable timer-thread handle on `__SWITCH__` (the OS reclaims it at process
exit) and guards the cleaner/event joins with `joinable()`. Because that timer
thread can still dereference RDRAM after the event/scheduler joins, the
Switch branch does **not** release RDRAM in `recomp::start`; the process is
exiting and the OS reclaims it. The `--mem-probe` mode still tests release
directly. Desktop behaviour is unchanged.

**Memory-pressure finding (control result).** At the game run's allocation,
`svcGetInfo` reported only **4,145,152 B (3.95 MiB) free**, and the 1280x720x4
readback buffer is **3,686,400 B (3.52 MiB)**, so memory pressure was a leading
hypothesis. The **no-readback control** (`t06-norb-20261211-2250`, artifact
`3823021C…`) loses the device identically at `update_screen #3/#4`, before the
first `send_dl`. The capture buffer is therefore **ruled out** as the necessary
cause; the game's first 16-bit VI presentation remains the common path. The
next check is a known-good 32-bit VI control with the same entrypoint and a
present-result counter.

## 7. Companion runtime patches in the same recorded diff

1. **Thread hooks (`ultramodern/src/threads.cpp`).** `set_native_thread_name`
   and `set_native_thread_priority` had no `__SWITCH__` arm; they are explicit
   no-ops (no clock/scheduler changes, no unavailable `pthread_setname_np`).
2. **Renderer-failure startup path (`librecomp/src/recomp.cpp`).** The game
   thread catches a renderer-initialisation exception under `__SWITCH__`, logs
   it, sets `exited` and returns instead of terminating the process.
3. **Join guards (`ultramodern/src/events.cpp`).** `join_event_threads` checks
   `joinable()` before each join, so a renderer setup failure that never created
   the VI thread still reaches the normal RDRAM release path. Desktop threads
   are always joinable, so Windows/Linux behaviour is unchanged.
4. **Timer thread (`ultramodern/src/timer.cpp`).** `pthread_detach` is ENOSYS
   on Horizon; the timer thread is kept joinable but its `std::thread` handle is
   intentionally leaked (one handle per process) instead of throwing.
5. **Thread cleaner (`ultramodern/src/threads.cpp`).** `join_thread_cleaner_thread`
   checks `joinable()` so a failure before `init_thread_cleanup` does not throw
   in the shutdown path.

## 8. What is not done here

- No gameplay pointer trace and no proof that all gameplay addresses stay below
  64 MiB.
- No 128 MiB fallback unless hardware demand requires it.
- No production allocator hardening beyond the single-allocation contract.
- No change to the renderer route, driver or ADR 0003B.
