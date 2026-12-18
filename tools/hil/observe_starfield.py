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
STARFIELD_MAX_ANOMALIES = 512

_UINT32_MAX = 0xFFFFFFFF
_INT32_MIN = -0x80000000
_INT32_MAX = 0x7FFFFFFF
_UINT64_MAX = 0xFFFFFFFFFFFFFFFF

# (name, type) in exact formatter order; type is "u32", "i32", or "u64".
_FIELDS = (
    ("frame", "u64"), ("seq", "u32"), ("level", "u32"), ("src", "u32"),
    ("cmask", "u32"), ("camfull", "u32"), ("cambg", "i32"), ("camid", "i32"),
    ("cmode", "i32"), ("cammodeid", "i32"), ("camarea", "i32"),
    ("ccell", "i32"), ("careaidx", "i32"), ("careamode", "i32"),
    ("camtable", "u32"), ("starinit", "u32"), ("bgarg", "i32"),
    ("dispatch", "u32"), ("producer", "u32"), ("cand", "u32"),
    ("depthok", "u32"), ("ndcok", "u32"), ("phiok", "u32"),
    ("rectok", "u32"), ("boundok", "u32"), ("emitted", "u32"),
    ("rdepth", "u32"), ("rndc", "u32"), ("rphi", "u32"),
    ("rrect", "u32"), ("rbounds", "u32"),
)


def _compile() -> re.Pattern:
    parts = []
    for name, kind in _FIELDS:
        if kind == "u64":
            pattern = r"[0-9]{1,20}"
        elif kind == "u32":
            pattern = r"[0-9]{1,10}"
        else:
            pattern = r"-?[0-9]{1,10}"
        parts.append(rf"{name}=({pattern})")
    return re.compile("^" + re.escape(STARFIELD_PREFIX) + " " +
                      " ".join(parts) + r"\r?$")


_STARFIELD_RE = _compile()


def _normalize_line(line: str | None) -> str | None:
    if not isinstance(line, str):
        return None
    if line.endswith("\n"):
        line = line[:-1]
    return op._strip_cr(line)


def parse_starfield(line: str) -> dict | None:
    raw = _normalize_line(line)
    if raw is None:
        return None
    match = _STARFIELD_RE.fullmatch(raw)
    if not match:
        return None
    record = {"line": raw}
    try:
        for index, (name, kind) in enumerate(_FIELDS):
            value = int(match.group(index + 1))
            if kind == "u64":
                if value < 0 or value > _UINT64_MAX:
                    return None
            elif kind == "u32":
                if value < 0 or value > _UINT32_MAX:
                    return None
            else:
                if value < _INT32_MIN or value > _INT32_MAX:
                    return None
            record[name] = value
    except ValueError:
        return None
    if record["frame"] < 1:
        return None
    if record["level"] < 1 or record["level"] > 32:
        return None
    if record["src"] != 2:
        return None
    if record["cmask"] > 0xFFFFFF:
        return None
    if record["camfull"] > 0xFFFF or record["camtable"] > 0xFFFF:
        return None
    if record["cambg"] < 0 or record["cambg"] > 3:
        return None
    if record["cambg"] != ((record["camfull"] & 0xC0) >> 6):
        return None
    if record["bgarg"] < 0 or record["bgarg"] > 3:
        return None
    if record["dispatch"] < 1:
        return None
    if (record["depthok"] + record["rdepth"] != record["cand"] or
            record["ndcok"] + record["rndc"] != record["depthok"] or
            record["phiok"] + record["rphi"] != record["ndcok"] or
            record["rectok"] + record["rrect"] != record["phiok"] or
            record["boundok"] + record["rbounds"] != record["rectok"] or
            record["emitted"] != record["boundok"]):
        return None
    return record


def stream_starfield(lines: list[str], start: int,
                     max_lines: int = STARFIELD_MAX_LINES) -> dict:
    """Parse STARFIELD markers in complete lines[start:] with fail-closed checks."""
    records: list[dict] = []
    anomalies: list[tuple[int, str]] = []
    anomalies_truncated = False
    malformed = False
    last_frame = None
    last_seq = None
    if not isinstance(max_lines, int) or max_lines < 0:
        max_lines = STARFIELD_MAX_LINES
    limit = min(max_lines, STARFIELD_MAX_LINES)

    def add_anomaly(index: int, code: str) -> None:
        nonlocal anomalies_truncated
        if len(anomalies) < STARFIELD_MAX_ANOMALIES:
            anomalies.append((index, code))
        else:
            anomalies_truncated = True

    for index in range(start, len(lines)):
        raw = _normalize_line(lines[index])
        if raw is None or not raw.startswith(STARFIELD_PREFIX):
            continue
        rec = parse_starfield(raw)
        if rec is None:
            malformed = True
            add_anomaly(index, "starfield-malformed")
            continue
        if (last_frame is not None and
                (rec["frame"] <= last_frame or rec["seq"] <= last_seq)):
            add_anomaly(index, "starfield-stale-or-duplicate")
            continue
        if len(records) >= limit:
            add_anomaly(index, "starfield-cap-exceeded")
            continue
        last_frame = rec["frame"]
        last_seq = rec["seq"]
        rec["line_index"] = index
        records.append(rec)
    return {
        "records": records,
        "anomalies": anomalies,
        "anomalies_truncated": anomalies_truncated,
        "malformed": malformed,
    }
