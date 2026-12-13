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
import re
import sys

FORBIDDEN = (
    "recompiledfuncs",
    "recompiledpatches",
    "librecomp",
    "ultramodern",
    "n64modernruntime",
    "libultra_rom",
)

# Short names need boundaries. A bare substring match on "nvk" also matches
# deko3d's legitimate NvKind enum in dk::detail::MemBlock::getGpuAddrForImage, and
# a bare "rt64" matches any symbol ending in "port64". These patterns still catch
# the real artifacts (nvk_device.c, libnvk.so, /nvk/, librt64.a, rt64_*, plume_*).
FORBIDDEN_PATTERNS = (
    ("rt64", re.compile(r"librt64|(?<![a-z0-9])rt64(?![a-z0-9])")),
    ("plume", re.compile(r"(?<![a-z0-9])plume(?![a-z0-9])")),
    ("nvk", re.compile(r"libnvk|(?<![a-z0-9])nvk(?![a-z0-9])")),
)

REQUIRED = {
    "platform": (),
    "native-no-lus": (
        "libsssvnx_game.a",
        "thread6",
        "submit_graphics_task",
    ),
    "native": (
        "libsssvnx_game.a",
        "main_1050.c.obj",
        "thread6",
        "submit_graphics_task",
        "sssvnx_rom_segments",
        "sssvnx_game_assets",
        "libultraship",
        "fast3d",
        "deko3d",
    ),
}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--map", required=True, dest="map_path")
    parser.add_argument("--phase", choices=("platform", "native"), default="platform")
    parser.add_argument("--with-lus", choices=("0", "1"), default="1")
    args = parser.parse_args()
    key = args.phase if args.phase != "native" else ("native" if args.with_lus == "1" else "native-no-lus")

    map_path = pathlib.Path(args.map_path)
    if not map_path.is_file():
        print(f"AUDIT phase={args.phase} result=FAIL reason=missing-map path={map_path}")
        return 2

    text = map_path.read_text(encoding="utf-8", errors="replace")
    # ld maps echo the host path separators; normalize before matching.
    lowered = text.replace("\\", "/").lower()

    violations = sorted({token for token in FORBIDDEN if token in lowered})
    violations += sorted({label for label, pattern in FORBIDDEN_PATTERNS if pattern.search(lowered)})
    missing = [token for token in REQUIRED[key] if token.lower() not in lowered]

    if violations or missing:
        for token in violations:
            print(f"AUDIT violation=forbidden token={token}")
        for token in missing:
            print(f"AUDIT violation=missing token={token}")
        print(f"AUDIT phase={key} result=FAIL violations={len(violations)} missing={len(missing)}")
        return 1

    print(f"AUDIT phase={key} result=PASS map={map_path.name} bytes={len(text)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
