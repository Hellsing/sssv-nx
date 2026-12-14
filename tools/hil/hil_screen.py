"""Last-resort UI evidence for B01, which has no foreground/dialog endpoint.

Calibrated on local 1280x720 German HOME captures. Match separate static labels
and the animated focus outline, not the clock, account icon or adjacent games.
An unsupported layout, locale or transition must never authorize a tap.
"""

from __future__ import annotations

import hashlib

import hil_switch as hil


def _label(gray, box: tuple[int, int, int, int]) -> str:
    # Hash a thresholded 32x8 luminance mask, not the device JPEG. Small JPEG
    # differences disappear and the source captures stay in the local run tree.
    mask = gray.crop(box).resize((32, 8)).point(lambda level: 255 if level > 125 else 0)
    return hashlib.sha256(mask.tobytes()).hexdigest()[:16]


def _focused(gray, points: tuple[tuple[int, int], ...]) -> bool:
    return all(gray.getpixel(point) > 105 for point in points)


def _identify(gray) -> str:
    if gray.getextrema()[1] < 24:
        return "black"
    if (_label(gray, (130, 280, 340, 344)) == "2cfc585346c7e08d"  # sphaira
            and _focused(gray, ((100, 300), (200, 187), (220, 456), (369, 350)))):
        if (_label(gray, (160, 400, 310, 430)) == "efa8da6c2c77551f"  # Aktiver Titel
                and _label(gray, (820, 668, 1030, 702)) == "e333eff49d3ddc97"):  # X close
            return "active"
        if _label(gray, (1136, 669, 1222, 703)) == "acf8d15a89852a24":  # Starten
            return "home"
    if (_label(gray, (530, 290, 965, 358)) == "2269a08fb0890810"  # close software?
            and _label(gray, (335, 294, 465, 340)) == "c1063f34e686c2d3"  # sphaira
            and _focused(gray, ((640, 495), (800, 458), (970, 533), (1028, 491)))):
        return "dialog"  # right-hand "Beenden" focused
    if (_label(gray, (600, 75, 690, 155)) == "291ee38e27f1c7ee"  # error symbol
            and _label(gray, (285, 308, 602, 347)) == "a0b2803fb599d012"  # software closed
            and _label(gray, (605, 546, 680, 583)) == "fa5d232c123fb51f"  # OK
            and _focused(gray, ((459, 563), (820, 563), (654, 533), (640, 594)))):
        return "crash"
    if (_label(gray, (62, 29, 245, 80)) == "eecb4e466244bf7b"  # Homebrew
            and _label(gray, (910, 652, 1222, 702)) == "337d59d6291c9554"):
        return "sphaira"
    if (_label(gray, (735, 260, 906, 432)) == "8e9a047a4e900276"  # HOME symbol
            and _label(gray, (747, 620, 905, 681)) == "ea031365f053abfa"):  # A Start
        return "start"
    if (_label(gray, (555, 260, 726, 432)) == "8e9a047a4e900276"
            and _label(gray, (267, 592, 1015, 628)) == "f730dd7f9ba4a013"):
        return "guard"  # press the same button three times
    return "unknown"


def classify(shot: dict) -> str:
    try:
        from PIL import Image
    except ImportError as exc:
        raise hil.HilError("Pillow is required for the HOME/dialog fallback") from exc
    try:
        with Image.open(shot["path"]) as frame:
            if frame.size != (1280, 720):
                return "unknown"
            return _identify(frame.convert("L"))
    except (OSError, ValueError, Image.DecompressionBombError) as exc:
        raise hil.HilError("cannot decode the console frame") from exc
