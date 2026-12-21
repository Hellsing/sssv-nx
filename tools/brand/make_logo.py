#!/usr/bin/env python3
"""Convert the maintainer-supplied square artwork to the Switch NRO icon.

The source image (assets/logo/sssv-nx-icon-source.jpg) is the 256x256 dog
portrait supplied by the project maintainer.  The output
(assets/logo/sssv-nx-icon.jpg) is the approved 256x256 baseline, three-component,
4:4:4 sRGB JPEG embedded in the NRO; it carries no alpha, EXIF or ICC metadata.

The normal NRO build embeds the checked-in output directly and does not invoke
this conversion tool.  Run it only to regenerate that approved JPEG from the
supplied source.
"""
from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image

REPO = Path(__file__).resolve().parents[2]
DEFAULT_SOURCE = REPO / "assets" / "logo" / "sssv-nx-icon-source.jpg"
DEFAULT_OUTPUT = REPO / "assets" / "logo" / "sssv-nx-icon.jpg"


def convert_icon(source: Path, output: Path) -> None:
    with Image.open(source) as image:
        if image.size != (256, 256):
            raise ValueError(
                f"icon source must be 256x256, got {image.size[0]}x{image.size[1]}")
        if image.mode != "RGB":
            raise ValueError(f"icon source must be RGB, got {image.mode}")
        rgb = image.convert("RGB")
    # Baseline JPEG, 4:4:4 chroma, no progressive scan and no extra metadata.
    rgb.save(output, format="JPEG", quality=95, subsampling=0,
             optimize=True, progressive=False)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args(argv)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    convert_icon(args.source, args.output)
    print(f"wrote {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
