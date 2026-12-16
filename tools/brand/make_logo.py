#!/usr/bin/env python3
"""Deterministic generator for the original sssv-nx logo assets.

Outputs (to --out-dir, default assets/logo/):
  * sssv-nx-logo.png  - 1024x320 RGBA badge with emblem and wordmark
  * sssv-nx-icon.jpg  - 256x256 RGB JPEG icon for the Switch home menu

The design is original project artwork: a navy badge, a geometric two-chevron
valley/space emblem and the lowercase project wordmark. It contains no
Nintendo marks and no game sprites or extracted artwork.
"""
from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

NAVY = (11, 18, 32, 255)
NAVY_DEEP = (8, 13, 24, 255)
BORDER = (30, 41, 59, 255)
TEAL = (45, 212, 191, 255)
TEAL_DARK = (15, 118, 110, 255)
CORAL = (251, 113, 133, 255)
WHITE = (248, 250, 252, 255)
MUTED = (148, 163, 184, 255)

SVG = """<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="320" viewBox="0 0 1024 320" role="img" aria-labelledby="title desc">
  <title id="title">sssv-nx logo</title>
  <desc id="desc">Original sssv-nx wordmark with a geometric two-chevron valley emblem.</desc>
  <rect x="4" y="4" width="1016" height="312" rx="44" fill="#0b1220" stroke="#1e293b" stroke-width="4"/>
  <rect x="72" y="72" width="176" height="176" rx="32" fill="#080d18" stroke="#0f766e" stroke-width="8"/>
  <polyline points="108,118 160,172 212,118" fill="none" stroke="#2dd4bf" stroke-width="22" stroke-linecap="round" stroke-linejoin="round"/>
  <polyline points="108,176 160,230 212,176" fill="none" stroke="#fb7185" stroke-width="22" stroke-linecap="round" stroke-linejoin="round"/>
  <circle cx="222" cy="96" r="9" fill="#f8fafc"/>
  <text x="300" y="166" fill="#f8fafc" font-family="DejaVu Sans, Arial, sans-serif" font-size="104" font-weight="700" letter-spacing="1">sssv-nx</text>
  <text x="304" y="224" fill="#2dd4bf" font-family="DejaVu Sans, Arial, sans-serif" font-size="27" font-weight="600" letter-spacing="5">SILICON VALLEY / SWITCH</text>
  <text x="304" y="268" fill="#94a3b8" font-family="DejaVu Sans, Arial, sans-serif" font-size="24">native source route</text>
</svg>
"""


def _font(size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.load_default(size=size)


def _draw_emblem(draw: ImageDraw.ImageDraw, ox: int, oy: int, scale: float) -> None:
    def p(x: float, y: float) -> tuple[int, int]:
        return (round(ox + x * scale), round(oy + y * scale))

    width = max(1, round(22 * scale))
    draw.rounded_rectangle(
        [p(72, 72), p(248, 248)],
        radius=round(32 * scale),
        fill=NAVY_DEEP,
        outline=TEAL_DARK,
        width=max(1, round(8 * scale)),
    )
    for points, color in (
        ([p(108, 118), p(160, 172), p(212, 118)], TEAL),
        ([p(108, 176), p(160, 230), p(212, 176)], CORAL),
    ):
        draw.line(points, fill=color, width=width, joint="curve")
        radius = width // 2
        for x, y in (points[0], points[-1]):
            draw.ellipse([x - radius, y - radius, x + radius, y + radius], fill=color)
    cx, cy = p(222, 96)
    r = max(1, round(9 * scale))
    draw.ellipse([cx - r, cy - r, cx + r, cy + r], fill=WHITE)


def render_logo(width: int = 1024, height: int = 320, ss: int = 4) -> Image.Image:
    img = Image.new("RGBA", (width * ss, height * ss), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    draw.rounded_rectangle(
        [4 * ss, 4 * ss, (width - 4) * ss, (height - 4) * ss],
        radius=44 * ss,
        fill=NAVY,
        outline=BORDER,
        width=4 * ss,
    )
    _draw_emblem(draw, 0, 0, ss)
    draw.text((300 * ss, 150 * ss), "sssv-nx", font=_font(104 * ss),
              fill=WHITE, anchor="lm")
    draw.text((304 * ss, 214 * ss), "SILICON VALLEY / SWITCH",
              font=_font(27 * ss), fill=TEAL, anchor="lm")
    draw.text((304 * ss, 258 * ss), "native source route",
              font=_font(24 * ss), fill=MUTED, anchor="lm")
    return img.resize((width, height), Image.Resampling.LANCZOS)


def render_icon(size: int = 256, ss: int = 4) -> Image.Image:
    img = Image.new("RGBA", (size * ss, size * ss), NAVY)
    draw = ImageDraw.Draw(img)
    # Slightly larger emblem, centred above the compact wordmark.
    scale = 0.88 * ss
    ox = round((size * ss - 176 * scale) / 2 - 72 * scale)
    oy = round(22 * ss - 72 * scale)
    _draw_emblem(draw, ox, oy, scale)
    draw.text((size * ss // 2, 224 * ss), "sssv-nx", font=_font(34 * ss),
              fill=WHITE, anchor="mm")
    flat = img.convert("RGB")
    return flat.resize((size, size), Image.Resampling.LANCZOS)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", default=str(Path(__file__).resolve().parents[2] / "assets" / "logo"))
    args = parser.parse_args(argv)
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    logo = render_logo()
    logo.save(out / "sssv-nx-logo.png", format="PNG", optimize=False)
    icon = render_icon()
    icon.save(out / "sssv-nx-icon.jpg", format="JPEG", quality=92, subsampling=0, optimize=False)
    (out / "sssv-nx-logo.svg").write_text(SVG, encoding="utf-8", newline="\n")
    print(f"wrote {out / 'sssv-nx-logo.svg'}")
    print(f"wrote {out / 'sssv-nx-logo.png'}")
    print(f"wrote {out / 'sssv-nx-icon.jpg'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
