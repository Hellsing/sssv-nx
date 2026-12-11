# Vendored o1heap (probe-only)

`o1heap.c` and `o1heap.h` are copied verbatim from the pinned N64ModernRuntime
checkout used by this project:

| Field | Value |
|---|---|
| Upstream | `https://github.com/N64Recomp/N64ModernRuntime` |
| Revision | `ca568b6ad79b9029d14077f0c3ffa757727c5559` |
| Path | `thirdparty/o1heap/o1heap/` |
| Licence | MIT, Copyright (c) 2020 Pavel Kirienko |
| Local SHA-256 | `o1heap.c` = `3D165D5A481AAC22FBCFD825BC02312F96E136F58CFE086386F94909C938ED65` (upstream/working copy, CRLF) / `FE223F15B1B8D705425AF9D20D84D3ED919B32B4C3A2DD6E97EB60E572FED2E8` (repository blob, LF-normalized); `o1heap.h` = `6B17FF0070B6041446781D8BFAA79D4EC19E026AA71E68357DA33DE2E2461ACC` (upstream/working copy) / `1E7C080A82BAC07CE27ECE6DE251D0614C2C51B56911743D17CCD721704CEBE8` (repository blob) |

The repository normalizes text files to LF. Apart from line endings the files are byte-for-byte
the upstream pin; the diff is `CRLF` → `LF` only.

The licence text is retained in both files. The vendor is used only by the
isolated memory probe; the production runtime remains the external pinned
dependency and is not vendored here. See `THIRD_PARTY_NOTICES.md`.
