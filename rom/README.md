# `rom/` — local ROM only

Place your **own** *Space Station Silicon Valley* (USA) 1.0 ROM in this folder.

- Expected format: big-endian `.z64` (magic `80 37 12 40`). `.v64`/`.n64` are accepted by the
  runtime but **not** by N64Recomp; convert to `.z64` before codegen.
- Expected XXH3-64: `912a068aadb0d0c5` (`xxhsum -H3 <file>`).
- The ROM is **ignored by git** and must never be committed, archived, uploaded or shared.
- Only this README is tracked; the folder itself is intentionally not ignored.

See `docs/milestones/M02-desktop-baseline.md` (T04) for the verification procedure.
