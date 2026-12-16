# HANDOFF - session resume brief

Overwritten each handoff. Not a log. Authoritative state and next action: `docs/PROGRESS.md`.

---

## Where we are

**M02 `DONE`**, **M03 `DONE` (owner accepted 2026-12-12)**, **M04 `ACTIVE`** (legacy Recompile
artifact, frozen as the N06 regression oracle), **M04A `ACTIVE`** (native source route, production
path since ADR 0004 / D-73), **HIL `OPERATIONAL`** (bounded hardware runs authorized, HIL §5.1;
**D-79 console restart prohibited without fresh explicit owner instruction**).

Session 38 (2026-12-16 UTC): repository cleanup, rebrand and canonical single-NRO policy on host;
no console deployment, migration or restart. Starting HEAD `62bf00e` clean.

- **Brand assets:** implemented original `assets/logo/sssv-nx-logo.svg`,
  `sssv-nx-logo.png` and `sssv-nx-icon.jpg` (256x256, 3-component JPEG) with deterministic
  `tools/brand/make_logo.py`; added `test_brand_assets.py` (assets, generator, CMake identity).
- **NACP/icon/build:** `switch/native/CMakeLists.txt` now writes NACP name `sssv-nx`, author
  `Hellsing`, version `0.1.0-m04a` (variant suffix preserved), embeds the icon via
  `elf2nro --icon=...`, and emits `sssv-nx.nro` (ELF/map remain `sssvnx-native.elf/.map`).
  `switch/CMakeLists.txt` stub NACP/icon updated too. `audit_artifact.py --profile full-native`
  now checks non-empty icon/NACP, 256x256 3-component JPEG, NACP name/author/version, canonical
  path presence and absence of old path/brand/NRO strings; tests cover all failure codes.
- **Canonical paths:** added `switch/native/src/sssvnx_paths.h`; native ROM default
  `sdmc:/switch/sssv-game/rom.z64`, assets `sdmc:/switch/sssv-game/data`, logs
  `/switch/sssv-game/native-{diag,boot,snapshot}.log`; all native path tests updated.
- **HIL policy:** `/switch/sssv-game/` is the only game folder; only
  `/switch/sssv-game/sssv-nx.nro` is writable/deployable for game builds; alternate `.nro` names
  and the old `/switch/sssvnx-game` root are denied; `default.sav`, legacy save and diagnostic logs
  are read-only through HIL; ROM `.z64` remains write-only; game folder remains non-listable;
  probe fixtures remain in `/switch/sssvnx-*`. `production_run.py` accepts only the canonical
  remote and log path. New `tools/hil/test_deployment_policy.py` pins the contract.
- **Docs/brand rename:** root `README.md` created (logo, Hellsing byline, honest status,
  build/run/deploy, single-NRO table, legal scope); `docs/README.md` and `docs/PROJECT.md`
  rewritten; `AGENTS.md`, `.opencode/*`, `opencode.jsonc`, `rom/README.md`, `THIRD_PARTY_NOTICES.md`,
  `docs/licensing/position.md`, `docs/deps.lock.md`, `docs/env-setup.md` and active HIL/M04 helper
  names updated. Historical evidence, legal patch notices and frozen legacy trees keep literal
  old names/paths as documented exceptions. `tools/hygiene/check_references.py` passes with
  `HYGIENE PASS references=0 broken_links=0`; `docs/HIL.md` §5.2 adds the owner-assisted
  migration/cleanup runbook and D4 native save decision.
- **Verification:** `switch_hil.py self-check` **37/37 PASS**; HIL offline **148 tests OK**;
  native Python **173 tests OK**; 21 host executables PASS (19 original suites + crash_log_gate
  10/0 + native_snapshot 118/0), including updated boot/store/policy/snapshot path suites.
- **Fresh candidate** `out/native/build-sssv-nx` (`sssv-nx-20261216`, `DIAGNOSTIC=OFF`,
  `LINK_GAME=ON`, `OVERLAY2_LINKED=ON`, isolated stages `sssv-sssv-nx` /
  `lus-staged-sssv-nx` / `imgui-staged-sssv-nx`):
  - NRO `6118FA91C62E0C4574CA2C02A4A7D2891AE69FB09DEEA50BE2D684EF99F88911` (13,548,811 B)
  - ELF `5EF3B134A24A09CD82C083DBB85B9B6E702B0F9A646E74D12F630226E16B09FF` (33,895,184 B)
  - map `F53D2F6EC156DB5CEBC9E36431512B667C461CE09AECC77A5C655A804F645080` (16,476,846 B)
  - NACP `DDAD6FCA4D99500DBBABEA19F7D73C93C71B4BBAA6B2E224B48FD7A767A5ED88`
  - audits: `audit_link` PASS bytes=16,286,861; UAM isolation 13/0 trace off;
    `audit_artifact --profile full-native` PASS errors=0 mapped=0x116e000 rela=638
    relr=984/32735; `nm -u` 0; parsed NACP name `sssv-nx`, author `Hellsing`, version
    `0.1.0-m04a`, icon 256x256 JPEG; old path/brand/ROM/NRO strings 0 in NRO/ELF; canonical
    `/switch/sssv-game` present; control stub NACP/icon verified.
- **Hardware validation (performed after non-restarting ready `recovery-20261216-184506-2mnh`,
  `ok=true`, `canTransfer=true`, `state=sphaira-visible`, uptime 187,543 s, no restart):**
  uploaded verified ROM to `/switch/sssv-game/rom.z64` (`bytes=8388608`, XXH3
  `912a068aadb0d0c5`, SHA-256 `B125BF0D...BA473`, on-card verified) and ran one bounded
  `production_run.py` deployment `nxlink-20261216-s38-cleanup1` of the unchanged candidate to
  `/switch/sssv-game/sssv-nx.nro` (on-card SHA matched), `--seconds=120 --stall-seconds=30`,
  log `/switch/sssv-game/native-diag.log`: 128,648.13 ms, exit 0, **PASS**, `RESULT: PASS`,
  `APP_EXIT=clean`, inputCleared=true, no timeout/crash/fatal, no restart; 5,751 presented
  frames, 0 failed; stdout/diag old-root string count 0; ROM loaded 8,388,608 B `Silicon Valley`
  country E, fresh `reset all data - 3..0`; observerComplete=true, finalLogIdentityValid=true,
  anomalies=[]; all six scene stages verified: trademark frame1 `9EF35451...018D`, overlay2_intro
  frame263 `9081B719...E40E`, post_intro frame1040 `AC94DC72...556E`, newscaster frame1476
  `15ED6A84...BA2F`, **title_screen frame4165 state3 spin0 `FC070A32...4FC7`**, **press_start
  frame4165 state3 ctrl1 pwin1 pdrawn1 `8CB3CA3A...141E`**; diag 3,698 B `2A5B220D...29F1`.
  Non-restarting restore `recovery-20261216-184747-p455` returned `state=netloader-ready`,
  `canTransfer=true`, `inputCleared=true`, uptime 187,703 s continuous (no restart). Owner-assisted
  removal of stale legacy game NRO copies and human visual/N08 acceptance remain NOT VERIFIED
  (HIL denies old root and exposes no delete/list; old saves untouched). Evidence under
  `out/native/evidence/session38/` and raw run `out/hil/runs/nxlink-20261216-s38-cleanup1/`.
  R56/R59/R60/R61/R62/R63 remain open; no push/release/milestone closure.

## Next action (one)

Owner: review the six session-38 in-window captures in `out/hil/runs/nxlink-20261216-s38-cleanup1/`
(including `title_screen-184658-331843.jpg` `FC070A32...4FC7` and
`press_start-184700-220456.jpg` `8CB3CA3A...141E`) for visual/N08 acceptance, and remove stale
legacy game NRO copies from the old console folder via a card reader/owner workflow (HIL denies
the old root and exposes no delete/list; preserve old saves). The canonical candidate remains
deployed at `/switch/sssv-game/sssv-nx.nro`; no restart under D-79; R56/R59/R60/R61/R62/R63 remain
separate.

## Owner no-restart directive (binding)

On 2026-12-14 the owner forbade any further console restart without a fresh, explicit owner
instruction for that restart (D-79). Unreadable/unknown screens are not authorization. Automatic
readiness/recovery/restore paths fail closed; manual restart requires BOTH confirmation and
explicit `owner_authorized`. Owner follow-up permits closing a hung foreground NRO via the
verified non-restarting `close-app` path. Never bypass close-app gates with blind input.

## Control-plane rules (binding)

- Never restart the console without fresh explicit owner instruction; no automatic reboot path.
- Bounded hardware runs are authorized (HIL §5.1): exclusive device lock, native nxlink, bounded
  watchdog, isolated save, input cleanup. No firmware, bootloader, NAND, sysmodule, clock or
  HIL-permission change. Never transfer ROMs/saves/ROM-derived data through HIL; metadata-only
  `hash_file` under lock is permitted.
- Game builds deploy only to `/switch/sssv-game/sssv-nx.nro`; do not use per-run game NRO names
  or the retired `sssvnx-game` folder. Probe fixtures stay under `/switch/sssvnx-*`.
- After positive `ready`/receiver UDP reply with `canTransfer=true`, do not re-probe: run
  `nxlink-run` without `--ensure`.
- Diagnostics may be HTTP 404 immediately and become readable later; preserve initial
  404/stale distinctions and re-read approved paths under `hil.device_lock` after closure.
- `--no-restore` skips netloader restoration/post-exit capture but still cleans input; clean FAIL
  teardown prints `SSSV_NATIVE_APP_EXIT status=clean`; exact `APP_EXIT=clean` is PASS-only.
- `0xe0ce`/transport errors are not foreground/sleep proof and never authorize restart. If the
  screen is `unknown`, stop device actions.
- The running MCP adapter may lag behind source commits; use fresh CLI processes for
  state-changing recovery until its operator restarts it.
- No push, no release. Public source only (D-14). Raw logs, captures, binaries, ROMs, assets,
  saves and credentials stay local.
- Evidence from session 38 is under `out/native/evidence/session38/` (build log, audit output,
  doc update helper, stub rebuild log). The build tree is `out/native/build-sssv-nx/`.
