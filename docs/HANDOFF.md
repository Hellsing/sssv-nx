# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - the production path since ADR 0004 /
D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**;
owner follow-up: a hung NRO may/should be closed via verified non-restarting
`close-app` to continue autonomous testing).

M04A status: N01/N02/N03 host-complete, N04 asset/address closure complete with
overlay 2 open, N05 Sprite2D host proof 200/200, N06 host oracle, N07 deferred
by owner, **N08 blocked by missing first native hardware frame; session 12
found and corrected the concrete startup symbol-provider defect on the host, but
no hardware run of the correction has occurred**.

## Owner no-restart directive (binding)

On 2026-12-14, after `ready --timeout 180` returned `screen=unknown`/
`screen-unverified` and the agent wrongly escalated to `reboot --confirm`
(`recovery-20261214-143840-5uqe`, 58.1 s, netloader-ready), the owner forbade
any further console restart. **Never restart the Switch without a fresh,
explicit owner instruction for that restart.** Unreadable/unknown screens are
not authorization. Automatic readiness/recovery/restore paths now fail closed in
HIL code; manual restart requires BOTH confirmation and explicit
`owner_authorized` (`reboot --confirm --owner-authorized`; MCP
`switch_reboot(confirm=true, owner_authorized=true)`). The owner follow-up of
2026-12-14 permits closing a hung foreground NRO via the verified non-restarting
`close-app`/`switch_close_app` path. Session 12 was host-only: no console
interaction occurred and the previous session's unverified foreground/receiver
state was preserved.

## Session 12 (2026-12-14, host-only) result

- **Local code commits:** `5d1cf1c` (native IDO string-helper isolation +
  link-map provider gate), `18edce5` (audit_artifact.py validator + minimal C0
  control + host tests), `54db5cb` (HIL D-79 fail-closed enforcement + 15 new
  offline tests), `e0ba570` (staged pointer-loop workaround for the devkitA64
  GCC 16.1.0 miscompiled game strcpy), `f10c094` (provider-audit parser
  hardening), `ff6f635` (staged-source guard + control audit token coverage),
  `64d6b19` (CLI timeout validation on all manual restart commands); docs
  commit follows review finalization. No push.
- **Confirmed defect (host evidence):** `libsssvnx_game.a(string.c.obj)` from
  pinned `mkst/sssv/src.us/core/string.c` supplies strong `strcat`, `strcpy`,
  `strncpy`, `strcmp`, `rand` with IDO signatures (`void strncpy(..., s16)`,
  etc.). In every full-game native ELF (session 10, session 11, frozen title)
  these overrode libc. libnx v4.12.0 `argvSetup()` expects standard C `strncpy`
  return `dst`; the game implementation leaves `x0 = dst + len`, corrupting
  argstorage progression and overwriting the `__system_argv` pointer array
  (session-11 args leave `argv[0]`/`argv[1]` as non-pointer ASCII bytes;
  `_NXLINK_`/`--run-id` are lost). Session-11 strong `__appInit` calls
  `sssv_diag_parse_run_id(__system_argc, __system_argv, ...)` before boot-log
  init/open and dereferences corrupted `argv[0]`; frozen-title `main()`
  dereferences corrupted `argv[1]` before platform init. This explains both
  missing session-10/11 diagnostics and the black-screen title path without
  assuming a loader/FS failure. Hardware confirmation is still pending.
- **Binary audit:** session-11 NRO/ELF passes pinned libnx v4.12.0/nx-hbloader
  v2.4.5 layout: NRO0 magic, mod_offset 0xF0, page-aligned segments, header
  0xBC0000, file 12,337,208 (ASET+NACP tail), BSS 0x3B9000, mapped 0xF79000
  (16,224,256 B); MOD0/BSS/LNY0 GOT `0xB9F2C8..0xBA7640`/LNY1 RELRO
  `0xB46000..0xBA8000` valid; 3 PT_LOAD DYN AArch64; no DT_NEEDED; RELA 74
  `R_AARCH64_NONE`; RELR 805 entries = 30,902 aligned targets in writable range;
  libc `memset` (pure NEON/DC-ZVA) clears BSS; `nm -u`=0. Full footprint:
  text 8,578,136; rodata 2,151,040; data 94,736; BSS 3,903,080; init_array 648
  B (81 entries); eh_frame 1,006,572; mapped 16,224,256. Assets are read-only
  `.rodata`; generated game data is writable `.data`; largest static objects
  include `g_arena` 1 MiB, `D_80302E88` 710,008 B, `gFrameContext` 496,224 B,
  `gfxdlist` 320,000 B, `gFramebuffer` 307,200 B, `D_80100000` 262,144 B.
- **Correction:** `switch/native/CMakeLists.txt` renames game copies to
  `sssvnx_game_*`; `audit_link.py` fails closed if project archives supply
  critical C-runtime symbols (RED on frozen maps with 5 conflicts). Corrected
  artifact `out/native/build-m04a-symfix` (build `m04a-symfix-20261214`):
  NRO `9B64D9F448C09709D863B7AF94AAB39C4D85959CC2B5918E077F179BDA0498BD`
  12,337,208 B; ELF
  `58957823805BFD76AB477387600D6806A1D714CD80840234364B2728EE316872`
  26,990,936 B; map
  `32006653859D98C35CFE26837FBE820F8A98499375DB7D252016F29705A3B5CE`
  14,742,249 B; NACP `A319F8C6...B378` 16,384 B. `AUDIT phase=native PASS`,
  `nm -u`=0; `strncpy` etc resolve to `libc.a`; `argvSetup` calls libc `strncpy`
  (0x818900). Not deployed.
- **New validator/control:** `switch/native/tools/audit_artifact.py` validates
  NRO/ELF/MOD0/RELA/RELR/BSS/startup/provider rules and has 20 synthetic
  malformed-fixture tests; `switch/native/tests/control_core_test.cpp` 42
  checks; minimal libnx-only C0 control `out/native/build-m04a-control-c0`
  (`m04a-control-c0-20261214`): NRO
  `10E23A47EE014CAB639F7BBA0585807DF435E4AFE2F72D79D89E1F939B0B5490`
  182,469 B; ELF
  `F0770D1967A04B6A49719B2524DA1DC855D7DC4D90DEF26A605CA814FA309CC3`
  3,160,032 B; map
  `016103F3DB7D0D58DD6685A5A048DDE22895B54A22D7696F66208036279F38DD`
  471,712 B; NACP `96367F10...E268` 16,384 B. Weak libnx `__appInit`, no
  game/LUS/SDL/deko3d/Fast3D/Mesa/ROM; bounded 5-attempt nxlink connect;
  `SSSV_CONTROL_*` protocol and clean return. Not deployed.
- **HIL D-79 enforcement:** `recovery.py` automatic modes never restart; manual
  helpers require keyword-only `owner_authorized=True`; unreadable frames end
  `screen-unverified`; `nxlink_runner` ensure/restore always non-restarting and
  rejects `--confirm-reboot`/reboot NRO; CLI `--no-restore` added; CLI/MCP
  manual reboot require BOTH confirm and owner-authorized; MCP `READY_SCHEMA`
  drops `allow_reboot`; deploy/run-test reject reboot NRO; docs/skill/agent
  guidance updated. HIL RED 12 new tests failed; GREEN **71 tests OK**,
  self-check **31/31 PASS**. Restart the MCP process to load the new schema.
- **Verification:** 15 native C++ host suites **892 checks, 0 failures**
  (`control_core_test` 42 added to prior 850); validator **21 tests OK**; HIL
  **71 tests OK**; self-check **31/31**; frozen session-10/11/title/legacy
  hashes unchanged. No hardware verification; no restart; no console
  interaction. See `docs/m04a/startup-isolation.md` for all tables and the
  differential matrix C0–C5 (C1–C4 design only; link-only full-game control
  deferred pending C0/ladder evidence and overlay-2 closure).

## Next action (one)

**Run exactly one bounded hardware experiment of the corrected artifact
`out/native/build-m04a-symfix/sssvnx-native.nro`
(`9B64D9F4...0498BD`, build `m04a-symfix-20261214`, remote
`/switch/sssvnx-game/sssvnx-native-symfix.nro`, args
`--seconds=60 --stall-seconds=30 --run-id=m04a-symfix-20261214-1`, host timeout
90 s, `--no-restore`, no controller input, no ROM/save access, no retry).** Only
after verified non-restarting readiness (`status`, `auth-check`,
`ready --no-reboot --timeout 180`); if the previous hung NRO must be cleared,
use verified non-restarting `close-app` per owner follow-up; if readiness
cannot be established without a restart, stop and report — never restart. Do
not use `--ensure` after `canTransfer=true` (one-shot discovery). Capture
`native-boot.log`/`native-diag.log`, live markers, on-card SHA, status/crash/
fatal listings; interpret per `startup-isolation.md` §9 (corrected artifact
success → root-cause defect confirmed / proceed; C0 control remains built as
fallback). Do not repeat frozen session-10/11 artifacts, do not rebuild frozen
artifacts, do not claim a frame/title until hardware evidence establishes it.

## Control-plane rules (binding)

- **Never restart the console without fresh explicit owner instruction.** D-79;
  automated recovery/restore now fail closed; manual restart requires
  `--confirm --owner-authorized` / `confirm=true, owner_authorized=true`.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, input cleanup. No firmware,
  bootloader, NAND, sysmodule, clock or HIL-permission change.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not
  re-probe: run `nxlink-run` without `--ensure` (HIL §11.2/§11.3).
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not proof of sleep or foreground identity. Always clear input after failures
  when safe/approved; never restart to recover. A hung foreground NRO may be
  closed via verified non-restarting `close-app` (owner follow-up 2026-12-14).
- No push, no release. Public source only (D-14). Raw logs, captures, binaries,
  ROMs, assets and saves stay local.
