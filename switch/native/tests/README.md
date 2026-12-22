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
  /I switch/native/src /I ..\sssv-native\libultraship-nx-fork\include ^
  switch/native/tests/f3dex_accept_test.cpp ^
  /Fe:$out\f3dex_accept_test.exe /Fo:$out\\"

REM Sprite2D producer proof plus actual staged main_10DC0.c sprite callers,
REM production compat header, real token registry and real snapshot helper.
REM The five host objects below use test-only host shims where MSVC needs them
REM (bitfield layout, include_next and the host switch.h); target builds compile
REM the production headers unchanged. The C fixture compiles the staged 2.0I GBI macros; the
REM translator and the real acceptance table are the production sources.
cmd /c "`"$vcvars`" >nul && cl /nologo /c /Gy /std:c17 /D_CRT_FUNCTIONS_REQUIRED=0 ^
  /D__SWITCH__ /D_LANGUAGE_C /D_FINALROM /DF3DEX_GBI /DWIN32 /DSSSV ^
  /DVERSION_US /DNON_MATCHING /DAVOID_UB ^
  /I out\native\staged\sssv\include\2.0I ^
  /I out\native\staged\sssv\include\2.0I\PR ^
  /I switch\native\compat /I out\native\staged\sssv\include ^
  /I ..\sssv-native\sssv\src.us /I ..\sssv-native\sssv\src.us\core ^
  /I ..\sssv-native\sssv\src.us\libultra\audio ^
  /FI `"%CD%\switch\native\compat\PR\ultratypes.h`" ^
  /FI `"%CD%\switch\native\tests\host_msvc_compat.h`" ^
  /FI `"%CD%\switch\native\compat\sssvnx_gbi_compat.h`" ^
  /Fo:$out\main_10DC0_host.obj out\native\staged\sssv\src.us\main_10DC0.c"

cmd /c "`"$vcvars`" >nul && cl /nologo /c /Gy /std:c17 /D_CRT_FUNCTIONS_REQUIRED=0 ^
  /D__SWITCH__ /D_LANGUAGE_C /D_FINALROM /DF3DEX_GBI /DWIN32 /DSSSV ^
  /DVERSION_US /DNON_MATCHING /DAVOID_UB ^
  /Dsssvnx_sprite_stage=sssvnx_sprite_stage_impl ^
  /I out\native\staged\sssv\include\2.0I ^
  /I out\native\staged\sssv\include\2.0I\PR ^
  /I switch\native\compat /I out\native\staged\sssv\include ^
  /I switch\native\src ^
  /FI `"%CD%\switch\native\compat\PR\ultratypes.h`" ^
  /FI `"%CD%\switch\native\tests\host_msvc_compat.h`" ^
  /Fo:$out\gu_compat_host.obj switch\native\src\gu_compat.c"

cmd /c "`"$vcvars`" >nul && cl /nologo /c /Gy /std:c17 /D_CRT_FUNCTIONS_REQUIRED=0 ^
  /D__SWITCH__ /D_LANGUAGE_C /D_FINALROM /DF3DEX_GBI /DWIN32 /DSSSV ^
  /DVERSION_US /DNON_MATCHING /DAVOID_UB ^
  /I out\native\staged\sssv\include\2.0I ^
  /I out\native\staged\sssv\include\2.0I\PR ^
  /I switch\native\compat /I out\native\staged\sssv\include ^
  /I ..\sssv-native\sssv\src.us /I ..\sssv-native\sssv\src.us\core ^
  /I ..\sssv-native\sssv\src.us\libultra\audio ^
  /FI `"%CD%\switch\native\compat\PR\ultratypes.h`" ^
  /FI `"%CD%\switch\native\tests\host_msvc_compat.h`" ^
  /FI `"%CD%\switch\native\compat\sssvnx_gbi_compat.h`" ^
  /Fo:$out\sprite2d_display_list_host.obj switch\native\tests\sprite2d_display_list_host.c"

cmd /c "`"$vcvars`" >nul && cl /nologo /c /Gy /std:c17 ^
  /I switch\native\tests\fake_switch /I switch\native\compat /I switch\native\src ^
  /Fo:$out\gfx_token_host.obj switch\native\src\gfx_token.c"

cmd /c "`"$vcvars`" >nul && cl /nologo /c /Gy /std:c17 /I switch\native\src ^
  /Fo:$out\run_state_host.obj switch\native\src\run_state.c"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src /I out\native\staged\sssv\include ^
  /I ..\sssv-native\libultraship-nx-fork\include ^
  switch/native/src/gfx_translate.cpp ^
  switch/native/tests/sprite2d_producer.c ^
  switch/native/tests/sprite2d_path_test.cpp ^
  out\native\tests\main_10DC0_host.obj ^
  out\native\tests\gu_compat_host.obj ^
  out\native\tests\sprite2d_display_list_host.obj ^
  out\native\tests\gfx_token_host.obj ^
  out\native\tests\run_state_host.obj ^
  /Fe:$out\sprite2d_path_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/startup_diag.c switch/native/src/run_state.c ^
  switch/native/src/run_verdict.c switch/native/tests/startup_diag_test.cpp ^
  /Fe:$out\startup_diag_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/startup_diag.c switch/native/src/platform_logging.c ^
  switch/native/src/run_state.c switch/native/tests/platform_logging_test.cpp ^
  /Fe:$out\platform_logging_test.exe /Fo:$out\\"

REM Direct Horizon diagnostic store contract with a fake filesystem enforcing
REM FsOpenMode_Append for extension writes.
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/platform_diag_store.c switch/native/src/sssvnx_fs.c switch/native/tests/platform_diag_store_test.cpp ^
  /Fe:$out\platform_diag_store_test.exe /Fo:$out\\"

REM Early boot-stage trace core (/switch/sssv-game/native-boot.log).
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/boot_diag.c switch/native/src/startup_diag.c ^
  switch/native/tests/boot_diag_test.cpp ^
  /Fe:$out\boot_diag_test.exe /Fo:$out\\"

REM Ordered fake service table proof for the diagnostic-only __appInit() sequence.
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/boot_diag.c switch/native/src/early_boot_sequence.c ^
  switch/native/tests/early_boot_sequence_test.cpp ^
  /Fe:$out\early_boot_sequence_test.exe /Fo:$out\\"

REM Native strict launch configuration parser (normal vs bounded) and exit combo.
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/native_args.c switch/native/tests/native_args_test.cpp ^
  /Fe:$out\native_args_test.exe /Fo:$out\\"

cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/native_exit.c switch/native/tests/native_exit_test.cpp ^
  /Fe:$out\native_exit_test.exe /Fo:$out\\"

REM Session 15 controller bridge ownership: main-thread ControlDeck preinit,
REM guest init consumes only the cached mask (fake libultraship headers).
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src /I switch/native/compat /I switch/native/tests/fake_lus ^
  switch/native/src/controller_bridge.cpp switch/native/src/mods.c ^
  switch/native/tests/controller_bridge_test.cpp ^
  /Fe:$out\controller_bridge_test.exe /Fo:$out\\"

REM Session 16 big-endian language text decode (synthetic fixtures, no ROM bytes).
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src /I switch/native/compat ^
  switch/native/src/text_compat.c switch/native/tests/text_compat_test.cpp ^
  /Fe:$out\text_compat_test.exe /Fo:$out\\"

REM Session 17 first-draw diagnostic stage mirror (header-only call order/trace names).
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src ^
  switch/native/tests/gfx_draw_stages_test.cpp ^
  /Fe:$out\gfx_draw_stages_test.exe /Fo:$out\\"

REM Session 31 diagnostic-only lock-free snapshot observer core with fake sink
REM and real host threads (blocked main, stalled guest, failed sink, bounds).
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch\native\src ^
  /c /Fo:out\native\tests\native_snapshot.obj switch\native\src\native_snapshot.cpp"
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch\native\src ^
  /c /Fo:out\native\tests\native_snapshot_test.obj switch\native\tests\native_snapshot_test.cpp"
cmd /c "`"$vcvars`" >nul && link /nologo /OUT:out\native\tests\native_snapshot_test.exe ^
  out\native\tests\native_snapshot.obj out\native\tests\native_snapshot_test.obj /OPT:REF"

REM Session 18/19 staged libultraship isolation+trace patch contract and real-object audit (Python).
python -m unittest switch\native\tests\test_sdk_consumer.py switch\native\tests\test_uam_isolation.py

REM Session 14 policy: bounded non-truncating ROM path and Horizon priority mask.
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/native_policy.c switch/native/tests/native_policy_test.cpp ^
  /Fe:$out\native_policy_test.exe /Fo:$out\\"

REM Composition: real direct-FS store + boot trace + startup diagnostic core.
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /I switch/native/src ^
  switch/native/src/platform_diag_store.c switch/native/src/sssvnx_fs.c ^
  switch/native/src/boot_diag.c switch/native/src/startup_diag.c ^
  switch/native/tests/boot_store_integration_test.cpp ^
  /Fe:$out\boot_store_integration_test.exe /Fo:$out\\"

REM Minimal C0 control core: strict run-id/hold parsing, bounded workload,
REM resource ownership and clean-exit selftest (host-only).
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 ^
  /I switch/native/src /I switch/smoke/control ^
  switch/smoke/control/control_core.c switch/native/tests/control_core_test.cpp ^
  /Fe:$out\control_core_test.exe /Fo:$out\\"

REM Read-only NRO/ELF/MOD0/relocation/symbol-provider validator tests (Python).
python -m unittest switch\native\tests\test_audit_artifact.py

REM Session 43 project-owned EEPROM store (isolated --save-id policy and
REM 512-byte read-modify-write semantics). The host path hook is compiled only
REM when SSSVNX_EEPROM_TEST_HOOK=1.
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++17 /EHsc /W4 /D_CRT_SECURE_NO_WARNINGS /DSSSVNX_EEPROM_TEST_HOOK=1 /I switch\native\src ^
  switch\native\src\sssvnx_fs.c switch\native\src\sssvnx_eeprom.c switch\native\tests\eeprom_store_test.cpp ^
  /Fe:$out\eeprom_store_test.exe /Fo:$out\\"

REM Session 56/57 WSL GCC/G++ ASan+UBSan host builders (each utility compiles/runs its own target):
python switch\native\tests\build_rom_discovery_host_test.py
python switch\native\tests\build_runtime_assets_host_test.py
python switch\native\tests\build_filesystem_safety_host_test.py
python switch\native\tests\build_controller_stick_sdk_host_test.py
python switch\native\tests\build_gui_imguihost_test.py
python switch\native\tests\build_o2r_sdk_reader_host_test.py
python switch\native\tests\build_audio_al_host_test.py
python switch\native\tests\build_audio_game_host_test.py
REM SDK fork tests (in ..\sssv-native\libultraship-nx-fork):
REM python tests\run_config_save_host_test.py
REM python -m unittest discover -s tests\tools -v

.\out\native\tests\gfx_translate_test.exe
.\out\native\tests\sprite2d_path_test.exe
.\out\native\tests\sched_core_test.exe
.\out\native\tests\run_verdict_test.exe
.\out\native\tests\dma_contract_test.exe
.\out\native\tests\overlay_dispatch_test.exe
.\out\native\tests\f3dex_accept_test.exe
.\out\native\tests\startup_diag_test.exe
.\out\native\tests\platform_logging_test.exe
.\out\native\tests\platform_diag_store_test.exe
.\out\native\tests\boot_diag_test.exe
.\out\native\tests\early_boot_sequence_test.exe
.\out\native\tests\native_args_test.exe
.\out\native\tests\native_exit_test.exe
.\out\native\tests\native_policy_test.exe
.\out\native\tests\controller_bridge_test.exe
.\out\native\tests\boot_store_integration_test.exe
.\out\native\tests\control_core_test.exe
.\out\native\tests\text_compat_test.exe
.\out\native\tests\gfx_draw_stages_test.exe
.\out\native\tests\native_snapshot_test.exe
.\out\native\tests\eeprom_store_test.exe
```

`out/native/staged/sssv/include` is produced by `stage_game_sources.py` (below).
The producer fixture must use the staged headers, not the pin: the stage applies
the 32-bit `Gfx` word fix and the `Mtx_t` fix the game target compiles with. The
host MSVC layout of `Gpopmtx`'s mixed bitfields differs from the target ABI, so
the fixture compacts each macro slot's `w0/w1`; `abi_game_contract.c` asserts the
target layout (`sizeof(Gfx) == 8`, `sizeof(uSprite) == 32`, field offsets).

Expected results (19 original suites plus Session 30's focused LookAt suite;
earlier baselines below):

```
RESULT: PASS checks=173 failures=0     # gfx_translate_test (session 27: 68 -> 173)
RESULT: PASS checks=220 failures=0     # sprite2d_path_test (session 20 adds the actual staged caller + registry/snapshot proof)
RESULT: PASS checks=38  failures=0     # sched_core_test
RESULT: PASS checks=82  failures=0     # run_verdict_test (session 42 normal/bounded exit semantics)
RESULT: PASS checks=32  failures=0     # dma_contract_test
RESULT: PASS checks=4   failures=0     # overlay_dispatch_test
RESULT: PASS checks=22  failures=0     # f3dex_accept_test
RESULT: PASS checks=93  failures=0     # startup_diag_test
RESULT: PASS checks=61  failures=0     # platform_logging_test
RESULT: PASS checks=66  failures=0     # platform_diag_store_test (initial RED 66/14; 13 append defects after test-harness cleanup)
RESULT: PASS checks=104 failures=0     # boot_diag_test
RESULT: PASS checks=76  failures=0     # early_boot_sequence_test
RESULT: PASS checks=386 failures=0     # native_args_test (session 42 launch grammar)
RESULT: PASS checks=75  failures=0     # native_exit_test (session 42 Minus+ZR hold policy)
RESULT: PASS checks=537 failures=0     # native_policy_test (session 14)
RESULT: PASS checks=29  failures=0     # controller_bridge_test (session 15 + session 42 exit-chord R mask)
RESULT: PASS checks=36  failures=0     # boot_store_integration_test
RESULT: PASS checks=42  failures=0     # control_core_test (session 12 C0)
RESULT: PASS checks=80  failures=0     # text_compat_test (session 26 registry refresh)
RESULT: PASS checks=5   failures=0     # gfx_draw_stages_test (session 17)
RESULT: PASS checks=45  failures=0     # lookat_pointer_path_test (session 30)
RESULT: PASS checks=114 failures=0     # native_snapshot_test (session 33 status report)
RESULT: PASS checks=72  failures=0     # eeprom_store_test (session 43 isolated EEPROM core; 62 -> 72 short-file RMW)
RESULT: PASS checks=86  failures=0     # native_snapshot_switch_test (session 33 adapter/status, WSL ASan/UBSan)
RESULT: PASS checks=295 failures=0     # mtx_layout_host_test canary and ASan (session 27)
RESULT: PASS mode=canary checks=71 failures=0  # pos_layout_host_test (session 26)
RESULT: PASS mode=asan   checks=71 failures=0  # pos_layout_host_test (session 26)
RESULT: PASS mode=canary checks=7 failures=0   # first_load_host_test (session 24)
RESULT: PASS mode=asan   checks=6 failures=0   # first_load_host_test (session 24)
RESULT: PASS mode=canary checks=4 failures=0   # dma_reject_host_test (session 25)
RESULT: PASS mode=asan   checks=19 failures=0  # dma_reject_host_test (session 25)
```

Python: `test_sdk_consumer.py` + `test_uam_isolation.py` (session 40; replaces retired
`test_lus_stage.py`, session 19 formerly 15 tests) -> OK. `test_pos_staging.py` (6 tests, session 26) +
`test_mtx_staging.py` (6 tests, session 27) -> 12 tests OK. Full
`python -m unittest discover -s switch\native\tests -p "test_*.py"`:
**138 tests OK** (session 31 adds `test_snapshot_contract.py` and
`test_crash_log_gate_contract.py` on top of session 30's counter totals,
plus the session-31 overlay/LUS/snapshot contract additions). HIL offline:
**92 tests OK**; `switch_hil.py self-check`: **31/31**. Nineteen existing
native host suites total **1,664 checks, 0 failures** (session 26 was 1,559;
session 27 replaced `gfx_translate_test`'s 68 with 173 checks). Session 30
adds the focused 20th suite `lookat_pointer_path_test` **45/0** (and a
`--legacy-producer` RED control `RESULT: FAIL checks=45 failures=15`);
including it, 20 suites total **1,709 checks, 0 failures**. Session 31 adds
the diagnostic observer suite `native_snapshot_test` **93/0**; the 21-suite
total is **1,802 checks, 0 failures** (diagnostic-only core; not linked into
production builds). Session 33 extends that suite with the observer status
report to **114/0**, adds the WSL ASan/UBSan adapter/status proof
`native_snapshot_switch_test` **86/0**, and keeps the supplied 13-case
observer probe passing; 21 MSVC suites total **1,819 checks, 0 failures**
(plus the separate 86-check adapter test).

Session 40 migrated all SDK-owned changes out of SSSV-NX into the
`Hellsing/libultraship-nx` SDK fork (`switch` branch). SSSV-NX now consumes the
SDK directly at an exact clean commit (`switch/native/pins.cmake`) with no
SDK patches applied, no SDK staging clone and no consumer-side SDK build
workarounds. The generic regression suite (real-Prism Fast3D render semantics
with pre-fix fixture negative control, UAM rename/isolation audits, safe
git-patch tests, generic render-diagnostics enabled/disabled tests, and
source-contract checks) lives in the SDK's `tests/` directory and runs without
SSSV-NX or game data. Consumer-side tests kept here verify the exact fork pin,
retired staging/patch paths, the diagnostic bridge from SDK generic stages to
SSSV snapshot slots/stderr prefixes, strict exact/clean pin enforcement
(staged, unstaged and untracked changes rejected), and link-level UAM
isolation negative controls (`audit_uam_isolation.py` against historical
build artifacts). Final pin `ebc73baf` adds the RDP alpha-compare/dither/
coverage fixes and diagnostic API hardening; see `docs/deps.lock.md` §10.3a.

Session 12 adds `control_core_test` (42 checks) and the Python validator suite
`test_audit_artifact.py` (21 tests: synthetic malformed NRO/ELF fixtures,
MOD0/BSS/relocation/provider checks, audit_link gate). Session 14 adds
`native_policy_test` (537 checks) for the bounded ROM path and Horizon thread
priority policy. Session 15 adds `controller_bridge_test` (25 checks, fake LUS
headers) for main-thread ControlDeck preinit, no-deck fail-closed behavior and
guest-thread cached-mask handoff. Session 16 adds `text_compat_test` (61 checks,
synthetic big-endian fixtures, no ROM-derived bytes) for the N64 language
segment decode: BE32 offset 1064, BE16 message swap, original `dst+copied`
layout, EOM requirement, bounds and safe EOM-only fallback. Session 17 adds
`gfx_draw_stages_test` (5 checks) for the diagnostic-only first-draw call-order
mirror (`mouse_start`, `gui_start`, `interp_start`, `interp_run`, `gui_end`,
`interp_end`, each bracketed by an entry/return marker) and updates
`startup_diag_test` for the 59th checkpoint `FIRST_GRAPHICS_STAGE`. Session 17's
nineteen native C++ host suites totaled **1,520 checks, 0 failures** at that
time (session 11 baseline 850; session 12 892; session 14 1,429; session 15
1,454; session 16 1,515; session 25 1,559; session 27 current **1,664 checks, 0
failures** after `gfx_translate_test` grew from 68 to 173 checks). A local host probe against the RNC-decompressed lang34 output (not
committed) returned 20 messages with offset14=666/offset16=712 and
data[offset]=352/339 ending EOM=30000.
The ABI contract is not an MSVC test.
`switch/native/src/abi_game_contract.c` is compiled by devkitA64 with each
target's real include order and fails the build if `Gfx != 8`, `TexRect != 16`,
`Mtx != 64`, `OSContPad != 6`, or the OSScTask slot is not exactly 160 bytes.
See `docs/m04a/native-source-route.md` §13 and
`docs/m04a/startup-isolation.md`.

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
| 12 | The optional F3DEX header selects `ucode_f3dex`, includes the zero packet (a valid G_SPNOOP the pin advances past), and leaves the first real command intact |
| 13 | A ROM-backed (big-endian) `E7 ... B8` list translates to exactly `E7 B8`; scalar words are swapped once |
| 14 | A big-endian Vtx operand is copied into the arena; only the six 16-bit fields (first 12 bytes) are byte-swapped and the final four independent RGBA or normal/alpha bytes are preserved; a host operand is passed unchanged |
| 15 | A host list that references a big-endian vertex still gets a full correct 16-byte host copy with RGBA/normal tail preserved |
| 16 | An unsupported opcode in a nested list fails at the child's source offset, not silently |
| 17 | A Sprite2D switch expands into standard F3DEX/RDP commands; no raw 0x09/0xBE/0xBD is emitted |
| 18 | Session 27: big-endian G_VTX multi-vertex lists (3 and maximum 32 vertices), signed coordinates/texture coordinates/flags, RGBA `11 22 33 44` and normal/alpha `80 7F 01 FE` tails, host-list and BE-list paths, native host-order pass-through, source immutability, arena alignment/bounds/guards, exact/undersized capacity failures, invalid counts (0/33/63 on both big-endian and host-order operands) and rich matrix/viewport conversion controls all hold |

`sprite2d_path_test` is the overlay-1 sprite proof. The producer is C compiled
against the staged 2.0I macros; the translator is the production
`gfx_translate.cpp` with the real static `AcceptF3dexOpcode` table.

| # | Guarantee |
|---|---|
| 1 | `gSPTextureRectangle`, `gSPScisTextureRectangle` and `gSPTextureRectangleFlip` are three-packet units (E4/E5 + B4 + B3); the following command is preserved |
| 2 | A standalone B3, a truncated unit, a malformed payload and `E4 B4 AF` fail closed with the command offset |
| 3 | A nested unit and a big-endian unit translate correctly |
| 4 | Real F3DEX `gSPCullDisplayList`/`gSPPopMatrix` (0xBE/0xBD) are forwarded; raw Sprite2D 0x09 under F3DEX is rejected as unsupported |
| 5 | F3DEX -> Sprite2D -> F3DEX, repeated loads, a Sprite2D-ending list and a nested F3DEX return all work; the sprite bytes are expanded, the post-return CULLDL/POPMTX pair is preserved |
| 6 | Sprite2D mode rejects G_MTX/G_VTX/G_TRI2 explicitly; unknown and S2DEX microcodes fail closed |
| 7 | `sizeof(uSprite)==32`, the BASE DMA length is 32, and the staged descriptor fields are at the LP64 offsets |
| 8 | A 24-byte length, a ROM-backed descriptor, an odd or low image pointer, a bad stride/offset, CI/TLUT, RGBA8, zero width, zero scale and invalid flips are rejected |
| 9 | A segmented BASE descriptor resolves through the segment table |
| 10 | A 4x4 RGBA16 sprite emits the exact SETTIMG/SETTILE/LOADTILE/SETTILESIZE/TEXRECT fields and 1:1 texture coordinates |
| 11 | Independent X/Y flips use negative dsdx/dtdy on G_TEXRECT (never TEXRECTFLIP's axis swap) |
| 12 | 320x240 at 1:1 tiles the scissored destination in 38 six-row bands, each load <= 4 KiB, with the left clip folded into S |
| 13 | 160x128 scaled to 320x241 is 13 guard-row bands and the fractional top clip adjusts T by floor(dtdy*dy/128) |
| 14 | 256x128 scaled to 256x126 at (32,32) is 22 guard-row bands with the top guard row accounted for |
| 15 | I8 and one-row sprites load with the byte format and a zero T extent; a 10x12 I8/RGBA16 sprite with a packed 10-texel row is accepted, while a one-row 10-texel I8 band fails closed (the importer would use the word-rounded render line) |
| 16 | A shrinking 2x flipped sprite, two draws (each with its own texture load), a rewritten descriptor and two descriptors in one list all use the right data |
| 17 | A sprite with no scissor uses the full range; a fully clipped sprite emits no rectangle |
| 18 | Arena exhaustion during expansion fails closed, restores the arena pointer and returns no partial list |
| 19 | The pinned `ImportTextureRgba16` byte order (high byte first) is mirrored with known colours and alpha |
| 20 | A `draw_chunked_image` 64x64 list still translates every chunk rectangle as a three-packet unit |
| 21 | Primitive depth, depth source, render mode, filter, prim/env colour and the scissor around the expansion are preserved |
| 22 | The actual staged `main_10DC0.c` `draw_sprite`/`draw_sprite_with_prim_depth` callers (production compat header) pass the live 64-bit descriptor to `sssvnx_sprite_stage` (guarded identity spy, no token dereference), advance one packet per BASE/draw stage and increment `usedSprites` once per draw; the real registry resolves w1 to a distinct snapshot that preserves the image pointer/fields after the live descriptor is overwritten, and the isolated 320x240 RGBA16 sprite still tiles in 38 scissored bands |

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
| 3 | Zero run frames, a stall after one frame, and a bounded early/user/platform exit FAIL with distinct reasons |
| 4 | Normal mode passes only on explicit user-exit or platform-exit; missing exit, zero frames, or a bounded deadline in normal mode FAIL |
| 5 | `--platform-checkpoint` produces `PLATFORM_ONLY`, never a game PASS |
| 6 | A diagnostic-log failure rejects PASS and PLATFORM_ONLY and propagates its reason |
| 7 | An earlier diagnostic failure dominates a later game failure; the ordering marker never blocks boot/frame |

`startup_diag_test` (portable diagnostic core with a fake durable sink):

| # | Guarantee |
|---|---|
| 1 | Header records schema, exact build ID, run ID and path; fresh runs truncate stale content |
| 2 | All 59 checkpoints have the exact expected ordered names (including `FIRST_GRAPHICS_STAGE`); out-of-range is rejected |
| 3 | Sequence numbers are monotonic with exact signed/unsigned values (including `INT64_MIN`) and tick |
| 4 | Notes sanitize newlines, spaces and `=`; no line injection or extra-line forging |
| 5 | Run-ID parser/validator accepts only the HIL-compatible alphabet and bounds |
| 6 | Repeated init is a byte-identical no-op; shutdown is idempotent and closes once |
| 7 | Unavailable filesystem, failed open and failed write are sticky, stop writes and never report ok |
| 8 | Invalid configuration is fail-closed (`diag-invalid-config`) and never touches the sink |
| 9 | Record limit fails closed without wrapping sequence or emitting a partial line |
| 10 | Late write failure (final `VERDICT`) makes diagnostics unavailable and cannot yield PASS |
| 11 | A never-initialized channel is unavailable and cannot yield PASS |
| 12 | The failure hook fires exactly once with the sticky reason |

`platform_logging_test` (logging lifecycle with fake libnx ops and fake diag sink):

| # | Guarantee |
|---|---|
| 1 | Success records exact socket/nxlink values and closes the nxlink fd before `socketExit`, then restores auto-sleep |
| 2 | Socket-init failure skips nxlink entirely and never calls `socketExit` |
| 3 | nxlink failure after socket success releases the socket once, closes no unowned fd, and preserves fd/errno |
| 4 | Auto-sleep failure is recorded and not falsely restored |
| 5 | fd 0 is tracked and closed as a valid nxlink fd |
| 6 | Repeated init does not repeat callbacks; a malformed repeat call preserves live ownership; re-init after shutdown works |
| 7 | Invalid arguments on a fresh state fail closed without callbacks |
| 8 | A successful nxlink connection normalizes a stale `EINPROGRESS` errno to 0 |
| 9 | First-failure preservation remains unchanged |

The Switch-specific direct libnx callbacks (`platform_diag_store_switch.c`), the
strong `__appInit()` glue (`early_boot_diag.c`) and the `userAppInit()` hook are
compiled and verified in the ELF (symbol/call-order/string checks). The actual
open/write/flush/close decision logic (`platform_diag_store.c`) is the same
host-compiled source exercised by `platform_diag_store_test`, and the sequence
policy (`early_boot_sequence.c`) is the same host-compiled source exercised by
`early_boot_sequence_test` with a fake service table. Actual Horizon IPC and SD
card durability remain the N08 hardware gate.

`platform_diag_store_test` (fake Horizon filesystem; rejects extension without
append permission with 0x307202):

| # | Guarantee |
|---|---|
| 1 | Missing-file delete ENOENT (0x202) is accepted, create size 0 is requested, open mode contains Write/Append (6), and header write extends the zero-length file |
| 2 | Exact offsets, lengths, FsWriteOption_Flush, file contents and actual size query are preserved |
| 3 | Stale file delete/recreate removes prior content; delete failure other than ENOENT fails closed before create |
| 4 | FS-open, create, open, header-write/extension and flush failures return/retain raw Result codes and clean up owned handles once |
| 5 | Failed writes do not advance the offset; close is idempotent; repeated open after cleanup works; invalid config never touches the FS |

`boot_diag_test` (portable `SSSV-BOOT-DIAG v1` channel):

| # | Guarantee |
|---|---|
| 1 | Exact header build/run/fixed path; pre-sink events are buffered with captured ticks and flushed in order with `buffered=1`; live sink-open/ready events follow |
| 2 | Live sequence/values including negative and INT64_MIN formatting; byte/record counters exact; repeat attach never reopens/truncates |
| 3 | Stale-run truncation; invalid path/build fail closed; invalid run becomes `unset` |
| 4 | Bounded early-open failure + late retry preserves raw results/order, marks late events `extra=1`, keeps sticky error and caps at two attempts |
| 5 | Write failure and record limit are sticky/fatal, stop later writes and never emit partial records |
| 6 | Close/shutdown idempotence; independent native-boot.log vs native-diag.log ownership and non-truncation |

`early_boot_sequence_test` (ordered fake service table):

| # | Guarantee |
|---|---|
| 1 | Exact upstream order with early FS probe and balanced extra fs guard ref (one real init, one extra fsExit, final __appExit cleanup once) |
| 2 | Loader-provided HOS version skips setsys; setsys failure is nonfatal and does not call setsysExit |
| 3 | SM/applet/HID/time/default-window failures abort with exact libnx InitFail/BadGfxInit results; normal fs failure aborts with InitFail_FS |
| 4 | Early FS failure is observer-only/nonfatal: normal init retries, no extra fsExit, late sink attempt after SD mount before cwd |
| 5 | Early sink-open failure still balances fs ref and retries once after mount; SD mount failure is recorded but ignored |
| 6 | HID skipped for AppletType_None; win/user hooks skipped when absent; userAppInit diagnostic failure cannot prevent APPINIT_RETURN |

`native_args_test`:

| # | Guarantee |
|---|---|
| 1 | No args selects normal interactive mode with no deadline or stall window; `--run-id` alone is only an identity tag |
| 2 | Explicit `--seconds=1..3600` selects bounded mode, default stall 20 s, optional `--stall-seconds=2..3600` |
| 3 | Empty/zero/sign/whitespace/junk/hex/exponent/overflow seconds and stalls, duplicates, stall-without-seconds, invalid/duplicate run IDs, duplicate/invalid/overlong/unsafe paths (must be `sdmc:/`, no traversal/dot/empty segment, backslash or control bytes), duplicate platform flags and unknown args all fail closed as INVALID, clear every parsed field and never become normal/unbounded |
| 4 | 255/256 value-length boundaries, 64/65 run-id boundaries, order independence, argv[0] ignored, null/empty argv handling | |

`native_exit_test`:

| # | Guarantee |
|---|---|
| 1 | Minus+ZR triggers only after 20 consecutive held polls (D-53), stays latched while held, and a single released poll resets the hold count |
| 2 | The raw button-mask predicate accepts only Minus+ZR, ignores unrelated held bits, and rejects either button alone | 

`controller_bridge_test` (session 15; fake libultraship headers; RED = link failure for missing `sssv_native_input_preinit` before implementation):

| # | Guarantee |
|---|---|
| 1 | Guest-thread `osContInit` path (`sssv_native_input_init`) fails closed before main-thread preinit and never touches the LUS ControlDeck |
| 2 | Main-thread `sssv_native_input_preinit` fails closed without a ControlDeck (leaving preinit not ready), then on success calls `ControlDeck::Init` exactly once, keeps persistent `controllerBits` storage, queries the four ports, and is idempotent |
| 3 | Guest-thread init after preinit returns the cached connected mask without re-initializing or reading the deck |
| 4 | `sssv_native_input_pump` is a no-op before preinit and otherwise calls `WriteToPad` on main and publishes the converted 6-byte game-visible pad fields for all four ports |
| 5 | While the platform exit chord is held, N64 R (0x0010) is stripped from all converted pads while A/Start and other bits stay intact; R returns normally when the chord is released |

`text_compat_test` (session 16; RED commit `5b98086` = unresolved
`sssv_native_decode_language` LNK2019/LNK1120; GREEN commit `bab8d86`):

| # | Guarantee |
|---|---|
| 1 | A synthetic language-2 fixture whose header carries big-endian bytes `00 00 04 28` decodes at offset 1064 (never 0x28040000) |
| 2 | The 12000-byte block is byteswapped to host s16 words (`0x015E` stored `5E 01`), with host-endian count 3 and length 6 |
| 3 | Message offsets are cumulative byte counts `[0, 6, 10]`; data is copied at `data + copied` (s16 indexing) preserving gaps, and `data[offsets[id]]` resolves each message |
| 4 | Zero-message segment succeeds with 0 and leaves data/offsets untouched (latent R49 for EU/lang0 stale table; US forces language 2 with 20 messages) |
| 5 | Out-of-range language (9, -1), undersized decompressed/scratch/data buffers, wild header offset 0x28040000, count >350/negative/>caller capacity, odd/zero/negative/overrunning lengths, data overflow, missing EOM and null pointers all fail with exact reason tokens and never overrun |
| 6 | Every failure clears the message table and installs an EOM-only safe fallback (data[0]=30000) so on failure stale font bytes cannot feed COPY_MESSAGE; zero-message success is the R49 exception (US path forces language 2) |
| 7 | A 0/1-byte reason buffer is handled without overrun and a 1-byte buffer is NUL-terminated |

`gfx_draw_stages_test` (session 17; RED commit `563a55c` = C1083 missing
`gfx_draw_stages.h`; GREEN commit `92de3ef`):

| # | Guarantee |
|---|---|
| 1 | All 12 first-draw diagnostic stage names are exact and the enum count is 12; out-of-range fails closed to `unknown` |
| 2 | The sequence mirrors pinned `Fast3dWindow::DrawAndRunGraphicsCommands` order: mouse StartFrame, Gui::StartDraw, Interpreter::StartFrame, Interpreter::Run, Gui::EndDraw, Interpreter::EndFrame |
| 3 | Each of the six operations is bracketed by its enter/return trace marker in exact order |

`test_sdk_consumer.py` + `test_snapshot_contract.py` + `test_uam_isolation.py` (session 40; consumer integration):

| # | Guarantee |
|---|---|
| 1 | SSSV-NX pins `Hellsing/libultraship-nx` `switch` at an exact clean commit descending from upstream base `90af8e5`; staged, unstaged and untracked SDK changes are rejected; fork remotes match origin/upstream roles |
| 2 | No active SDK patch/staging files or CMake stages remain; SDK is consumed by direct `add_subdirectory`; retired consumer workarounds (Annex K, clonefile overrides, MSYS2 tool guard, prism PIC, glad include/link) are absent |
| 3 | `LUS_ENABLE_RENDER_DIAGNOSTICS` follows `SSSVNX_NATIVE_DIAGNOSTIC`; `lus_diag_bridge.cpp` is compiled only in diagnostic builds and maps all generic SDK stages to SSSV snapshot slots/owners and the three trace prefixes without SDK-side game knowledge |
| 4 | `lus_platform.cpp` registers/unregisters callbacks under the diagnostic guard; `gfx_submit.cpp` toggles first-overlay-2-job tracing through the bridge (no weak SDK hook) |
| 5 | Snapshot stage numeric codes, HIL capture allowlist and observer contracts remain unchanged |
| 6 | Real-object link audit CLI still exposes `--build-dir`, `--bin-dir`, `--expect-trace`; historical drawtrace/prodcheck baselines FAIL and shadertrace PASSES |
| 7 | Generic SDK-side tests live in the SDK fork and run without SSSV-NX, ROM or game assets |

`native_policy_test` (session 14; RED 281 checks / 12 failures before implementation):

| # | Guarantee |
|---|---|
| 1 | The authoritative default ROM path is `sdmc:/switch/sssv-game/rom.z64` and fits `SSSVNX_ROM_PATH_MAX` |
| 2 | Bounded path copy rejects NULL, empty, zero-capacity and overlong inputs without modifying the destination; exact-capacity paths are accepted and never truncated |
| 3 | Every N64 priority 0..255 maps inside nx-hbloader's permitted Horizon range 0x1C..0x3B, monotonically (higher N64 priority is never a lower scheduling priority) |
| 4 | N64 idle 0 maps to 0x3B (lowest), 255 maps to 0x1C (highest), out-of-range inputs clamp, and the game's 8/10/20 priorities keep order without leaving the main pump below them or producing rejected 0x3E |

`boot_store_integration_test` (actual `platform_diag_store.c` + `boot_diag.c` +
`startup_diag.c` composition against a fake Horizon filesystem):

| # | Guarantee |
|---|---|
| 1 | Boot file is created zero-length and opened with mode 6; header/buffered records/live events use exact offsets and Flush; native-diag open on its separate path cannot truncate or disable the boot channel |
| 2 | Each channel owns/closes exactly its own file/FsFileSystem handles; shutdown of one leaves the other writable |
| 3 | Successful create followed by a simulated 0x307202 header-write failure leaves a zero-length file and preserves the raw code/status (does not explain a missing file) |
| 4 | Early FS-handle failure is buffered and a late retry through the same store succeeds, preserving raw failure/late markers in order |

`dma_contract_test`:

| # | Guarantee |
|---|---|
| 1 | Every request posts exactly one completion, including a rejection |
| 2 | A rejected read performs no destination write and increments an observable failure counter |
| 3 | Offset+length overflow, a null destination and a missing ROM are rejected |
| 4 | A rejected 4096-byte request over a 16-byte destination leaves the destination/guards untouched (canary + ASan regression) |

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
  --pin 9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba `
  --repo .
```

Expected (session 25): `data_files=637 replacements=2181 include_files=77`
(75 plus `sssvnx_text.h` and `sssvnx_level.h`).

The AArch64 syntax check for all 637 staged data files and the patched code is
recorded in `docs/m04a/native-source-route.md` §12. It is not a committed
script because it needs the devkitAArch64 toolchain and the out-of-tree pin.

## Session 22 overlay-2 data closure

```powershell
python -m unittest switch\native\tests\test_overlay2_data.py
```

34 tests cover the 7C6F90 `struct107[68]` array schema/14-byte stride/0x88
remainder, synthetic and pinned Dan rig decoding, malformed/truncated pointer
rejection with clip/offset diagnostics, both pinned C controls, all 33 real
clips against pinned asm/ROM, the ON-only binary mipmap asset, the scalar
`dan.h` declaration/address-of transform and CMake wiring. Combined with the
existing Python suites: 79 tests OK.

```powershell
python switch\native\tests\build_dan_host_test.py
```

Test-only utility; builds a fresh local stage under `out/native/tests/dan_host`,
generates the real Dan typed data and guarded host-bank shim, compiles the real
staged `dan.c` plus both pinned C data controls with host doubles (never
production), and runs the focused selection/playback harness. Expected:
`RESULT: PASS checks=4697 failures=0`. It covers `func_80397734_7A8DE4(10, 0)`,
slot offsets 0/23/10, both banks, clips 13 and 21, repeated loads, long then
short transfers with guard canaries, signed extremes, null count-0 tracks and
the fixed 10-track loop independent of the leading field.

## Session 23 overlay-2 residual data closure

```powershell
python -m unittest switch\native\tests\test_overlay2_generated.py switch\native\tests\test_overlay2_staging.py switch\native\tests\test_overlay2_data.py
```

New `test_overlay2_generated.py` covers the strict multi-label assembly parser,
YAML/ld metadata drift rejection, deterministic manifest/files, group batch
isolation, typed generated sources and fail-closed ROM-hash/group errors;
`test_overlay2_staging.py` adds the Gorilla/rabbit/scorpion pose declaration,
D52E8/D5330 BE over-read helper, particle interior-alias transform tests, and
stager CLI group-normalization/OFF-isolation checks. Full Python discovery:
**95 OK** (59 targeted overlay2 tests).

```powershell
python switch\native\tests\build_overlay2_consumer_host_test.py
```

Test-only utility; stages a fresh tree, runs the production
`gen_overlay2_data.py` with the verified ROM, compiles generated
Gorilla/pose/particle data with the real staged `overlay2_6DCA10.c` and pinned
`pose_interpolation.c` via MSVC (test-only doubles, never production), and runs
the consumer harness. Expected: `RESULT PASS checks=473 failures=0`. It covers
all 13 pose triples at steps 0/1/16/17/30/31/32, the particle record 25/124 and
overlapping view values, and `D_80151424`.

REM Session 24 first-load water DMA host regression (real staged init.c/images.c, verified ROM slice; canary + ASan).
python switch\native\tests\build_first_load_host_test.py

REM Session 24 overlay-2 dispatch/logging gap regression (sequence 1,1,0,0; production vs diagnostic).
python switch\native\tests\test_dispatch_logging_gap.py

REM Session 25 serialized level boundary + bounded RNC regression.
python switch\native\tests\build_level_compat_test.py
python switch\native\tests\build_level_loader_host_test.py --mode canary
python switch\native\tests\build_level_loader_host_test.py --mode asan
python switch\native\tests\build_level_rnc_all_test.py --mode both
python switch\native\tests\build_dma_reject_host_test.py

REM Session 25 full-ROM offline level contract + staging drift checks (Python).
python -m unittest switch\native\tests\test_level_all.py switch\native\tests\test_level_staging.py -v

`build_level_compat_test.py` compiles the portable
`switch/native/src/level_compat.c` with `level_compat_test.cpp` (canary and
ASan) and checks chunk framing, `.dat` defined-field/opaque preservation,
command endianness across all union types, counted sections, `.paf` padding,
`.geo` cells/tail, `.cam`, type 14/15, texture bank/level remaps, and span
checks; expected `RESULT PASS checks=1254 failures=0` in both variants.

`build_level_loader_host_test.py` compiles the real staged
`overlay2_72C680.c`, staged bounded `core/rnc.c`, `level_compat.c`, string and
terrain sources with narrow boundary doubles and runs the verified ROM INTRO
stream plus malformed raw-stream cases. Expected canary `163/0` and ASan
`161/0`; observed INTRO values are `segment=0 textureBank=6 sourceFovY=75
fovY=75.0 nearClip=5 farClip=7000 animalId=61 primDepth=43`, exact 8 DMA calls,
425 commands, 122 geometry faces, texture hash `0x41F3D46A6CA3B62F`,
grid hash `0x3420907746402BC4`, and `gfxspecific` span 28,848 inside 40,000.

`build_level_rnc_all_test.py` generates an uncommitted corpus under `out/`
from all 36 verified level outer streams, 504 inner section RNC chunks, 98
texture RNC streams and model collision (508 unique blobs, 2,644,315 B) with
independent Python `rncu` hashes and runs the real staged bounded decoder in
canary and ASan; expected `RNC_CORPUS cases=508 bytes=2644315` and
`RESULT PASS checks=2045 failures=0` in both.

`test_level_all.py` validates all 36 levels offline (section order/lengths,
counts/capacities, PAF pads, geometry cell ends/tails, 92 command types,
texture/object spans and worst `levelObjects` span `0x9990 <= 0x9C40`).
`test_level_staging.py` checks the stage transforms, drift failures, CMake
mandatory staged list, function signatures and staged manifest. Session 25
Python discovery total: **105 tests OK**.

## Session 26 Pos layout staging

```powershell
python switch\native\tests\build_pos_layout_host_test.py
python -m unittest switch\native\tests\test_pos_staging.py -v
```

`build_pos_layout_host_test.py` stages a fresh pinned tree, compiles the real
staged/pinned `spawn_animal`, `spawn_object`, collision-grid registration and
grid-update bodies with the actual staged `include/structs.h`, and runs canary
and MSVC ASan variants. Expected: `RESULT PASS mode=canary checks=71 failures=0`
and `RESULT PASS mode=asan checks=71 failures=0`; both check the 65,536 signed
read/write alias cases and the synthetic animal/object collision cells.
`test_pos_staging.py` (6 tests) covers the exact-one-match
`transform_pos_little_endian` transform, little-endian `Pos` ABI assertions in
`abi_game_contract.c`, staging drift/negative controls and the full pinned-tree
stage (`u16 fraction; s16 h;` with `w` at offset 0).

## Session 27 FracIntHelper layout and G_VTX tail bytes

```powershell
python switch\native\tests\build_mtx_layout_host_test.py
python -m unittest switch\native\tests\test_mtx_staging.py -v
```

`build_mtx_layout_host_test.py` stages a fresh pinned tree, extracts the real
`func_80126388`, `func_80127994`, `build_ship_window_z_projection_matrix`,
`build_ship_window_x_projection_matrix`, `guMtxF2L` and `guMtxL2F` bodies by
exact signature, compiles them against the actual staged `include/structs.h`,
extracts the pinned fixed-point decode loop from
`Interpreter::GfxSpMatrix`, and links the production `gfx_translate.cpp`.
Canary and MSVC ASan both expect `RESULT: PASS checks=295 failures=0`: layout
size 8/alignment 4, offsets `w.unk0=0`, `w.unk4=4`, `h.unk2=0`, `h.unk0=2`,
`h.unk6=4`, `h.unk4=6`; zero read/write mismatches across 65,536 alias cases;
all 16 packed words and all 16 fixed-point interpreter-decoded values plus
all 16 `guMtxL2F` values for the axis, joints, z-window, x-window and gu-control
matrices; and native plus big-endian translator paths. `test_mtx_staging.py` (6 tests) covers the exact-one-match
`transform_fracint_little_endian` transform, required field order
`unk2,unk0,unk6,unk4`, preserved word offsets/size/alignment, ABI assertions in
both game targets, missing/duplicate/already-transformed/mixed/order/spacing
drift negative controls, and the full pinned-tree stage.

Signed-shift verification is separate: the pinned `mtx.c` producer bodies
contain pre-existing ISO C signed left-shift UB (`u16` promoted to `int`,
e.g. `sp0.h.unk4 << 0x10` for `FTOFIX32(-1.0)` at `mtx.c:600` and `:621`;
broader instances listed in session 27 evidence). UBSan via the installed
x64 `clang-cl` reproduced these; signed right shifts are implementation-defined
(arithmetic on target GCC/MSVC) and are not reported as UB. The production
`gfx_translate_test` compiled with clang-cl UBSan passes `checks=173
failures=0` with no UBSan reports; the pinned producer UB is not fixed here
(out of scope) and MSVC ASan does not diagnose it.

## Session 28 overlay-2 reload and pipeline diagnostics

```powershell
python -m unittest switch\native\tests\test_overlay2_staging.py switch\native\tests\test_overlay2_gfx_diag_contract.py
python switch\native\tests\test_dispatch_logging_gap.py
```

Session 28 added diagnostics-only overlay-2 instrumentation for the stalled
level-frame transition, with RED/GREEN evidence under
`out/native/evidence/session28/`. `transform_overlay2_frame_diag` now also
brackets the exact pinned reload branch (`overlay2_6A6500.c:295-304`) with
frame-ordinaled entry/return markers for `load_data_section`,
`load_level_texture_data`, `load_water_texture`, state clearing, optional
widescreen mode, reload completion and bounded frame exit (`reload != 0` or
first four frames, including the terminal-background early return). Every
injected marker is under `SSSVNX_NATIVE_DIAGNOSTIC`; drift in any anchor fails
closed. `test_overlay2_staging.py` asserts marker order, exact call order,
bounded terminal/end exits, per-line guard membership and six drift negative
controls.

`test_overlay2_gfx_diag_contract.py` (7 tests) pins the diagnostic graphics
contract: the scheduler-done hook is a weak declaration in `gfx_bridge.h` with
a null-checked wrapper in `libultra_compat.c` (so diagnostic `LINK_GAME=OFF`
platform builds link, verified by a separate Session-28 offcheck build); a
bounded budget (`kDiagOverlay2MaxTrackedTasks=8`, reset at callee entry and
reload) marks tasks in `SssvNativeGfxJob.diag_overlay2_tracked`; each tracked
task logs `TASK_ENTER`, `IDLE_WAIT_ENTER/RETURN`,
`TRANSLATE_ENTER/RETURN`, `SUBMIT`, `DEQUEUED`, `RENDER_ENTER`, `DRAW`, all 12
`STAGE` entry/return markers, `DRAW_RETURN`, `PRESENT`, `WORKER_RETURN` and
`SCHED_DONE`. Main-thread markers are gated by the tracked job flag, worker
markers by the task flag, and `SCHED_DONE` is consumed once and cleared on
failed completion sends (posted-status argument). Production staging does not
apply the transform, production still calls
`Fast3dWindow::DrawAndRunGraphicsCommands` directly, and the production S27
ELF contains none of the new marker strings. Expected focused result:
**24 tests OK**; dispatch sequence `1,1,0,0` production/diagnostic PASS; full
Python discovery **124 tests OK**; target `-fsyntax-only` (prod + diag) rc=0.
New diagnostic candidate (NOT DEPLOYED): `out/native/build-m04a-ov2-diags28`
(`m04a-ov2-diag-20261215-s28`, `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`,
`DIAGNOSTIC=ON`, `EARLY_BOOT_DIAGNOSTIC=OFF`); see
`out/native/evidence/session28/final-evidence.txt`.

## Session 29 KSEG pointer-mask staging

```powershell
python -m unittest switch\native\tests\test_kseg_pointer_staging.py
python -m unittest discover -s switch\native\tests -p "test_*.py"
```

Session 29 localized the overlay-2 graphics stall to pinned
`src.us/sssv/hilites.c:24-25`, which masked `&gDisplayListContext->lookAts[
usedHilites]` with `0x1FFFFFFF` (N64 KSEG-to-physical) before passing it to
`gSPLookAtX/Y`. On the 64-bit native target that strips the high host bits
and makes the interpreter read from an unmapped low address. The three
same-class sites are now staged with exact-one-match drift guards:
`sssv/hilites.c` passes live `.l[0]`/`.l[1]` host pointers,
`sssv/teleporters.c` passes the `unk303F0` vertex pointer directly, and
`sssv/animals/tortoise.c` passes the `ci8` image pointer directly (its second
site already uses staged `K0_TO_PHYS`). CMake's mandatory staged-source list
includes all three files and `manifest.code_files` records them.
`test_kseg_pointer_staging.py` (4 tests) covers each transform, rejects masked
or drifted inputs, and pins the CMake mandatory entries. The staging CLI test
also asserts the staged `hilites.c`, `teleporters.c`, `tortoise.c` and the
quoted sibling `tortoise.h` copy (follow-up TDD `7be8de3` -> `70d01c9`). Full native Python
discovery: **129 tests OK**; HIL offline **91 tests OK**.

## Session 30 LookAt pointer producer-to-consumer regression

```powershell
python switch\native\tests\build_lookat_pointer_host_test.py
```

`build_lookat_pointer_host_test.py` validates both pinned checkouts
(`mkst/sssv` and the `libultraship-nx-fork` SDK pin read from `pins.cmake`, plus clean
state), stages a
fresh pinned tree, asserts the exact corrected staged `hilites.c` statements
(and no `0x1FFFFFFF`), and compiles `switch/native/tests/lookat_pointer_producer.c`
as C against the staged 2.0I GBI headers with the production
`sssvnx_gbi_compat.h` force-included, then links the real `gfx_token.c`
registry, `run_state.c` and production `gfx_translate.cpp` with
`lookat_pointer_path_test.cpp`. Expected:
`RESULT: PASS checks=45 failures=0` (with expected
`SSSV_NATIVE_WARN token_low_pointer` line(s) from the synthetic low-address
round-trip and the controlled legacy masked-pointer control; the host
contexts are deterministic >4 GiB allocations with low16 `0x2340` so the
legacy mask is well-defined). It proves: full-width native
`&lookAts[i].l[0]`/`.l[1]` pointers survive the real `gSPLookAtX/Y` ->
`SSSVNX_GFX_ADDR` -> `sssvnx_gfx_token_from_ptr` -> `ResolveToken` ->
`F3DGfx` path; opcode/index/length (`0x03`, `0x84`/`0x82`, `0x10`) are
preserved; the translated operand is the full 64-bit Light address
(index 0 and nonzero index 3); 16-byte `Light` source memory is read back
unchanged after translation (for the pinned 12-byte F3DGfx consumer copy; the
Fast3D consumer itself is not linked into this host proof); two independent
contexts stay distinguishable; existing dynamic/KSEG tokens are not
retokenized; legitimate low host pointers still round-trip and translate
without dereference; and the historical `(s32)&... & 0x1FFFFFFF` producer is
detected as a truncated low address (never dereferenced). A controlled RED
run is reproducible with
`python switch\native\tests\build_lookat_pointer_host_test.py --legacy-producer`
(compiles the corrected fixture path as the old masked producer):
`RESULT: FAIL checks=45 failures=15`, exit 1, recorded at
`out/native/evidence/session30/lookat-pointer-host-test-red.txt`. The 19
existing host suites were re-run at **1,664/0**; Python discovery **129 tests
OK**; HIL offline **91 tests OK**; self-check **31/31**. Evidence:
`out/native/evidence/session30/`.

## Session 31 diagnostic snapshot observer and crash-log gate

`switch/native/tests/native_snapshot_test.cpp` links the real diagnostic-only
`native_snapshot.cpp` core with deterministic fake-sink/thread handshakes:
blocked main thread with `stalled=1`, frozen guest tick/growing `age_ms`,
sink open/write/stopped-line failures, bounded records and bytes (including
the exact header+line byte boundary), torn-read formatting (`torn`, never
`never`), both concurrent publication variants, job/LUS/guest hook mappings,
default config and header sanitization. Expected:
`RESULT: PASS checks=93 failures=0`. `test_snapshot_contract.py` pins
diagnostic guards on all production hooks, no stdout/nxlink/heap allocation
in snapshot code, HIL read-only allowlisting plus the 300000-byte snapshot
capture budget, consumer generic-diagnostics bridge stage/owner mappings and guest
declaration signature equality (the pinned SDK pin/clean checkout check lives in
`test_sdk_consumer.py`). `crash_log_gate_test.cpp` links the real
project diag/logging/run-state sources with fake nxlink/game-controller ops:
`RESULT: PASS checks=10 failures=0` (NotStarted gate drops crash output,
Connected positive control forwards exact text, Lost stops writes, single
project socket/nxlink owner). Full native Python discovery: **138 tests OK**;
HIL offline **92 tests OK**.

## Session 33 observer status report and adapter proof

The diagnostic-only observer now publishes a coherent lock-free `SssvSnapStatus`
(seqlock over 32-bit atomics) separating thread startup, core completion,
open/header/first-record/later/final-line/flush outcomes, raw store
`first_failure_rc/op`, successful record count and final join state. The
observer never writes stdout/startup_diag; main reports change-only
`SSSV_NATIVE_SNAPSHOT_STATUS at=startup|progress|shutdown ...` lines after a
bounded 500 ms startup observation, at the existing 10 s progress checkpoint
and after stop. `native_snapshot_test` now covers prompt first-record
visibility before join, -1/-2/-3/final-line/cap/flush/coherence status cases:
`RESULT: PASS checks=114 failures=0` (MSVC and WSL GCC ASan/UBSan). The new
adapter proof links the real core, `native_snapshot_switch.cpp`,
`platform_diag_store.c` and `platform_diag_store_switch.c` against the
test-only fake `switch.h`:

```bash
bash switch/native/tests/run_native_snapshot_switch_test.sh "$PWD" "$PWD/out/native/evidence/session33/adapter-status-test"
```

Expected `RESULT: PASS checks=86 failures=0`; it covers success, raw open/
header/first/later/final-line failure, final-flush failure with core rc=0,
record cap/single close, threadCreate/threadStart separation, join timeout and
busy restart refusal. `test_snapshot_contract.py` (7 tests) adds the main
reporting guard/change-only contract. The supplied package probe
`probe/run.sh` still reports all 13 baseline cases PASS against the changed
adapter/core.

## Session 31 GU compatibility host correction

```powershell
python switch\native\tests\build_gu_compat_host_test.py --expect-red
python switch\native\tests\build_gu_compat_host_test.py
```

`build_gu_compat_host_test.py` verifies both pinned checkouts and clean state,
stages a fresh pinned 2.0I header tree, compiles the real
`switch/native/src/gu_compat.c` against it (no vendored implementation), and
runs three proofs in MSVC normal and clang-cl
`-fsanitize=undefined,float-cast-overflow` builds: the supplied
`gu_probe_host.c` (62 checks), `gu_extra_probe.c` (178 checks: overlay-2
perspective, independent unsigned s15.16 decode, rotated/unequal/near-opposite
Hilite, Reflect axes, rotate/rotateRPY), and `gu_translate_payload_test.cpp`
(29 checks: actual `guLookAtHilite`/`guLookAtReflect` payload through staged
`gSPLookAtX/Y`, production `gfx_token.c`, production `gfx_translate.cpp`,
plus the staged SDK `gSPLookAt` macro comparison). Pre-fix RED baseline
(`--expect-red`, exit 0): `GU_PROBE checks=62 failures=43`,
`GU_EXTRA checks=178 failures=58`, UBSan `gu_compat.c:42/45` signed left-shift
runtime errors; baseline payload software result was
`RESULT: FAIL checks=29 failures=6`. Post-fix GREEN:
`GU_PROBE checks=62 failures=0`, `GU_EXTRA checks=178 failures=0`,
`RESULT: PASS checks=29 failures=0`, no UBSan output in either normal or
UBSan builds. The GU correction is a separate commit and is **not** in the
Session-31 diagnostic artifact; hardware validation is NOT PERFORMED.

## Session 35 deleted-entity collision-grid sentinel guard

```powershell
python switch\native\tests\build_deleted_collision_guard_host_test.py
python switch\native\tests\build_deleted_collision_guard_host_test.py `
  --legacy-pinned --root out\native\tests\deleted_collision_guard_host_negative
python -m unittest switch\native\tests\test_deleted_collision_guard_staging.py
python -m unittest switch\native\tests\test_guest_diag_staging.py
python -m unittest discover -s switch\native\tests -p "test_*.py"
```

Pinned US 1.0 `src.us/sssv/collision.c` only enables the 1.1 (EU) guard
`if (arg0->collisionGridCells[0] == 0x7FFF) return 0;` under `#ifdef BUGFIX`.
After INTRO script 33 executes opcode `0x13` and deletes its DOG, the
post-script movement/collision path reaches
`check_collision_against_animals_6C8C7C`; without the guard the sentinel
`0x7FFF` indexes `gCollisionGridHeads[32767]` (stride 24 on LP64), which lands
inside populated overlay-1 intro image BSS in the native map. Staging now
applies `transform_collision_deleted_entity_guard` to `sssv/collision.c` in
every staging mode (exact pinned anchor, already-transformed/drift rejected);
diagnostic staging layers its markers onto the already-guarded staged copy.
CMake requires the staged file in the production mandatory list.

`build_deleted_collision_guard_host_test.py` stages a fresh pinned tree,
decodes the local Session-25 INTRO command/can sections through production
`level_compat.c`, compiles staged `include/structs.h`, real
`overlay2_725D10.c` interpreter, `overlay2_6D9330.c` deletion,
`ssv/collist2.c` and staged `ssv/collision.c` under WSL GCC ASan+UBSan, runs
the Session-34 mid-script state (base 33, count 9; globals 42/43/44), asserts
the slot decrement/delete/sentinel grid state, and directly calls the real
`check_collision_against_animals_6C8C7C` on the deleted DOG. Expected GREEN:
`RESULT: PASS checks=75 failures=0` (`deleted lookup rc=0 hit=0`). Negative
control `--legacy-pinned` must fail with UBSan
`collision.c:862:38: runtime error: index 32767 out of bounds for type
'CollisionNode [40]'` and `NEGATIVE_CONTROL: PASS`. This proves the guarded
lookup contract and the real interpreter/delete transition; the post-return
caller chain is established by source audit, not compiled in the host test.
`test_deleted_collision_guard_staging.py` (4 tests) pins the exact transform,
fail-closed anchors, staging/manifest wiring and CMake production mandatory
entry; `test_guest_diag_staging.py` (4 tests) adds default-staging and
production-manifest guard checks. Session-35 full native Python discovery:
**153 tests OK**; HIL offline **110 tests OK**; self-check 31/31. Fresh
diagnostic candidate `out/native/build-m04a-frame562fix-s35`
(`m04a-frame562fix-20261216-s35`, NRO
`C1D369F5E20F859FF387A4029FEAAE286C221C7FD7B764602FB3EED847E50F45`) passed
all audits and one bounded hardware run (`nxlink-20261216-155557-ox92`):
60 s `RESULT: PASS`/`APP_EXIT=clean` with 2,411 game frames, progress through
`elapsed=50`, overlay load=1 and no frame-562 stall; see
`out/native/evidence/session35/`.


## Session 36 CmdType77 little-endian bitfield staging

```powershell
python switch\native\tests\build_cmd77_layout_host_test.py
python switch\native\tests\build_cmd77_layout_host_test.py --legacy-cmd77 `
  --root out\native\tests\cmd77_layout_host_negative
python -m unittest switch\native\tests\test_cmd77_staging.py
python -m unittest discover -s switch\native\tests -p "test_*.py"
```

Pinned `CmdType77` byte6/byte7 declarations are IDO big-endian layouts (verified
against original ROM MIPS assembly at `execute_entity_command` ROM 0x727AB8
cases 0x4D/0x4E/0x4F and the pinned IDO 5.3 probe). On little-endian AArch64
GCC/Clang the first declared field occupies the low bits, so the staged copy
reverses each one-byte declaration list (`pad7:1, unk6:1, unk5:1, s8 unk0:5`;
`unk5:3, unk0:5`) while preserving size 8, alignment 1, offsets, signedness and
the raw production decoder payload bytes. `transform_cmd77_little_endian` is
exact-anchor and fails closed on missing/duplicate/drift input; the ABI contract
asserts the layout and requires a little-endian target; `CmdType89` is separate
and untouched. Host regression stages fresh pinned source, decodes the local
Session-25 INTRO command section through production `level_compat.c`, compiles
staged `include/structs.h` and the real `overlay2_725D10.c`
`execute_entity_command` with WSL GCC ASan+UBSan, intercepts only the external
camera consumers to record their exact arguments, and exhaustively sweeps all
256 byte6/256 byte7 values (sign extension, special `0xF` -> -3/+5, false
special controls) for types 0x4D/0x4E/0x4F plus the seven real INTRO 0x4E
indices 235/300/324/387/390/393/397. Expected RED `8d44a22`: `RESULT: FAIL
checks=21398 failures=3862`; GREEN: `RESULT: PASS checks=21398 failures=0`;
`--legacy-cmd77` negative control FAIL 3863. `test_cmd77_staging.py` (5 tests)
covers exact transform/drift, stager wiring, ABI needles, full pinned stage and
devkitA64 target compiler object bytes (`F8 78 87 25`/`08 FF 00 15`) plus
getter disassembly. Session-36 full native Python discovery: **158 tests OK**;
HIL offline **128 tests OK**; self-check 31/31. Corrected candidate
`out/native/build-m04a-cmd77-s36` (`m04a-cmd77-20261216-s36`) built/audited,
NOT DEPLOYED; evidence `out/native/evidence/session36/`.

## Session 39/40 glyph-width and migrated SDK render-semantics regression

Consumer-specific glyph test remains here; render semantics, generic UAM audit,
git-patch safety and diagnostics tests moved to the SDK fork (`tests/README.md`
in `..\sssv-native\libultraship-nx-fork`; run `python tests/run_render_semantics_host_test.py`,
`python tests/run_render_diagnostics_test.py`, `python -m unittest discover -s tests/tools` there).

```powershell
python -m unittest switch\native\tests\test_glyph_widths.py
```

- `test_glyph_widths.py` (6 tests, synthetic fixtures no ROM bytes): generator
  parses pinned `asm/data/2FA70.data.s` with strict ROM/VRAM/label/comment
  checks, verifies optional ROM slice equality and SHA-256, rejects malformed /
  truncated inputs without writing output, and pins removal of the zero
  `D_80154370` stub plus staging/CMake wiring.
- Migrated SDK harness (fork): compiles real `include/fast/n64_rdp.h`,
  `src/fast/combiner_generation.cpp` and processes the real
  deko3d/OpenGL/DirectX/Metal templates with real Prism under GCC ASan+UBSan.
  Final-pin results: `RESULT: PASS checks=370 failures=0`, legacy control
  `NEGATIVE_CONTROL: PASS checks=7 failures=0`; SDK tools `21 tests OK`
  (2 optional skips); diagnostics enabled `17/0` and OFF variant no-symbol/
  inert-API PASS. Coverage: real `GenerateColorCombiner`/`gfx_cc_get_features`
  first-cycle alpha preservation, captured/clamped cycle-0 alpha compare and
  final output preservation in all four templates, random-threshold dither,
  OpenGL per-draw uniform refresh contract, and separated
  `N64AlphaCompare`/coverage flags. Host has no GPU shader execution or
  readback; generated GLSL/HLSL/Metal math and shader compilation are not
  executed. Physical captures are recorded in
  `out/native/evidence/session39/` (migration parity pin) and
  `out/native/evidence/session40/` (final pin `ebc73baf`).

## Session 41 framebuffer coherency and interactive START tests

- `python switch\native\tests\build_framebuffer_readback_host_test.py` compiles the production
  `src/framebuffer_readback.c` with `framebuffer_readback_host_test.cpp` (WSL GCC/G++ ASan+UBSan):
  `NEGATIVE_CONTROL: PASS legacy naive framebuffer copy rejected`,
  `RESULT: PASS checks=131 failures=0`. Covers 4:3 geometry at 1280x720/1920x1080/320x240,
  aspect/overflow rejection, exact 153,600-byte big-endian RGBA5551 conversion, point-sampling
  and vertical flip, destination canaries, partial-write prevention on failure, incomplete/
  partial readback rejection, scratch sentinel and texture-cache invalidation callbacks,
  single/multiple consumer serialization, and abort during an in-flight service.
- `python -m unittest switch.native.tests.test_framebuffer_staging -v` covers insertion-only
  staging transforms for `overlay1_63C310.c`, `thread6.c`, `overlay2_6A6500.c`, CMake mandatory
  sources, renderer-owner pump/service reporting, and absence of stale `fb_cpu=unavailable`.
- `python switch\native\tests\build_scene_observe_host_test.py` -> `RESULT: PASS checks=64
  failures=0` with the appended read-only `ready/pad/g00c/g020/pending` snapshot fields,
  nonzero roundtrip/format checks and worst-case formatter buffer coverage.
- HIL: `test_observe_production.py` 30 tests and `test_interactive_start.py` 13 tests cover
  source-backed START guard conjunction, single direct `PLUS` tap/one-shot, ordered causal
  event sequence, zero-readback rejection, conclusive-absence suppression, tap error
  non-retry, strict tap-ok response, old-marker rejection, mandatory verified/fresh-log-
  bracketed post-start capture (timeout/guard-refused/capture-error/unverified/transition-
  during-capture), pre-tap fb-sync rejection, out-of-order events, finalize fresh-log
  reparse, and launcher wiring preserving the passive input path.
- Session 41 final discovery: native Python **180 tests OK**, HIL **161 tests OK**,
  self-check 37/37, hygiene PASS. Full evidence: `out/native/evidence/session41/`.
- Session 42 final discovery: native Python **191 tests OK** (adds intro fade
  semantic/drift, launch wiring contract, overlay2 contract update), HIL
  **178 tests OK** (adds normal-launch fail-closed/input-guard tests and shared
  game-launch grammar tests), self-check 37/37, hygiene PASS. Full evidence:
  `out/native/evidence/session42/`.
- Session 43 final discovery: native Python **204 tests OK** (adds isolated
  save contract, scene-observe staging/detail-progress, audio contract probe
  negative controls), HIL **224 tests OK** (adds save-id grammar, gameplay
  marker parser/predicates, interactive gameplay observer fail-closed/exit/
  anomaly tests), self-check 37/37, hygiene PASS; `eeprom_store_test` **72/0**
  (MSVC, `/DSSSVNX_EEPROM_TEST_HOOK=1`), `scene_observe_host_test` **120/0**
  (WSL GCC ASan/UBSan, includes 1024-line progress cap), `native_args_test`
  **458/0**. Full evidence: `out/native/evidence/session43/`.

## Session 46 dynamic billboard texture pointer KSEG fix and provenance

- Session 45 job 8295 `G_SETIMG` `w1=0x0B6A4FED80` equals module base +
  `0x80000000` + `img_D_0103ECB0_78580_i8__png` (`0x998D80`) + `0x1000`:
  pinned `overlay2_6AE5A0.c:258` hard-codes `+ 0x80000000` on the LP64 host
  image pointer instead of using the staged `OS_PHYSICAL_TO_K0` identity macro.
  The validator resolved the bogus pointer and Fast3D's signature guard
  (`OtrSignatureCheck` `strncmp`) faulted on it.
- New staging regression: `python -m unittest discover -s switch\native\tests -p "test_kseg_pointer_staging.py" -v`
  -> 5 tests OK (includes drift/duplicate/missing-anchor failure cases and
  CMake mandatory staged-file check).
- New producer-to-registry-to-translator regression:
  `python switch\native\tests\build_billboard_pointer_host_test.py` stages a
  fresh tree, extracts the exact staged `overlay2_6AE5A0.c` category-48
  `gDPSetTextureImage` expression, and compiles it with the production headers,
  real token registry and production translator:
  `RESULT: PASS checks=21 failures=0` (diagnostic build; provenance checks
  included). Negative control `--legacy-producer` compiles the pinned
  `+ 0x80000000` expression and reports
  `RESULT: FAIL checks=22 failures=5` (delta `0x80000000`), proving the
  regression detects the historical defect.
- Diagnostic-only `SSSV_NATIVE_TEX_ORIGIN` provenance (up to 4 G_SETIMG
  commands per translated list: source list/offset, opcode, original token,
  resolved host pointer, w0) is printed only for `job.sequence` 8200..8400 and
  is absent from production builds.
- Session 46 HIL in-level mission brief fix (RED `88e094f` -> GREEN `99eab3e`):
  `observe_gameplay.is_inlevel_mission_brief` recognizes the source-backed
  `mscreen=40` (`LEVEL_PROGRESS_FLAG_64`) screen; the gameplay observer excludes
  it from `unexpectedMenu`, sends one guarded `inlevel_brief` A tap, and
  requires the returning gameplay-ready detail and capture evidence. New tests:
  predicate field matrix and full observer flow with `pre_inlevel_brief`
  capture; evidence `out/native/evidence/session46/observer-brief/`.
  Follow-up `172a25a` RED -> `09e6700` GREEN accepts a benign brief dismissal
  during the pre-capture (status `already-dismissed`, no input sent, no
  `inputFailure`, transition verified in finalize).
- Session 46 final discovery: native Python **205 tests OK**, HIL **246 tests
  OK**, self-check 37/37, hygiene PASS; `gfx_translate_test` **173/0**,
  `sprite2d_path_test` **246/0**, `native_snapshot_test` **135/0**,
  `lookat_pointer_path_test` **45/0** (+ legacy control **FAIL 45/15**),
  `rom_identity_test` **11/0**, remaining MSVC suites PASS. Full evidence:
  `out/native/evidence/session46/`.

## Session 47 intro news-image texture-cache coherence and intro observer

- Reproduction and root cause (S47-V01): pinned `src.us/overlay1_6384F0.c`
  decompresses the five intro broadcast images into the same mutable buffer
  `D_80302E88 + 0x3A000` and draws them through chunked `TEXRECT`/`Sprite2D`
  paths; Fast3D cached source memory by address + metadata only, so later
  news images reused stale earlier entries. The title logo later overwrites
  `+0x50000` inside the same `[0x3A000, 0x62000)` range.
- SDK fork (`Hellsing/libultraship-nx` pin
  `fabbab44c59175cb0a6aa9c754c2fdacd960dee7`): host-testable texture-cache core
  extracted (`ba546bc8`), RED stale mutable reuse regression (`18f49237`),
  GREEN byte-range invalidation through existing `OTR_G_INVALTEXCACHE` (`0x34`
  low 24 bits length; `w1` base; `w1=0,len=0` full clear; `w1!=0,len=0` exact
  delete) plus `gsSPInvalidateTexCacheRange` (`58657074`), docs (`fabbab44`).
  SDK host suites: texture cache 76/0, texture import 246/0 + legacy 3/0,
  render diagnostics 36/0 + OFF variant PASS, render semantics 479/0 + legacy
  7/0, tools 24 OK (2 optional skips), standalone Switch library build and
  minimal consumer link rc=0; `test_sdk_consumer.py` 5 OK.
- Consumer staging contract:
  `python -m unittest discover -s switch\native\tests -p "test_intro_news_cache_staging.py" -v`
  -> 4 tests OK (six fail-closed anchors: five broadcast unpacks plus logo
  `+0x50000`; insertion-only; drift/duplicate/missing reject; both profiles).
- Producer-to-cache host regression:
  `python switch\native\tests\build_intro_news_cache_host_test.py`
  -> `RESULT: PASS checks=16 failures=0`; `--legacy-producer` negative control
  -> `RESULT: FAIL checks=16 failures=6` (`LEGACY_PRODUCER_CONTROL`). The six
  in-range keys include the 0x16000 title-logo alias offset.
- Translator/f3dex acceptance: `gfx_translate_test` **182/0**,
  `f3dex_accept_test` **23/0** (MSVC); `scene_observe_host_test` **131/0**
  (WSL GCC ASan/UBSan).
- Intro-only HIL observer profile: `SSSV_NATIVE_INTRO_PRESENTED` (level 36,
  30-frame heartbeat + field changes; read-only `objects_used`/
  `particles_active` nonzero-lifetime-slot approximation), `IntroObserver`
  20 stages with validated `0.12 s` guard probe, `production_run.py
  --profile intro` requiring `--seconds=106..112`, one `--save-id=m04-*`,
  no input plan, matching fresh `SSSV_NATIVE_SAVE_REPORT` and unused local
  save id; DMA phase validation rejects stale past-phase captures; final
  scene/intro anomalies, input, gameplay state, and title/PRESS START end
  state fail closed. Focused tests: `test_intro_observer.py` 12 OK; updated
  scene-observer/scene-snapshot cases in the native Python suite.
- Session 47 final discovery: native Python **209 tests OK**, HIL **261 tests
  OK**, self-check 37/37, hygiene PASS. Full evidence:
  `out/native/evidence/session47/` (TDD, reviews, hardware summaries).

## Session 48 S47-V04 sheep wool big-endian morph staging and regression

```powershell
python -m unittest switch\native\tests\test_sheep_morph_staging.py -v
python switch\native\tests\build_sheep_morph_host_test.py
python switch\native\tests\build_sheep_morph_host_test.py --legacy-producer
python -m unittest discover -s switch\native\tests -p "test_*.py"
```

Pinned `src.us/sssv/animals/sheep.c:487-534` `func_803622DC_77398C` reads the
template coordinates from raw big-endian `gfxanim` (offset `0x2F28`) through
host-native `Vtx` fields, writes 52 target vertices (`0x29D0..0x2D0F`) as host
little-endian into that still-big-endian buffer, and the existing `G_VTX`
`CopyBigEndianVertices` swaps bytes 0..11 again. The Vtx layout is six 16-bit
fields (0..11) + four independent 8-bit bytes (12..15); flag/tc (6..11) and
alpha (15) are not written by the morph, normals bytes (12..14) are signed
bytes, and the template plus the following 8 vertices at `0x2D10` must remain
untouched. Session 48 adds `transform_sheep_morph_big_endian` in
`stage_game_sources.py` (unconditional in default/prod/diag staging): exact
unique function replacement with static byte-level
`sssvnx_sheep_be16_load/store` + UB-free `sssvnx_sheep_phase` helper preserving
the original tick guard (literal tick 0 skipped), 52 loop, SIN/COS index
behavior, coordinate arithmetic and normal bytes, storing target coordinates
big-endian. `sheep.h` is staged byte-identically next to `sheep.c`;
`manifest["sheep_header"]` and CMake mandatory `sheep.c`/`sheep.h` gates
(only when `STAGE_GAME_SOURCES AND LINK_GAME`). No translator, `game_glue`,
SDK or pin changes; the three BE pool registrations (gfxdlist/gfxanim/
gfxspecific) remain unchanged.

- `test_sheep_morph_staging.py` (5 tests, part of discovery): exact transformed
  output and helper body pins; fail-closed on missing/duplicate/drifted/extra
  raw accesses/pre-transformed input and a simulated partial post-replacement
  body; structural sheep.h copy path + manifest `code_files`/`sheep_header`;
  CMake production mandatory entries; fresh CLI stage in default, prod
  (`--overlay2-linked`) and diag (`--overlay2-linked --diagnostic`) profiles
  with byte-identical sibling header and no diagnostic leakage; game_glue
  still exactly registers the three BE ranges.
- `build_sheep_morph_host_test.py` (WSL GCC/G++ ASan+UBSan; manual harness):
  stages a fresh pinned tree, compiles the actual staged `sheep.c` (positive;
  positive now fails closed if staged source is missing or helper counts/raw
  accesses drift), pinned `mtx.c` for real `gSineTable256`, real `gfx_token.c`/
  `run_state.c`, production `gfx_translate.cpp`, `sheep_morph_producer.c`
  (staged GBI/compat: segment 4 bind + exact target `gsSPVertex(0x040029D0,32)`
  and `0x04002BD0,20` + `G_ENDDL`) and `sheep_morph_host_test.cpp` using
  synthetic license-safe 16-byte BE vertices in an aligned 95,520-byte
  `gfxanim` fixture. Independent reference covers ticks 0/1/2/8/16 and phases
  0/1/8/16, all 52 vertices raw BE and translated host output, positive/
  negative/zero/asymmetric coordinates, observed-value morph bounds, normals
  bytes, preserved flags/tc/alpha/template/adjacent/full-buffer mutation mask,
  same-tick guard, repeated updates, LE vertex-pool pass-through control, and
  staged Vtx/Gfx layout probes. Positive: `RESULT: PASS checks=74 failures=0`;
  `--legacy-producer` compiles the pinned unfixed `sheep.c`: `RESULT: FAIL
  checks=74 failures=20` with exact decoded vertex-0
  `(269,-325,19)` vs `(3330,-18744,29459)` and `NEGATIVE_CONTROL: PASS`.
- Session 48 full discovery: native Python **214 tests OK**; HIL **261 OK**;
  self-check **37/37**; hygiene PASS; `scene_observe_host_test` 131/0; intro
  news-cache 16/0 + legacy 16/6; MSVC all 22 suites refresh PASS
  (`gfx_translate_test` 182/0, `f3dex_accept_test` 23/0). Detailed evidence:
  `out/native/evidence/session48/` (`TDD.md`, `reviews.md`,
  `research-sheep-morph.md`, `hardware/README.md`).

## Session 49 S47-V03 zero-mask interior I8 TMEM fix and cache geometry

```powershell
# in the libultraship-nx fork checkout
python tests/run_texture_import_host_test.py
```

Pinned id35 sequence (research only) loads 2048 16-bit texels = 4096 bytes at
TMEM word 0 from `img+0x400`; the I8 render tile is at TMEM word `0x100`
(byte offset `0x800`), line=4 words (32 B), explicit coordinates 32x128,
`masks=0`/`maskt=0`. `n64_tmem_level_layout` derived dimensions only from
`1<<mask`, so it collapsed to 1x1 and sampled only `img+0xC00` (row96 col0=0).
Per N64 manual 13.4.7/13.4.11, mask=0 clamps to explicit tile coordinates
`(SL,TL)-(SH,TH)` while nonzero masks keep `2^mask` wrap; the addressable
interior view is the remaining 2048 bytes = 32x64 at stride 32, distinct from
the 32x192 complete source and 32x128 declared tile. Session 49 fixes
`include/fast/n64_tmem.h` with `n64_tmem_level_axis_extent` (nonzero mask ->
`1<<mask`; zero mask -> finite explicit coordinate extent, equal -> 1,
invalid/nonfinite/out-of-range fail closed; existing `lround +4` convention
for positive spans), defaulted coords on `n64_tmem_level_layout`, tile coords
passed by the resolver, interior layout height/`level_bytes` clamped to
remaining whole rows, zero-mask interior `line<row_bytes` failing closed and
exact-base metadata preserved; the coordinate helper is finite/range guarded.
`include/fast/texture_cache.h` and `src/fast/interpreter.cpp` add trailing
defaulted `layout_width`/`layout_height`/`layout_row_bytes` to
`TextureCacheKey`/`MakeTextureCacheKey` and a `MakeTextureCacheKeyForLayout`
helper that passes geometry only when `interior_level` (non-interior
exact-base/fallback/HD keys use zeros), preventing stale cross-geometry cache
aliasing (32x64/row32 vs 16x128/row16, both 2048 B). No renderer, shader,
audio, framebuffer or game-specific changes; no new dependency or ROM data.

- TDD RED against unchanged SDK `fabbab44`: `RESULT: FAIL checks=411
  failures=52`, `NEGATIVE_CONTROL: PASS checks=3 failures=0` (layout width
  expected 32 got 1, height expected 64 got 1, row stride 32 got 1, usable
  bytes 2048 got 1, view size 2048 got 1; evidence
  `out/native/evidence/session49/red-zeromask-host.txt`). Cache-key second
  cycle had intended compile/contract RED (`red-cache-key-compile.txt`,
  `red-cache-key-contract.txt`).
- GREEN final: `RESULT: PASS checks=492 failures=0`,
  `NEGATIVE_CONTROL: PASS checks=3 failures=0`, `TEXTURE_IMPORT_HOST_TEST:
  PASS` (strict ASan+UBSan; all four SDK host runners now
  `-fno-sanitize-recover=undefined` + `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`;
  `-Wall -Wextra -Wpedantic` clean for host test). Independent synthetic
  fixture: 32x192 I8 source=6144 B; loaded region source
  `[0x400,0x1400)=4096 B`; interior source `0xC00..0x1400=2048 B=32x64`; I8
  R=G=B=A=intensity; reference samples `(0,0)=0`, `(16,31)=172`, `(31,63)=57`,
  2040 nonzero pixels; tri width2=32 height2=128, tri/import 32x64. Coverage
  includes explicit masks/starfield 32x32, 1x1, RGBA16 mip chain,
  partial/multi-row/insufficient/unsupported/invalid coords/inf/NaN, HD/null,
  overlap/newest-gen, geometry source-key/cache key+map separation and legacy
  7-arg back-compat.
- SDK host final at `f7e98b7757a0c56ef95c652de2ae3648e7c59ac3`: tools 25 OK
  (2 optional skips); render diagnostics 36/0 + 1/0 + OFF PASS; render
  semantics 479/0 + legacy 7/0; texture cache 76/0; texture import 492/0 +
  legacy 3/0; standalone Switch library build rc=0; minimal consumer link
  rc=0 (ELF SHA-256
  `A8753B40F9335A6FCB570B222AA98F0F3903FA803AD3B79477311C1750F9A318`).
  Fresh clone at `out/native/evidence/session49/fresh-clone/sdk-fork` verified
  HEAD `f7e98b77` clean, ancestor `90af8e5` true and all host suites PASS.
- SSSV-NX pin advanced in `switch/native/pins.cmake` to `f7e98b77`;
  `test_sdk_consumer.py` 5 OK; native Python **214 OK**; HIL **261 OK**;
  self-check **37/37**; hygiene PASS; intro news-cache producer positive
  `RESULT: PASS checks=16 failures=0`, legacy control `RESULT: FAIL checks=16
  failures=6` (`LEGACY_PRODUCER_CONTROL detected`). No SSSV C++ source changed;
  MSVC all-suite refresh NOT PERFORMED (pin/SDK header-only change verified by
  devkitA64 full candidate build + Python/consumer tests).
- Candidate build/audits: `out/native/build-m04a-s49-tmem` (`sssv-nx-20261218-s49-tmem`)
  NRO `DC581709333FE9FFEF1CA5BAA237A4A0798D1EA03617F9BBD5DD40D75E5860FA`
  (13,585,675 B), ELF
  `E97B85B2792ED45585741451D20E7A7A9A614367106B9E86422EF5AAA83C7C87`,
  map `E7CE90A39C699C229F9226518358ED3913EE4B3E1E197F203AFD4615C0B9A155`;
  artifact PASS errors=0 `nro_bytes=13585675` mapped=0x1178000 rela=638
  relr=984/32737; link PASS bytes=16,325,945; UAM 13/0 trace absent; `nm -u`
  empty.
- Hardware (D-79 non-restarting): intro-only run
  `nxlink-20261218-s49-intro-tmem-r1` (save `m04-s49-tmem-r1`, 110 s) PASS
  observerComplete 20/20, final title frame 4149, final GFX 5777/0, clean
  exit; restore netloader-ready (+127 s continuous, no restart). Agent-observed
  captures show newly rendered bright dotted circular I8 billboard sprites in
  previously pure-black particle regions, static stages byte-identical and
  `dma_sheep_closeup` changed `F4F5F1C7...` 58,164 B -> `F98DEA55...` 66,295 B.
  Named-human N08 NOT VERIFIED; S47-V02 remains open. Detailed evidence:
  `out/native/evidence/session49/` (`TDD.md`, `reviews.md`,
  `research-tmem-zeromask.md`, `hardware/README.md`).

## Session 50 S47-V02 / id20 dust / intro observer regression coverage

```powershell
python -m unittest discover -s switch\native\tests -p "test_rig_modelview_staging.py" -v
python -m unittest discover -s switch\native\tests -p "test_scene_observe_staging.py" -v
python -m unittest discover -s tools\hil -p "test_intro_observer.py" -v
python switch\native\tests\build_dan_host_test.py
python switch\native\tests\build_dan_host_test.py --legacy-dan
python switch\native\tests\build_scene_observe_host_test.py
python -m unittest discover -s switch\native\tests -p "test_*.py"
python -m unittest discover -s tools\hil -p "test_*.py"
python tools\hil\switch_hil.py self-check
```

- `test_rig_modelview_staging.py` (**4 tests OK**): fail-closed
  `transform_dan_rig_modelview_balance` for all Dan rig variants (variant 4 keeps
  its second middle-joint transform), `transform_world_cell_state_barrier` exact
  anchors before `gXluDL`/opaque/translucent world-cell passes, fresh stage wiring,
  duplicate/drift rejection. Baseline RED against pre-change code: 4 run, 3
  failures, 1 skipped (`baseline-red-rig-modelview.txt`).
- `test_scene_observe_staging.py` (**8 tests OK**): read-only `sssvnx_scene_observe`
  contract, overlay2 observer transform fail-closed sentinel, publisher exact
  order, production/diagnostic staging outputs. Baseline RED in temp worktree was
  skipped for missing pinned sibling (NOT a valid RED; recorded).
- `build_scene_observe_host_test.py` (**141 checks / 0 failures**, WSL GCC ASan+
  UBSan): 37-field `SssvSceneSnapshot` roundtrip, extended `same_intro_key`
  volatile-field behavior, bounded formatter, read-only checks. Baseline compile
  RED: missing `cam_x`/`fade_timer` (`baseline-red-scene-observe-host.txt`).
- `build_dan_host_test.py` (staged, **PASS checks=4734 failures=0**, prints
  `dan source: staged (balanced MODELVIEW transform verified)`): balanced
  MODELVIEW push/pop replay for variant 0 and variant 4/arg7!=2 non-DMA poses,
  capacity guard, staged-marker verification. `--legacy-dan` controlled pinned
  unfixed `dan.c` fails as intended: **FAIL checks=4734 failures=12**
  (`dan-host-legacy-red.txt`).
- `tools/hil/test_intro_observer.py` (**13 tests OK**): maps all 37 fields,
  bounded numeric groups (no unbounded `int()`), rejects old 12-field intro lines
  as malformed anomalies, computed-snippet and exact publisher argument order,
  DMA/title/save/input fail-closed gates. Baseline RED on old parser:
  13 run, 7 failures (`baseline-red-hil-intro.txt`).
- Full discovery: native Python **218 tests OK**, HIL **262 tests OK**, self-check
  **37/37**, hygiene `PASS references=0 broken_links=0`; `test_sdk_consumer.py`
  **5 OK** at SDK pin `4a206097...`.
- Hardware evidence (final candidate `out/native/build-m04a-s50-final`, run
  `nxlink-20261218-s50-final-r1` PASS 20/20): new `out/native/evidence/session50/`
  (`TDD.md`, `reviews.md`, `hardware/README.md`, `hardware/final-r1/` timeline,
  metrics, gallery, occlusion/RGB crops, `particle-textures/`). SDK-side tests for
  the paired fix live in the SDK fork (`tests/README.md`, texture import 705/0).

## Session 51 offline root-cause analysis (no production or test source change)

Session 51 changed no production code, game C, SDK, build script or test source;
the DMA intro upper-right black notch was proven Outcome B (exposed
expanded-scissor/widescreen margin outside original N64 visible scissor) with
existing host checks re-run unchanged: native Python **218 tests OK**, HIL
**262 tests OK**, self-check **37/37**, hygiene **PASS**, SDK consumer **5/5**,
and local evidence self-test **54/54**. No production TDD RED/GREEN cycle applied
(no production change); no Session 51 hardware run or console restart (D-79). Evidence and reproducible
diagnostic scripts: `out/native/evidence/session51/` (`TDD.md`, `reviews.md`,
`metrics.json`, sections A-E, host-checks). R65/R78 record the open output-aspect
policy decision; named-human N08 remains NOT VERIFIED.

## Session 52 RDP task defaults, N64 viewport Z and title depth regression (SDK `8a9928f6`)

SDK fork `Hellsing/libultraship-nx` branch `switch` advanced `4a206097` ->
`8a9928f666ac3870a3ac85aac17803d6c5d91188` (5 commits `1e0c83f7`..`8a9928f6`:
task-default RDP state RED/GREEN `1e0c83f7`->`b1462b43`; contract hardening
`9eb8535c`; tiny-`w` clip-Z RED/GREEN `b5cc38e8`->`8a9928f6`). The fix is
generic N64 semantics: `Interpreter::Run` applies the documented task-start
RDP defaults (`other_mode_l=0`, `other_mode_h=0x00080CFF`, restoring
`G_ZS_PIXEL`) after `SpReset`; `CalcAndSetViewport` captures
`vscale[2]/vtrans[2]`; `n64_viewport_clip_z` maps clip Z through the N64
chapter 12.7.6 window-Z formula in a division-free affine form; and
`n64_vertex_clip_z(is_rect, ...)` keeps legacy near depth for screen-space/
Sprite2D-expanded rectangles while 3D triangles use the viewport mapping.
No game-specific identifiers or scene workarounds were added.

- SDK host checks (fork and fresh remote clone): contract **14 OK**; tools
  **27 OK** (2 optional skips); render diagnostics **36/0 + 1/0 + OFF PASS**;
  texture import **705/0 + negative 3/0**; texture cache **76/0**; render
  semantics **PASS checks=560 failures=0** + legacy negative control **7/0**
  (was RED `checks=557 failures=1` tiny-`w` non-finite before `8a9928f6`);
  standalone Switch library and minimal Switch consumer builds
  `FINAL_BUILD_EXIT=0`.
- SSSV host checks: core 22 C++ suites PASS including `gfx_translate_test`
  **182/0**, `f3dex_accept_test` **23/0**, `sprite2d_path_test` **246/0**
  (sections 15-17/25-26 cover 320x240 title background, 160x128->320x241
  `0xFFFF` clipped prim depth, 256x128->256x126 at `(32,32)` `0xFDE8` prim
  depth, expansion band tiling and preserved primitive-depth/depth-source/
  render-mode state plus malformed/unsupported negatives),
  `native_policy_test` **537/0**, plus Dan **4734/0** (legacy 4734/12),
  scene-observe **141/0**, sheep-morph **74/0** (legacy 74/20), GU
  **62/0+178/0+29/0**, lookat **45/0**, level loader/compat/RNC, overlay2,
  DMA reject, first-load, framebuffer, pos/mtx/cmd61/cmd77/deleted-guard
  suites all PASS. Full discovery: native Python **218 OK**, HIL **262 OK**,
  self-check **37/37**, hygiene PASS, `test_sdk_consumer.py` **5 OK**.
- Hardware (`out/native/build-m04a-s52-final`, run
  `nxlink-20261218-s52-intro-r1`, save `m04-s52-intro-r1`, D-79
  non-restarting): **PASS observerComplete=true 20/20**, all introChecks true,
  empty input, isolated save, final GFX 5777/0, clean exit, on-card SHA
  matched; restore netloader-ready/home/inputCleared with uptime
  348,876 -> 349,002 s (+126 s continuous, console restarted NO). Title
  `title_screen` capture shows the 3D ship overlapping the logo in front:
  **1,582 px** inside the decoded title-logo alpha mask changed from baseline
  dark-blue logo extrusion mean RGB `(31.1,4.6,53.4)` to fixed purple ship
  mean RGB `(127.4,37.5,156.4)` in bbox `(599,270)-(744,344)`. Agent-observed
  screenshots only; named-human N08 remains **NOT VERIFIED**. Evidence:
  `out/native/evidence/session52/` (`README.md`, `TDD.md`, `reviews.md`,
  `metrics.json`, sections A-D, host-checks).

## Session 53 SMASHING START starfield parity and read-only diagnostics

- **Production fix:** `switch/native/src/gu_compat.c` `guRandom()` now matches
  the original libultra `random.o` recurrence (`xseed=0x0A6B99CD`, 30-bit
  quadratic output) instead of a 15-bit LCG. `guRandom` regression is pinned by
  `starfield_host_test.c` / `build_starfield_host_test.py` (extracts the pinned
  generator, draw, projection-cache and real `func_802B4148_6C57F8` producer
  bodies; links production `gu_compat.c`): RED `RESULT: FAIL checks=31
  failures=15` -> GREEN `RESULT: PASS checks=35 failures=0` (flag-4 producer
  path 66 base / 119 four-copy rects). Test helper `--root` is restricted under
  `out/native/tests` and generated WSL paths are shell-quoted.
- **Read-only diagnostics:** `sssvnx_scene_observe.h` / `scene_observe.c` add
  trailing camera/background (`cam_mask_full0`, `cam_bg_mode`, area/camera ids,
  table mask0) and starfield init/dispatch/producer/candidate/gate/emit counters.
  `SSSV_NATIVE_STARFIELD_PRESENTED` is bounded to 512 lines, emitted only after
  presentation for overlay2 levels 1..32 with `star_dispatch != 0` (30-frame
  heartbeat/change); legacy markers/fields are unchanged. `observe_starfield`
  uses a lookup-only slot match so unknown framebuffers cannot corrupt an
  occupied slot; `frame_begin()` has no unused mask parameter. Staging
  `transform_starfield_observe` and overlay2 dispatcher brackets are
  insertion-only with fail-closed unique anchors; staged `sssv/starfield.c` is
  required in prod/diag builds when overlay2 is linked.
- **Pure parser:** `tools/hil/observe_starfield.py` parses the marker read-only
  with bounded numeric fields/type ranges, level 1..32, background/dispatch
  consistency, gate/emit invariants, 512-line clamp, 512-anomaly cap and CRLF
  handling. It is not wired into auto-start/post-save execution; intro-only HIL
  safety and D-79 are unchanged.
- **Tests:** `build_scene_observe_host_test.py` **174/0** (ASan+UBSan, includes
  occupied-slot eviction and partial-write stress); parser **8 tests OK**
  (`test_observe_starfield.py`); `test_starfield_observe_staging.py` **6 OK**;
  `test_overlay2_staging.py` updated overlay2 manifest count to 7;
  `build_starfield_host_test.py` **35/0**. Full discovery: native Python
  **224 OK**, HIL **270 OK**, core 22 MSVC C++ suites PASS, all builder suites
  PASS with negative controls, self-check **37/37**, hygiene PASS, SDK consumer
  **5/5**.
- **Evidence:** `out/native/evidence/session53/` (root cause/call graph, camera
  visibility table, historical capture classification, starfield projection
  model/counts, TEXRECT audit, 13-stage first-divergence matrix, TDD/reviews,
  host checks, candidate audits, hardware post-save run). Owner clarified
  post-save progression is always allowed; bounded non-restarting
  `interactive_gameplay.py` run `nxlink-20261218-s53-postsave-r1` **PASS**
  (397,865.96 ms, 13,677/0 frames, 512 marker lines emitted61..399 with 0 zero
  lines, `first_gameplay` 2,578 px/190 components outside planet vs historical
  S46 0; agent-observed only). Restore uptime 354,033->354,460 s (+427 s
  continuous), **no console restart (D-79)**, no milestone closure/binary
  release; named-human N08 remains **NOT VERIFIED**. R65 deferred; R80 updated
  (marker cap frame5877, GPU sampling/filter residual).


## Session 54 opt-in original game audio tests

- **Staging/probe:** `test_native_audio_staging.py` (5 tests) pins
  `transform_audio_native_audiomgr` exact anchors, duplicate-anchor rejection
  (`replace_unique`), both `audio_initialise_statement` modes, `--native-audio`
  flag/manifest wiring and pinned-source anchors. `test_audio_contract.py`
  extended for the strictly opt-in `SSSVNX_NATIVE_AUDIO` infrastructure
  (`analyze_native_audio_enabled`, scoped CMake guard blocks, negative controls
  for default-OFF/disabled marker/CMake source/define/bridge/SDK rename, LUS
  32000 Hz stereo settings, game_glue/scheduler wiring, staging guarded call);
  default audio-disabled checks remain unchanged. Run:
  `python -m unittest switch.native.tests.test_audio_contract switch.native.tests.test_native_audio_staging`
  -> **15 OK**.
- **AL runtime host (`build_audio_al_host_test.py`, WSL GCC ASan+UBSan):**
  mixer primitives 85/0, AI model 36064/0, AL runtime including CSeq relative
  multi-track deltas, malformed seqfile lengths (>0x7FFF), safe native empty
  `ALSeqFile`/`ALBankFile` headers, registration bounds, CSeq idempotent
  division and sub-sample ALPlayer delta -> **182/0**.
- **Original game integration (`build_audio_game_host_test.py`):** compiles
  staged `core/audiomgr.c` + native ALCSPlayer (Session 54 used the then-pinned
  `csplayer.c`; Session 59 replaces it with `audio_al_csplayer.c`) + AL runtime against the local
  owner ROM with host DMA/token shims, ASan+UBSan; requires WSL GCC. Verifies
  2 banks / 318 instruments / 381 sounds / 110 loops / 381 books / 30 sequences,
  heap 250000/278000, arena 101632/393216, title track 19 -> seq 18 (128,208
  stereo frames, peak 4312, RMS 1153.9 milli, 0 clipped, voices 10/6), SFX 143
  (64,000 frames, peak 4216), stop/drain, AI 240,208 submitted=accepted with
  0 rejects/underruns/errors; writes local-only WAVs under
  `out/native/evidence/session54/audio/`; returns 77 (not PASS) if the local ROM
  is absent -> **1374/0**.
- **Scheduler route/task (`build_audio_sched_route_host_test.py`):** pure
  routing classifier + `sssv_native_audio_task_execute` exactly-one 8-byte
  `A_SPNOOP` validation, rejects GFX/wrong ucode/oversized/multi-command/
  non-SPNOOP -> **18/0**.
- **Probe/discovery:** `python -m unittest discover -s switch/native/tests -p
  "test_*.py"` -> **232 OK**; `python tools/m04/audio_contract_probe.py`
  -> `ok=true`, `native_audio_enabled.ok=true`, 32000 Hz/2ch.
- **Hardware evidence (D-79 non-restarting):** final candidate
  `out/native/build-m04a-s54-audio` NRO
  `DF709DB700E91286A9ADD8B42BA61C5A5C1B332FB9A0DCDE5458B180C660EF3C`; runs
  `nxlink-20261218-s54-audio-r2` (150 s) and `-r3` (180 s) **PASS** with audio
  failures=0, 5,759,328 AI/bridge frames accepted, zero rejects/skips/drops/
  underruns/errors, GFX 9,973/0 presented, title state 3, uptime continuous
  +188 s (no restart). Agent-observed only; named-human audible/N08 NOT
  VERIFIED. Evidence `out/native/evidence/session54/`.


## Session 55 original newscaster/SFX root cause and coverage tests

- **AL runtime regression** (`audio_al_host_test.c` via `build_audio_al_host_test.py`,
  WSL GCC ASan+UBSan): same-timestamp immediate/ramp volume FIFO ordering, immediate->ramp->
  immediate sequence, repeated same-type burst coalescing + alternating ramp/immediate pairs,
  nonzero-ramp negative control, SNDP preplay volume semantics, DECAY after stop guard,
  queued and latched pending-event purge on deallocate/allocate, 8-slot utilization/recycling,
  repeated/alternating playback, same-timestamp scalar pan/pitch FIFO + SNDP pitch resampling,
  empty-slot/sentinel/7-tick rejection cases -> **281 checks/0 failures** final
  (`out/native/evidence/session55/host-checks/cycle14-al.txt`).
- **Original game integration** (`audio_game_host_test.c` +
  `build_audio_game_host_test.py`): parses the pinned overlay1 newscaster timeline at build
  time (55 state-2 `play_sound_effect` events + reward `func_80132F70(86,0x5000)`, final frame
  2580, reward frame 2534, 37 high-ID events), checks per-ID PCM, empty ID 188 rejection/
  expiry, `SFX_INVALID=10000` sentinel, 7-tick not-started grace, EE default volume, fade,
  exact mixed sum `clip(sfx_only + music_only) == combined` with zero steals/clipped sources
  -> base **10961/0**, news_sfx **9737/0**, news_music **9735/0**, news_combined **9737/0**,
  `HOST_NEWS_MIX 2,816,000` samples 0 mismatches.
- **Full SFX bank raw coverage** (`audio_sfx_coverage_host_test.c` +
  `build_audio_sfx_coverage_host_test.py`): all 299 game IDs through production bank parser
  and VADPCM/raw16 decode; asserts 262 valid / 37 empty (188-219, 283-287) / 0 decode failures
  / 0 silent / 0 multi-sound / 46 loops plus per-ID decode success+nz and 13 control IDs;
  writes `sfx-bank-coverage.json` and local-only `raw/raw_sfx_*.wav` -> **662 checks/0**.
- **Full mixed production-path coverage** (`audio_sfx_mixed_coverage_host_test.c` +
  `build_audio_sfx_mixed_coverage_host_test.py`): all 299 IDs through production
  `alBnkfNew` -> `ALSndPlayer` -> synth -> mixer; asserts 262 valid / 37 empty / 0 alloc,start,
  cleanup failures / 0 silent / 45 forced + 217 natural stops / 10,560 blocks -> **38 checks/0**.
- **Staging/contract/probe/discovery:** `test_native_audio_staging.py` pins the six read-only
  SFX diagnostic anchors, actual `func_80132F70` pitch and `pitch-range` rejection guard,
  hook-after-`alSndpPlay` order and exact counts; combined audio contract + staging **15 OK**;
  audio contract probe `ok=true`; native Python discovery **232 OK**.
- **Diagnostics contract:** `sssvnx_audio_hooks.h` adds SFX/music request/scheduled/allocated/
  started/stopped/completed/rejected/expired/voice/frame/nonzero/peak/RMS/preclip counters and
  per-ID request histogram (299 IDs); bounded `SSSV_NATIVE_SFX_REQUEST` (512), `SCHED` (512),
  `REJECT` (256), `EXPIRE` (256) markers; `SSSV_NATIVE_AUDIO_SOURCES` and
  `SSSV_NATIVE_AUDIO_SFX_IDS` report lines. `*_preclip` means per-source pre-summation range
  crossings, not final output clipping; RMS denominator is total generated frames; freed
  counters exclude stolen voices (`voices_stolen`).
- **Evidence (local-only under ignored `out/`):**
  `out/native/evidence/session55/` (`README.md`, `TDD.md`, `reviews.md`,
  `baseline-investigation.md`, `newscaster-timeline.*`, `full-width-id-alias-trace.md`,
  `first-divergence-matrix.md`, `voice-lifetime-audit.md`, `final-regression-results.md`,
  `audio/`, `hardware/`, `host-checks/`); hardware run raw
  `out/hil/runs/nxlink-20261219-s55-audio-r1/`. Hardware brief: run PASS 123,151.79 ms,
  isolated save `m04-s55-audio-r1`, 37 high-ID newscaster requests + reward 86 matched
  timeline, SFX source 1,514,433 nonzero frames peaks 12,373/12,528, music 2,343,136 nonzero
  frames peaks 9,729/9,848, failures=0/clipped=0, restore netloader-ready uptime +182 s
  continuous, **no restart (D-79)**; human listening/N08 NOT VERIFIED.

**Test-only follow-up `8f48f9a`:** final delta review LOW notes — alternating ramp/immediate test widened to 29 pairs (63 events with START + coalesced scalar events) to pin the 64-entry queue capacity and would fail at the old 32 limit; combined-mode zero-clip assertion documented as intentional extra output-quality gate. Cycle15 rerun: AL 281/0, game host 4 modes PASS + exact mix 0 mismatches, staging 15 OK.

**Session 56 (2026-12-19, offline; no Switch hardware) - runtime assets/O2R archive/config menu tests.** `build_rom_discovery_host_test.py` + `rom_discovery_test.c` (WSL GCC ASan+UBSan): SHA vectors, z64/v64/n64 normalization, arbitrary/Unicode/no-extension/mixed-case filenames, canonical/CWD/argv0 discovery, deterministic selection, explicit `--rom` exact incl. empty-path argument rejection/no fallback, non-recursive/dedupe/retry/immutability -> **42 checks/0** (final). `build_runtime_assets_host_test.py` + `runtime_assets_host_test.c` (WSL GCC ASan+UBSan): regenerates runtime assets deterministically and compares staged outputs, golden digest `F9FCB66B96D876BA` from an independent Python reference decoder over all 3479 descriptors (Vtx/Gfx/Rig/Demo/Typed/ObjectData/RigAnimation/images/glyph), archive build/validate/open/apply round trip, wrong-ROM rejection, **ZIP/manifest-valid tampered archive rejection `archive-rom-mismatch` + store rebuild**, corrupt/truncated archive rejection, first/second boot, explicit rebuild, corrupt-store rebuild, `.bak` recovery, failed rebuild preserves prior archive, ObjectData bindings -> **55 checks/0** + stdlib `zipfile` compatibility **3481 entries**; golden digest and 128-byte zero pointer-table rule pinned. `test_runtime_assets_tooling.py` (15 tests): skeleton C/asm audit (brace/scalar/string initializers, inline asm/plain asm data directives, pointer table tokens, BSS-only dan_ram), ELF/object checks (invalid ELF, runtime 128-zero pointer table, asset-table plain writable data rejected), fail-closed synthetic audit fixtures (missing paths/objects, NRO/ELF/object anchor injection, positive control requirement, object-root scan), generator outputs/payload-free descriptors/terminal padding/deterministic stage compare/ROM hash mismatch-before-write. `test_sssv_gui_contract.py` (7 tests): non-vacuous hidden-on-start menu, R3 edge modal/startup guards, gameplay input blocking/R3/L3 remap, categories/settings coverage, versioned clamped CVar validation and deferred-save/no-per-frame-SD rules, startup no-ROM/Retry/bounded flow, audio gain hook with configured-gain preservation across `alInit` and unity reset. `controller_bridge_test` **44/0** adds physical deadzone threshold 0 passthrough and 25% zero/rescale on all ports; `audio_al_host_test` **305/0** adds gain survival/unity checks; `run_verdict_test` **86/0** adds pre-boot normal/bounded exits. Full native Python discovery **254 OK**; HIL offline **270 OK**; self-check **37/37**; hygiene PASS. Audit evidence: `out/native/evidence/session56/`; hardware validation NOT PERFORMED (offline session only).

**Session 57 (2026-12-20) - user-file safety, SDK deadzone/input ownership, explicit menu navigation, O2R v2/SDK integration.** New `filesystem_safety_host_test.c` via `build_filesystem_safety_host_test.py` (WSL GCC ASan+UBSan) -> **59/0** (final): FAT path normalization/case folding/`sdmc:`/dot segments/root clamp, `sdmc:/` and drive-letter root-prefix parsing, `sdmc:` CWD and drive-letter CWD relative-path resolution, overlong/short-buffer rejection, nested dir creation + occupied-dir conflict preserving the file, `sdmc:/...` cache dir creation only under an existing device root (never creating a literal `sdmc:` directory), unique `.tmp.N`/`.bak.N` sibling selection never reusing/removing existing files, owned log-prefix detection, full JSON-object config validation (invalid/truncated/trailing/empty collisions rejected, nested values accepted) and 8 MiB ROM-image header/size detection. `build_runtime_assets_host_test.py` expanded to **115/0** + `ZIP_COMPAT: PASS entries=3481 format=sssvnx-o2r version=2`: cache path `cache/sssv-assets.o2r`, version-2 SDK-compatible manifest (`name`/`version` strings + strict JSON schema), unknown/foreign file and directory-conflict preservation, legacy migration only when strictly valid (invalid legacy untouched), unique temp/backup siblings never clobbering user `.tmp`/`.bak` files, direct `archive_build` refusal of an existing temp path preserving it, external `.bak` recovery (invalid backups untouched), ownership-prefix rules, and fault injection for write/backup/promote/recover-rename/post-promotion-decode failures with prior archive restore. `build_o2r_sdk_reader_host_test.py` + `o2r_sdk_reader_host_test.cpp` compiles the actual pinned SDK `O2rArchive` reader/writer path (verifies the fork is at the exact clean `pins.cmake` revision): **11/0** `entries=3481 name=SSSV-NX Runtime Assets version=1.0`, including read-only missing-archive no-create and bulk `WriteFiles` readback. `build_controller_stick_sdk_host_test.py` + `controller_stick_sdk_host_test.cpp` compiles the actual pinned SDK `ControllerStick.cpp`: **53/0** (zero/NaN input, zero deadzone, 0/20/25/50/100% circular rescale, deadzone clamp, non-saving `SetDeadzone(..., false)`). `controller_bridge_test` rewritten to **162/0** (single SDL pump/SDK pump disabled, per-port R3/L3 raw state, edge-only R3 with held latch, suppression until release/neutral, device reconnect reset, blocked-input zeroing, no post-deadzone processing). `build_gui_imguihost_test.py` + `gui_imguihost_test.cpp` runs the actual menu against real ImGui **74/0** (explicit `NoNav` navigation/focus/scroll, R3 safe close/cancel pending modal never accepting, B back/cancel, A default Cancel, game-input blocked while confirmation modal open, left/right adjust, held adjust key defers save and dirty shutdown saves exactly once, deadzone applied via real SDK stubs, persistence/deferred saves, startup progress/no-ROM/error screens and single input pump per tick). `eeprom_store_test` **99/0** (MSVC and WSL GCC ASan+UBSan clean; protected ROM/save refusal, >512-byte foreign file preserved, short-own-save zero-extension), `platform_diag_store_test` **80/0**, `boot_store_integration_test` **36/0** add owned log-prefix pre-check before truncation (foreign files preserved byte-for-byte) and fail-closed missing-`read_prefix` handling; `native_snapshot_switch_test` updated for the read-prefix callback **99/0** (foreign snapshot log preserved, owned log replaced; WSL ASan/UBSan). SDK fork `tests/run_config_save_host_test.py` **30/0** (real `Config.cpp`: unique temp/backup siblings, backup recovery/quarantine, invalid backup untouched, non-regular refusal, invalid existing config preserved byte-for-byte with no replace, non-JSON primary/backups untouched, settings preservation) and SDK `tests/tools` **27 OK (2 optional skips)**; `test_sdk_consumer.py` **5 OK** at clean pin; `test_sssv_gui_contract.py` **8 OK**. Full native Python discovery **255 OK**; HIL offline **270 OK**; self-check **37/37**; hygiene PASS. Audio regression re-run: AL **305/0**, mixer **85/0**, AI **36064/0**, scheduler route **18/0**, game host base **10961/0**, news_sfx **9737/0**, news_music **9735/0**, news_combined **9737/0**, exact mixed 2,816,000 samples 0 mismatches. `nm -u` 0 on both candidate ELFs; source provenance note added for SGI `csplayer.c` (`THIRD_PARTY_NOTICES.md`, `docs/licensing/position.md`). **Hardware (D-79 non-restarting, 2026-12-20):** run `nxlink-20261220-s57-audio-r1` on final audio NRO `9670B5A4...9E1F74D0`: **PASS** 122,783.15 ms, 5,775 presented frames/0 failed, archive built+mounted at `sdmc:/switch/sssv-game/cache/sssv-assets.o2r` v2 entries 3479/3481, audio frames 3,519,792 failures=0 clipped=0, isolated save `m04-s57-audio-r1` reads=4/writes=6/write_fail=0, input plan 2/2 R3 taps applied, `RESULT: PASS`/`APP_EXIT=clean`, restore netloader-ready/home uptime 506,376->506,500 s (+124 s continuous; console restarted NO). Detailed visual/audio listening acceptance remains NOT VERIFIED. Audit evidence `out/native/evidence/session57/`.

**Session 58 (2026-12-20) - responsive menu UI, startup focus, confirmation dialogs, real-SDK persistence, token classification fix; 9-run interactive hardware validation PASS.** `sssv_gui.cpp` responsive actual-ImGui layout preserving SDK 2x scaling (local menu style scaling, wrapped all controls/footer, fixed modal width constraints, NoScrollbar sidebar/modal, category scroll reset/boundary/wrap, ABOUT controller scroll), startup first-A focus + held-input guards + friendly problem text, Cancel-left/Confirm-right + vertical narrow modal navigation with B/R3 safe cancel/focus outline and all four confirmations, accurate GAME DATA facts (format version, SDK manifest name/version, descriptors, total entries, archive file size, extracted payload bytes), bounded change-only GUI markers reset on init with a single confirm cap. Host actual-ImGui harness (`build_gui_imguihost_test.py`, real emitter marker validation, >=1.91.4 ImGui + pins.cmake): functional **131/0 x2** (unscaled/Switch 2x), layout **4070/0 x2** (viewport/scale/diagnostic matrix, narrow vertical modal Up/Down, ABOUT/CONTROLS scroll, scale changes), markers **138/143/282/282 lines bad=0**. New real pinned-SDK `build_config_persistence_host_test.py` + `config_relaunch_host_test.cpp` + `fake_gui_lus_realcfg/` (actual `Config.cpp`/`ConsoleVariable.cpp`, C++17 ASan/UBSan, pin HEAD/clean checked, saveToConfig non-saving assertions, bounded timeouts) -> **CONFIG_RELAUNCH: PASS failed_processes=0** (10 process phases, 125 checks: write/verify/cleared, v1->v2 default 25->20 and explicit 33 migration, missing-backup, corrupt-primary quarantine + restore, invalid backup untouched). `runtime_assets_host_test.c` -> **126/0** digest `F9FCB66B96D876BA` + ZIP 3481 v2 (adds entry_count/file_size assertions). `gfx_token.c`: host pointers below 4 GiB with high bit set are no longer misclassified as N64 KSEG tokens (only registered static N64 VRAM ranges pass through); `lookat_pointer_path_test` **48/0** + legacy control **15/48**. `test_sssv_gui_contract.py` **12 OK** (marker field order/caps/reset, Game Data, vertical/no-legacy widths). New `tools/hil/interactive_menu.py` safe normal-mode menu/settings/rebuild observer (strict state-file path/schema validation, fail-closed policy/capture/exit gating, intro overlay-2 classification, JSON-safe records, fresh-log finalize re-derivation) + `test_interactive_menu.py` **20 OK**; HIL offline **290 OK**; native Python **259 OK**; self-check **37/37**; hygiene PASS; controller_bridge **162/0**; audio game host news_combined **9737/0**. Final candidates: audio `out/native/build-m04a-s58-audio` NRO `A02FC77CA1FFB9DFED544C07F3189DBC32D170056FA563258631E592ACB6A897` (12,893,451 B), fallback `out/native/build-m04a-s58-fallback` NRO `CAF58B07D9642FC3DA59C9F877E46A1C6C7981FAAE800EBDE63075752A88F7E5` (12,827,915 B), both full-native/link/UAM/payload PASS, `nm -u` 0. Hardware (D-79 non-restarting): 9 interactive runs **PASS** on final audio/fallback NROs (warm, menu tour 54 captures, settings change/verify/final-verify persisted across real relaunches and restored, rebuild schedule/verify/warm-after source=rebuilt entries 3479 v2 bytes 1,748,139 flag cleared then archive reused, fallback warm); all observerComplete/missingEvidence []/clean exit/inputCleared/on-card SHA match; restores netloader-ready/home uptime 519,662->522,317 s continuous (no restart). Scenario E no-ROM/error hardware NOT VERIFIED (no safe normal-mode HIL path; host harness only); named-human N07/N08 visual/audio NOT VERIFIED; SGI csplayer local-only blocker unchanged; residuals R85.

**Session 59 (2026-12-20) - independent MIT clean-room ALCSPlayer replacement, ABI comparison, synthetic tests, provenance audit; bounded non-restarting hardware PASS on final audio/fallback NROs.** Code/tests/tooling commit `bd9d5da5807ee43f6f7fdd7d4e6c08e090f839d5`. New `switch/native/src/audio_al_csplayer.c` (independently authored, SPDX MIT) + `audio_al_seq_common.c` + `audio_al_music_bridge.c` + `compat/sssvnx_al_audio.h` replace the pinned proprietary `csplayer.c` in every build/test path; `al_stubs.c` retains only public fallback no-ops/fatal `alCSPNew` plus typed `gMusicBeatPhase`/`gPreviousMusicBeatPhase` storage. CMake excludes the pinned `src.us/libultra/audio/` glob/staging directory, rejects staged `csplayer.c`, matches the exact native-audio source allowlist, and removes the pinned audio-internal include directory from game includes. `audio_al_csplayer_host_test.c` via `build_audio_al_csplayer_host_test.py`: **244/0** covering init/repeated-init, single/multiple/chord notes, channels/legacy silent indices 9-11, same-timestamp CC/program ordering, tempo/API override, volume/pan/pitch/bend/fx/priority, decay/release/decay=-1 semantics, sustain hold/pedal-up/stop-while-sustained, CC120/123, loops/stop/restart/sequence replacement, stolen-pvoice state recovery, voice/event exhaustion, malformed/zero-progress, long stability, game bridge flags/beat/slot-0 track handshake and public CSeq markers. `audio_al_abi_compare_host_test.c` via `build_audio_al_abi_compare_host_test.py` (pin HEAD/clean checked): **316** size/offset/constant entries match pinned public 2.0I headers (event payload offsets, player/synth/bank/seq structures). Existing host suites final: AL runtime **305/0**, game integration base **10961/0** / news_sfx **9737/0** / news_music **9735/0** / news_combined **9737/0**, `HOST_NEWS_MIX 2,816,000` samples **0 mismatches**, all existing host WAVs **bit-identical** to the prebuilt old-provider baseline; SFX raw coverage **662/0** (262 valid/37 empty), mixed coverage **38/0**. New `switch/native/tools/audit_audio_provenance.py` POST_BUILD gate + `test_audio_provenance.py` **11 tests OK**: checks MIT/clean-room sources, no pinned SDK includes in native audio sources, no proprietary notices/ROM header magic/ROM segment references, clean-room marker in both ELF and NRO (including fixed rodata marker surviving packaging), fail-closed required inputs when `--expect-native-player`, CMake glob/staging/guard/exact source-set/include-list anchors, staged content, stale object/dependency/build metadata/archive/map/ELF/NRO reintroduction, AR long names/malformed/thin archives, and negative controls for prefix/extension variants, escaping includes, comment-only CMake mentions, and top-level binary artifacts; out/ ignored local evidence excluded. `test_audio_contract.py` **9 OK** (probe no longer reads pinned csplayer.c; source list exposed and asserted; comment-stripped CMake source-list checks) and `test_native_audio_staging.py` **6 OK**; full native Python discovery **270 OK**; HIL offline **290 OK**, self-check **37/37**; `tools/m04/audio_contract_probe.py` ok. Independent ECC reviews (code/cpp/python/security) findings addressed: sustain/stop stuck voices, stolen-pvoice CC-list mutation, CC120/123 semantics, locking getters, saturating microsecond/envelope validation and event-queue tail/negative-delta handling, cseq marker silent traversal, music-bridge sequence-count fail-closed, CMake include-path removal, audit fail-closed/allowlist/parser/test hardening, ABI pin check; residuals recorded R86 (general sequence/controller behavior not exhaustively bit-exact against old provider, curTime saturation after ~35.8 min, caller sequence buffer in-place division conversion, cross-thread game globals, legacy remaining game/SDK header boundary not legally cleared, named-human N07/N08 and Session 58 acceptance still NOT VERIFIED). Final candidates: audio `out/native/build-m04a-s59-audio` NRO `10A9230809670544EC1641D7474E527052466B1B670617D4CD8F46BCBEEB8DA4` (12,897,547 B), ELF `644B5F58...E2DC7` (34,865,416 B), map `7DFA6E8A...E0ADE` (16,311,379 B); fallback `out/native/build-m04a-s59-fallback` NRO `924DECF43F7C933B54FEF5AF2222A7A5AC85EA6456FF255F88A53B067D0BDBA5` (12,827,915 B), ELF `DD7AC1D2...782DD` (34,493,016 B), map `8211E729...BCE0A` (16,236,092 B); build audit link PASS `bytes=16,123,364`/`16,049,149`, UAM 13/0, payload PASS `28/29/192/0/0`, provenance PASS issues=0, `audit_artifact --profile full-native` PASS both, `nm -u` 0. Hardware (D-79 non-restarting, no console restart): `nxlink-20261220-s59-audio-r2` **PASS** 116,797.50 ms on-card SHA matched, title state 3 frame 4149, R3 at 95 s opened menu (`visible=1 screen=menu cat=AUDIO modal=none`), audio frames 3,519,552 failures=0 clipped=0 peak 12,528, SFX 227 req/229 sched/alloc/start/stop/done reject/expire 0, music voices 1,165 frames_nz 2,344,028 peaks 9,729/9,848, AI 3,519,024 accepted rejects/drops/underruns/errors 0; `nxlink-20261220-s59-fallback-r2` **PASS** 116,407.34 ms title state 3 frame 4149, clean exit; both restores netloader-ready/HOME inputCleared/restartAuthorized=false, uptime 531,234->531,356->531,485 s continuous. Evidence local-only `out/native/evidence/session59/`, raw HIL runs `out/hil/runs/nxlink-20261220-s59-{audio,fallback}-r2/`; no binary/ROM/WAV/reference evidence committed; no milestone closure/binary release. **Owner/user audio confirmation (2026-12-20):** after the user reported the fallback lacked audio, the final audio NRO (`10A92308...EB8DA4`) was relaunched as `nxlink-20261220-s59-audio-verify`; the user confirmed "Yes, this version has audio now" and closed the NRO themselves; that interactive run lacks `RESULT`/`APP_EXIT` (not a formal harness PASS; r2 remains formal PASS), on-card SHA matched, console restored non-restartingly to netloader-ready/Sphaira at uptime 532,288 s continuous, no restart. Full named-human N07/N08 visual/audio review and Session 58 acceptance remain not claimed beyond this owner audible confirmation.

**Session 63 (2026-12-21) - mkst/sssv PR #169 pin update and optional R3 Mods enhancements.** `pins.cmake` advances `mkst/sssv` to `2a51ff684623632a15e9282d8e977eb4584fee41` (direct child; PR #169, 10 files, +115/-4). `pin_reader.py` supplies the active pin to native Python tests; `build_native.ps1` passes current pin values so stale CMake caches cannot override defaults. Preprocessed staged/pinned game sources verified all PR #169 `AVOID_UB` paths active and BUGFIX-only paths inactive (**22/0** checks: fog equal-min, water div-zero, radial modelview limit, slot read/write endpoints, matrix/vtx bounds, collision grid bounds, tail/trail matrix guards, visibility mods, Dan MODELVIEW balance with BUGFIX pop absent, UI wrap/EOM). `build_cmd61_layout_host_test.py` **25/0** (canary + ASAN), `test_cmd61_staging.py` **5 tests OK**, `test_overlay2_staging.py` **17 tests OK** (~8.7 s), `build_deleted_collision_guard_host_test.py` **75/0** (~12.3 s), `test_rig_modelview_staging.py` **4 tests OK** (~3.3 s), `build_dan_host_test.py` **4734/0**. New Mods boundary: `build_mods_host_test.py` **77/0** (defaults, invalid clamp, snapshot round-trip, title A/B mapping and held-button consumption latch, fresh-save skip policy preserving EEPROM, LOD threshold and matrix-pool fallback, held/toggle fast-forward state machine, cancel/release suppression); `test_mods_staging.py` **3 tests OK** (~3.3 s, exact overlay1/visibility transforms, fail-closed drift/idempotency, fresh stage manifest); `build_audio_bridge_ff_host_test.py` **51/0** (discard while active, queue bound and 1x resume); `build_audio_ai_host_test.py` **36681/0** (~8.1 s, accelerated clock + clean return); `controller_bridge_test` manual MSVC command **204/0** (updated README command includes `src/mods.c` and `/I switch/native/compat`). GUI/config suites: `test_sssv_gui_contract.py` **14 OK**, `build_gui_imguihost_test.py` functional **137/0 x2** + layout **4598/0 x2**, markers bad=0, `build_config_persistence_host_test.py` **CONFIG_RELAUNCH: PASS failed_processes=0** (~129 s; mods write/verify/relaunch, migration defaults, invalid mods reset to defaults while valid settings preserved). Audio/regression re-runs: AL **305/0** (~8.1 s), game host **PASS** exact mix 2,816,000 samples 0 mismatches (~25.0 s), scheduler route **18/0** (~2.6 s), `test_audio_contract.py`, `test_audio_provenance.py`, `test_sdk_consumer.py`, `test_launch_contract.py`, `test_scene_observe_staging.py`, `test_guest_diag_staging.py`, `test_intro_news_cache_staging.py`, `test_release_metadata.py`, `test_repo_references.py` PASS. Final development build `out/native/build-s63-pin` (`sssv-nx-dev-mods`, AUDIO ON, LINK_GAME/OVERLAY2_LINKED ON): NRO `out/native/build-s63-pin/sssv-nx.nro` **13,100,698 B** SHA-256 `C70F5544F3DC4F6CFFE438AED79E2EB26AD47EFC1FC3EA578EEC7CD39453C4D2`; link audit PASS `bytes=16129056`, UAM **13/0**, payload **28/29/192/0/0**, provenance `issues=0`, `audit_artifact.py --profile full-native` PASS `errors=0 mapped=0x1374000 rela=645 relr=1188/39887`, `nm -u` **0**. Bounded non-restarting hardware (D-79, startup/intro/title/R3 only; isolated save `m04-s63-mods-r1`, no save selection/load/world, no title-confirm input): `nxlink-20261221-s63-mods-r1` **PASS** 123,204.8 ms, on-card SHA matched, `RESULT: PASS`/`APP_EXIT=clean`, 3/3 inputs applied (RSTICK at 95 s -> menu `cat=AUDIO`; UP -> `cat=MODS`; B -> hidden `cat=MODS`), isolated save reads=4/write=6/io_failed=0, audio failures=0/clipped=0/ff_discarded_frames=0, restore netloader-ready/home inputCleared=true uptime 2877->3002 s continuous, **console restarted NO**. Hardware scope does not exercise actual Mods option activation or Switch fast-forward performance; those remain host-tested only. Deferred/unexposed: output aspect (R65 policy), Mirror Mode, skip new-game cutscene, HD text/HUD/world textures, broader PC general-fix audit. Evidence `out/hil/runs/nxlink-20261221-s63-mods-r1/`; no release/tag/push or handoff file.

**Session 64 (2026-12-21) - asset-bank layout, rendering investigation and optional HD texture packs.** `build_runtime_assets_host_test.py` and `runtime_assets_host_test.c` cover contiguous image banks/aliases and payload-free archive invariants: **PASS checks=127 failures=0 digest=F9FCB66B96D876BA** + `ZIP_COMPAT entries=3481 version=2`; `test_runtime_assets_tooling.py` **18 OK** (ImageBankPlan incl. isolated VMA/ROM discontinuities, unsafe-symbol rejection, bank metadata/payload/determinism); `test_rendering_investigation_contract.py` **4 OK** (ELF/staged bank offsets, LookAt/light recalculation truth table, blue-ground shadow/combiner facts; pinned-checkout tests skip cleanly when checkouts absent). New HD pack tests: `build_hd_texture_host_test.py` **PASS checks=56 failures=0** (manifest/type/limits/path/format/source-bounds/SHA known vectors/source probe/category isolation/rollback/retry/duplicate-resource/empty-category/off->on->off/revision cache); `build_hd_texture_pack_host_test.py` **PASS checks=381 failures=0 entries=91 decoded_bytes=44367872** using real local converted pack + pinned stb (incl. source-probe collision fallback); `test_hd_pack_tool.py` **5 OK** in project venv (converter hash/sprite vectors, path containment/cleanup, png header caps, manifest/probe checks; system Python 4 OK + 1 xxhash skip); `test_hd_texture_contract.py` **7 OK** (F3DEX/Sprite2D translator callback, SDK resource/API wiring, deferred request/process wiring, Mods rows/CVars, 64-bit atomic snapshot, no draw-time disk I/O, shutdown/limits/converter hardening). Updated regression suites: `gfx_translate_test.cpp` replacement block **191/0** (manual WSL ASan/UBSan; includes Sprite2D replacement), `build_lookat_pointer_host_test.py` **48/0**, `test_sdk_consumer.py` **5 OK**, `build_mods_host_test.py` **83/0** (incl. NULL reset HD fields), `test_mods_staging.py` **3 OK**, `test_sssv_gui_contract.py` **14 OK**, `build_gui_imguihost_test.py` actual ImGui functional **138/0 x2** + layout **4598/0 x2** (markers bad=0), `build_config_persistence_host_test.py` **CONFIG_RELAUNCH: PASS failed_processes=0** (out-of-range HD values clamp tested), `build_audio_bridge_ff_host_test.py` **51/0** (discard while active, bounded queue, immediate 1x audio/volume recovery; intentional fast-forward silence unchanged), full native Python discovery **301 OK** (1 skip system interpreter covered by project venv). Commands in `docs/BUILDING.md`; design/limits in `docs/m04a/hd-textures.md`; rendered asset/LookAt/blue-ground facts in `docs/m04a/rendering-investigation.md`.


**Session 65 (2026-12-21) - HD title/HUD/Mission Brief hardware validation and gameplay terrain telemetry.** `gfx_translate_test.cpp` **201/0** MSVC + WSL ASan/UBSan (full-image HD Sprite2D single-rect collapse; non-full-image, offset, cropped-width and flipped-X/Y descriptors fail closed to stock tiles without querying/emitting replacement); `test_hd_texture_contract.py` **8 OK** (updated full-image guard assertion); `build_gui_imguihost_test.py` functional **142/0 x2** (includes long-frame held-Right repeat regression for MODS discrete choices) + layout **4598/0 x2** markers bad=0; `test_sssv_gui_contract.py` **14 OK**; `build_hd_texture_host_test.py` **69/0**; `build_hd_texture_pack_host_test.py` **384/0 entries=91 decoded_bytes=44367872** (local converted pack); `test_hd_pack_tool.py` **5 OK**; `build_mods_host_test.py` **83/0**; `test_mods_staging.py` **3 OK**; `test_scene_observe_staging.py` **8 OK**; `build_scene_observe_host_test.py` **179/0**; `test_rendering_investigation_contract.py` **4 OK**; `test_guest_diag_staging.py` **4 OK**; `test_overlay2_staging.py` **17 OK**; `test_repo_references.py` **3 OK**; `test_save_isolation_contract.py` **6 OK**. Final source NRO `FE78FA3E7DB9C0000BC1CA05D20C1E7893E438070DBE55B949D21207DE3B3FA6`; hardware evidence/logs in `docs/m04a/hd-textures.md` Session 65, `out/native/evidence/s65/host-tests-final.log` and `out/hil/runs/nxlink-20261221-s65-*`.


**Session 66 (2026-12-22) - HD runtime segment-5 mapping and probe bounds.** TDD `58ff92e` -> `de3a9e0`, `6143735` -> `0b9ac4f`, `9e0758d` -> `bb5c66a`: `build_hd_texture_host_test.py` **71/0** ASan/UBSan (source-probe bounds and mandatory `gfxspecific` probe regressions), `build_hd_texture_pack_host_test.py` **389/0 entries=91 decoded_bytes=44367872** (ASan/UBSan; 4 source probes incl. `gfxspecific` 0x4210/0x4A10 collision fallback), `test_hd_pack_tool.py` **6 OK** (runtime-asset mapping incl. non-level actor negative + regenerated pack manifest), `test_hd_texture_contract.py` **8 OK** (weak `gfxspecific` adapter, converter mapping, single `load_rncu` symlink check), `build_mods_host_test.py` **83/0**, `test_sssv_gui_contract.py` **14 OK**, `test_mods_staging.py` **3 OK**, `test_rendering_investigation_contract.py` **4 OK**, `test_repo_references.py` **3 OK**. Active local converted pack default moved to `out/native/evidence/s66/hd-pack` (91 entries, manifest SHA-256 `3B6B6F02...97E18C`). Hardware and report evidence: `out/native/evidence/s66/`, `docs/m04a/hd-textures.md` Session 66.

**Session 67 (2026-12-22) - PR #170 integration, fog/widescreen/DMA fixes, enhanced Mods defaults and HD fallback.** Local code commits `d44afbf` + `d62e67f`; pins `mkst/sssv` `9ad37b0d0fb8dc930cacc56036a1c9ed0e9eb7ba` and SDK fork `7ec3ebdde486037a7c5e8429ad6c47e37f6a8279` clean (SDK local `a08b002a`/`1734c147`/`7ec3ebdd` unpushed). Final host log `out/native/evidence/s67/host-tests-final.log`: native Python discovery **301 OK** (1 skipped: `test_hd_pack_tool.test_native_and_sprite_hash_vectors_and_bounds`, xxhash absent in system interpreter); `build_overlay2_consumer_host_test.py` **473/0**; `build_dan_host_test.py` **4734/0**; new `build_widescreen_host_test.py` **32/0**; new `build_world_texrect_host_test.py` **19/0**; `build_scene_observe_host_test.py` **182/0**; `build_mods_host_test.py` **93/0**; `build_cmd61_layout_host_test.py` **25/0** canary+ASan; `build_hd_texture_host_test.py` **77/0**; `build_hd_texture_pack_host_test.py` **389/0 entries=91 decoded_bytes=44367872**; `build_audio_bridge_ff_host_test.py` **51/0**; `build_controller_stick_sdk_host_test.py` **53/0**; `build_runtime_assets_host_test.py` **127/0 digest=B591A01E708B0456** + `ZIP_COMPAT entries=3325 version=2` (stale golden/stage updated for PR #170 descriptors 3479->3323); `build_config_persistence_host_test.py` `CONFIG_RELAUNCH: PASS failed_processes=0`; `build_gui_imguihost_test.py` functional **146/0 x2** + layout **4598/0 x2** markers bad=0; `f3dex_accept_test` MSVC **25/0**; `controller_bridge_test` MSVC **226/0**; `gfx_translate_test` WSL ASan/UBSan **239/0**; SDK `run_fast_helpers_host_test.py` PASS, `tests.tools.test_sdk_contracts` 15 OK, `run_render_semantics_host_test.py` **560/0** + negative control **7/0**. Staging tests updated for PR #170 removal of animal/7C6F90 generators and new widescreen/DMA/bounded-original transforms (visibility FOV-mask gate axis fix and vertical guard preserved; CMake mandatory staged `visibility.c`/`billboards.c`; `parse_asm_region` opt-in trailing labels tested; empty `--groups` rejected). Final artifact `out/native/build-s67-final` NRO `1EB59B1AFA01E1FBD00FA879555AE7393278505A85C4D82B16CF9E763D17DEBE` (13,194,906 B), ELF `D005CC552A432A82817D3A01A63F3BD006BEDDEB75C69051AB5DA6C1B2018760`, map `33E34FC11AE08E9CBDD8BF437C4648C1791FD2FD83C3F2312434F6D5153707DB`; link/UAM 13/0/payload 14-15-192-0-0/provenance PASS, full-native audit PASS errors=0 mapped=0x138a000 rela=645 relr_entries=1177 relr_targets=39542, `nm -u` 0. Bounded non-restarting D-79 hardware `nxlink-20261222-s67-intro-r1` PASS startup/intro/title only (0 input, 5714 frames, HD 0x1F 91 loaded, isolated save, `ff_discarded_frames=0`, current owner config preserved `5C887F09...AB802`, no restart); gameplay/camera/DMA visual acceptance remains NOT VERIFIED.
