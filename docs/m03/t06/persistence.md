# T06 persistence consolidation - Horizon save finalization (2026-12-12)

- **Scope:** the save-file write failure that made every final T06 hardware run
  report `failures=1` / `RESULT: FAIL`. Rendering, VI, presentation, shutdown,
  the Option P driver and every accepted architecture decision are unchanged.
- **Starting checkpoint:** `39f6e391cd4979c7c511278029d93a14463e434e`,
  branch `main`, clean tree.
- **Production change:** one narrow `__SWITCH__` patch to the pinned
  N64ModernRuntime, `docs/m03/patches/0004-n64modernruntime-switch-save-finalize.patch`.
  No renderer, driver, RDRAM, JIT/mod, RSP or game-code change.
- **Status:** implementation and host fixture complete; hardware persistence
  evidence is recorded in section 5 and the frozen evidence directory named there.
  This is a **normal-operation** persistence fix, not a crash-consistency or
  power-loss guarantee.

---

## 1. Exact failure

### 1.1 Registration and path

| Item | Value | Evidence |
|---|---|---|
| Game id | `sssv.n64.us.1.0` | `switch/game/src/main.cpp` registration |
| Save type | `recomp::SaveType::Eep4k` | upstream desktop registration `SSSV-upstream/src/main/main.cpp:665` ("SSSV uses EEPROM"); `switch/game/src/main.cpp` registers the same |
| Save buffer size | `0x200` (512 bytes) | `librecomp/src/pi.cpp` `get_save_size(Eep4k)` |
| Runtime config path | `sdmc:/switch/sssvnx-game` | `register_config_path(kConfigPath)` |
| Primary path | `sdmc:/switch/sssvnx-game/saves/sssv.n64.us.1.0.bin` | `set_save_file_path(u8"", current_game_id())` |
| Temporary path | primary + `.temp` | `open_output_file_with_backup` |
| Backup path | primary + `.bak` | `finalize_output_file_with_backup` |
| Parent directory | created by `mkdir` in `main` and `create_directories` in `read_save_file` | not the failure |

ROM loading from the SD card succeeding does not prove the save directory or
filesystem operations are equivalent; the save path was verified independently.

### 1.2 Failing operation and mechanism

`update_save_file()` writes the 512-byte save buffer to the temporary file, then
calls `recomp::finalize_output_file_with_backup()`. The pinned implementation
uses `std::filesystem::copy_file()` for both steps:

1. if the primary exists, copy primary -> backup with `overwrite_existing`;
2. copy temp -> primary with `overwrite_existing`;
3. remove the temp file.

The actual hardware failure is at the first `copy_file` call and is more
specific than the reference patches' `fchmod` note:

1. libnx 4.12.0 `fsdev_fstat()` (and therefore `fsdev_stat()`) zeroes the
   `struct stat` and fills only size, mode and timestamps. `st_dev` and
   `st_ino` remain **0**.
2. libstdc++'s `equiv_files()` compares `st_dev` and `st_ino`. With both zero
   for every file, it reports that any two distinct files are the same file.
3. `do_copy_file()` checks `equiv_files()` **before** opening the destination
   and returns `std::errc::file_exists` (`EEXIST`, 17). It never reaches
   `open(O_TRUNC)` or `fchmod`.
4. Hardware observation: `copy_file(src, dst, overwrite_existing)` returned
   `ec=17 "File exists"`, and the existing 8-byte destination was unchanged
   (size 8, not truncated).
5. libnx `fsdev_fchmod()` independently returns `ENOSYS` (errno 88), confirmed
   directly on a disposable file, but it is not the step that fails first for
   `copy_file`. If the zero-inode problem were fixed, the next failure would be
   the `fchmod` after `O_TRUNC`, which could leave the destination truncated.

Consequences for the observed T06 runs:

- the save operation fails in finalization (`copy_file`), not directory
  creation, mount initialization, space, or the stream write;
- on this toolchain the failed `copy_file` does **not** truncate the
  destination, because it fails before the open; the temp file remains complete;
- the app reports the save error and `failures=1`;
- the reference ports' rename rotation avoids both the zero-inode equivalence
  check and the `fchmod` path.

The frozen T06 logs show the message-box path immediately after
`STAGE: entrypoint-return` and before `STAGE: first-send-dl`, which is
consistent with the game's early EEPROM save write. The exact
`std::error_code`/`errno` is captured by the disposable diagnostic in section
5:
`copy_file ec=17`, `chmod/fchmod errno=88`, and rename-with-existing-
destination `EEXIST` with both files intact.

### 1.3 Local toolchain confirmation

| Check | Result |
|---|---|
| Installed compiler | `aarch64-none-elf-g++ (devkitA64) 16.1.0` |
| `aarch64-none-elf/include/c++/16.1.0/aarch64-none-elf/bits/c++config.h` | `_GLIBCXX_USE_FCHMOD 1`; `_GLIBCXX_USE_FCHMODAT` and `_GLIBCXX_USE_COPY_FILE_RANGE` undefined |
| `libstdc++.a(fs_ops.o)` disassembly of `do_copy_file` | `bl fchmod` at `do_copy_file+0x138`, result checked with `cbnz w0` before the copy loop |
| libnx v4.12.0 `fs_dev.c` (SHA-256 `6A0138DF373FFCA4D1237854B5A3CD24742FC4EE696A122C4DAEAE2CF83CA2B4`) | `fsdev_chmod` and `fsdev_fchmod` return `ENOSYS`; `fsdev_rename` forwards to `fsFsRenameFile`; `fsdev_fsync` forwards to `fsFileFlush`; `fsdev_fstat` zeroes `struct stat` and leaves `st_dev`/`st_ino` at 0 |
| libstdc++ `ops-common.h` `equiv_files` | compares `st_dev` and `st_ino`; `do_copy_file` returns `EEXIST` when they match |
| Hardware observation (2026-12-12) | `copy_file` `ec=17 File exists`, destination unchanged; `chmod`/`fchmod` `errno=88`; rename-with-existing-destination `EEXIST` with both files intact |

The active implementation is the installed devkitA64 build, not an assumed
upstream configuration: the disassembly proves the `fchmod` call is present in
the shipped `libstdc++.a`, and the hardware diagnostic proves the earlier
`equiv_files` check fails first. The reference patches' `fchmod` explanation is
true as a second incompatibility but does not describe the observed first
failure.

---

## 2. Reference-first analysis

### 2.1 N64ModernRuntime (pinned)

| Field | Value |
|---|---|
| Repository | `https://github.com/N64Recomp/N64ModernRuntime` |
| Commit | `ca568b6ad79b9029d14077f0c3ffa757727c5559` |
| Source | `librecomp/src/files.cpp`, `librecomp/src/pi.cpp` |
| Pristine SHA-256 | `files.cpp` `81A7E94F53859B5CA534C9E864D460A819EB1D2EBE5415D4BFEB4631509F7887`; `pi.cpp` `30189D04FE830F26EE69EC0F3AAE8A4E37FFEDC74CFEE3294D5AC135038F90CA`; `files.hpp` `CFBB1CCFDCBABEF84A5B3A500628ABCD53B9740932A1A9C2ADC9E8B7BD11CCE9` |
| Functions | `open_output_file_with_backup()`, `finalize_output_file_with_backup()`, `open_input_file_with_backup()`, `open_input_backup_file()`, `update_save_file()`, `read_save_file()`, `ultramodern::init_saving()`, `join_saving_thread()` |

The read path opens the primary and falls back to the backup when the primary
cannot be opened. The project additionally retries the backup when the primary
opens but its read is short, so a truncated primary does not silently suppress
an available valid backup. A present-but-size-correct corrupt file is still not
detected; that is recorded as a limitation (section 8).

### 2.2 Reference Switch ports (exact branch snapshots)

| Project | Branch | Commit | Runtime submodule | Relevant patch | Local patch SHA-256 | Adopted / rejected |
|---|---|---|---|---|---|---|
| DK64Recomp-NX | `nx` | `c8d12fe20ff1ab2f1136948b36f0a9a197feb3a9` | `8fe786b52177d087821cf3affb85296f663b508d` | `switch/patches/n64modernruntime.patch` | `5219E3D533CC14CE80A9BEF58C12FB2B9A147C132DF228282F249FCE4AF45011` | adopted the rename-rotation pattern; rejected the unconditional backup removal, the JIT/mods changes and the other Runtime changes |
| MegaMan64Recomp-NX | `main` | `3970135e4e3707cee59920c6cd1974fd9bb9ffc7` | `9ae9dbbe41cafcd6f425135c726aebe80777d682` | `switch/patches/runtime-switch.patch` | `BBFE630E431B9CB9DDC68AF3B5C561DBB7F1CFAC0E407E1BDA42DE9D4D75D659` | same pattern; it independently uses the same unconditionally removed backup, which this project corrects |
| BM64Switch | `main` | `41ae3937a72963cc666fb9661bf82d9d7efe88a6` | `0bb76b0fc7078cdec37ec3d220af4aaf8212c611` | `lib-patches/N64ModernRuntime-switch.patch` | `1D6A6ABE085C2320029ECC4751E727B7A4C085868F9EDE3206812A9690EB5BD5` | viable stdio byte-copy alternative; **not chosen** because the rename rotation is smaller, preserves the existing naming/backup concept, and is already proven by two independent ports |

Reference build integration:

- DK64: `switch/build.sh` applies `switch/patches/n64modernruntime.patch` with
  `git apply`, guarded by `git apply --reverse --check` so it is idempotent.
- MegaMan: `switch/build.sh` does the same for
  `switch/patches/runtime-switch.patch`.
- BM64: `tools/setup.sh` applies `lib-patches/N64ModernRuntime-switch.patch`.

All three repositories are GPL-3.0. The reference patches identify
`fchmod`/`copy_file` as the reason for the Switch branch. **The local hardware
diagnostic refines that explanation**: on this toolchain `copy_file` fails
first at the zero-inode `equiv_files` check (`EEXIST`), before `fchmod` is
reached. The rename rotation is still the correct compatible correction for
both problems. The references do not contain independent proof of every
failure/recovery case; this project adds the backup-preservation rules in
section 3.

### 2.3 libnx and libstdc++ references

- libnx v4.12.0 `fs_dev.c`:
  `https://raw.githubusercontent.com/switchbrew/libnx/v4.12.0/nx/source/runtime/devices/fs_dev.c`
  (SHA-256 as above). Compatibility facts: `chmod`/`fchmod` `ENOSYS`; regular
  file rename -> `fsFsRenameFile`; `fsync` -> `fsFileFlush`.
- GCC 16.1.0 `libstdc++-v3/src/filesystem/ops-common.h` (SHA-256
  `C96F36F11B22E53CE1750B9D858A5102F1F0F5FE8B0E47A96658714D0F52106E`)
  and `ops.cc` (SHA-256
  `2887327A70420D036AF1E9B0B2724159D22A0DA2B7E794320B3DE63330B06DBC`).
  `do_copy_file` first checks `equiv_files` (`st_dev`/`st_ino`); when they
  match it returns `EEXIST` before opening. Otherwise it opens the destination
  with `O_TRUNC`, calls `fchmod`, and only then copies. The local installed
  archive was checked separately (section 1.3).

### 2.4 Licensing and provenance

The new patch is a GPL-3.0 section 5(a) modification notice against the pinned
Runtime. It records the three reference revisions and the adopted pattern in
its header and in `THIRD_PARTY_NOTICES.md` section 1.1c. No reference source file is
copied wholesale; only the established platform behavior is reimplemented
against the actual pinned function. The reference repositories are GPL-3.0 and
their inputs are not redistributed here.

---

## 3. Production implementation

### 3.1 Patch identity

| Item | Value |
|---|---|
| Patch | `docs/m03/patches/0004-n64modernruntime-switch-save-finalize.patch` |
| SHA-256 | `4BAAA03980C48D119B7B99F25CC10EE26C5073969AD7018FD3F90E65D040BE6F` |
| Base | N64ModernRuntime `ca568b6...`; applies cleanly after 0001/0002 (verified with `git apply --check` in a detached worktree at the pin; the applied diff equals the working-tree diff) |
| Changed files | `librecomp/include/librecomp/files.hpp`, `librecomp/src/files.cpp`, `librecomp/src/pi.cpp` |
| Patched SHA-256 | `files.cpp` `C4D3F3C6393BCDBFC7715C975854A2437B588B10389C6D254DEB65C0767F97F1`; `pi.cpp` `2DA379265D03F64DC7C4DC4DDA08CF48A59D83F469E306C41F3727240F65D613`; `files.hpp` `98DCF6939F02BDC143C2FBDF80D3293EC1B85BC8EBB827587B9C13CAD0C467CB` |

### 3.2 `__SWITCH__` finalize behavior

`finalize_output_file_with_backup(filepath, expected_size)`:

1. `file_size(temp)` must succeed; if `expected_size` is not
   `recomp::no_expected_size`, the size must match exactly. No mutation occurs
   before this check.
2. `exists(primary, ec)`: a set `ec` is an inspection error, not "absent";
   return failure.
3. When `expected_size` is known, `file_size(primary)` must match it before the
   primary is allowed to replace the backup. A set `ec` fails.
4. If the primary exists and is complete:
   - inspect the backup; a set `ec` fails;
   - remove the existing backup only now (Horizon rename does not replace an
     existing destination);
   - rename primary -> backup; failure returns without touching the primary.
5. If the primary exists but is incomplete (for example the zero-length file
   the old `copy_file` path created), remove only the invalid primary and keep
   the existing backup; the complete temp can then be promoted.
6. Rename temp -> primary. On failure, if a complete primary had moved to the
   backup, attempt to restore backup -> primary; keep the complete temp file;
   return failure.
7. On success the temp file has been moved to the primary; no temp remains.

Preserved invariants:

- a failed finalization never truncates the primary; a complete primary is only
  renamed;
- an incomplete primary is never promoted to the backup; it is removed while
  the backup stays;
- a valid backup is not deleted when the primary is absent, unreadable or
  incomplete (the reference patches remove it unconditionally);
- a complete temp file is required before any rotation;
- write, flush, close and finalize failures all return failure and emit the
  existing message box; no false success is reported;
- the read path keeps the open-failure `.bak` fallback and adds a short-read
  fallback; arbitrary size-correct corruption is not detected;
- the desktop branch is byte-for-byte the original behavior; the new
  `expected_size` parameter defaults to `no_expected_size` for the existing
  `config.cpp`/`mods.cpp` callers.

### 3.3 `update_save_file()` and the saving thread

`update_save_file()` now:

- holds the save-buffer mutex only around the write;
- checks `good()` after `write` and after an explicit `flush`;
- calls `close()` and checks `fail()`;
- only then calls finalize with the exact save-buffer size.

The saving thread no longer exits as soon as `exited` is set. It runs until
`join_saving_thread()`, which is called after the game and event threads are
joined; it then drains any pending write signals and performs one final write
before returning. This removes the pre-existing race where a save signaled just
before quit could be dropped. It does not change the coalescing limit or the
save-buffer ownership.

### 3.4 What is intentionally not changed

- Save type, save filename construction, `.temp`/`.bak` suffixes, save buffer,
  EEPROM entry points, save thread architecture (apart from the drain).
- The read helper API and the open-failure `.bak` fallback; `read_save_file`
  only adds a short-read retry.
- RDRAM sizing/ownership, renderer, RT64, NVK/Plume, VI, timer/RDRAM lifetime.
- No fake `chmod` success, no global POSIX override, no second save subsystem,
  no new filesystem driver.

---

## 4. Host-side validation

`tools/m03/t06/save_finalize_host.cpp` compiles the actual patched
`files.cpp` with `-D__SWITCH__` and exercises the helper logic on a host
filesystem. It is not Horizon evidence.

Command (MSVC x64, VS 18 BuildTools; the exact script is
`out/m03-t06/save-fixture/build.cmd`):

```
cl /nologo /EHsc /std:c++20 /D__SWITCH__ /I<runtime>/librecomp/include \
   /I<runtime>/librecomp/include/librecomp /I<runtime>/librecomp/src \
   tools/m03/t06/save_finalize_host.cpp <runtime>/librecomp/src/files.cpp
```

Result: **32/32 PASS**:

- first save: primary A, no backup;
- replacement: primary B, backup A, no temp;
- further replacement with an existing backup: primary C, backup B (the
  remove-existing-backup path);
- short temp (100 bytes vs 512): rejected, primary C preserved, temp preserved;
- truncated primary (0 bytes) with backup B: invalid primary removed, backup B
  preserved, new temp D promoted;
- primary absent with backup B: new temp E promoted, backup B preserved;
- missing temp: rejected, primary E and backup B preserved.

This proves the ordering and the backup-preservation rule; it does not prove
Horizon rename/remove behavior. The hardware diagnostic in section 5 does.

---

## 5. Hardware validation

Artifact family: `t06-save-1`; NRO SHA-256, ELF, map and NACP are recorded in
the frozen directory and in section 5.4. The application is the normal production
integration built from the same pinned inputs, with the diagnostic mode
selected only by argv.

### 5.1 Diagnostic design

`--save-diag=first|verify --save-diag-folder=<id> --run-id=<id>` replaces the
game entrypoint with a disposable Runtime persistence round trip. It uses:

- the real registered game entry (save type `Eep4k`),
- the real Runtime `init_saving` / save buffer / saving thread,
- the real EEPROM entry points (`osEepromLongWrite_recomp` /
  `osEepromLongRead_recomp`),
- the real `update_save_file` / `finalize_output_file_with_backup`,
- the real save path, switched with `ultramodern::change_save_file()` to
  `sdmc:/switch/sssvnx-game/saves/save-diag-<id>/sssv.n64.us.1.0.bin`.

The production primary/backup is never written by the diagnostic: the normal
`init_saving` read of the production save occurs before the entrypoint, and the
entrypoint then switches to the isolated folder. The app verifies its own
disposable files and logs sizes and XXH3 hashes only; the HIL external read
restriction is unchanged.

### 5.2 Phase `first`

- payload A -> wait for primary A;
- payload B -> wait for primary B and backup A;
- direct helper tests (first save, short-temp rejection, backup fallback,
  `copy_file` error/truncation, `chmod`/`fchmod` errno, rename-with-existing
  destination behavior);
- payload C written, then a controlled quit with the write still pending; the
  saving thread must drain it.

### 5.3 Phase `verify` (new process, same folder)

- `change_save_file` loads the primary through `read_save_file`;
- the EEPROM read path returns payload C; the primary and backup are checked
  app-side.

### 5.4 Results

Final artifact family (frozen in `out/frozen/m03-t06-save-20261212/`):

| Item | Value |
|---|---|
| Build ID | `t06-save-1` |
| NRO | `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` (18,980,920 B) |
| ELF | `515178861898176EB14099D6DC822607BB66A15BFC679B4EC55774E149A48DC4` (134,819,128 B) |
| Map | `C973FDD3CF7B7D1E33AA59A6B0C1B3A229059BBBE6EBACDF297BE851A60DB3FE` (11,331,491 B) |
| NACP | `A06EFB7D3F4BC8CD1C7492BDC02E783BFE48D18149B6D2297F5BD8EB59D337E6` (16,384 B) |

| Run | UTC window | Result | HIL verdict |
|---|---|---|---|
| `t06-save-diag-first-20261211-2350` | 23:29:52-23:30:48 | `RESULT: PASS entrypoint=1 checks=23 failures=0 forced=0 grace=0 how=clean` | PASS |
| `t06-save-diag-verify-20261211-2353` | 23:30:53-23:31:53 | `RESULT: PASS entrypoint=1 checks=13 failures=0 forced=0 grace=0 how=clean` | PASS |
| `t06-save-game-r1-20261211-2355` | 23:32:01-23:34:32 | `RESULT: PASS entrypoint=1 checks=10 failures=0 forced=0 grace=0 how=clean` | PASS |
| `t06-save-game-r2-20261211-2357` | 23:34:39-23:37:16 | `RESULT: PASS entrypoint=1 checks=10 failures=0 forced=0 grace=0 how=clean` | PASS |

All four: `deployment_method=nxlink`, local/on-card NRO hash match
`7D754719...`, unique `RUN_ID` marker, `APP_EXIT=clean`, `forced=0`, `grace=0`,
post-exit capture, input cleared.

Phase `first` actual evidence:

```
[save-diag] phase=first path=sdmc:/switch/sssvnx-game/saves/save-diag-t06-20261211-2350/sssv.n64.us.1.0.bin
[save-diag] eeprom-write tag=A size=512 xxh3=AE4855483B69759A
SAVE_DIAG: PASS first-save
[save-diag] eeprom-write tag=B size=512 xxh3=A1B7568588F38EFB
SAVE_DIAG: PASS replacement-save
SAVE_DIAG: PASS previous-generation-backup
SAVE_DIAG: PASS no-temp-after-success
[save-diag] eeprom-read size=512 xxh3=2123BA8E30BA4A1A
SAVE_DIAG: PASS runtime-short-primary-fallback
SAVE_DIAG: PASS helper-first-save
SAVE_DIAG: PASS short-temp-rejected
SAVE_DIAG: PASS backup-read-fallback
[save-diag] copy_file ec=17 category=generic message=File exists dest_size=8
SAVE_DIAG: OBSERVED copy-file-reports-error ...
SAVE_DIAG: UNEXPECTED copy-file-truncates-dest
[save-diag] chmod result=-1 errno=88 (Function not implemented)
[save-diag] fchmod result=-1 errno=88 (Function not implemented)
[save-diag] rename-existing-destination ec=17 category=generic dest_size=3 source_exists=1
[save-diag] eeprom-write tag=C size=512 xxh3=DFB9495AF1FB86C2
[save-diag] final primary_size=512 backup_size=512 temp_exists=0 primary_xxh3=DFB9495AF1FB86C2 backup_xxh3=A1B7568588F38EFB
SAVE_DIAG: PASS shutdown-drained-final-write
SAVE_DIAG: PASS shutdown-preserved-backup
SHUTDOWN: clean
APP_EXIT=clean
RESULT: PASS entrypoint=1 checks=23 failures=0 forced=0 grace=0 how=clean
```

`UNEXPECTED copy-file-truncates-dest` is an **observation**, not a run failure:
it records that the fchmod/truncation hypothesis was not the first observed
failure. The `copy_file` call returned `EEXIST` before opening the destination,
so the destination stayed at 8 bytes. The platform observations are deliberately
not counted as failures.

Phase `verify` actual evidence:

```
[save-diag] phase=verify path=sdmc:/switch/sssvnx-game/saves/save-diag-t06-20261211-2350/sssv.n64.us.1.0.bin
[save-diag] eeprom-read size=512 xxh3=DFB9495AF1FB86C2
SAVE_DIAG: PASS cross-process-runtime-load
SAVE_DIAG: PASS cross-process-file-primary
SAVE_DIAG: PASS cross-process-file-backup
[save-diag] final primary_size=512 backup_size=512 temp_exists=0 primary_xxh3=DFB9495AF1FB86C2 backup_xxh3=A1B7568588F38EFB
SAVE_DIAG: PASS verify-process-primary
SAVE_DIAG: PASS verify-process-backup
SHUTDOWN: clean
APP_EXIT=clean
RESULT: PASS entrypoint=1 checks=13 failures=0 forced=0 grace=0 how=clean
```

This proves the disposable Runtime save buffer, saving thread, finalize and
read path across processes. It does not prove game progress.

Experiment note (bounded diagnostic loop): the first diagnostic attempt
(`t06-save-diag-first-20261211-2325`) failed 6/23 because the test passed raw
RDRAM offsets to the EEPROM entry points, which expect KSEG0 guest addresses,
and staging did not account for the N64 big-endian `MEM_B` byte order. The fix
uses `0xFFFFFFFF80001000`/`0xFFFFFFFF80002000` and word-reverses the staging
buffer. The failed attempt is kept in `out/hil/runs/` as a diagnostic record;
it is not used as persistence evidence and did not change the production code.

### 5.5 Production game regression

Both runs used the final NRO above with `--no-readback --seconds=120
--task-grace=0`.

| Run | Save state after shutdown | Graphics/shutdown |
|---|---|---|
| `t06-save-game-r1-20261211-2355` | `[save] primary_size=512 backup_size=0 temp_exists=0`; no save error | `STAGE: first-send-dl`; NVK device present; no Vulkan errors; `SHUTDOWN: clean`/`APP_EXIT=clean`; `forced=0`, `grace=0`; `RESULT: PASS`, `failures=0` |
| `t06-save-game-r2-20261211-2357` | same sizes; no save error and no new save write (the game did not change the save) | same clean markers and `RESULT: PASS` |

The real game's early EEPROM write now creates a 512-byte production save
(`sdmc:/switch/sssvnx-game/saves/sssv.n64.us.1.0.bin`) with no message box and
no failure counter. Run r2 starts with that save present; it is loaded through
the Runtime read path and the game emits no new write, so the backup stays
empty. This is **game-generated save creation**; it is **not** a demonstrated
game-progress reload. The final artifact is uninstrumented, so no
graphics-task counter is claimed for it; the earlier counter artifacts
(`FFA1B1B3...` 569/569 and `C300E76C...` 1181/1181) remain separate evidence,
and the final artifact's `first-send-dl` confirms the real game task path.
Readback is disabled and no diagnostic readback buffer was allocated.

---

## 6. Official T06 reconciliation

The official T06 matrix (milestone file) is A-H:

| Stage | Official predicate | Recorded status | Evidence / caveat |
|---|---|---|---|
| A | T05 formally closed | PASS | T05 closure record; owner observation |
| B | Native Runtime allocation integrated/executed | PASS | 78/78 fixture; `recomp::start`; final artifact runs |
| C | Full link with real generated SSSV functions | PASS | ELF/map; 34 generated units; NVK/libnx |
| D | NRO starts, reaches Runtime init | PASS | final runs; renderer setup/VI |
| E | Real game entrypoint executes | PASS | `STAGE: entrypoint`; game continues |
| F | Real game graphics task reaches RT64 | PASS | 428-1297 real `send_dl`; F3DEX `detected_id=6`; no fallback; no device loss after the empty dummy |
| G | First game frame rendered/presented | PASS (panel-observed only) | owner observed game rendering on `2C2A4CA2...`; same behavior on `F14EEB73...`; instrumented counter artifacts 569/569 and 1181/1181; **no GPU readback** |
| H | Controlled shutdown + repeatability | PASS | seven same-artifact runs in two families; `SHUTDOWN: clean`/`APP_EXIT=clean`; `forced=0`, `grace=0` |

Reconciliation details:

- The official milestone wording for G is "first game frame
  rendered/presented" and the acceptance text explicitly allows a named human
  observation. It does **not** name GPU readback. The historical report section 19
  used the stricter phrase "rendered / read back" and marked G-render FAIL; the
  continuation's `PASS (panel-observed only)` is a clarification against the
  actual official wording, not a new acceptance definition. No owner waiver is
  required under the official text. The absence of readback, image capture and
  pixel comparison remains an evidence limitation and must not be described as
  pixel-perfect.
- The 569/569 and 1181/1181 counters belong to the instrumented counter builds,
  not to the final uninstrumented `F14EEB73...`. The final artifact's
  presentation evidence is the owner panel observation plus the unchanged game
  VI path; do not merge the counter builds into a claim about one artifact.
- H's shutdown predicates pass independently of the HIL aggregate verdict. The
  prior HIL verdicts were FAIL because `app_result_pass` consumed the
  application's `RESULT: FAIL` from the save failure; the `app_exit_clean`
  predicate itself passed. H is a T06 stage; the HIL aggregate is a harness
  predicate.
- Save persistence is **outside** the official A-H matrix: the T06 scope
  amendment (T06-D1..D4) explicitly excludes persistence work, and the A-H
  predicates are startup, execution, rendering/presentation and shutdown. The
  previous report's classification is therefore consistent, but it is an
  explicit scope exclusion, not a waiver of a save predicate.
- M04 remains `PENDING`. This task does not close M03-T07, M04 or M05.

---

## 7. Evidence consistency and timestamps

The T06 continuation run ids and directories contain `20261212` and the
owner-observation id contains `2212`, while the authoritative `result.json`
fields are:

| Run | `startedUtc` | `completedUtc` |
|---|---|---|
| `t06-final-r1-20261212` | 2026-12-11T22:04:54Z | 2026-12-11T22:07:26Z |
| `t06-final-r2-20261212` | 2026-12-11T22:07:29Z | 2026-12-11T22:10:02Z |
| `t06-panel-observe-20261212-2212` | 2026-12-11T22:10:32Z | 2026-12-11T22:13:04Z |
| `t06-final2-r1-20261212` | 2026-12-11T22:31:36Z | 2026-12-11T22:34:08Z |
| `t06-final2-r2-20261212` | 2026-12-11T22:34:15Z | 2026-12-11T22:36:47Z |
| `t06-final2-panel-20261212` | 2026-12-11T22:36:54Z | 2026-12-11T22:39:26Z |
| `t06-final2-panel2-20261212` | 2026-12-11T22:44:43Z | 2026-12-11T22:47:16Z |

The host timezone is W. Europe Standard Time (UTC+1 in December). Local times
were 23:04-23:47 on **2026-12-11**, and the commits are dated
2026-12-11 23:43-23:48 +0100. The harness's `new_run_id()` uses
`datetime.now(timezone.utc)` plus a random suffix; the observation id lacks the
suffix, so it was supplied manually. The `20261212` date is a session/document
label, not the harness UTC stamp, and `2212` is not the actual UTC window
(22:10:32-22:13:04Z) nor the local window (23:10-23:13). The exact author intent
for the manual label cannot be established; the frozen evidence was not
renamed or overwritten. The authoritative correlation is the artifact SHA-256
in `result.json` plus `startedUtc`/`completedUtc` and the log content.

---

## 8. Remaining limitations

- The Runtime read path falls back to `.bak` when the primary cannot be
  **opened**, and now also when a short read leaves the buffer incomplete. A
  present, openable, size-correct but corrupt primary is not detected; do not
  claim detection of every corrupt primary.
- The finalize rotation is reliable for normal operation but is **not** a
  power-loss atomicity or crash-consistency guarantee. A power loss between
  backup removal and the primary->backup rename loses the older backup; the
  primary is still valid. A power loss after the primary->backup rename leaves
  the backup readable by the existing fallback.
- Game-progress persistence is not demonstrated. The game reaches its opening
  rendering; controller input and actual progress saving/restoring remain M04+
  work. Disposable Runtime persistence is not game progress.
- GPU readback is not used; the 3.52 MiB diagnostic buffer hung teardown and is
  default-off. The owner panel observation is the G-render evidence.
- Timer-thread lifetime and RDRAM ownership remain as before: one joinable
  timer-thread handle is intentionally leaked on Horizon because
  `pthread_detach` is ENOSYS, and RDRAM is not freed while that thread can
  still access it. Do not free RDRAM in a shutdown path that can race it.
- The saving-thread drain relies on `recomp::start` joining the game, event and
  cleaner threads before `join_saving_thread()`; no producer can signal after
  that point in this frontend. The hardware test writes a final payload just
  before quit, but it cannot force the exact pending window; the drain is
  proven by the code ordering plus the persisted final payload, not by a
  deterministic race injection.
- `save_write`/`save_write_ptr` still bound the save buffer with `assert` only;
  the release build has `NDEBUG`. The diagnostic uses EEPROM address 0, and the
  game's registered type is Eep4k, but an out-of-range game address would be an
  unchecked write. Replacing the assert with a checked fail-closed path is
  recorded as future hardening, not changed here.
- KSEG1/KSEG2 alias analysis remains NOT PERFORMED; the 64 MiB layout is
  unchanged.
- The adapter publication gate (`switch/game/src/runtime_adapter.{h,cpp}`)
  remains local-only; no licensing status is claimed resolved.
- ADR 0003B remains PROPOSED; Option P remains experimental; no production
  driver readiness is claimed.






