#!/usr/bin/env python3
"""Parser for the Session 53 read-only camera/starfield marker.

SSSV_NATIVE_STARFIELD_PRESENTED is emitted by the renderer owner only after
successful presentation. It is bounded to STARFIELD_MAX_LINES lines per run
and only for overlay2 levels 1..32 with the starfield dispatcher invoked.
This module is pure/read-only; it never talks to the console.
"""

from __future__ import annotations

import re

import observe_production as op

STARFIELD_PREFIX = "SSSV_NATIVE_STARFIELD_PRESENTED"
STARFIELD_MAX_LINES = 512

# (name, signed) in exact formatter order.
_FIELDS = (
    ("frame", 0), ("seq", 0), ("level", 0), ("src", 0),
    ("cmask", 0), ("camfull", 0), ("cambg", 1), ("camid", 1),
    ("cmode", 1), ("cammodeid", 1), ("camarea", 1), ("ccell", 1),
    ("careaidx", 1), ("careamode", 1), ("camtable", 0),
    ("starinit", 0), ("bgarg", 1), ("dispatch", 0), ("producer", 0),
    ("cand", 0), ("depthok", 0), ("ndcok", 0), ("phiok", 0),
    ("rectok", 0), ("boundok", 0), ("emitted", 0), ("rdepth", 0),
    ("rndc", 0), ("rphi", 0), ("rrect", 0), ("rbounds", 0),
)


def _compile() -> re.Pattern:
    parts = []
    for name, signed in _FIELDS:
        pattern = r"-?[0-9]+" if signed else r"[0-9]+"
        parts.append(rf"{name}=({pattern})")
    return re.compile("^" + re.escape(STARFIELD_PREFIX) + " " +
                      " ".join(parts) + r"\r?$")


_STARFIELD_RE = _compile()


def parse_starfield(line: str) -> dict | None:
    if not isinstance(line, str):
        return None
    raw = op._strip_cr(line)
    match = _STARFIELD_RE.fullmatch(raw)
    if not match:
        return None
    record = {"line": raw}
    for index, (name, _signed) in enumerate(_FIELDS):
        record[name] = int(match.group(index + 1))
    if record["frame"] < 1 or record["seq"] < 0:
        return None
    if record["src"] != 2 or record["level"] > 255:
        return None
    if record["cambg"] < 0 or record["cambg"] > 3:
        return None
    if record["bgarg"] < -1 or record["bgarg"] > 3:
        return None
    if record["camfull"] > 0xFFFF or record["camtable"] > 0xFFFF:
        return None
    if record["dispatch"] < 1:
        return None
    return record


def stream_starfield(lines: list[str], start: int,
                     max_lines: int = STARFIELD_MAX_LINES) -> dict:
    """Parse STARFIELD markers in complete lines[start:] with fail-closed checks."""
    records: list[dict] = []
    anomalies: list[tuple[int, str]] = []
    malformed = False
    last_frame = None
    last_seq = None
    for index in range(start, len(lines)):
        raw = op._strip_cr(lines[index])
        if not raw.startswith(STARFIELD_PREFIX):
            continue
        rec = parse_starfield(raw)
        if rec is None:
            malformed = True
            anomalies.append((index, "starfield-malformed"))
            continue
        if (last_frame is not None and
                (rec["frame"] <= last_frame or rec["seq"] <= last_seq)):
            anomalies.append((index, "starfield-stale-or-duplicate"))
            continue
        if len(records) >= max_lines:
            anomalies.append((index, "starfield-cap-exceeded"))
            continue
        last_frame = rec["frame"]
        last_seq = rec["seq"]
        rec["line_index"] = index
        records.append(rec)
    return {
        "records": records,
        "anomalies": anomalies,
        "malformed": malformed,
    }
