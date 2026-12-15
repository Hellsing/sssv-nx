# M04A N08 — Session 12 startup isolation and binary audit (2026-12-14)

**Scope:** host-only session. No console service call, deployment, controller
input, recovery, restart, GDB or physical console interaction was performed.
The previous session's unverified foreground/receiver state was preserved.
**Outcome:** confirmed a concrete runtime symbol-provider defect in every
full-game native build, corrected it in source and built a separately identified
corrected artifact; added a read-only NRO/ELF/MOD0/relocation validator with
synthetic malformed fixtures; built a minimal libnx-only C0 control NRO; closed
the HIL automatic-restart enforcement gap under D-79 with offline tests. No
hardware result is claimed for any new artifact; N08 remains open.

This record complements [`startup-diagnostics.md`](startup-diagnostics.md)
§§13–15 and [`native-source-route.md`](native-source-route.md) §18. It follows
the owner's directive to replace instrumentation escalation with controlled
dependency isolation and a complete loader/ELF audit.

---

## 1. Reconciled state and frozen evidence

- Repository: branch `main`, starting HEAD
  `101483e63cbdb8bd8e51fe1c02ccdba2c41f5881` (parent code commit `d7093ed`),
  clean worktree before work.
- Pins verified clean at:
  `mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
  `MintCarasique/libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`,
  reference `Shipwright-NX` `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`
  (sibling lowercase `sssv-native/shipwright`), legacy upstream reference
  `SSSV-upstream` at `a4dbfe40e205bd804c76db62227e94f6d5858a9b` (reference only;
  nested submodule worktree state not modified).
- Toolchain: devkitA64 GCC 16.1.0, binutils 2.46.0, libnx `4.12.0-1`
  (upstream commit `7644c9b26099aa2d2145bc72a21ee24190e92085`), switch-tools
  `1.13.1-1`, CMake `4.3.1-msvc1`, Ninja `1.13.2`, Git `2.56.1.windows.2`.
- Frozen artifacts re-hashed at session start and before handoff (all
  unchanged):

| Artifact | SHA-256 | Bytes |
|---|---|---:|
| session-11 bootdiag NRO `out/native/build-m04a-bootdiag/sssvnx-native.nro` | `59108D5F9722068C36DD4F9DC2C36E46675F6D8814A7ACFAA571762BB775E987` | 12,337,208 |
| session-11 ELF `native/sssvnx-native.elf` | `44232F1B7AFFE69FB5BC60BFAD42CB7840FA5F66C9DBA243EF9733E7326FE704` | 26,990,576 |
| session-11 map `sssvnx-native.map` | `273EA2FC673B571ACA1834B09A438A1DFE7CFCAB8CDB25B70DAE2A749C12169F` | 14,735,764 |
| session-11 NACP | `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378` | 16,384 |
| session-10 diag NRO | `1CA4790DBBA3E518C90241D1E02F14881B13F15EFF0872D3C0CB316537BFC2BF` | 12,324,920 |
| session-10 diag ELF | `CD8A8A510ED98A77E933828BB7A3629A518DAD5251BC7C2E4E64EF8EE9E6A366` | 26,896,864 |
| session-10 diag map | `B6CB40DDE181A0576AB388FAFE085A809198013C4AB8F9E28E1034CD1872B63A` | 14,705,997 |
| frozen title NRO `out/native/build-m04a-sprite2d/sssvnx-native.nro` | `300EDE652EA9725CB7BFE047D17BD3AAE4BBA6B2139D6D0A8B219258CAF35EBE` | 12,312,632 |
| frozen title ELF | `CDBEFA39003E7AACBD369A227DF54A7DAA89CE7D1E1E00191EC80A3EAFDBC1FE` | 26,816,208 |
| frozen title map | `9908BE5DF0AA0C9E95CDE7FE20045550C0E4EEE1EF78712359D1BA581153F62C` | 14,688,430 |
| legacy oracle NRO `out/frozen/m03-t06-save-20261212/sssvnx-game-save-7D754719.nro` | `7D7547190E7ADE5161E77D1CA402B911969F58E5B256FE425361A3E5FB44349B` | 18,980,920 |

- Session-11 raw evidence re-hashed unchanged:
  `out/hil/runs/m04a-bootdiag-20261214-1441/result.json` 4,209 B
  `9AEA049A3908938B7FD15C8850CE9F723E342453CC9B96FA9A46DF2189B817EE`;
  `nxlink.stdout.log` 143 B
  `FF84192FD76FA6A7713DB46EB7DB4BC287D3C0B38DEE1975F4FFAD3C51BBECD1`
  (`Sending ...`, `5675550 sent (46.00%), 484 blocks`, `starting server`,
  `server active ...`); `nxlink.stderr.log` 0 B `E3B0C442...B855`;
  `post-run-checks.json` 817 B
  `542C0A3683BB91D4FB271DCBBD5601B5C7ACDA50D26EC7E6C4627392138C8168`.
  No new crash/fatal evidence was established and `0xe0ce` does not identify a
  foreground application.

**Corrected interpretation of the missing files.** The session-11 observation
(no live marker, no accessible file, timeout) remains unchanged. The
interpretation that this must locate the stop inside/at early `__appInit` and
FS creation was overconfident: the host audit below found that argv is already
corrupted before the strong observer runs, and the frozen title's `main()`
dereferences corrupted argv before platform init. The missing files are fully
consistent with a pre-observer data abort; hardware confirmation of the
correction is still required.

---

## 2. Complete binary-level audit of the session-11 artifact

Raw outputs preserved in `out/native/evidence/session12-audit/` (gitignored):
`readelf-h/l/S/d/r/s.txt`, `nm-n.txt`, `nm-size-sort.txt`, `objdump-d.txt`
and `layout-summary.txt`.

### 2.1 NRO header and loader mapping

Parsed against `nx/include/switch/nro.h` (`NroStart` 16 B, `NroHeader` 0x70 B)
and the pinned nx-hbloader v2.4.5 `loadNro()` (and Sphaira 1.1.0's hbl fork):

```text
NRO_MAGIC                0x304F524E ("NRO0") at file 0x10
NroStart.branch_word     0x14000020 -> b +0x80 (within text segment)
NroStart.mod_offset      0x000000F0 (= ELF __nx_mod0)
NroHeader.unk1/version   0 (libnx nro.h names this field unk1; no version field)
HEADER_IMAGE_SIZE        0x00BC0000 (12,320,768) = last segment end
ACTUAL_FILE_SIZE         12,337,208 (0xBC4038) = image + 0x4038 ASET/NACP tail
TEXT   file_off=0x000000 size=0x82F000 (8,581,120)
RODATA file_off=0x82F000 size=0x317000 (3,239,936)
DATA   file_off=0xB46000 size=0x07A000 (499,712)
BSS_SIZE                 0x003B9000 (3,903,488)
ASSET header             ASET at 0xBC0000; version 0; icon/romfs 0;
                         NACP off=0x38 size=0x4000 (16,384 B)
MAPPED_IMAGE_SIZE        0x00F79000 (16,224,256) = align_up(0xBC0000+0x3B9000,0x1000)
rw_size                  0x00433000 (4,403,200) = align_up(0x7A000+0x3B9000,0x1000)
ALIGNMENT_VALID          yes (all segments 0x1000 aligned, contiguous, no overflow)
SEGMENT_LAYOUT_VALID     yes (off+size <= header size; text starts 0)
```

Expected loader algorithm result (no console heap size is invented): nx-hbloader
computes `total_size = align_up(header->size + bss_size, 0x1000) = 0xF79000`,
`rw_size = align_up(seg[2].size + bss_size, 0x1000) = 0x433000`,
`nro_size = seg[2].file_off + rw_size = 0xF79000`,
`nro_heap_start = g_heapAddr + 0xF79000`, and
`nro_heap_size = g_heapSize - 0xF79000`. Therefore a full Application-mode
loader heap must leave at least 16,224,256 B mapped for the image plus runtime
allocations/heap; the exact runtime `g_heapSize` on the console was not
re-observed in this host-only session. The compressed nxlink transfer size
(5,675,550 B) is unrelated to the mapped footprint.

### 2.2 ELF, MOD0, LNY and relocation audit

```text
ELF64 little-endian DYN AArch64, entry 0x0, 3 PT_LOAD (RX/R/RW) + PT_DYNAMIC
__nx_mod0 = 0xF0; MOD0 magic 0x30444F4D
  MOD0 dynamic   = 0xB9F178 (self-relative 0xB9F088 + 0xF0) == .dynamic
  BSS start/end  = 0xBBF220 / 0xF785D0 == __bss_start__/__bss_end__
  eh_frame_hdr   = 0xA50170/0xA50170 (empty range; no .eh_frame_hdr section)
  LNY0 GOT       = [0xB9F2C8, 0xBA7640) (.got + .got.plt)
  LNY1 RELRO     = [0xB46000, 0xBA8000) (0x62000, page aligned; .dynamic/.got
                   inside; svcSetMemoryPermission(Perm_R) then lock)
PT_LOAD text      vaddr 0x000000 filesz 0x82E4C8 memsz 0x82E4C8
PT_LOAD rodata    vaddr 0x82F000 filesz 0x316D80 memsz 0x316D80
PT_LOAD rw        vaddr 0xB46000 filesz 0x79218  memsz 0x4325D0
NRO segments cover page-rounded ELF segments; mapped end 0xF79000 >= ELF end 0xF785D0
```

Relocations (checked against pinned `dynamic.c` and its exact RELR decoder):

```text
.rela.dyn: 74 entries, all R_AARCH64_NONE (offset 0, addend 0) -> no-op
.relr.dyn: 805 8-byte words -> 30,902 unique 8-byte-aligned targets
  target range 0xB46000..0xBBF210, all inside writable PT_LOAD [0xB46000,0xF785D0)
  per-section: .init_array 81, .fini_array 86, .data.rel.ro 25,024,
               .got 4,198, .data 1,512
  initial addends all non-zero, 0x1B80..0xF79000; no duplicates; no integer
  overflow; RELA applied before RELR; no DT_NEEDED; .dynsym only null + 2
  SECTION locals (no external symbol imports)
```

`_start` at 0x0 branches to 0x80, calls `__nx_dynamic(0, 0xF0)` before
`__libnx_init`; `__nx_dynamic` calls libc `memset` at 0x808F40 to clear
`[0xBBF220, 0xF785D0)` (3,904,432 B); that `memset` is pure NEON/DC-ZVA with no
calls, TLS or heap/global dependency. No unsupported relocation or structural
loader defect was found. `nm -u = 0` proves symbol closure, not relocation
correctness; the relocation tables were independently decoded and validated.

### 2.3 Memory footprint

Session-11 ELF section sizes (unchanged in corrected build except small text/
eh_frame growth; see manifest):

```text
.text             8,578,136     .rodata            2,151,040
.data                94,736     .bss               3,903,080
.tdata                    8     .tbss                  1,328
.main.tls             1,344     .init_array              648 (81 entries)
.fini_array             688     .data.rel.ro          363,576
.dynamic                336     .got                   33,632
.got.plt                 24     .rela.dyn               1,776
.relr.dyn             6,440     .eh_frame             1,006,572
.gcc_except_table    73,256     mapped image        16,224,256
```

Largest static objects and origins include: `g_arena` 1,048,576 B `.bss`
(`native/CMakeFiles/sssvnx-native.dir/src/gfx_submit.cpp.obj`); `D_80302E88`
710,008 B `.bss` (`overlay1_6384F0.c.obj`); `gFrameContext` 496,224 B `.bss`
(`thread6.c.obj`); `gfxdlist` 320,000 B `.bss` (`gfxdlist.c.obj`);
`gFramebuffer` 307,200 B `.bss` (`framebuffer.c.obj`); `D_80100000` 262,144 B
`.bss` (`unpack.c.obj`); `fontawesome_compressed_data_base85` 155,711 B
`.rodata` (`libultraship.a(Gui.cpp.obj)`); `enum_string_table` 91,933 B
`.rodata` (`libEGL.a`); `gfxanim` 95,520 B `.bss` (`gfxanim.c.obj`);
`gl_ctx` 74,224 B `.bss` (`libuam_private.a(uam_local.o)`); `g_dynamic`
65,536 B `.bss`; `D_800EF0D0` 65,536 B `.bss` (`output_buff.c.obj`);
`fontbuffer` 57,008 B `.bss`; `g_symbols` 32,768 B `.tbss`;
`__nx_exception_stack` 32,768 B `.bss` (libultraship SwitchImpl). Image assets
(`img_*`, 941,261 B total) are emitted into
read-only `.rodata.sssvnx_assets` (`gen_game_assets.py`); ROM layout symbols
are `SHN_ABS`; generated game data segments remain writable `.data.*` (not
moved — no defect established). Full list:
`out/native/evidence/session12-audit/symfix-top-objects.txt`.

### 2.4 Runtime symbol providers and the confirmed defect

`memset`, `memcpy`/`memmove`, `memcmp`, `bzero`, `malloc`/`calloc`/`realloc`/
`free`, `abort`, `exit`, `printf`, `snprintf`, `getenv`, `strlen`, `strncmp`,
`strtol`, `strtoul` are provided by devkitA64 `libc.a` (or `libsysbase.a` for
`_exit`); libnx provides `_start`, `__nx_mod0`, `__nx_dynamic`, `__libnx_init`,
`__libnx_initheap`, `__libnx_init_thread`, `envSetup`, `argvSetup`,
`newlibSetup`, `virtmemSetup`, `nxlinkSetup`, `__appExit`, `__nx_win_init`;
`_getentropy_r` is intentionally project-defined; `__stack_chk_fail`/guard are
absent (no stack protector). No project/game object defines `memset`.

**Confirmed defect:** `libsssvnx_game.a(string.c.obj)` — the pinned
`src.us/core/string.c` — defined strong global `strcat`, `strcpy`, `strncpy`,
`strcmp`, `rand` with IDO-era signatures (`void strncpy(u8*, u8*, s16)`,
`void strcpy`, `s32 strcmp` returning 0/1, `u16 rand`). Because the game archive
precedes libc on the link line, these became the final ELF providers in
session-10, session-11 and frozen title artifacts (all three fail the new
provider audit with 5 conflicts; the map proves the provider object).

Why this is a startup defect, not cosmetic:

1. libnx v4.12.0 `argv.c argvSetup()` (compiled with newlib headers) calls
   `strncpy(argstorage, argstart, arglen)` and relies on the standard C return
   value `char* == dst`; the compiled caller at `0x2D4F0` / `0x2D59C` uses the
   returned `x0` as the next argstorage pointer.
2. The game `strncpy` (session-11 ELF `0x124A20`) is declared `void`, truncates
   `num` with `sxth`, writes NUL at `dst+i`, and leaves `x0 = dst+i`.
3. In the session-11 arg string tokens (`--seconds=240`,
   `--stall-seconds=30`, `--run-id=m04a-bootdiag-20261214-1441`; Sphaira also
   prepends the quoted NRO path and appends `<hex>_NXLINK_`), the corrupted
   progression advances argstorage by `2*len+1` per token, so later token copies
   overwrite the `__system_argv` pointer array itself. For the args-only form
   the final `argv[0]`/`argv[1]` are ASCII byte patterns
   (`0x6f622d6134306d3d`, `0x322d67616964746f`); for the actual Sphaira
   `sdmc:` path + args + `_NXLINK_` form, `argv[0]` is non-pointer ASCII
   (`0x30333d73`), `argv[1]` is an empty-string pointer, and `argv[2]` is
   non-canonical bytes (host simulation of the compiled libnx loop; the
   session-10 diag and title forms similarly corrupt their argv arrays). In all
   forms `nxlinkSetup` sees an empty last token, so `__nxlink_host` stays zero.
4. Session-11 strong `__appInit` (`early_boot_diag.c`) calls
   `sssv_diag_parse_run_id(__system_argc, __system_argv, ...)` as its first
   action; `sssv_diag_parse_run_id` dereferences `argv[0]` (`ldrb` at
   `0x1B358`), which is a pre-file-open data abort — before
   `sssv_boot_diag_init` and before the early `fsInitialize`/`fsFsCreateFile`.
   `nxlinkSetup` also cannot see `_NXLINK_` from the corrupted last token.
5. Frozen title `build-m04a-sprite2d` has libnx weak `__appInit`, no
   `userAppInit`, and its `main()` loops from `argv[1]` (`strncmp` at
   `0x79C8/0x79D8`), dereferencing a corrupted pointer before
   `sssv_native_platform_init`/logging/game boot. Its one hardware run used
   `--seconds=240 --stall-seconds=30 --run-id=m04a-title-20261214-110509`.
6. **Additional confirmed codegen defect:** the pinned `strcpy` compiled with
   devkitA64 GCC 16.1.0 `-O2` is independently miscompiled (`x2` byte index
   never increments, so every byte is written to `dst[0]` and the destination
   becomes empty; reproduced in a minimal GNU C test by the independent
   reviewer). In the uncorrected ELFs this broken function served ~40 newlib/
   Mesa/libultraship call sites; after the symbol rename those call sites use
   standard libc `strcpy`. The renamed latent game copy is fixed separately by
   staging a pointer-loop implementation (`e0ba570`), verified by compiled
   object disassembly (`strb [x0],#1; ldrb [x1,#1]!; strb wzr,[x0]`); it is
   GC-discarded in the corrected full-game link (`sssvnx_game_strcpy` has no
   retained callers). `strcmp` returning only 0/1, `strncpy` return/count/
   padding semantics, and 15-bit IDO `rand` were also isolated likewise.

This is a concrete, falsifiable explanation for both the missing early
diagnostic file/live markers (sessions 10/11) and the otherwise unexplained
black-screen startup. It does **not** establish that hardware reached the
abort instruction; that requires a hardware run of the corrected artifact.
The defect was previously invisible because `nm -u = 0` only checks symbol
closure and the game's `functions.h` emitted conflicting-type warnings. Also,
libultraship provides a strong `__libnx_exception_handler` (`SwitchImpl.cpp.obj`)
that calls `NetLogWrite` (inactive before `platform_init`), sleeps 2 s and
returns to libnx's exception return path, which ends in `svcBreak`/loop; absence
of a new crash/fatal report is therefore not proof that no fault occurred and
does not distinguish a fault from a pre-main hang or launch failure.

---

## 3. Narrow correction and corrected artifact

- `switch/native/CMakeLists.txt` adds target-local `target_compile_definitions`
  for `sssvnx_game`: `strcat=sssvnx_game_strcat`, `strcpy=sssvnx_game_strcpy`,
  `strncpy=sssvnx_game_strncpy`, `strcmp=sssvnx_game_strcmp`,
  `rand=sssvnx_game_rand`. Game call sites and declarations use the renamed
  symbols consistently (preserving game semantics); libnx/newlib/libstdc++/
  libultraship resolve to standard C runtime providers. No other game symbol
  collides with libc/libnx (full archive-symbol intersection checked).
- `switch/native/tools/audit_link.py` now fails closed if any final map
  provider for a critical C-runtime symbol is not a system runtime archive.
  RED against the frozen session-11 map: 5 violations (`rand`, `strcat`,
  `strcmp`, `strcpy`, `strncpy` from `libsssvnx_game.a(string.c.obj)`).
- Corrected artifact `out/native/build-m04a-symfix` (same configuration as
  session-11: `-LinkGame -Diagnostic -EarlyBootDiagnostic -BuildId
  m04a-symfix-20261214`, `SSSVNX_BUILD_GAME=OFF`,
  `SSSVNX_NATIVE_OVERLAY2_LINKED=OFF`):
  - `sssvnx-native.nro` `9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`
    12,337,208 B;
  - `native/sssvnx-native.elf` `58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`
    26,990,936 B;
  - `sssvnx-native.map` `32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`
    14,742,249 B;
  - `sssvnx-native.nacp` `A319F8C61AA8E6F2CE13C345E2A10B9AD7933CD39F051C5B0A21184AC3D8B378`
    16,384 B.
- `switch/native/tools/stage_game_sources.py` stages a pointer-loop `strcpy`
  workaround (`e0ba570`) for the verified devkitA64 GCC 16.1.0 miscompilation;
  compiled object disassembly saved in
  `out/native/evidence/session12-audit/staged-game-strcpy-disassembly.txt`.
- Verification: `AUDIT phase=native result=PASS`; `nm -u = 0`; corrected ELF
  resolves `strncpy` (0x818900), `strcmp`, `strcpy`, `strcat`, `rand` to
  `libc.a`; `argvSetup` calls the standard libc `strncpy`; renamed game helpers
  are discarded by `--gc-sections` (no retained game callers; only
  `bzero_sssv`/`memset_bytes`/`memcpy_sssv` remain from `string.c.obj`); strong
  `__appInit`/`userAppExit`, `userAppInit`, weak `__appExit`/`__libnx_init`,
  NRO/MOD0/RELA/RELR layout identical to session-11 (mapped 0xF79000, RELA 74
  NONE, RELR 805 entries / 30,902 targets; `.text` 8,578,904, `.rodata`
  2,151,040, BSS 3,903,080, `.eh_frame` 1,006,628, init_array 648/81 entries).
  `audit_artifact.py --profile full-native` PASS; session-10/11/title
  artifacts FAIL only the provider check and remain untouched.

---

## 4. Minimal control artifact C0

**Reused infrastructure:** `switch/smoke/Makefile` was parameterized with
overridable defaults (`TARGET`, `OUTDIR`, `SOURCES`, `DATA`, `INCLUDES`,
`APP_TITLE`, `APP_AUTHOR`, `APP_VERSION`, `BUILD_ID`) so the C0 control uses
the same M01 smoke build system without modifying the frozen smoke source or
`out/smoke/` artifacts. New files: `switch/smoke/control/main.c`,
`control_core.c/.h`; host test `switch/native/tests/control_core_test.cpp`.

**Dependencies:** only libnx + devkitA64 C runtime (`-lnx`; map archive
providers are `libg.a`, `libgcc.a`, `libnx.a`, `libsysbase.a`; the newlib PIC
objects live in `libg.a`), no libultraship/SDL/deko3d/Fast3D/Mesa/NIR/uam,
no game source/compat runtime, no generated ROM/assets, no Recompile/RT64, no
diagnostic store/boot_diag, no custom `__appInit` or strong
`userAppInit`/`__appExit`/`__nx_win_init`. Uses ordinary libnx weak
`__appInit`/`__appExit`; `_start`/MOD0/LNY/RELR validated.

**Behavior:** parses strict `--run-id=<[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}>` and
optional `--hold-ms=0..2000` (default 400 ms); calls
`appletSetAutoSleepDisabled(true)`, `socketInitializeDefault()`, then up to 5
bounded `nxlinkConnectToHost(true,true)` attempts (150 ms apart, covering the
known host-listener startup race; never unbounded); prints (unbuffered):
`SSSV_CONTROL_BOOT build=...`, `RUN_ID=...`,
`SSSV_CONTROL_APPLET_TYPE value=...`, `SSSV_CONTROL_SOCKET result=ok|fail
rc=...`, `SSSV_CONTROL_NXLINK fd=... errno=... attempts=...`,
`SSSV_CONTROL_MAIN_REACHED`, `SSSV_CONTROL_SELFTEST status=PASS|FAIL reason=...`;
sleeps bounded hold; prints `RESULT: PASS|FAIL`, `APP_EXIT=clean`; closes only
owned fd, calls `socketExit()` only if socket init succeeded, restores
auto-sleep only if acquired, and returns normally to the loader. A missing log
connection never extends the workload or retries indefinitely. **Logging-channel
limitation:** because C0 deliberately has no consoleInit or SD sink (and does
not depend on the existing diagnostic filesystem store), if socket init or all
five bounded nxlink connects fail, stdout/stderr remain unconnected and the
host sees only timeout/no marker — indistinguishable from a pre-main hang. C0
must not be used alone to attribute a silent run to the loader/toolchain; use
post-exit/read-only console state or another reviewed experiment before that
conclusion. Once connected, `SSSV_CONTROL_SOCKET`, `SSSV_CONTROL_NXLINK`
(`fd/errno/attempts`), `SSSV_CONTROL_MAIN_REACHED`, `SSSV_CONTROL_SELFTEST
reason=...`, `RESULT` and `APP_EXIT` separately identify main entry, logging
status and clean return.

**Artifact (final, `out/native/build-m04a-control-c0`, build ID
`m04a-control-c0-20261214`):**

| Artifact | SHA-256 | Bytes |
|---|---|---:|
| `sssvnx-control-c0.nro` | `10E23A47EE014CAB639F7BBA0585807DF435E4AFE2F72D79D89E1F939B0B5490` | 182,469 |
| `sssvnx-control-c0.elf` | `F0770D1967A04B6A49719B2524DA1DC855D7DC4D90DEF26A605CA814FA309CC3` | 3,160,032 |
| `sssvnx-control-c0.map` | `016103F3DB7D0D58DD6685A5A048DDE22895B54A22D7696F66208036279F38DD` | 471,712 |
| `sssvnx-control-c0.nacp` | `96367F10C82CCE423FBAF9412AABC23BA3F231891398BDB4C02DCEB55BF4E268` | 16,384 |

NRO layout: header size 0x27000 (159,744); text `(0,0x1D000)`, rodata
`(0x1D000,0x5000)`, data `(0x22000,0x5000)`, BSS 0x4000, mapped 0x2B000
(176,128 B), asset tail 0x4038 (icon + NACP); MOD0 at 0xF0, LNY0/LNY1 valid;
RELA 0; RELR 17 entries / 379 targets; `.init_array` 8 B (1 entry, crtbegin);
weak libnx `__appInit`/`__appExit`; no `userAppInit`/`__nx_win_init`;
`audit_artifact.py --profile control-c0 --expect-build-id
m04a-control-c0-20261214` PASS. A second build into a different directory had
identical `.text`/`.rodata`/`.data`/`.relr.dyn` and NACP hashes, but differed in
debug info/build-id/NRO build-id bytes because the compile include path
contains the output directory (`out/native/.../obj`); this is recorded as a
non-blocking path-dependent build-id limitation, not a stale manifest (final
manifest uses the primary build path).

---

## 5. HIL no-restart enforcement (D-79) and TDD

**Audit findings:** before session 12, automatic `recover`, `Recovery.run`,
`ensure_netloader`, `restore_netloader` defaulted restart-capable;
`run_nxlink` derived `allow_reboot` from absence of `bootPolls` and restored by
default; black/unavailable frames triggered an HTTP restart; offline
readiness fell back to the NXLink reboot NRO; CLI `ready` defaulted restarts;
MCP `READY_SCHEMA` defaulted `allow_reboot=true` and `switch_reboot` accepted
agent-supplied `confirm=true`; `reboot-unlock`/`relaunch-sphaira` lacked
confirmation checks; the generic nxlink runner could launch the reboot NRO.

**Implemented (host-only):**
- `recovery.py`: automatic modes never restart; `_restart_http`/`_restart_nro`
  require `self.owner_authorized`; `Recovery.run` rejects restart modes without
  `owner_authorized=True`; `recover()` hardcodes non-restarting; manual helpers
  require keyword-only `owner_authorized=True`; unreadable-frame path performs
  one HOME escape then ends `screen-unverified`; offline readiness raises; the
  fallback reserve applies only to manually authorized `restart`.
- `nxlink_runner.py`: `ensure_netloader`/`restore_netloader` always
  non-restarting (`allow_reboot` ignored); `run_nxlink` restoration passes
  `allow_reboot=False`; `--confirm-reboot` rejected case-insensitively; reboot
  NRO rejected by path and pinned hash via `is_reboot_artifact`; CLI
  `--no-restore` added for launches that must not touch the console afterward.
- `switch_hil.py` / `mcp_switch_server.py`: `ready`/`recover` non-restarting;
  MCP `READY_SCHEMA` removes `allow_reboot`; manual `reboot`/`reboot-unlock`/
  `relaunch-sphaira` (CLI) and `switch_reboot` (MCP) require BOTH confirmation
  and `owner_authorized`; deploy/run-test/upload paths reject the reboot NRO;
  MCP instructions/descriptions updated. Non-restarting unlock/close-app/kill
  safe restore and diagnostic capture before cleanup remain.
- Docs/skill/agent guidance updated (AGENTS.md no-restart block, project-local
  `.opencode` skill/agent, docs/HIL.md); owner follow-up records that a hung
  NRO may and should be closed via verified non-restarting `close-app`.

**TDD evidence:** RED run of 12 new policy tests failed 9/6 (failures/errors)
against old code (`out/native/evidence/session12-audit/hil-policy-red.txt`);
GREEN `python -m unittest discover -s tools/hil -p "test_*.py"` = **71 tests
OK** (56 prior + 15 D-79 cases); `python tools/hil/switch_hil.py self-check` =
**31/31 PASS** (host-only). No console operations were used.

Residual limitation: `owner_authorized`/`--owner-authorized` are explicit
caller-supplied flags, not cryptographic proof of a fresh owner instruction;
direct Python/REST access (`SwitchClient.restart`, raw HTTP with bearer token)
remains outside the HIL adapter's enforcement. The code boundary and updated
instructions make automatic paths fail closed and separate manual restart.

---

## 6. Differential startup isolation matrix (design)

Existing flags map to levels as follows; C0 is the new minimal control; C1–C5
are host-side categories (only C0 and the corrected C5-class diagnostic were
built this session):

| Level | Purpose | Dependencies / flags | Expected binary signature / marker | PASS/FAIL meaning |
|---|---|---|---|---|
| C0 | Minimal libnx control | libnx only, `switch/smoke` Makefile + `control` sources; weak `__appInit`; no `__nx_win_init`; no game/LUS/FS store | NRO 182,469 B; mapped 176,128 B; BSS 16,064 B; 1 init entry; 379 RELR/0 RELA; `SSSV_CONTROL_*`, `RESULT: PASS`, `APP_EXIT=clean` | PASS = loader/toolchain/ordinary libnx startup/nxlink logging/return work; FAIL = common launcher/toolchain/logging issue, do not add game/LUS |
| C1 | Platform harness without LUS/game | `SSSVNX_NATIVE_LUS=OFF`, `LINK_GAME=OFF`, no LUS objects; current `native_main.cpp` still reports `libultraship-missing` fail (needs stage-aware verdict) | ~0.2 MB NRO; 1 init entry; no LUS/game; `SSSV_NATIVE_BOOT`, `GAME linked=no` | PASS = native platform harness/logging works; FAIL = harness/nxlink/diag branch |
| C2 | LUS linked, init withheld | `LUS=ON`, `LINK_GAME=OFF`, needs new withhold-LUS-init control (runtime stage preferred to avoid GC) | ~10.8 MB NRO; ~10.1 MiB mapped; 74 init entries; 29,391 RELR targets; strong `__nx_win_init`; LUS constructors; no game | PASS = LUS link/constructor/win-init footprint safe; FAIL = LUS link/pre-main footprint, not runtime Init* |
| C3 | LUS initialized, no game | `LUS=ON`, `LINK_GAME=OFF`, `--platform-checkpoint` equivalent after stage verdict fix | same binary as C2; `LUS_INIT_*`/`context=ready` markers | PASS = LUS Init* chain works; FAIL = last LUS step (window/audio/resource/log) |
| C4 | Full game linked, entry withheld | `LUS=ON`, `LINK_GAME=ON`, needs runtime `--withhold-game-entry` stage and retention audit (keep static call edges; verify game objects in map/relocs/BSS/ctors) | ~12.3 MB NRO; mapped 16,224,256 B; BSS ~3.9 MB; 81 init entries; 30,902 RELR; game objects retained | PASS = full static footprint loads/pre-main works; FAIL = game-link footprint; invalid if GC removed game closure |
| C5 | Full game startup | current production/corrected `m04a-symfix` classes | full markers `SSSV_NATIVE_BOOT`/`RUN_ID`/`RESULT`/`APP_EXIT`; boot log `SSSV-BOOT-DIAG v1` | PASS = bounded run reaches real present; FAIL = last checkpoint (with corrected symbol providers) |

**Link-only full-game control (C4):** feasible in principle only with runtime
entry-withheld selection retaining static references to `game_glue.cpp`/
`sssvnx_game`; compile-time removing the call lets `--gc-sections` discard game
objects, turning the build into C2/C3. A strict all-objects retention variant
remains blocked by the overlay-2 data closure (`func_80294E50_6A6500` pulls
undefined data symbols; gate OFF). Deferred until C0/basic ladder evidence
exists; no new CMake flags were added speculatively this session.

---

## 7. Independent observation strategy and chainload findings

Upstream research (pinned libnx v4.12.0 `7644c9b`, nx-hbloader v2.4.5
`82b9512`, Sphaira 1.1.0 `5beb09c`, switch-tools v1.13.1 `2275606`) confirmed:

- nxlink upload final `ERR_OK` and matching on-card hash do not prove launch:
  Sphaira sends final `ERR_OK` before `nro_verify`/`nro_launch`; `starting
  server`/`server active` are local host prints after upload/arg exchange when
  the host binds TCP 28771. No "accepted" line exists; connection failure or
  no launch look identical to a quiet timeout.
- There is a real race: Sphaira's teardown/hbl reload can overlap the host's
  post-upload bind/listen on 28771; libnx's `nxlinkConnectToHost` has one
  nonblocking connect + 1 s poll and no retry. C0 adds a bounded 5-attempt
  connect window; a timeout does not prove executable startup failure.
- `svcOutputDebugString` has no inspected retail receiver in this environment;
  `diagAbortWithResult` only calls `svcBreak`. `nxlink -s` receives only what
  the NRO writes after `nxlinkConnectToHost`/`nxlinkStdio` succeeds.
- Therefore available observation channels are: live nxlink stdout/stderr,
  exact approved SD diagnostic logs captured by `nxlink_runner`, on-card
  SHA-256, authenticated status/uptime, crash/fatal listings, verified screen
  capture (subject to `0xe0ce` for console-framebuffer/hung foreground), and
  normal return to loader/home (screen capture after exit). No independent
  loader/eLog channel was established; this limitation is documented honestly.
  The C0 protocol separates `MAIN_REACHED`/`SELFTEST` from socket/nxlink
  status/exit; a missing connection is bounded and visible as timeout/no marker.

---

## 8. Session-12 verification summary

- `python -m unittest switch/native/tests/test_audit_artifact.py` — 21 tests OK
  (synthetic malformed NRO/ELF fixtures + real-artifact checks via CLI).
- `audit_artifact.py` on session-11/session-10/title: FAIL only provider
  conflict (5 each); on `m04a-symfix`: PASS full-native; on C0: PASS control-c0.
- `audit_artifact.py` ran against session-11/session-10/title and symfix/C0
  artifacts; raw outputs in `out/native/evidence/session12-audit/`.
- `control_core_test`: RED link failure (11 unresolved symbols) -> GREEN
  `RESULT: PASS checks=42 failures=0`.
- `audit_link.py`: RED on frozen session-11 map (5 providers) -> PASS on
  corrected `m04a-symfix` map.
- Native suites (14 existing + new control_core): actual recomputed total
  **892 checks, 0 failures** (68/200/38/35/32/4/22/91/61/66/104/76/17/36 + 42);
  session-11 baseline 850 preserved.
- HIL: **71 tests OK**, self-check **31/31 PASS**.
- Frozen session-10/11/title/legacy hashes unchanged; no binary or ROM-derived
  files committed; no push.

---

## 9. One recommended subsequent hardware experiment

**Default corrected-artifact experiment (selected over C0-first because the
audit established a direct corrective path):** one bounded launch of corrected
artifact `out/native/build-m04a-symfix/sssvnx-native.nro`
(`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`,
12,337,208 B; ELF
`58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`;
map
`32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`),
build ID `m04a-symfix-20261214`, remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, unique run ID
`m04a-symfix-20261214-1`, args
`--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-1`, host
timeout 90 s, no controller input, no ROM/save access, no automatic retry.

Why more informative than C0-first: this artifact contains the same full game,
LUS, assets, early `__appInit` observer and boot log as session-11, differing
by the isolated runtime-symbol correction. A PASS-like observation (early boot
file + `RUN_ID`/`SSSV_NATIVE_BOOT`/`RESULT`/`APP_EXIT`) directly confirms the
root-cause fix and unblocks the next milestone question; C0 remains built and
available as the dependency-isolation fallback if symfix still yields no
observable execution. C0 cannot test the confirmed full-game defect.

**Future procedure (NOT PERFORMED this session):**
1. Host/operator: reread `docs/HIL.md`; confirm MCP server process
   reloaded with D-79 schema; verify local artifact hash above; confirm
   exclusive `device.lock` absent.
2. Non-restarting preflight only: `status`, `auth-check`; then
   `switch_hil.py ready --no-reboot --timeout 180`. Because the previous
   session left a possibly hung foreground NRO and receiver readiness
   unverified, first use non-restarting `close-app` only if the authenticated
   service is reachable and the verified screen path can close it (owner
   follow-up: closing a hung NRO is permitted; no restart). If the receiver
   cannot be established (`canTransfer=false`, `screen=unknown`/
   `screen-unverified`, service unreachable) **stop; do not restart**; report
   the physical/network/state blocker.
3. After a positive `canTransfer=true`, go straight to the bounded native
   nxlink transaction; do **not** re-probe with `--ensure` (one-shot discovery).
   Use `--no-restore` so the run leaves the console state untouched for
   post-run read-only evidence; exact diagnostic logs are still captured under
   the device lock. If the app times out and a non-restarting verified
   `close-app` is needed to continue autonomous testing, that is permitted;
   never restart.
4. Command shape:
   `python tools/hil/switch_hil.py nxlink-run
   out/native/build-m04a-symfix/sssvnx-native.nro
   --remote /switch/sssvnx-game/sssvnx-native-symfix.nro
   --args "--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-1"
   --run-id m04a-symfix-20261214-1 --timeout 90
   --sha256 9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD --no-restore`
   (HIL enforces `--seconds` 60..600, app parser accepts 0..3600; 60 s is the
   shortest HIL-valid bounded workload).
5. Evidence: nxlink stdout/stderr, `result.json`, on-card SHA, exact captured
   `native-boot.log`/`native-diag.log` (if present), status/crash/fatal listing,
   optional post-run verified screenshot; preserve all logs. Stop on hash
   mismatch, timeout, crash, missing marker, or any unexpected state; no retry
   without new review. Expected markers: `SSSV_BOOT_DIAG` header with matching
   `BUILD=m04a-symfix-20261214`/`RUN=m04a-symfix-20261214-1`; live
   `SSSV_NATIVE_BOOT route=native-source build=m04a-symfix-20261214`,
   `RUN_ID=...`, `RESULT: PASS`, `APP_EXIT=clean` (or an explicit failure marker
   telling the next branch). If only early boot file appears, inspect its last
   checkpoint with `addr2line`/symbols; if no marker at all and C0 passes, move
   to C1/link-stage matrix.

**C0 fallback experiment (only if symfix still leaves no application evidence
and owner/reviewer prefers baseline isolation):** one bounded launch of
`out/native/build-m04a-control-c0/sssvnx-control-c0.nro`
(`10E23A47EE014CAB639F7BBA0585807DF435E4AFE2F72D79D89E1F939B0B5490`), remote
`/switch/sssvnx-smoke/sssvnx-control-c0.nro`, args `--run-id=<id>` (plus
optional `--hold-ms=400`), host timeout 60 s, same non-restarting preflight and
no-restore; expected `SSSV_CONTROL_BOOT`/`RUN_ID`/`SSSV_CONTROL_MAIN_REACHED`/
`SSSV_CONTROL_SELFTEST status=PASS`/`RESULT: PASS`/`APP_EXIT=clean`.

**Conditional interpretation:** control/baseline fails with no live output →
common launcher/toolchain/logging path; control reaches main but logging fails
→ logging channel independently; corrected full-game fails after early boot
file → use last boot checkpoint (services/FS/applet/LUS/game); corrected
artifact succeeds → root-cause defect confirmed and N08 advances to game
title/frame evidence (still no frame/title claim until observed).

---

## 10. Independent ECC reviews and limitations

Independent agents used in this session: ECC-style planner, architect,
code-explorer, deep-research, security-reviewer (pre-fix audit and post-fix
verification), cpp-reviewer (binary/startup audit), code-reviewer (final
fresh-context review: **no blocking findings** after fixes). cpp-reviewer independently reproduced the NRO/ELF/
MOD0/RELR findings and confirmed the argv corruption/ABI defect in all three
audited artifacts, then found the additional miscompiled game `strcpy`
(`x2` index never advanced); both were fixed (`e0ba570` + rebuilt symfix).
security-reviewer verified the D-79 requirements 1–7 pass with 71 offline
tests and 31/31 self-check and found one remaining generic upload bypass
(`tool_run_test`); fixed with the shared reboot-artifact guard and tested,
plus stale skill/agent/HIL wording updated and MCP-process reload noted.
Planner/architect/explore/deep-research supplied the C0–C5 matrix, link-only
GC analysis, local artifact inventory and pinned upstream loader/chainload
facts (nx-hbloader/Sphaira/switch-tools/nxlink timing race). Findings
resolved: HIL fail-closed gap; deploy/run-test reboot-NRO bypass; stale
skill/agent guidance; HIL docs counts/reserve wording; schema/TOCTOU/
case-insensitive-arg hardening; runtime-provider parser hardening
(`f10c094`); bounded C0 logging retry; validator fixture gaps. Final
code-reviewer nonblocking items resolved: configure-time staged `core/string.c`
guard (`ff6f635`), control-profile forbidden-token coverage/reset support
(21 tests OK), CLI timeout validation on all manual restart commands
(`64d6b19`), fresh evidence snapshots (71 HIL tests), C0 logging-channel
ambiguity documented explicitly above. Residual
limitations: no hardware confirmation of corrected artifact; no console heap
size observed; no independent loader/log channel; `0xe0ce` capture ambiguity;
historical artifacts were not rebuilt; debug/build-id path-dependence in C0
across build directories; declarative `owner_authorized` boundary; direct
Python/REST restart access outside the HIL adapter remains possible with the
bearer token; overlay-2 link closure remains open; C1–C4 stage
implementations not built (design only). Local code commits:
`5d1cf1c`, `18edce5`, `54db5cb`, `e0ba570`, `f10c094`, `ff6f635`, `64d6b19`;
docs commit follows.

---

## 11. Session 13 hardware validation (2026-12-14)

The §9 experiment was executed exactly once on the reviewed, unchanged
corrected artifact (`out/native/build-m04a-symfix`, build
`m04a-symfix-20261214`, NRO
`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`,
ELF `58957823...16872`, map `32006653...3B5CE`, NACP `A319F8C6...B378`;
hashes re-verified byte-identical to the manifest; no rebuild). Host gates:
15 native suites **892 checks/0 failures**, validator 21 tests OK, HIL offline
71 tests OK, self-check 31/31; `audit_artifact.py --profile full-native` and
`audit_link.py --phase native` PASS; frozen session-11 still fails with the
five runtime-provider conflicts; frozen session-10/11/title/legacy artifacts
unchanged. Independent cpp-reviewer re-confirmed the pre-fix `argvSetup`
corruption instructions and that `nxlinkSetup` did not fault before the
pre-fix `ssvv_diag_parse_run_id` `argv[0]` load for the planned argv layout;
independent security-reviewer verified D-79 enforcement and no restart-capable
path in the procedure.

Non-restarting preflight (FW 22.5.0, AMS 1.12.2, sys-autopilot 1.6.0, auth
401/200, uptime 5403 s, lock absent, port 28771 free, both log paths HTTP 404
baseline) returned `ready --no-reboot --timeout 180`: `ok=true`,
`canTransfer=true`, `state=sphaira-visible`, `screen=sphaira`, no input,
`restartAuthorized=false` (the screenshot command's advisory guard had
already consumed the one-shot UDP discovery reply with a positive Sphaira
reply; `ready` verified the Sphaira frame instead and did not re-probe after
it). Previous NRO was not foreground; no close-app.

Run `m04a-symfix-20261214-170952-1` (remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, effective args
`--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-170952-1`,
timeout 90 s, `--no-restore`, no input plan, no ROM/save transfer) completed
in 4,592.41 ms with nxlink exit 0, on-card SHA match, `inputCleared=true`,
`timedOut=false`, `processLeaked=false`. The application produced live output
and a fresh 3,126 B `native-diag.log` (SHA-256
`5DE4F91AE4B39097B095A13217FEB4DFC203EE8CDDAC6BE23847C06B190F0CA2`):
`SSSV_NATIVE_BOOT`/`RUN_ID`/platform/logging markers, `APPLET_TYPE=0`,
`SSSV_NATIVE_ENGINE context=ready backend=deko3d`, all nine libultraship
`Init*` steps successful with `LUS_INIT_RETURN=0`, then
`GAME_BOOT_ENTER` -> `GAME_ROM_ENTER` -> `GAME_ROM_RETURN value=-1 extra=1`
-> `ROM_PROBLEM=open` -> `GAME_BOOT_RETURN value=1` -> verdict FAIL
`reason=rom-open` -> clean `SSSV_NATIVE_APP_EXIT status=clean`. All 55
diagnostic records `#0..#54` are valid and monotonic; `GAME_ENTRY_ENTER` and
all graphics/frame checkpoints are absent. The exact ROM path is
`sdmc:/switch/sssv/rom.z64`; `rom_loader.c` `fopen(path,"rb")` returned NULL
(reason `open`); no contents/CRC/name/country validation was performed.

`native-boot.log` was HTTP 404 pre-run, in capture, and on re-read; the early
observer sequence ran (`PREMAIN` from `userAppInit` is present) but the boot
sink did not attach/persist and its failure events are RAM-buffered when no
sink attaches, so the exact open Result is unobserved. This is a
diagnostic-channel gap separate from the complete native-diag/live trace.

Post-run: crash/fatal listings unchanged (newest 2026-12-11,
2026-12-11T07:16:32Z, no new report); post-run screenshots failed
(`ConnectionResetError`, then HTTP 500 `0xe0ce`); final foreground not
screen-verified; final UDP probe silent; device lock released; port 28771
free; no nxlink process; uptime 5452 s -> 5794 s continuous (no restart);
no close-app; `--no-restore` skipped netloader restoration. Raw evidence:
`out/hil/runs/m04a-symfix-20261214-170952-1/` (result.json 4,327 B SHA
`50EF2864CD855F3ABCDC77244084664417409BD94170A63B517B1330AC71CB3F`,
nxlink stdout 1,787 B `49B12317...AEC63`, stderr 26 B `B2CF22C8...607BFC`,
native-diag 3,126 B `5DE4F91A...F0CA2`).

**Outcome classification:** Outcome A/B/C/D-combination — fresh early/main,
live application output, complete durable `native-diag.log`, all libultraship
initialization and game boot reached; execution stops at the ROM open boundary
inside `sssv_native_rom_load`. Historical root-cause claims: ABI collision and
argument-corruption mechanics confirmed by source/link/disassembly; the old
pre-correction hardware fault itself remains inferred, while the corrected
artifact's newly observable execution is directly hardware-proven. The C0
control remains built (`10E23A47...5490`) and was not deployed. The first new
blocker is exact as `fopen("sdmc:/switch/sssv/rom.z64","rb") == NULL`; the
source/config discrepancy between native default and the established
`/switch/sssvnx-game/rom.z64` destination is a leading hypothesis, not proven
cause (missing file/dir vs `fsdevMountSdmc` devoptab failure remain
indistinguishable without metadata/errno/mount evidence). The smallest next
action, recorded in `docs/PROGRESS.md`, is to verify the on-card metadata hash
of the established ROM path read-only, then (if present/expected) run one
bounded experiment of the unchanged artifact with `--rom=sdmc:/switch/sssvnx-game/rom.z64`;
if open repeats, diagnose devoptab/mount/ROM presence before any source change.

---

## 12. Session 14 hardware validation and corrections (2026-12-14)

**Outcome.** Session 14 executed the recorded single experiment on the
unchanged reviewed symfix artifact
(`out/native/build-m04a-symfix/sssvnx-native.nro`, build
`m04a-symfix-20261214`, NRO
`9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`,
ELF `58957823...16872`, map `32006653...3B5CE`, NACP `A319F8C6...B378`,
manifest `959F4921...AEE53`, all re-hashed byte-identical; no rebuild), with
only the effective ROM path and run ID changed. It hardware-confirmed the
ROM-path discrepancy: the verified ROM at
`/switch/sssvnx-game/rom.z64` loaded and validated under
`--rom=sdmc:/switch/sssvnx-game/rom.z64`, and original game entry
(`func_80125950`) was reached. `GAME_ROM_RETURN=0`, `ROM_PROBLEM=ok`,
`GAME_ENTRY_ENTER`, `GAME_ENTRY_RETURN=0`, `GAME_BOOT_RETURN=0` (wrapper return markers are unconditional; actual original-code execution is proven by live `osInitialize` and the `init2`/`threadCreate id=1` failure inside the call); then
`osInitialize` -> `init2` -> `osCreateThread(&gThread1, 1, ..., 10)` failed
with `threadCreate id=1 rc=0xe001` (Kernel `InvalidPriority`) and
`threadStart rc=0xe401` (`InvalidHandle`). No ROM header DMA, scheduler,
controllers/EEPROM, overlay 1, graphics task, frame, title or gameplay ran;
`game_frames=0`; verdict FAIL `no-game-frame`; app exit clean
(`SSSV_NATIVE_APP_EXIT status=clean`). Host runner verdict FAIL (exact
`APP_EXIT=clean` is PASS-only; `app_exit_clean=false` wording remains a known
caveat). No restart; no close-app; no ROM/save transfer.

**Metadata verification (read-only, under device lock,
2026-12-14T17:26:34Z).** Local verified US 1.0 ROM
`rom/SpaceStation Silicon Valley (USA).z64`: 8,388,608 B, XXH3-64
`912a068aadb0d0c5`, SHA-256
`B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473`.
HIL metadata endpoint `GET /files/hash?path=/switch/sssvnx-game/rom.z64`
returned `hash=b125bf0d761547ba878e44ef83f9e1ec3f400da7c46cf9a404b6caee6f9ba473`,
`size=8388608`; identity match. The HTTP endpoint ignores `expected` and
returns `hash` rather than `sha256`; comparison was performed locally;
no ROM bytes were transferred. `/files/hash` hashes locally on-console and
returns metadata only; content read of `.z64` remains denied. Raw response and
later recheck are archived in `out/hil/evidence/session14-preflight/rom-hash.json`;
post-run status snapshot in the run directory `post-run-status.json` (17:54:39Z,
uptime 11,720 s); pinned nx-hbloader `hbl.json` excerpt in
`out/hil/evidence/session14-preflight/nx-hbloader-82b95122-hbl.json` (SHA-256
`1EFEF8ED...4EBA`).

**Non-restarting preflight and D-79 audit.** Local CLI used (not a stale MCP
process). `auth-check` 401/200, version 1.6.0; FW 22.5.0, Atmosphère 1.12.2,
battery 76 % not charging, controller unattached, port 28771 free, device lock
absent; `ready --no-reboot --timeout 180` returned in 69 ms `ok=true`,
`ready=true`, `canTransfer=true`, `state=netloader-ready`,
`restartAuthorized=false`, no input/navigation, uptime 10,048 s. Security
reviewer independently verified before the run: `ready` always
`allow_reboot=False`, automatic recovery/restore fail closed, unreadable/
unknown frames never restart, manual restart requires `--confirm
--owner-authorized`, `--no-restore` skips restore while still capturing
diagnostics and clearing input, `close-app` is non-restarting, and
`hash_file` must be called under an explicit lock (no CLI subcommand; Python
client only). All followed. Uptime continuous 10,026 -> 10,048 -> 10,143 ->
10,892 -> 10,908 s; no restart. Residual limitations: declarative
`owner_authorized`; direct REST outside adapter possible with bearer token;
on-card app own SD access outside HIL path policy.

**Pre-run and delayed boot log.** `native-diag.log` baseline 3,126 B SHA
`5DE4F91A...F0CA2`. `native-boot.log` was now readable pre-run with the
session-13 trace: 2,740 B SHA
`4EF3F11B287202E71F36CBE76519AA5158EBBC1C528F80BEB60CC19D471E4301`, 44
records `#0..#43`, including `SD_MOUNT_RETURN value=0`,
`BOOT_SINK_OPEN_RETURN value=0`, `DIAG_FLUSH_RETURN value=0 extra=3126`;
preserved under `out/hil/evidence/session14-preflight/`. This corrects
session 13's 404-only conclusion: the file appeared after that session's
capture. Session 14's own `native-boot.log` also returned 404 in immediate
runner capture and later read successfully under lock: 2,737 B SHA
`97FDD5D75AF3672A27A3D14685089E5CA63CD864ACD09C6A0BCAF5453512EA79`,
header `BUILD=m04a-symfix-20261214` / `RUN=m04a-rompath-20261214-1727-1`,
`#0..#43`, including `SD_MOUNT_RETURN value=0`, `DIAG_FILE_DELETE_RETURN
value=0`, `DIAG_FLUSH_RETURN value=0 extra=3491`; saved in the run directory.
Thus `sdmc:` mount failure is ruled out; this matches libnx v4.12.0
`fsdevMountSdmc` returning 0 and LUS `InitLogging` requiring a successful
`fopen("./logs/SSSV native.log")`.

**Hardware run details.** Run `m04a-rompath-20261214-1727-1`
(17:26:57Z-17:28:03Z), remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, on-card SHA matched local,
effective args `--seconds=60 --stall-seconds=30
--rom=sdmc:/switch/sssvnx-game/rom.z64
--run-id=m04a-rompath-20261214-1727-1` (runner appended run ID once), host
timeout 90 s, `--no-restore`, no input plan, no ROM/save transfer. nxlink
exit 0, 65,109.54 ms, `timedOut=false`, `processLeaked=false`,
`inputCleared=true`; stderr `socket error 0x0 on poll`. Live markers include
`SSSV_NATIVE_LIMITS rom=sdmc:/switch/sssvnx-game/rom.z64`, `SSSV_NATIVE_ROM
loaded bytes=8388608 name=Silicon Valley country=E
crc=BFE23884/EF48EAAF`, `SSSV_NATIVE_GAME boot=func_80125950
entrypoint=native: sdmc:/switch/sssvnx-game/rom.z64`,
`SSSV_NATIVE_LIBULTRA osInitialize`, `SSSV_NATIVE_FATAL threadCreate id=1
rc=0xe001`, `SSSV_NATIVE_FATAL threadStart rc=0xe401`, progress lines
frames 997..4989 game_frames=0, zero graphics counters, report failures=0
first=none dma=0 rom=0, verdict FAIL `no-game-frame` frames_run=5986
game_frames=0, `SSSV_NATIVE_APP_EXIT status=clean`. Fresh `native-diag.log`
3,491 B SHA
`89D8656060D512DEE82CAE489FD4AAC5713F256C39F129A7E775219FA5769031`,
61 valid records `#0..#60`: `GAME_ROM_RETURN value=0`, `ROM_PROBLEM=ok`,
`GAME_ENTRY_ENTER`, `GAME_ENTRY_RETURN=0`, `GAME_BOOT_RETURN=0`,
`FIRST_GAME_FRAME_ENTER`/`FIRST_GFX_PUMP_ENTER`/`RETURN=0`/`FIRST_GAME_FRAME_RETURN=0`,
then `PRECHECK value=0` reason `no-game-frame`, LUS shutdown 0,
`VERDICT value=0` FAIL. Full trace in
[`startup-diagnostics.md`](startup-diagnostics.md) §17.

**Root cause and focused corrections (TDD `7596bb3` -> `797e2d5`).**
`0xe001` is `MAKERESULT(1, 112 InvalidPriority)`; `0xe401` is
`InvalidHandle(114)` because the failed create left no valid handle. Old
`map_priority` mapped N64 priorities 0..12 including the game's 8/9/10 to
`0x3E`. Atmosphere `CreateThread` checks
`process.CheckThreadPriority(priority)` and rejects priorities outside the
process mask; nx-hbloader `v2.4.5` `hbl.json` gives
`main_thread_priority=44 (0x2C)`, `highest_thread_priority=59 (0x3B)`,
`lowest_thread_priority=28 (0x1C)` -> allowed mask `0x1C..0x3B`. Fixed with
`sssv_map_n64_priority` in `native_policy.c`: 0 -> 0x3B (lowest), 8 -> 0x3A,
9/10 -> 0x39, 20 -> 0x38, 255 -> 0x1C (highest). Also implemented shared
authoritative ROM default `sdmc:/switch/sssvnx-game/rom.z64` in
`sssvnx_rom.h`/`native_main.cpp`/`rom_loader.c`, non-truncating
`sssv_copy_bounded_path` with NULL/empty/overlong rejection and fail-closed
`rom-path-invalid` override handling, effective-path logging, and sticky
thread-create/thread-start failure cleanup. `options.asset_dir` has no code
consumer beyond `SSSV_NATIVE_LIMITS`; actual assets are compiled/ROM-backed;
no asset-path correction made. New host test
`native_policy_test` RED 281 checks/12 failures -> GREEN 537/0; full host
16 suites 1,429/0, validator 21, HIL 71, self-check 31/31.

**New reviewed candidate (NOT deployed).**
`out/native/build-m04a-rompath` (build `m04a-rompath-20261214`, base
`c39de915`, commits `7596bb3`+`797e2d5`, same flags, overlay2 OFF):
NRO `F83568B872F28CEC3AA6648A21AC8554D2157068066F25EBB4E6030AFBEF41DF`
12,337,208 B; ELF
`4CA4875A781EC02C8725D2DD06EF6AB1AAA7274BA3570D2D47C6E58A9A66D338`
26,992,264 B; map
`3B932E04EA73C872A4DBB5E198C996E63FEA63060EA9CEAA3E3E5ED76416BFED`
14,744,597 B; NACP `A319F8C6...B378` 16,384 B; manifest
`84E5FF64156F2673EBD2D4FC29E130215C89422403B36E987A82BAA59134B3A0`
5,171 B. `audit_artifact.py --profile full-native --expect-build-id
m04a-rompath-20261214` PASS errors=0; `audit_link.py --phase native` PASS
bytes=14579825; `nm -u` 0; ELF has new default string, no old
`sdmc:/switch/sssv/rom.z64` literal, asset literal present; disassembly
verifies priority formula. Candidate audit: **NOT PERFORMED on hardware.**

**Post-run.** No new crash/fatal (newest 2026-12-11T07:16:32Z); device lock
released; port 28771 free; no nxlink process; input cleared; no close-app;
`--no-restore` (netloader not restored). One read-only post-run screenshot
succeeded: 156,536 B SHA
`FEC8B46DF89306F0FFD13523F87C409856133620017D7EA4F69DD414FD4C71D7`,
1280x720, HOME menu with Sphaira tile selected (not game content). Raw run
evidence `out/hil/runs/m04a-rompath-20261214-1727-1/`: `result.json` 4,228 B
SHA `0C9700BA...C689F5D5`; `nxlink.stdout.log` 2,338 B
`79B78295...B66B1E`; `nxlink.stderr.log` 26 B `B2CF22C8...607BFC`;
`native-diag.log` 3,491 B `89D86560...69031`; `native-boot.log` 2,737 B
`97FDD5D7...2EA79`; post-run screenshot.

**Independent review and next action.** ECC planner, explorer, architect,
security-reviewer, cpp-reviewer, deep-research and fresh-context
code-reviewer findings are recorded in
`out/handoffs/session-14-supervisor-handoff.txt`. One next action: one bounded
hardware experiment of the new candidate `out/native/build-m04a-rompath`
(`F83568B8...F41DF`, build `m04a-rompath-20261214`, no `--rom` override,
`--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`) after
non-restarting readiness; expect ROM load/game entry + thread1/6/7/9 creation,
header DMA, scheduler, controller/EEPROM, overlay 1, then first graphics
task/frame or next exact blocker. Never restart without fresh explicit owner
instruction.

---

## 13. Session 15 hardware validation and main-thread ControlDeck fix (2026-12-14)

**Outcome.** Session 15 executed the recorded single experiment on the
unchanged reviewed candidate `out/native/build-m04a-rompath` (`m04a-rompath-20261214`,
NRO `F83568B8...F41DF`, ELF `4CA4875A...66D338`, map `3B932E04...16BFED`,
manifest `84E5FF64...B3A0`, all re-hashed byte-identical; no rebuild) with
**no `--rom=` override** (`m04a-rompath-20261214-1836-1`). Preflight auth
401/200, FW 22.5.0/AMS 1.12.2, lock absent, port 28771 free; metadata-only ROM
hash under lock matched local `B125BF0D...BA473`/8,388,608; `ready --no-reboot
--timeout 180` returned `ok=true`, `canTransfer=true`,
`state=netloader-ready`, `restartAuthorized=false`, no input. The run loaded
the ROM via the compiled default and **hardware-confirmed the thread-priority
fix**: no `threadCreate`/`threadStart` fatal; `osInitialize`/`func_80125950`/
`init2` ran on the main thread, and original thread6 executed ROM header DMA
(`region=US`), `osCreateScheduler`, audio skip, `SSSV_NATIVE_SCHED client=0
clients=1`, controller-init path/EEPROM `reset all data - 3..0`, and the
staged `SSSV_NATIVE_OVERLAY load=1` / `SSSV_NATIVE overlay=1 linked=native`
wrapper. Thread7/thread9 starts produced no fatal but their execution and
overlay-1 entry were not directly observed. Output stopped there; main had
completed first pump
(`FIRST_GFX_PUMP_RETURN=0`, `FIRST_GAME_FRAME_RETURN=0`) but never printed
10 s progress or produced a graphics task; host timeout 90,193.94 ms, nxlink
exit 1, `timedOut=true`, `processLeaked=false`, `inputCleared=true`; no new
crash/fatal report; screenshot `0xe0ce`. `native-diag.log` (3,021 B
`537238BC...769D84`) and `native-boot.log` (2,624 B `34FD7F5D...240E`) were
404 at immediate/early capture and recovered on a later delayed read; both
validate BUILD/RUN and show `SD_MOUNT_RETURN=0`/`CWD_INIT_RETURN=0`.

**Confirmed source defect and host correction (TDD).** The last live LUS line
was `Could not open "./sssv-native.json.tmp" to save config` from guest-thread6
`osContInit` -> `ControlDeck::Init` -> `AddDefaultMappings`; that code mutates
Controller mapping containers and the unsynchronized `ConsoleVariables` map
while main's pump calls `WriteToOSContPad`/`ReadToOSContPad`/`GetInteger`.
All threads are created with `cpuid=-2` (process ideal core 0) and main
(0x2C) preempts thread6 (0x39), confirming a real source defect on the
executed path (concurrent mutation/read or libc-lock priority inversion); it
is the leading explanation for the main-loop hang, while exclusive causality
is not hardware-proven and the next markers will confirm or refute it. TDD
`012a6c2` RED (link failure for missing `sssv_native_input_preinit`) ->
`d40e7d3` GREEN plus hardening `8393c2c`:
`sssv_native_input_preinit` runs on main before game boot and calls
`ControlDeck::Init` once, caches the connected mask and publishes the neutral
snapshot; guest `sssv_native_input_init` only returns the cached mask (no
LUS access); `sssv_native_input_pump` no-ops before preinit and uses cached
mask. Also added preinit fail-closed `input-preinit`, scheduler `threadStart`
checks and partial cleanup, missing `appletExit()` returns/sticky failures
(including token tables), fail-closed boot-entry return when sticky failure is
already set, and targeted live markers. `controller_bridge_test` 25/0; 17
native suites **1,454/0**; `rom_identity_test` 11/0; validator 21; HIL 71;
self-check 31/31.

**New candidate (NOT DEPLOYED).** `out/native/build-m04a-inputfix2` (`m04a-inputfix2-20261214`,
source `012a6c2` + `d40e7d3` + `8393c2c`; supersedes preserved pre-hardening
`out/native/build-m04a-inputfix`): NRO
`9345B401A553A995542B5852CED3FED036BE78F3E97F251C16679F25DE222046`
12,341,304 B; ELF
`1BAFEB7AE55522F28B12208AAD8F641236B2BDF18A51711CD05E1A20541E16F4`
27,001,168 B; map
`BE8AA554B0B016C4CA5B23F4A9A7E20848FDA768AD20B782AD71D158241CD373`
14,746,238 B; NACP `A319F8C6...B378`; manifest
`7DFAA3AA4C81C38CE3FDDF8C441CA3F7B92383E59D4040FBE307B2A08DA6C42C`
6,247 B. `audit_artifact.py --profile full-native --expect-build-id
m04a-inputfix2-20261214` PASS errors=0; `audit_link.py --phase native` PASS
bytes=14,581,445; `nm -u` 0. Frozen rompath/symbol/session-10/11/title/
legacy/C0 artifacts unchanged.

**Post-run and console state.** No new crash/fatal (`final-crash-reports.json`/
`final-fatal-reports.json` newest mtime 1796973392 = `2026-12-11T07:16:32Z`);
one non-restarting `close-app` attempt (`recovery-20261214-183835-d1s2`)
observed unavailable frames/transport errors, sent one HOME escape, then
failed closed `state=screen-unverified`, `ok=false`, `restartAuthorized=false`,
`inputCleared=true` (raw snapshot 14,356 s, battery 61 %). Console left
untouched; no restart; raw uptime chain 13,430 s (preflight `status.json`) ->
14,174 (ready) -> 14,277 (post-run `status.json`) -> 14,356 (close-app) ->
15,703 s at 19:01:05Z (`final-status.json`, battery 57 %, controllerAttached
true virtual/HOME observation); `final-observation.json` records device lock
absent, port 28771 free, no nxlink process. No save data read/transferred via
HIL; legacy production save untouched; LUS EEPROM uses relative
`./default.sav` (inferred expected `/switch/sssvnx-game/default.sav`, not
directly observed) and the game printed `reset all data - 3..0`; write
success/file creation is not claimed (relative config temp open also failed).
Full raw traces and evidence are in
`out/hil/runs/m04a-rompath-20261214-1836-1/` and
[`startup-diagnostics.md`](startup-diagnostics.md) §18; independent
fresh-context review in `out/handoffs/session-15-supervisor-handoff.txt`.

**Next action (one).** Verify console foreground/readiness non-restartingly
(it was `screen-unverified`; never restart under D-79). If safely ready, run
one bounded experiment of `out/native/build-m04a-inputfix2/sssvnx-native.nro`
(`9345B401...222046`, build `m04a-inputfix2-20261214`, unchanged, no
`--rom=`, `--seconds=60 --stall-seconds=30`, timeout 90 s, `--no-restore`)
and follow the new live markers to first graphics task/frame or next exact
blocker.

---

## 14. Session 16 hardware validation, non-restarting close-app, and language-text endian fix (2026-12-14)

**Outcome.** Session 16 executed the recorded single bounded experiment on
the unchanged reviewed candidate `out/native/build-m04a-inputfix2`
(`m04a-inputfix2-20261214`, NRO
`9345B401A553A995542B5852CED3FED036BE78F3E97F251C16679F25DE222046`,
12,341,304 B; ELF `1BAFEB7A...1E16F4`; map `BE8AA554...1CD373`; manifest
`7DFAA3AA...A6C42C`, re-hashed byte-identical to manifest; frozen artifacts
unchanged) as `m04a-inputfix2-20261214-1934-1` with no `--rom=`, remote
`/switch/sssvnx-game/sssvnx-native-inputfix2.nro`, args
`--seconds=60 --stall-seconds=30` + runner run ID once, timeout 90 s,
`--no-restore`, no input/ROM/save transfer; on-card SHA matched local.
Preflight auth 401/200, FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0, battery
50 %; ready 17,637 s (19:33:17Z), status-before 17,643 s (19:33:23Z); read-only `--force-sphaira` screenshot classified
`sphaira`; lock absent/port 28771 free; metadata-only ROM hash under lock
matched local verified ROM `B125BF0D...BA473`/8,388,608; baseline logs
matched session 15; newest crash/fatal mtime 1796973392
(`2026-12-11T07:16:32Z`). `ready --no-reboot --timeout 180` at 19:33:17Z:
`ok=true`, `canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`,
`restartAuthorized=false`, uptime 17,637 s, no input; run launched without
re-probe.

**Hardware result.** The run validated the session-15 main-thread input fix
and explicit startup markers: live `SSSV_NATIVE_INPUT preinit=ok owner=main
connected=0x0F` before ROM load (and no LUS config-save error), ROM loaded
verified, THREAD create/start id=1/6/7/9, `setprio=0x3b`, SCHED
retrace=enter/worker=enter/`retrace=first clients=0` (expected before client
registration; later delivery proven by overlay entry), `threads=started
prio=0x38`, `osCreateScheduler cmdq=8 retrace=16.666ms`, audio skip,
`client=0 clients=1`, OVERLAY load=1, `overlay=1 linked=native`,
**`SSSV_NATIVE_OVERLAY_FRAME enter id=1`**, `SSSV_NATIVE_PUMP first_rc=0`.
Then output stopped: no `OVERLAY_FRAME return`, no thread6/thread7 handshake,
no graphics task/frame, no 10 s PROGRESS, no RESULT/exit; nxlink timed out at
90,170.68 ms (exit 1, `timedOut=true`, `processLeaked=false`,
`inputCleared=true`, `failureCategory=timeout`). `native-diag.log` ends at
`FIRST_GAME_FRAME_RETURN value=0` (#51); `native-boot.log` ends at
`MAIN_ENTER` (#41). The no-reset-data absence in live output is consistent
with readable prior EEPROM state/matching magic (inferred; save not
inspected via HIL). `connected=0x0F` reflects LUS four-port objects, not
physical pads. No new crash/fatal; no frame/title claim.

**Non-restarting close-app and delayed logs.** Screenshot attempts returned
HTTP 500 `0xe0ce`; the identified hung project NRO was closed with the
verified owner-permitted non-restarting `close-app`
(`recovery-20261214-194245-xk91`): two unavailable frames, one HOME, active
frame, X, dialog frame, A, verified HOME frame 156,726 B SHA
`D03B60FB...45BF5`, `state=closed`, `ok=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 18,205 s. No restart. Runner capture plus four
delayed reads (19:35:38-19:40:03Z) returned HTTP 404 for both logs; after
close, a lock-protected read at 19:42:56Z recovered
`native-diag.log` 3,029 B SHA
`1D40D87ADF95FB339893E5C1911395F449401F5A16477D99A140C90B1A0DAB4C`
(52 records, ends `FIRST_GAME_FRAME_RETURN value=0`) and
`native-boot.log` 2,628 B SHA
`E07AB92E652952C80EEEEC6B09A655C9AA6874CC518CD0B702FD76E7D9695CA9`
(42 records, `SD_MOUNT_RETURN=0`, `CWD_INIT_RETURN=0`, ends `MAIN_ENTER`),
both exact BUILD/RUN. Final read-only snapshot at 19:46:45Z: uptime 18,445 s
continuous (ready 17,637 -> status-before 17,643 -> post-run 17,789 -> 18,205
close-app -> 18,445 final), battery 47 %, controllerAttached true virtual/HOME
observation; device lock absent, port 28771 free, nxlink process gone; raw
crash/fatal/fatal_errors listings no new report. Console left on HOME; no
restart, no ROM/save transfer; legacy save untouched.

**Confirmed source defect reachable from the entered overlay-1 frame path (title_init/font_init/language-load execution not directly observed in inputfix2) and host correction (TDD).** Pinned
`core/fontinit.c` writes 18,992 B (fonts RNC) into
`D_8022E3F0.scratch` (14,000 B union inside 28,700 B `LanguageData`),
overwriting `messages[]`/`data[]`; `func_802950B8_638758` then calls
`load_level_text_data(gEepromGlobal.language, 33, ...)` (US forces
`LANG_ENGLISH=2`). Pinned `main_78F0.c` reads the RNC-decompressed big-endian
header via `((s32*)src2)[language]`; on AArch64 LE language 2 bytes
`00 00 04 28` read as `0x28040000` instead of `1064`, followed by a wild
12,000-byte copy; message count/lengths/s16 words are big-endian too; stale
`messages[]` feeds `COPY_MESSAGE` through `get_message_address_by_id`,
risking wild BSS corruption. Host RNC probe (`out/native/evidence/
session16-analysis/`, pinned `core/rnc.c`, staged `pp.h`) confirmed fonts and
all intro/lang streams `UnpackRNC` result 0; lang34 uncompressed 8,000 B,
header offsets `[48,56,1064,2040,3128,4136,5216,5832,6904]`, language 2 = 20
messages (928 B, all EOM 30000; offsets 14=666,16=712); fonts uncompressed
51,200 B. This leading explanation for the thread7 stall/missing main
heartbeat is not hardware-proven at instruction level (no crash/stack).

TDD commits `5b98086` (RED host `text_compat_test`: unresolved
`sssv_native_decode_language` LNK2019/LNK1120) -> `bab8d86` (GREEN 61/0):
`switch/native/src/text_compat.c` + `compat/sssvnx_text.h` decode BE32 header
offset, swap BE16 12,000-byte block to host order, preserve original
`dst+copied` layout, validate language/buffer/count/length/range/EOM and fail
closed with cleared offsets + EOM-only data; staged `main_78F0.c` checks
`UnpackRNC`, calls helper, reports sticky `text-*` via `sssv_native_text_fail`
in `game_glue.cpp`; targeted live markers added for overlay1/title_init/
font_init/lang and main pump calls/idle stages. Host probe on actual
decompressed lang34 output: 20 messages, offset14=666/offset16=712,
data14=352/EOM, data16=339/EOM PASS. Host final: 18 native suites
**1,515/0**, `rom_identity_test` 11/0, validator 21, HIL offline 71,
self-check 31/31. New candidate `out/native/build-m04a-textfix`
(`m04a-textfix-20261214`, source `5b98086`+`bab8d86` on base `0f85fdb`):
NRO `04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`
12,345,400 B; ELF `EC17CFDB...E884D` 27,020,872 B; map `400EFC19...9A583`
14,749,854 B; NACP `A319F8C6...B378`; manifest
`57A4BDA2...AAA50` 8,074 B; full-native artifact audit PASS errors=0
(nro_bytes=12,345,400, mapped=0xF7B000, rela 74, relr_entries 805,
relr_targets 30,902); link audit PASS bytes=14,585,013; `nm -u` 0;
disassembly confirms helper call/fail fallback. **Not deployed; no second
hardware launch.** Full raw traces and evidence:
`out/hil/runs/m04a-inputfix2-20261214-1934-1/`,
`out/hil/evidence/session16-preflight/`,
[`startup-diagnostics.md`](startup-diagnostics.md) §19,
[`native-source-route.md`](native-source-route.md) §23, and
`out/handoffs/session-16-supervisor-handoff.txt`. N08 remains OPEN.

**Next action (one).** Establish non-restarting readiness (console on HOME
after verified close-app; never restart under D-79; stop/report if readiness
fails). If positive (`ready --no-reboot --timeout 180`, `canTransfer=true`; no
re-probe), run exactly one bounded experiment of
`out/native/build-m04a-textfix/sssvnx-native.nro` (`04F3E6B3...18BFD`, build
`m04a-textfix-20261214`, unchanged, no `--rom=`, `--seconds=60
--stall-seconds=30`, timeout 90 s, `--no-restore`) and follow the new
`TEXT`/`TRACE`/`PUMP`/`GFX` markers to the first graphics task/frame or next
exact blocker; claim no frame/title without hardware evidence.

## 15. Session 17 hardware validation, non-restarting close-app, and first-draw diagnostic instrumentation (2026-12-14)

**Outcome.** Session 17 executed one bounded run of the unchanged reviewed
candidate `out/native/build-m04a-textfix` (`m04a-textfix-20261214`, NRO
`04F3E6B3A2640093B39BC52E31520D1AED4EDE0FE0F98EF876AE1DC517F18BFD`,
12,345,400 B; ELF `EC17CFDB...E884D`; map `400EFC19...9A583`; manifest
`57A4BDA2...AAA50`) as `m04a-textfix-20261214-2023-1`, with no `--rom=`,
remote `/switch/sssvnx-game/sssvnx-native-textfix.nro`, args
`--seconds=60 --stall-seconds=30` + runner run ID once, timeout 90 s,
`--no-restore`, no input/ROM/save transfer; on-card SHA matched local. The
run hardware-validated the language-text fix through title init/font/lang
markers (`SSSV_NATIVE_TEXT language=2 messages=20`), `OVERLAY_FRAME return
id=1`, and the first F3DEX task accepted/translated (`GFX_TASK seq=1
packets=28 used_words=98 sprite_draws=0`), then stopped inside the first
`DrawAndRunGraphicsCommands` after `ImportTexture` null-tile and deko3d
default-shader-template warnings, before `PUMP call=2 rc`/
`FIRST_GRAPHICS_PRESENT`/10 s progress/RESULT; nxlink timed out at 90,167.58
ms (exit 1, `processLeaked=false`, `inputCleared=true`). No new crash/fatal;
no frame/title claim.

**Preflight and proof.** Starting HEAD `77c9d18...` clean; pins/frozen
artifacts unchanged; reviewed candidate hashes matched manifest. Host baseline
18 suites 1,515/0, `rom_identity_test` 11/0, validator 21, HIL 71, self-check
31/31. Preflight auth 401/200, FW 22.5.0/AMS 1.12.2/sys-autopilot 1.6.0,
battery 40 %, uptime 20,451->20,458 s, lock absent/port 28771 free; read-only
screenshot 156,295 B SHA `804839F9...41BE3`; metadata-only ROM hash under lock
matched local `b125bf0d...ba473`/8,388,608; baseline logs matched session 16;
newest crash/fatal mtime 1796973392. `ready --no-reboot --timeout 180` at
20:20:43Z returned `ok=true`, `canTransfer=true`, `state=netloader-ready`,
reply `626f6f746e78`, `restartAuthorized=false`, uptime 20,483 s; run launched
without re-probe. Runner capture and pre-close delayed read (20:22:54Z) both
returned HTTP 404 for `native-diag.log` and `native-boot.log`.

**Non-restarting close-app and delayed logs.** The identified hung project NRO
was closed with the verified owner-permitted non-restarting `close-app`
(`recovery-20261214-202257-lftl`): two unavailable/`TransientError` frames,
one HOME tap, active frame, X, dialog frame, A, verified HOME frame
`close-after-202300-993250.jpg` 156,921 B SHA
`FA79050C40B854D351A83B5A014AD0559D3F720813C5C98F04A4561DC60F4A4F`;
`state=closed`, `ok=true`, `restartAuthorized=false`, `inputCleared=true`,
`canTransfer=false`, uptime 20,617 s. A lock-protected post-close delayed read
at 20:23:04Z recovered both logs with exact BUILD/RUN: `native-diag.log`
3,148 B SHA `048C8ADBE54A118B76C8E1CA9ECB9BF2A3FDB3A5C1F09C957B0239F71991AC77`
(54 records, ends `FIRST_GRAPHICS_DRAW_ENTER value=0 extra=56`) and
`native-boot.log` 2,624 B SHA
`BE623269ED78DAE935E7FEF62CD8A4C49E6313A1F00BBBE7978B1231BC342E89`
(42 records, ends `MAIN_ENTER`). Initial 404s and attempts preserved in
`result.json` and `delayed-read-attempts.txt` (741 B SHA `60829168...D7117D`).

**Final state and policy note.** Uptime chain continuous: 20,451 -> 20,458 ->
20,483 -> 20,617 -> 20,721 s (`final-status.json`, battery 41 %, charging
true, controllerAttached true virtual/HOME observation); lock absent, port
28771 free, nxlink gone, no new crash/fatal (newest mtime 1796973392 =
2026-12-11T07:16:32Z); no restart/reboot/GDB/netloader restore/ROM-or-save
transfer; console left on HOME. No `reset all data` lines appeared (consistent
with readable prior native EEPROM state/magic, inferred; HIL did not stat/read
saves), so R48 remains open; legacy save untouched. R47/R49 remain open; the
payload-boundary latent limitation is unchanged.

**Post-run diagnostic candidate.** TDD `563a55c` (RED) -> `92de3ef` (GREEN)
added diagnostic-only first-draw stage mirror markers
(`SSSV_NATIVE_GFX_STAGE`/`FIRST_GRAPHICS_STAGE`) and diagnostic LUS INFO
logging, production path unchanged; 19 suites 1,520/0, rom_identity 11/0,
validator 21, HIL 71, self-check 31/31. New candidate
`out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`, NRO
`591F161A...8072`, ELF `A3E540CE...E36D3`, map `D56CB0E0...BEB5D`, manifest
`BD8B27D9...BCEB`) built/audited PASS, **NOT DEPLOYED**; no second hardware
launch. R50 added for the first-draw stall.

**Next action.** Establish non-restarting readiness (`ready --no-reboot
--timeout 180`; console on HOME after close-app; never restart under D-79),
then run one bounded experiment of the unchanged `m04a-drawtrace` candidate to
localize the first-draw stage; preserve delayed logs and claim no frame/title
without hardware evidence. Full record: `startup-diagnostics.md` §20,
`native-source-route.md` §24, `HIL.md` §11.10, handoff
`out/handoffs/session-17-supervisor-handoff.txt`.

---

## 16. Session 18 first-draw diagnostic validation, isolated save cwd, and staged shader trace candidate (2026-12-14)

**Starting state.** HEAD `f721e8cc9eb1468e5695e1b5342bf72592897de8`
clean; pins clean (`mkst/sssv` `1ed404c386dba09450502b96b631643e343b09e3`,
`libultraship-nx` `90af8e5d52e0999048d5a24256c2d242e5a3a4bc`, Shipwright
reference `ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac`). Reviewed
`out/native/build-m04a-drawtrace` (`m04a-drawtrace-20261214`, source
`563a55c`+`92de3ef` on base `77c9d18`) matched its manifest byte-for-byte:
NRO `591F161A...8072` 12,345,400 B, ELF `A3E540CE...E36D3` 27,556,368 B,
map `D56CB0E0...BEB5D` 14,750,172 B, NACP `A319F8C6...B378`, manifest
`BD8B27D9...BCEB` 8,564 B; full-native artifact audit PASS errors=0
(`nro_bytes=12345400 mapped=0xf7b000 rela=74 relr_entries=805
relr_targets=30903`), link audit PASS bytes=14,585,325, `nm -u` 0. Frozen
textfix/drawtrace/prodcheck/inputfix2/rompath/symfix/sprite2d/diag/bootdiag
and legacy oracle artifacts remained unchanged.

**Host gates.** Pre-change 19 C++ suites 1,520 checks / 0 failures
(`gfx_draw_stages_test` 5, `startup_diag_test` 91), `rom_identity_test`
11/0, validator 21 tests OK, HIL offline 71 OK, self-check 31/31 PASS.
Initial UAM global-symbol linkage audit: 3,578 renamed UAM private symbols,
3 public `uam::` API definitions (`init`/`compile`/`shutdown`), 101 undefined
symbols in `uam_local.o` with no Mesa/GLSL/`_debug` references, UAM calls
resolve to `uamp_*` internal providers and libEGL's `_mesa_*` providers remain
separate; local Shipwright reference pins the same libultraship commit. The
deeper post-run audit found 52 omitted local COMDAT signatures (below),
corrected only in the new staged candidate; the tested drawtrace artifact
retains that defect.
No dependency checkout was modified.

**Save-isolation preflight decision (R48).** Native EEPROM uses
`./default.sav` relative to process cwd (`GetPathRelativeToAppDirectory`
falls through to `.` on Switch; libnx cwd is the NRO directory). Existing
`/switch/sssvnx-game/default.sav` is not designated disposable and remains
outside the HIL isolated-save policy. The unchanged reviewed NRO was therefore
deployed to the approved isolated directory
`/switch/sssvnx-hil/sssvnx-native-drawtrace.nro` for the one run; fixed
diagnostic logs stayed at `/switch/sssvnx-game/native-{diag,boot}.log`. Live
`ARGV0=sdmc:/switch/sssvnx-hil/sssvnx-native-drawtrace.nro` and LUS
`Reading archive: sdmc:/switch/sssvnx-hil/.` confirmed the cwd; `reset all data
- 3/2/0` interleaved lines reflected the fresh isolated save state. Existing
`/switch/sssvnx-game/default.sav` and legacy save were not accessed/transferred
through HIL; R48 remains open for normal game-directory deployment.

**Hardware preflight and run.** Auth-check 401/200 OK; FW 22.5.0 / Atmosphere
1.12.2 / sys-autopilot 1.6.0, battery 67 %, charging true, uptime 24,773 s
(`out/hil/evidence/session18-preflight/`); read-only screenshot 156,910 B
`3AA0F957...BE4B`; lock absent, port 28771 free, no nxlink; metadata-only ROM
hash under lock matched local `b125bf0d...ba473`/8,388,608; baseline logs
matched session 17 (`048C8ADB...AC77`, `BE623269...2E89`); newest crash/fatal
mtime 1796973392. `ready --no-reboot --timeout 180` at 21:32:47Z returned
`ok=true`, `canTransfer=true`, `state=netloader-ready`, reply `626f6f746e78`,
`restartAuthorized=false`, `inputCleared=true`, uptime 24,807 s. Exactly one
run `m04a-drawtrace-20261214-2133-1` launched the unchanged NRO once (on-card
SHA matched local `591F161A...8072`, args `--seconds=60 --stall-seconds=30` +
run ID once, timeout 90 s, `--no-restore`, no input plan/ROM/save transfer);
started 21:33:04Z, timed out 21:34:35Z at 90,195.09 ms (nxlink exit 1,
`timedOut=true`, `processLeaked=false`, `inputCleared=true`, failure
`timeout`; no RESULT/APP_EXIT).

**Live evidence and localization.** `SSSV_NATIVE_LUS_LOGGING level=info
diagnostic=1` appeared; `deko3d: renderer initialized` and
**`deko3d: uam ready`** logged at 22:33:12.637; full title/language path
completed (`SSSV_NATIVE_TEXT language=2 messages=20`, `OVERLAY_FRAME return
id=1`), first F3DEX task accepted/translated (`GFX_TASK seq=1 bytes=208
packets=28 used_words=98 sprite_draws=0`), `PUMP call=2 enter`, stage markers
through `interp_run_enter`, then ImportTexture null-tile warning and default
shader template warning at 22:33:16.221, then no further output (no compiled
vertex/fragment shader, no `interp_run_return`, no present/progress). No new
crash/fatal. This proves the shader worker started and `uam::init(true)`
returned; the unchecked `threadStart` path was not the cause of this hang.
The remaining boundary is inside `Interpreter::Run` between `LoadTemplate`
fallback and first shader compile result: prism load/process, cache lookup/
queue, worker wake/scheduling, UAM compile, or result publication/receipt.

**Delayed logs and non-restarting cleanup.** Immediate and pre-close delayed
read (21:34:48Z) returned HTTP 404 for both fixed logs. Verified non-restarting
`close-app` (`recovery-20261214-213454-k4k6`) succeeded with verified HOME
frame 156,973 B `C8882329...B3BB` (`state=closed`, `ok=true`,
`restartAuthorized=false`, `inputCleared=true`, uptime 24,934 s). Post-close
lock-protected read at 21:35:02Z recovered `native-diag.log` 3,568 B
`F058BFE4...CB57` (61 records, ends `FIRST_GRAPHICS_STAGE value=6 extra=0` =
`interp_run_enter`) and `native-boot.log` 2,628 B `77934F90...AE43` (42
records, ends `MAIN_ENTER`), exact BUILD/RUN. Pre-close 404s preserved in
`delayed-read-attempts.txt`. Non-restarting `netloader --restore`
(`recovery-20261214-213526-r3fu`) verified HOME, tapped A, returned
`state=netloader-ready`, `canTransfer=true`, `restartAuthorized=false`,
`inputCleared=true`, uptime 24,966 s. Final status before restore: uptime
24,954 s, battery 68 %, charging true, lock absent, port 28771 free, nxlink
gone; no new crash/fatal/fatal_errors (newest mtime 1796973392). No restart;
uptime chain 24,773 -> 24,807 -> 24,934 -> 24,954 -> 24,966 s continuous;
console left in verified Sphaira/netloader-ready foreground; no ROM/save
transfer, legacy save untouched; no frame/title claim.

**Staged shader trace candidate (not deployed).** New checked-in LF patch
`switch/native/patches/lus-native-shader-trace.patch` (15,018 B, SHA
`C563EC38C0FB196B9CD968E788978A5DF513758529053F142D5F803E8C9E547D`) and
`switch/native/tools/stage_lus.py` clone pinned libultraship to a build-owned
LF tree, apply/verify the patch, and never modify the pinned checkout
(`out/native/deps/lus-staged/libultraship-src`, patched `gfx_deko3d.cpp` SHA
`69DC8C31...AD5E`, patched `cmake/dependencies/switch.cmake` SHA
`675ACBEE...797C`). The patch also fixes the confirmed UAM rename pipeline
defect: `nm --defined-only -g` omitted 52 local COMDAT group signatures
(`_ZN...D5Ev`); 39 collide with loaded libEGL members, dropping 123 UAM
destructor symbols and zeroing virtual-destructor slots in 34 UAM vtables
(concrete zero-call on the `nv50_ir_generate_code` cleanup path via
`Function::~Function` deleting `DominatorTree`). The fix uses
`nm --defined-only` with uppercase globals or `n` local COMDAT signatures
(3,578 -> 3,630 renamed symbols; all 696 `.group` signatures prefixed
`uamp_`; public `uam::init/compile/shutdown` preserved). Trace code is
compile-time-gated by `SSSVNX_NATIVE_SHADER_TRACE=1` for diagnostic builds,
emits bounded compile-time-gated `SSSV_NATIVE_SHADER_TRACE ...` stderr markers, and adds no
timeouts, SD writes, threads or shader replacements. TDD RED `9f92533` ->
GREEN `fb046d0` (trace patch; 5 tests OK) and RED `86aec9a` -> GREEN
`2477401` (COMDAT rename fix; 8 tests OK). New diagnostic candidate
`out/native/build-m04a-shadertrace` (`m04a-shadertrace-20261214`)
built/audited: NRO `7A50046149D0DDA7CC109443BB1345430C7977F79DD831481947E45ACA460C9D` 12,357,688 B; ELF `254A9A45F37B007A9D9DC1A16459D615B2E05BED3E260A2FF30F319BB192A152` 27,575,248 B; map `A239B44B21DA765C24380F7A71A4B42671D243A995CF45685589C057BBC65210` 14,770,913 B; NACP `A319F8C6...B378`; manifest `1B8D9223903F5A056E340D02B2D0A28B082C32AFCF3F3F3076C9635124576A18` 5,931 B; build log SHA `8357934504EF9C93980BC2C5AABE76CE45023CFCA1172728B091CD79E245A7D5` 190,593,126 B; full-native artifact audit PASS errors=0 (`nro_bytes=12357688 mapped=0xf7e000 rela=74 relr_entries=805 relr_targets=30978`); link audit PASS bytes=14605873; `nm -u` 0; 42 `SSSV_NATIVE_SHADER_TRACE` format strings in NRO; UAM rename list 3,630 lines (52 `D5Ev`), 696/696 `.group` signatures prefixed `uamp_`, 3 public `uam::` symbols, new ELF 2 remaining zero vtable slots are pre-existing inline empty abstract base slots (`Value`/`CodeEmitter` in original `uam_all.o`), DominatorTree D1/D2/D0 and vtable slots restored; **NOT DEPLOYED**; no second
hardware launch. Production builds keep the pinned clean checkout and compile
the markers out.

## 17. Session 20 hardware validation of the Sprite2D caller fix and isolated-save deployment (2026-12-15)

Fresh production `out/native/build-m04a-sprite-prod/sssvnx-native.nro` (`m04a-sprite-prod-20261215`,
NRO `3EEC125E46D78DCE78C0572D0D39518155AB5F1BBB34F0B278AF227EC8F603C4`, on-card SHA matched) was
deployed once to approved isolated `/switch/sssvnx-hil/sssvnx-native-sprite.nro` (live
`NOTE ARGV0=sdmc:/switch/sssvnx-hil/sssvnx-native-sprite.nro`, LUS archive path
`sdmc:/switch/sssvnx-hil/./mods`; `./default.sav`/cache remain isolated from
`/switch/sssvnx-game/default.sav`; R48 open; no save/ROM transfer). Run
`nxlink-20261215-113348-ci5k` completed cleanly in 9,827.52 ms (nxlink exit 0, `timedOut=false`,
`processLeaked=false`, `inputCleared=true`) with verdict FAIL `overlay2-not-linked` after 262
presented frames and 238 expanded/presented title-sprite frames (38 rects each; 0 translation
failures); no visible content capture was made (NOT OBSERVED). Fresh `native-diag.log` 3,757 B SHA
`BC341F1D8FDEBDA428B8FBF9C621866522B256665CD3A69C8D87BB783FE95601`; `native-boot.log` remained stale
session-19 `688A9D78...4828` (production early-boot diagnostic OFF). Non-restarting
`netloader --restore` (`recovery-20261215-113423-cjgx`) failed closed `screen-unverified` with
`inputCleared=true`/`restartAuthorized=false`; final non-restarting `ready --no-reboot`
(`recovery-20261215-113528-0dhb`) returned ok=true, canTransfer=true, state=sphaira-visible, screenshot
`F95BDB8574C2DA9A51F37672169349A00100799A46F1520971F85212CD0ECB76`, uptime 75,367 s. Final uptime
chain 75,262 (ready) -> 75,296 (post-run) -> 75,301 (restore attempt) -> 75,382 s (final), continuous,
no restart; lock absent/port 28771 free/nxlink gone; crashes/fatals newest mtime 1796973392 unchanged;
D-79 honored.
