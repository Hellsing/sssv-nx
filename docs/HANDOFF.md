# HANDOFF - session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M01 `DONE`**, **M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**,
**M04 `ACTIVE`** (legacy Recompile artifact, frozen as the regression oracle),
**M04A `ACTIVE`** (native source route - **the production path since ADR 0004 /
D-73**), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1).

`mkst/sssv` `1ed404c` and `libultraship-nx` `90af8e5` are pinned out-of-tree and
verified clean at configure time. HEAD is `7e93247`; the tree is clean before
this session's source changes.

## What this session established

1. **N04/N05 data transform is done and measured.** `switch/native/tools/
   stage_game_sources.py` stages a build-owned copy of the include tree, the
   nine patched code files and all 637 generated data segments. Every
   address-position symbol is replaced by its original 32-bit N64 token:
   **2,181 replacements**, **637/637 data files compile for AArch64**, and
   **0** `(u32)&symbol` initializers survive. The pin is unchanged.
2. **The two address-model sites are resolved in the stage.**
   `main_C770.c` takes `uintptr_t data_ptr`; `audiomgr.c` uses
   `uintptr_t Sound.object` plus a collision-free literal namespace;
   `overlay2_78E970.c` keeps the original `0x803B5750` token. `Mtx_t` is `s32`,
   restoring the 64-byte `Mtx`.
3. **The F3DEX -> `F3DGfx` translator exists and is host-proven.**
   `gfx_translate.{h,cpp}` walks 8-byte GBI1 packets, resolves segmented,
   absolute and dynamic tokens, recurses through `G_DL`, consumes the two
   `gSPLoadUcodeEx` packets, and fails with list/offset/opcode/token/microcode
   diagnostics. `gfx_token.c` interns full 64-bit host pointers. The host test
   passes **44/44** checks.
4. **The N06 scheduler boundary exists.** Blocking message queues, a 60 Hz
   retrace thread, client queues, and a worker that posts done after the weak
   `sssv_native_gfx_submit_task` hook. The host oracle passes **26/26** checks,
   including four retraces with zero done and a delayed completion.
5. **The regular link is source-complete and stops at exactly 169 symbols.**
   `SSSVNX_NATIVE_LINK_GAME=ON` compiles every game/data/audio source and
   reaches the final link. The unresolved set is 32 `img_*` assets, 56 AL
   audio/synthesis symbols and 81 `*_SegmentRomStart/End` offsets. There are
   **no** OS, gu, ucode or font-buffer symbols left.

## The exact boundary

No ELF/NRO exists yet, so `AUDIT phase=native` is **NOT PERFORMED**. The link
log is `out/native/build-n05/build-log13.txt`; the full record is
[`m04a/native-source-route.md`](m04a/native-source-route.md) §12.

Two runtime gaps remain after the link closes:

- `sssv_native_gfx_submit_task` is not implemented. The scheduler worker has a
  valid mailbox but currently retires the task without translating/drawing it.
- libultraship's `s2dexHandlers` has no `G_SPRITE2D_BASE`, `SCALEFLIP` or
  `DRAW`. The title/menu/HUD path needs a project sprite2d executor.

Do **not** call a 169-symbol image runnable. Do **not** fabricate an N04 asset
or N07 synthesis claim.

## The one thing to know

**The regular build is the native route, and the decomp is out-of-tree.**
Do not commit game source, `.inc.c` files, assets, ROM data, saves or builds.
`switch/native/pins.cmake` fails configure on a pin mismatch.
`switch/native/tools/audit_link.py` is map-text only; on a failed link it has
no map, so this session's evidence is the compiler/link log and the host tests.
The Recompile evidence remains the N06 oracle: baseline `7659E1FA...` (four
retraces, zero done, wrap at 79692) and corrected `F738106C...` (counter 1
after the same drain, overlay 2 at 80300, Level 1 at 90005).

## Control-plane rules (unchanged)

- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock,
  native nxlink, bounded watchdog, isolated save, netloader restore. No
  firmware, bootloader, NAND, sysmodule, clock or HIL-permission change. A new
  explicit stop is obeyed immediately.
- **No HIL run was performed this session** because there is no ELF/NRO.
- B-only wake; never use HOME as a wake button. `0xe0ce` = capture unavailable,
  not sleep. Always `clear` input after failures.
- No push, no release. Public source only (D-14).

## Immediate next action

**One action:** close the 169-symbol boundary in this order: (1) generate the
81 segment offsets from `sssv.us.yaml` + `symbol_addrs.us.txt` (or a decomp ROM
map where a name is not derivable), (2) generate the 32 `img_*` arrays from the
extracted `assets/`, (3) mute `initialise_audio` and add the minimum
N07-deferred AL stubs. Then re-link and audit. Only after that, implement
`sssv_native_gfx_submit_task` and the S2DEX executor. Full record:
[`m04a/native-source-route.md`](m04a/native-source-route.md) §12; milestone:
[`M04A`](milestones/M04A-native-source-route.md).
