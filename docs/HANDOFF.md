# HANDOFF — session resume brief

Overwritten each handoff. Not a log.

---

## Where we are

**M02 `DONE`** — accepted 2026-12-10 with two waivers. **M01 `DONE`**. **M03 `ACTIVE`** — T01–T04
done, **ADR 0002 accepted (D-16)**; T05 is next and is **not blocked**.

Repository: `C:\Users\laris\OneDrive\Dokumente\SSSV`, branch `main`, `origin` =
`https://github.com/Hellsing/sssv-nx.git` (**public**, D-14).

Frozen M01 artifact: `out/smoke/sssvnx-smoke.nro`, 215,237 bytes, SHA-256
`dc28e3995940e570b8665834899c2cdcbe8000df057ea05c6087d93f711f4cd1`, built from `d35a8ee`.

Upstream checkout (disposable, never pushed): `C:\Users\laris\OneDrive\Dokumente\SSSV-upstream` @
`a4dbfe4`. N64Recomp clone: `C:\tools\sssv-m02\n64recomp` @ `81213c18`. Tool assets:
`C:\tools\sssv-m02\` (`xxhsum`, `n64-toolchain`, `logs`).

## What changed in the last session

1. **T04 was audited, and the audit changed the conclusion's scope, not its direction.** The probe
   behind the spike omitted RT64's own `HLSL_CPU`/`FFX_GCC` defines. Re-running the same nine
   translation units under the real defines takes the residual from **886 to 2** diagnostics.
   `select()` is never compiled, so the patch the spike prescribed is **not required**.
2. **RT64's actual Switch blockers were missing from the 9-unit sample.** Sweep of 86 of 221 units
   under correct defines: **50 clean, 36 failing** — SDL2/window (30, including every `gbi/` file),
   thread `static_assert` (1), `char8_t` (2), `zstd` (1), texture hasher (1).
3. **ADR 0002 revised and accepted** by the owner (D-16). Strategy B stands. The revision record is
   in the ADR itself; T05's scope is rewritten in `docs/milestones/M03-arm64-stub.md`.
4. **Public notice obligations closed (D-17).** `LICENSES/` (GPL-3.0, MIT, Zlib, MPL-2.0),
   `THIRD_PARTY_NOTICES.md`, and dated modification headers on both patch files. GPL-3.0 §5(a),
   §4/§6 and zlib clauses 2/3 were previously unmet.
5. **Two personal-infrastructure disclosures redacted:** a private LAN share path in
   `docs/milestones/M01-toolchain-smoke.md` and a credential-name sentence in this file's
   constraints.
6. **Opcode histogram withdrawn (D-15).** `docs/m02/opcode-histogram.*` were ROM-derived and
   published; removed, generator kept, output path gitignored.

## The one thing to know

**A probe is only as good as its flags.** T04's "886 errors" was almost entirely the absence of
`-DHLSL_CPU` — RT64's own CMake applies it directory-wide (`lib/rt64/CMakeLists.txt:296-297`), and
`rt64_hlsl.h:7` switches entire namespaces on it. Any future compile probe against RT64 must carry
`-DHLSL_CPU -DFFX_GCC` or it measures a configuration that never ships.

Second trap: `clang-cl` is the only missing desktop compiler. CMake `4.3.1-msvc1` and Ninja
`1.13.2` live inside VS 18 BuildTools but are not on PATH.

Third trap: the global `make` is Embarcadero 37.0; use GNU make by absolute path, never prepend all
of `C:\devkitPro\msys2\usr\bin` (it shadows MSVC `link.exe`).

Fourth trap: N64Recomp does **not** normalize ROM byte order. Codegen needs the verified big-endian
`.z64`.

## What is not done

- **M03 T05** — matrix, vendoring, uam, patches, link. Scope in the milestone file.
- **M03 T06–T07** — full stub link, symbol audit, docs, closure.
- **M04 blocker** — RDRAM's 4 GiB virtual reservation (libnx).
- M11 license request — deferred by decision; do not chase.

## Immediate next action

Run the full RT64 compile matrix under `-DHLSL_CPU -DFFX_GCC` (`contrib/` and `gui/` excluded) and
record every residual, classified, in `docs/m03/t05/compile-matrix.md`. 86 units have been sampled
once; that is not the complete list, and no patch set is frozen until it is.

## What T04 established (do not re-derive)

- The two plume interfaces are **not divergent forks**. The sa2-nx copy is a strict **superset**:
  virtuals 123→128 (+5/−0), enums 263→273 (0 removed), structs 80→81, **0 of 115 shared signatures
  changed**. All five added virtuals have default bodies.
- RT64's own interface **cannot compile for `__SWITCH__`** — it ends in
  `static_assert(false, "RenderWindow was not defined for this platform.")`. Strategy A as
  originally worded ("keep the RT64 pin untouched") is unattainable.
- With the sa2-nx interface, **0** diagnostics name plume across 9 renderer TUs. With RT64's
  interface the same TUs fail only on the `RenderWindow` cascade.
- `plume_deko3d` vs RT64's interface: 18 distinct missing entities. vs sa2-nx: exit 0.
- `plume_deko3d` uses `uam_api.h`, not `uam.exe`; uam must be vendored as a static library and is
  **not reentrant** (single compile thread).
- `RenderCommandSemaphore` / empty `RenderSwapChain::wait()` are explained by construction: one
  queue, `presentWait` defaults to `false` (`plume_render_interface_types.h:1790-1791`). Static
  reading only; M05 confirms at runtime.

Full evidence: `docs/m03/t04/interface-spike.md`; corrections: ADR 0002 §Revision record.

## Constraints to carry forward

- Build tree stays in OneDrive (D-1). The OneDrive client is not running on this host (D-12), but
  re-check each session.
- `L:` is a network backup share. No build tree or toolchain there, and its address is not to be
  re-recorded.
- Do not re-add `C:\devkitPro\msys2\usr\bin` to the global PATH (T03 deviation 2).
- Public **source** only (D-14): docs, tooling, stub, GPL-3.0 runtime patches. Never binaries/`.nro`,
  releases, ROM data, ROM-derived files, `SSSV_Recomp` code, or GLideN64. See
  `docs/licensing/position.md` §4.
- The environment holds live API credentials. Never paste environment dumps into transcripts, and
  never record a credential name plus its status in a public document.
