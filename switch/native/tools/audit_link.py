#!/usr/bin/env python3
"""Link-map guard for the SSSV native source route.

The production target must contain the original game C compiled from the
pinned mkst/sssv checkout and libultraship-nx's platform/renderer, and must not
contain any Recompile, RT64, plume, NVK or MIPS-libultra code.

This is a text check over the GNU ld map file; it is a posture check, not a
substitute for the runtime evidence the milestone requires.
"""

from __future__ import annotations

import argparse
import pathlib
import sys

FORBIDDEN = (
    "recompiledfuncs",
    "recompiledpatches",
    "librecomp",
    "ultramodern",
    "n64modernruntime",
    "rt64",
    "plume",
    "nvk",
    "libultra_rom",
    "patches.bin",
)

REQUIRED = {
    "platform": (),
    "native": (
        "/src.us/",
        "libultraship",
        "fast3d",
        "deko3d",
    ),
}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--map", required=True, dest="map_path")
    parser.add_argument("--phase", choices=sorted(REQUIRED), default="platform")
    args = parser.parse_args()

    map_path = pathlib.Path(args.map_path)
    if not map_path.is_file():
        print(f"AUDIT phase={args.phase} result=FAIL reason=missing-map path={map_path}")
        return 2

    text = map_path.read_text(encoding="utf-8", errors="replace")
    lowered = text.lower()

    violations = sorted({token for token in FORBIDDEN if token in lowered})
    missing = [token for token in REQUIRED[args.phase] if token.lower() not in lowered]

    if violations or missing:
        for token in violations:
            print(f"AUDIT violation=forbidden token={token}")
        for token in missing:
            print(f"AUDIT violation=missing token={token}")
        print(f"AUDIT phase={args.phase} result=FAIL violations={len(violations)} missing={len(missing)}")
        return 1

    print(f"AUDIT phase={args.phase} result=PASS map={map_path.name} bytes={len(text)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
