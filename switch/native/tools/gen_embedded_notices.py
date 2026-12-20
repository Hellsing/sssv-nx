#!/usr/bin/env python3
"""Generate the embedded third-party notice header from THIRD_PARTY_NOTICES.txt.

The About screen includes the generated header so the notice text accompanies
each copy inside the NRO. The checked-in header is kept in sync with the root
plain-text notice file by test_release_metadata.py.
"""
from __future__ import annotations

import argparse
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
DEFAULT_SOURCE = REPO / "THIRD_PARTY_NOTICES.txt"
DEFAULT_OUTPUT = REPO / "switch" / "native" / "src" / "sssv_embedded_notices.h"
DELIMITER = "SSSVNOTICES"


def render(source_text: str) -> str:
    text = source_text.replace("\r\n", "\n").replace("\r", "\n")
    if not text.endswith("\n"):
        text += "\n"
    if f"){DELIMITER}\"" in text:
        raise ValueError("notice text contains the raw-string terminator")
    return (
        "/* Generated from THIRD_PARTY_NOTICES.txt by gen_embedded_notices.py.\n"
        " * Do not edit by hand; the sync test enforces byte-for-byte equality. */\n"
        "#pragma once\n\n"
        f"static const char kSssvThirdPartyNotices[] = R\"{DELIMITER}({text}){DELIMITER}\";\n"
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--check", action="store_true",
                        help="fail if the output does not match the generated text")
    args = parser.parse_args(argv)
    source_text = args.source.read_text(encoding="utf-8")
    expected = render(source_text)
    if args.check:
        actual = args.output.read_text(encoding="utf-8") if args.output.is_file() else ""
        if actual != expected:
            print(f"embedded notices out of sync: regenerate {args.output}")
            return 1
        print(f"embedded notices in sync: {len(expected.encode('utf-8'))} bytes")
        return 0
    args.output.write_text(expected, encoding="utf-8", newline="\n")
    print(f"wrote {args.output} ({len(expected.encode('utf-8'))} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
