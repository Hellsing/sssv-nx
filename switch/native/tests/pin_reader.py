"""Read dependency pins from switch/native/pins.cmake for tests and builders.

Tests and host builders verify the actual pinned checkout headers and sources,
so they must reuse the single authoritative pin values instead of embedding a
second copy that silently goes stale when pins.cmake advances.
"""

from __future__ import annotations

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def read_pin(name: str, repo: Path | None = None) -> str:
    root = Path(repo) if repo is not None else REPO
    text = (root / "switch" / "native" / "pins.cmake").read_text(
        encoding="utf-8")
    match = re.search(r'set\(' + re.escape(name) + r' "([0-9a-f]{40})"', text)
    if match is None:
        raise RuntimeError("%s missing from pins.cmake" % name)
    return match.group(1)


def sssv_pin(repo: Path | None = None) -> str:
    return read_pin("SSSVNX_SSSV_PIN", repo)


def lus_pin(repo: Path | None = None) -> str:
    return read_pin("SSSVNX_LUS_PIN", repo)
