#!/usr/bin/env python3
"""Parsers and source-backed predicates for the autonomous gameplay observer.

Reads the unchanged session-37 ``SSSV_NATIVE_SCENE_PRESENTED`` marker plus the
session-43 ``SSSV_NATIVE_SCENE_DETAIL_PRESENTED`` and
``SSSV_NATIVE_GAMEPLAY_PROGRESS`` markers. All three are emitted only after
the renderer presentation path returned success; nothing here reads console
save contents or inspects pixels for state identity.
"""

from __future__ import annotations

import re

import nxlink_runner as nxr
import observe_production as op

DETAIL_PREFIX = "SSSV_NATIVE_SCENE_DETAIL_PRESENTED"
PROGRESS_PREFIX = "SSSV_NATIVE_GAMEPLAY_PROGRESS"
SCENE_PREFIX = "SSSV_NATIVE_SCENE_PRESENTED"

_DETAIL_FIELDS = (
    ("frame", 0), ("seq", 0), ("src", 0), ("state", 0), ("overlay_state", 0),
    ("level", 0), ("loaded", 0), ("lready", 0), ("c0426", 0),
    ("overlay_id", 0), ("menu0", 0), ("mflow", 0), ("mscreen", 0),
    ("manim", 0), ("msub", 0), ("mchoice", 0), ("bank", 0), ("curlev", 0),
    ("animals", 0), ("pok", 0), ("pid", 0), ("pstate", 0), ("pmove", 0),
    ("pcan", 0), ("input_mode", 0), ("init", 0), ("progress", 0),
)
_PROGRESS_FIELDS = (
    ("frame", 0), ("seq", 0), ("level", 0), ("loaded", 0), ("menu0", 0),
    ("input_mode", 0), ("init", 0), ("lready", 0), ("progress", 0),
    ("animals", 0), ("pok", 0), ("pid", 0), ("px", 0), ("py", 0), ("pz", 0),
    ("phead", 0), ("phealth", 0), ("pmove", 0), ("pstate", 0), ("pcan", 0),
    ("pad", 0), ("ga", 0), ("gb", 0), ("glr", 0), ("gdp", 0), ("sx", 0),
    ("sy", 0), ("gtick", 0), ("tasks", 0), ("pow", 0),
)


def _compile(prefix: str, fields) -> re.Pattern:
    body = " ".join(f"{name}=(-?[0-9]+)" for name, _signed in fields)
    return re.compile("^" + re.escape(prefix) + " " + body + r"\r?$")


_DETAIL_RE = _compile(DETAIL_PREFIX, _DETAIL_FIELDS)
_PROGRESS_RE = _compile(PROGRESS_PREFIX, _PROGRESS_FIELDS)


def _parse(line: str, regex: re.Pattern, fields) -> dict | None:
    if not isinstance(line, str):
        return None
    raw = op._strip_cr(line)
    match = regex.fullmatch(raw)
    if not match:
        return None
    record = {"line": raw}
    for index, (name, _signed) in enumerate(fields):
        record[name] = int(match.group(index + 1))
    if record["frame"] < 1 or record["seq"] < 0:
        return None
    return record


def parse_detail(line: str) -> dict | None:
    return _parse(line, _DETAIL_RE, _DETAIL_FIELDS)


def parse_progress(line: str) -> dict | None:
    return _parse(line, _PROGRESS_RE, _PROGRESS_FIELDS)


def stream_gameplay(lines: list[str], start: int) -> dict:
    """Parse all three marker families from complete lines[start:].

    Existing scene parsing/anomaly rules are reused verbatim. Detail and
    progress records must be strictly increasing in both frame and seq;
    duplicates/stale records are anomalies and never evidence; malformed
    lines set ``malformed`` (fail closed in the observer).
    """
    scene_records, scene_anomalies, scene_malformed = op._scene_stream(
        lines, start)
    detail_records: list[dict] = []
    progress_records: list[dict] = []
    anomalies = list(scene_anomalies)
    malformed = bool(scene_malformed)
    last_detail_frame = None
    last_detail_seq = None
    last_progress_frame = None
    last_progress_seq = None
    for index in range(start, len(lines)):
        raw = op._strip_cr(lines[index])
        if raw.startswith(DETAIL_PREFIX):
            rec = parse_detail(raw)
            if rec is None:
                malformed = True
                anomalies.append((index, "detail-malformed"))
                continue
            if (last_detail_frame is not None and
                    (rec["frame"] <= last_detail_frame or
                     rec["seq"] <= last_detail_seq)):
                anomalies.append((index, "detail-stale-or-duplicate"))
                continue
            last_detail_frame = rec["frame"]
            last_detail_seq = rec["seq"]
            rec["line_index"] = index
            detail_records.append(rec)
        elif raw.startswith(PROGRESS_PREFIX):
            rec = parse_progress(raw)
            if rec is None:
                malformed = True
                anomalies.append((index, "progress-malformed"))
                continue
            if (last_progress_frame is not None and
                    (rec["frame"] <= last_progress_frame or
                     rec["seq"] <= last_progress_seq)):
                anomalies.append((index, "progress-stale-or-duplicate"))
                continue
            last_progress_frame = rec["frame"]
            last_progress_seq = rec["seq"]
            rec["line_index"] = index
            progress_records.append(rec)
    return {
        "scene": scene_records,
        "detail": detail_records,
        "progress": progress_records,
        "anomalies": anomalies,
        "malformed": malformed,
    }


def expected_save_path(save_id: str) -> str:
    validated = nxr.validate_save_id(save_id)
    return f"/switch/sssv-game/saves/{validated}/default.sav"


# ------------------------------------------------------------------ predicates

def is_bank_select(rec: dict) -> bool:
    """BANK SELECT screen with the safe default bank 0 and level 0 selected."""
    return (rec.get("src") == 2 and rec.get("overlay_state") == 2 and
            rec.get("menu0") == 1 and rec.get("mflow") == 0 and
            rec.get("mscreen") == 3 and rec.get("msub") == 0 and
            rec.get("bank") == 0 and rec.get("curlev") == 0)


def is_bank_menu_select(rec: dict) -> bool:
    """SELECT/COPY/DELETE submenu open with SELECT highlighted on bank 0."""
    return (rec.get("src") == 2 and rec.get("overlay_state") == 2 and
            rec.get("menu0") == 1 and rec.get("mflow") == 0 and
            rec.get("mscreen") == 3 and rec.get("msub") == 1 and
            rec.get("mchoice") == 0 and rec.get("bank") == 0 and
            rec.get("curlev") == 0)


def is_zone_select(rec: dict) -> bool:
    # mscreen=4 also appears for one transition frame while the bank
    # submenu is still open (msub=1); only the closed-submenu screen is the
    # actual zone-select menu.
    return (rec.get("src") == 2 and rec.get("overlay_state") == 2 and
            rec.get("menu0") == 1 and rec.get("mflow") == 0 and
            rec.get("mscreen") == 4 and rec.get("msub") == 0 and
            rec.get("mchoice") == 0 and rec.get("bank") == 0 and
            rec.get("curlev") == 0)


def is_mission_brief(rec: dict) -> bool:
    return (rec.get("src") == 2 and rec.get("overlay_state") == 2 and
            rec.get("menu0") == 1 and rec.get("mflow") == 0 and
            rec.get("mscreen") == 10 and rec.get("level") == 1 and
            rec.get("msub") == 0 and rec.get("mchoice") == 0 and
            rec.get("bank") == 0 and rec.get("curlev") == 0)


def is_inlevel_mission_brief(rec: dict) -> bool:
    """In-level Smashing Start mission brief (mscreen=40, menu0=1).

    overlay2_6A6500.c calls trigger_mission_brief_screen() when
    gLevelProgress has LEVEL_PROGRESS_FLAG_64; overlay2_7A0DA0.c sets
    unk18 (mscreen) = 40, unk0 (menu0) = 1 and returns to gameplay when
    START or A is pressed. This is a legitimate gameplay screen, not an
    unexpected return to the title/bank menus.
    """
    return (rec.get("src") == 2 and rec.get("overlay_state") == 2 and
            rec.get("menu0") == 1 and rec.get("mflow") == 0 and
            rec.get("mscreen") == 40 and rec.get("level") == 1 and
            rec.get("loaded") == 1 and rec.get("lready") == 1 and
            rec.get("pok") == 1 and rec.get("input_mode") == 0 and
            rec.get("init") == 0)


def is_gameplay_ready_detail(rec: dict) -> bool:
    return (rec.get("src") == 2 and rec.get("overlay_state") == 2 and
            rec.get("menu0") == 0 and rec.get("mflow") == 0 and
            rec.get("input_mode") == 0 and rec.get("init") == 0 and
            rec.get("level") == 1 and rec.get("loaded") == 1 and
            rec.get("lready") == 1 and rec.get("pok") == 1)


def is_gameplay_progress_ready(rec: dict) -> bool:
    return (rec.get("level") == 1 and rec.get("loaded") == 1 and
            rec.get("menu0") == 0 and rec.get("input_mode") == 0 and
            rec.get("init") == 0 and rec.get("lready") == 1 and
            rec.get("pok") == 1)


def progress_has_input(rec: dict) -> bool:
    return (rec.get("pad", 0) != 0 or rec.get("ga", 0) != 0 or
            rec.get("gb", 0) != 0 or rec.get("glr", 0) != 0 or
            rec.get("gdp", 0) != 0 or rec.get("sx", 0) != 0 or
            rec.get("sy", 0) != 0)


def progress_stick_response(rec: dict) -> bool:
    """Processed analog stick exceeded the game's +/-17 deadzone."""
    return abs(rec.get("sx", 0)) > 17 or abs(rec.get("sy", 0)) > 17


def progress_a_response(rec: dict) -> bool:
    return (rec.get("pad", 0) & 0x8000) != 0 or rec.get("ga", 0) != 0


def position_delta(ref: dict, rec: dict) -> dict:
    dx = rec["px"] - ref["px"]
    dy = rec["py"] - ref["py"]
    dz = rec["pz"] - ref["pz"]
    return {
        "dx": dx,
        "dy": dy,
        "dz": dz,
        "manhattan": abs(dx) + abs(dy) + abs(dz),
        "heading_abs": abs(rec["phead"] - ref["phead"]),
    }


def _later(ref: dict, records: list[dict]) -> list[dict]:
    return [r for r in records if r.get("frame", -1) > ref.get("frame", -1)]


def stick_response_observed(ref: dict, records: list[dict]) -> bool:
    for rec in _later(ref, records):
        if not progress_stick_response(rec):
            continue
        delta = position_delta(ref, rec)
        if (delta["manhattan"] > 0 or delta["heading_abs"] > 0 or
                rec.get("pstate") != ref.get("pstate") or
                rec.get("pmove") != ref.get("pmove")):
            return True
    return False


def a_response_observed(ref: dict, records: list[dict]) -> bool:
    pad_seen = False
    for rec in _later(ref, records):
        if (rec.get("pad", 0) & 0x8000) != 0:
            pad_seen = True
        if pad_seen and rec.get("ga", 0) != 0:
            return True
    return False


def summarize_response(ref: dict, records: list[dict]) -> dict:
    samples = [r for r in records
               if r.get("frame", -1) >= ref.get("frame", -1)]
    max_manhattan = 0
    max_heading = 0
    stick_seen = False
    a_pad_seen = False
    a_processed_seen = False
    b_processed_seen = False
    for rec in samples:
        delta = position_delta(ref, rec)
        max_manhattan = max(max_manhattan, delta["manhattan"])
        max_heading = max(max_heading, delta["heading_abs"])
        if progress_stick_response(rec):
            stick_seen = True
        if (rec.get("pad", 0) & 0x8000) != 0:
            a_pad_seen = True
        if rec.get("ga", 0) != 0:
            a_processed_seen = True
        if rec.get("gb", 0) != 0:
            b_processed_seen = True
    if samples:
        tick_advance = ((samples[-1]["gtick"] - ref["gtick"] + 32768)
                        & 0xFFFF) - 32768
    else:
        tick_advance = 0
    return {
        "sampleCount": len(samples),
        "maxManhattan": max_manhattan,
        "maxHeadingDelta": max_heading,
        "stickSeen": stick_seen,
        "aPadSeen": a_pad_seen,
        "aProcessedSeen": a_processed_seen,
        "bProcessedSeen": b_processed_seen,
        "tickAdvance": tick_advance,
    }
