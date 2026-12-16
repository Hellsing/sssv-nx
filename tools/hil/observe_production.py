#!/usr/bin/env python3
"""Multi-stage in-window screenshot observer for production native builds.

Reuses the existing title/trademark trigger predicate and guarded screenshot
rules from observe_trademark.py, and runs only through the existing
nxlink_runner conditional callback under the exclusive device lock. It does not
add a new hardware-control path and never takes a post-exit/HOME screenshot.

Stages (all correlated to complete stdout lines after the unique RUN_ID line,
with no terminal marker present):
  * trademark      exact pre-existing frame 11..48 draws=1 rects=38 predicate
  * overlay2_intro progress elapsed 10..29 with game_frames>0 after the level-36
                    entry/return and overlay load=0, before overlay load=1
  * post_562       progress elapsed>=30 after earlier progress>=20, overlay
                    load=0 and level-36 return (post previously failing job 562
                    in the diagnostic session-35 timeline)
  * title_screen   at least 25 presented sprite frames (draws=1 rects>=50)
                    after overlay load=1 (title screen after the DMA intro)
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import time
from pathlib import Path

import observe_trademark as trademark

STAGES = ("trademark", "overlay2_intro", "post_562", "title_screen")

# Any of these lines ends the in-game observation window for every stage.
TERMINAL_PREFIXES = (
    "SSSV_NATIVE_FATAL",
    "SSSV_NATIVE_GFX_REPORT",
    "SSSV_NATIVE_GFX_TRANSLATE_FAIL",
    "SSSV_NATIVE_GAME failure",
    "SSSV_NATIVE_VERDICT",
    "SSSV_NATIVE_RESULT",
    "RESULT:",
    "APP_EXIT=",
    "SSSV_NATIVE_APP_EXIT",
    "SSSV_NATIVE_PRECHECK",
)

_PROGRESS_RE = re.compile(
    r"^SSSV_NATIVE_PROGRESS elapsed=(\d+) frames=(\d+) game_frames=(\d+)\r?$")
_OVERLAY_RE = re.compile(
    r"^SSSV_NATIVE_OVERLAY load=(\d+) state=([A-Za-z0-9_-]+) entry=(-?\d+)\r?$")
_LEVEL_RETURN_RE = re.compile(r"^SSSV_NATIVE_LEVEL return level=36(?:\s|$)")
_PRESENTED_RE = re.compile(
    r"^SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=(\d+) seq=(\d+) draws=(\d+) "
    r"rects=(\d+) arena_peak=(\d+)\r?$")


def _complete_lines(text: str) -> list[str]:
    return text.split("\n")[:-1]


def _strip_cr(line: str) -> str:
    return line.rstrip("\r")


def _tail_after_run_id(lines: list[str], run_id: str):
    ids = [(i, _strip_cr(s)) for i, s in enumerate(lines)
           if s.startswith("RUN_ID=")]
    if len(ids) != 1 or ids[0][1] != "RUN_ID=" + run_id:
        return None
    return ids[0][0] + 1


def _first_terminal_line(lines: list[str]):
    for line in lines:
        if line.startswith(TERMINAL_PREFIXES):
            return _strip_cr(line)
    return None


def _has_terminal_after_run_id(lines: list[str], start: int) -> str | None:
    return _first_terminal_line(lines[start:])


def _parse_progress(line: str):
    m = _PROGRESS_RE.fullmatch(line)
    if not m:
        return None
    return {"elapsed": int(m.group(1)), "frames": int(m.group(2)),
            "game_frames": int(m.group(3)), "line": _strip_cr(line)}


def _parse_overlay(line: str):
    m = _OVERLAY_RE.fullmatch(line)
    if not m:
        return None
    return {"load": int(m.group(1)), "state": m.group(2),
            "entry": int(m.group(3)), "line": _strip_cr(line)}


def _parse_presented(line: str):
    m = _PRESENTED_RE.fullmatch(line)
    if not m:
        return None
    return {"frame": int(m.group(1)), "seq": int(m.group(2)),
            "draws": int(m.group(3)), "rects": int(m.group(4)),
            "arena_peak": int(m.group(5)), "line": _strip_cr(line)}


def _has_overlay_load1_after_overlay0(lines: list[str]) -> str | None:
    overlay0_index = None
    for i, line in enumerate(lines):
        parsed = _parse_overlay(line)
        if parsed is None:
            continue
        if (overlay0_index is None and parsed["load"] == 0 and
                parsed["entry"] == 2):
            overlay0_index = i
        elif overlay0_index is not None and parsed["load"] == 1:
            return parsed["line"]
    return None


def detect_stages(text: str, run_id: str) -> dict:
    """Return every stage whose exact trigger currently matches complete text."""
    lines = _complete_lines(text)
    found = {}

    # Title/trademark stage: reusable exact predicate (already ignores partial
    # lines, requires unique RUN_ID, and rejects its stop prefixes).
    if trademark.eligible(text, run_id):
        start = _tail_after_run_id(lines, run_id)
        if start is not None and _has_terminal_after_run_id(lines, start) is None:
            last_idx = None
            for i in range(len(lines) - 1, -1, -1):
                if lines[i].startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "):
                    last_idx = i
                    break
            latest = trademark.latest_presented(text)
            if last_idx is not None and latest is not None:
                found["trademark"] = {
                    "triggerLine": latest["line"],
                    "triggerLineIndex": last_idx,
                    "triggerFrame": latest["frame"],
                    "triggerSeq": latest["seq"],
                    "triggerDraws": latest["draws"],
                    "triggerRects": latest["rects"],
                }

    start = _tail_after_run_id(lines, run_id)
    if start is None:
        return found
    if _has_terminal_after_run_id(lines, start) is not None:
        return found

    # Non-title stages share the post-RUN_ID tail only.
    tail_indices = list(range(start, len(lines)))

    overlay_lines = []
    level_return_indices = []
    progress_entries = []
    for i in tail_indices:
        line = lines[i]
        ov = _parse_overlay(line)
        if ov is not None:
            overlay_lines.append((i, ov))
        if _LEVEL_RETURN_RE.match(line):
            level_return_indices.append(i)
        pr = _parse_progress(line)
        if pr is not None:
            progress_entries.append((i, pr))

    overlay0 = next(((i, ov) for i, ov in overlay_lines
                     if ov["load"] == 0 and ov["entry"] == 2), None)
    # Production boot logs an early overlay1 (title/copyright) load=1 before
    # the level-36 overlay0 load=0; only the load=1 that occurs after overlay0
    # is the post-intro transition back to overlay1.
    overlay1_after = next(
        ((i, ov) for i, ov in overlay_lines
         if ov["load"] == 1 and overlay0 is not None and i > overlay0[0]),
        None)
    level_return = next((i for i in level_return_indices
                         if overlay0 is not None and i > overlay0[0]), None)

    if (overlay0 is not None and level_return is not None and
            overlay1_after is None):
        for i, pr in progress_entries:
            if (i > level_return and 10 <= pr["elapsed"] < 30 and
                    pr["game_frames"] > 0):
                found["overlay2_intro"] = {
                    "triggerLine": pr["line"],
                    "triggerLineIndex": i,
                    "triggerProgress": pr,
                    "overlayLoadLine": overlay0[1]["line"],
                    "levelReturnLine": _strip_cr(lines[level_return]),
                    "levelReturnLineIndex": level_return,
                }
                break

    if overlay0 is not None and level_return is not None:
        seen20_prior = False
        for i, pr in progress_entries:
            if i <= level_return or pr["elapsed"] < 20:
                continue
            if pr["elapsed"] < 30:
                seen20_prior = True
                continue
            if (seen20_prior and pr["elapsed"] >= 30 and
                    pr["game_frames"] > 0):
                found["post_562"] = {
                    "triggerLine": pr["line"],
                    "triggerLineIndex": i,
                    "triggerProgress": pr,
                    "overlayLoadLine": overlay0[1]["line"],
                    "levelReturnLine": _strip_cr(lines[level_return]),
                    "overlayLoad1Seen": overlay1_after is not None,
                }
                break

    if overlay0 is not None and level_return is not None and overlay1_after is not None:
        post = []
        for i in tail_indices:
            if i <= overlay1_after[0]:
                continue
            parsed = _parse_presented(lines[i])
            if parsed is not None and parsed["draws"] == 1 and parsed["rects"] >= 50:
                post.append((i, parsed))
        if len(post) >= 25:
            i, parsed = post[-1]
            found["title_screen"] = {
                "triggerLine": parsed["line"],
                "triggerLineIndex": i,
                "triggerFrame": parsed["frame"],
                "triggerSeq": parsed["seq"],
                "triggerDraws": parsed["draws"],
                "triggerRects": parsed["rects"],
                "postLoad1SpriteFrames": len(post),
                "overlayLoadLine": overlay1_after[1]["line"],
                "overlayLoadLineIndex": overlay1_after[0],
            }
    return found


class ProductionObserver:
    """run_nxlink conditional callback with bounded per-stage captures."""

    def __init__(self, run_id: str, stdout_path, run_dir,
                 timeout_s: int = 90, max_capture_timeout_s: float = 5.0,
                 stages=STAGES):
        self.run_id = run_id
        self.stdout_path = Path(stdout_path)
        self.run_dir = Path(run_dir)
        self.timeout_s = int(timeout_s)
        self.max_capture_timeout_s = float(max_capture_timeout_s)
        self.stages = tuple(stages)
        self.record = {
            "runId": run_id,
            "stages": {
                name: {
                    "name": name,
                    "fired": False,
                    "outcome": "not-triggered",
                    "triggerUtc": None,
                    "triggerElapsedMs": None,
                    "triggerLine": None,
                    "triggerLineIndex": None,
                    "terminatedBeforeCapture": False,
                    "transitionedBeforeCapture": False,
                    "terminationLine": None,
                    "transitionLine": None,
                    "latestFrameBeforeRequest": None,
                    "requestUtc": None,
                    "requestElapsedMs": None,
                    "requestTimeoutS": None,
                    "returnUtc": None,
                    "returnElapsedMs": None,
                    "capture": None,
                    "captureError": None,
                    "guardRefused": False,
                }
                for name in self.stages
            },
            "finalTerminationLine": None,
        }

    def _write_record(self) -> None:
        try:
            self.run_dir.mkdir(parents=True, exist_ok=True)
            path = self.run_dir / "observer.json"
            data = json.dumps(self.record, indent=2, sort_keys=True).encode(
                "utf-8")
            tmp = path.with_name(path.name + ".tmp")
            tmp.write_bytes(data)
            os.replace(tmp, path)
        except (OSError, TypeError, ValueError) as exc:
            self.record["recordWriteError"] = f"{type(exc).__name__}: {exc}"

    def _fresh_text(self, fallback: str):
        try:
            return self.stdout_path.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            self.record["freshLogReadError"] = f"{type(exc).__name__}: {exc}"
            return None

    def __call__(self, client, text, elapsed_ms, marker_seen):
        return self.observe(client, text, elapsed_ms, marker_seen)

    def observe(self, client, text, elapsed_ms, marker_seen):
        if not marker_seen:
            return False
        if all(self.record["stages"][name]["fired"] for name in self.stages):
            return False
        detected = detect_stages(text, self.run_id)
        stage_name = next((name for name in self.stages
                           if name in detected and
                           not self.record["stages"][name]["fired"]), None)
        if stage_name is None:
            return False
        stage = self.record["stages"][stage_name]
        # One-shot flag is set before any I/O, including failing I/O.
        stage["fired"] = True
        trigger_mono = time.monotonic()
        trigger_utc = trademark.utc_now()
        trigger = dict(detected[stage_name])
        stage.update({
            "triggerUtc": trigger_utc,
            "triggerElapsedMs": round(float(elapsed_ms), 2),
            "triggerLine": trigger.pop("triggerLine", None),
            "triggerLineIndex": trigger.pop("triggerLineIndex", None),
        })
        # Keep stage-specific trigger details from detect_stages.
        for key, value in trigger.items():
            stage[key] = value
        self._write_record()

        fresh = self._fresh_text(text)
        if fresh is None:
            stage.update({
                "outcome": "fresh-log-unavailable",
                "freshLogUnavailable": True,
            })
            self._write_record()
            return True
        fresh_lines = _complete_lines(fresh)
        fresh_start = _tail_after_run_id(fresh_lines, self.run_id)
        if stage_name == "trademark":
            term = trademark.termination_line(fresh)
            if term is None and fresh_start is not None:
                term = _has_terminal_after_run_id(fresh_lines, fresh_start)
            elif term is None:
                term = _first_terminal_line(fresh_lines)
            if term is not None:
                stage.update({
                    "outcome": "terminated-before-capture",
                    "terminatedBeforeCapture": True,
                    "terminationLine": term,
                    "latestFrameBeforeRequest": trademark.latest_presented(fresh),
                })
                self._write_record()
                return True
        else:
            term = None
            if fresh_start is not None:
                term = _has_terminal_after_run_id(fresh_lines, fresh_start)
            else:
                term = _first_terminal_line(fresh_lines)
            if term is not None:
                stage.update({
                    "outcome": "terminated-before-capture",
                    "terminatedBeforeCapture": True,
                    "terminationLine": term,
                    "latestFrameBeforeRequest": trademark.latest_presented(fresh),
                })
                self._write_record()
                return True
            if stage_name == "overlay2_intro":
                transition = _has_overlay_load1_after_overlay0(
                    fresh_lines[fresh_start:] if fresh_start is not None
                    else fresh_lines)
                if transition is not None:
                    stage.update({
                        "outcome": "transitioned-before-capture",
                        "transitionedBeforeCapture": True,
                        "transitionLine": transition,
                        "latestFrameBeforeRequest": trademark.latest_presented(fresh),
                    })
                    self._write_record()
                    return True

        latest = trademark.latest_presented(fresh)
        stage["latestFrameBeforeRequest"] = latest
        remaining_s = max(0.0,
                          (self.timeout_s * 1000.0 - float(elapsed_ms)) / 1000.0)
        # save_screenshot(force=False) first runs a bounded UDP discovery guard
        # probe (up to 1.5 s) before the HTTP capture. Fail closed if that
        # probe plus a minimal HTTP request cannot fit in the remaining run
        # budget.
        probe_budget_s = 1.5
        if remaining_s <= probe_budget_s + 0.25:
            stage.update({
                "outcome": "timed-out-before-request",
                "requestTimeoutS": None,
            })
            self._write_record()
            return True
        old_timeout = getattr(client, "timeout", None)
        has_old = hasattr(client, "timeout")
        short = min(self.max_capture_timeout_s,
                    max(0.25, remaining_s - probe_budget_s - 0.25))
        if isinstance(old_timeout, (int, float)) and old_timeout > 0:
            short = min(float(short), float(old_timeout))
        request_timeout = round(max(0.05, short), 3)
        request_utc = trademark.utc_now()
        request_mono = time.monotonic()
        stage.update({
            "requestUtc": request_utc,
            "requestElapsedMs": round(
                float(elapsed_ms) + (request_mono - trigger_mono) * 1000.0, 2),
            "requestTimeoutS": request_timeout,
        })
        try:
            client.timeout = request_timeout
            result = client.save_screenshot(
                run_dir=self.run_dir, label=stage_name, force=False)
            return_mono = time.monotonic()
            return_utc = trademark.utc_now()
            capture = dict(result) if isinstance(result, dict) else {
                "result": str(result)}
            path = Path(capture.get("path", ""))
            verified = True
            try:
                resolved = path.resolve()
                if not resolved.is_relative_to(self.run_dir.resolve()):
                    capture["localReadError"] = (
                        "path outside observer run_dir")
                    data = None
                else:
                    data = resolved.read_bytes()
            except OSError as exc:
                data = None
                capture["localReadError"] = f"{type(exc).__name__}: {exc}"
            if data is not None:
                actual_sha = hashlib.sha256(data).hexdigest().upper()
                claimed_sha = str(capture.get("sha256", "")).upper()
                if claimed_sha and claimed_sha != actual_sha:
                    capture["sha256Mismatch"] = {
                        "claimed": claimed_sha, "actual": actual_sha}
                    verified = False
                capture["sha256"] = actual_sha
                capture["bytes"] = len(data)
                dims = trademark.jpeg_dimensions(data)
                capture["width"], capture["height"] = (
                    dims if dims is not None else (None, None))
                if dims is None:
                    verified = False
            else:
                verified = False
            capture["localVerified"] = verified
            stage.update({
                "returnUtc": return_utc,
                "returnElapsedMs": round(
                    float(elapsed_ms) + (return_mono - trigger_mono) * 1000.0,
                    2),
                "capture": capture,
                "outcome": "captured" if verified else "capture-unverified",
            })
        except Exception as exc:  # expected local capture failure: keep runner alive
            return_utc = trademark.utc_now()
            return_mono = time.monotonic()
            message = str(exc)
            refused = "refusing screenshot" in message
            stage.update({
                "returnUtc": return_utc,
                "returnElapsedMs": round(
                    float(elapsed_ms) + (return_mono - trigger_mono) * 1000.0,
                    2),
                "captureError": f"{type(exc).__name__}: {message}",
                "guardRefused": refused,
                "outcome": "guard-refused" if refused else "capture-error",
            })
        finally:
            if has_old and isinstance(old_timeout, (int, float)):
                client.timeout = old_timeout
        self._write_record()
        return True

    def finalize(self):
        try:
            final = self.stdout_path.read_text(encoding="utf-8",
                                               errors="replace")
        except OSError as exc:
            self.record["finalLogReadError"] = f"{type(exc).__name__}: {exc}"
            self._write_record()
            return self.record
        self.record["finalTerminationLine"] = _first_terminal_line(
            _complete_lines(final))
        self._write_record()
        return self.record
