#!/usr/bin/env python3
"""Emit the RT64 file_to_c-compatible C array for one SPIR-V blob.

Usage:
    gen_spirv_c.py <input.spv> <SymbolName> <out.c> <out.h>

The emitted layout matches the pinned host file_to_c output (signed char
initialisers, a <Symbol>_size symbol, LF line endings).
"""

import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 5:
        print(__doc__, file=sys.stderr)
        return 2

    source = pathlib.Path(sys.argv[1])
    symbol = sys.argv[2]
    out_c = pathlib.Path(sys.argv[3])
    out_h = pathlib.Path(sys.argv[4])

    data = source.read_bytes()
    if not data:
        print(f"gen_spirv_c: empty input: {source}", file=sys.stderr)
        return 1

    values = ", ".join(str(value - 256 if value > 127 else value) for value in data)
    out_c.parent.mkdir(parents=True, exist_ok=True)
    out_c.write_text(
        "#include <stddef.h>\n"
        f"extern const char {symbol}[{len(data)}];\n"
        f"const char {symbol}[{len(data)}] = {{{values}}};\n"
        f"extern const size_t {symbol}_size;\n"
        f"const size_t {symbol}_size = sizeof({symbol}) / sizeof({symbol}[0]);\n",
        encoding="ascii",
        newline="\n",
    )
    out_h.write_text(
        "#ifdef __cplusplus\n"
        '  extern "C" {\n'
        "#endif\n"
        "#include <stddef.h>\n"
        f"extern const char {symbol}[{len(data)}];\n"
        f"extern const size_t {symbol}_size;\n"
        "#ifdef __cplusplus\n"
        "}\n"
        "#endif\n",
        encoding="ascii",
        newline="\n",
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
