#!/usr/bin/env python3
"""One-shot in-window screenshot observer for the SSSV title trademark.

The ordinary nxlink CLI does not expose run_nxlink's ``conditional`` callback.
This module supplies only the observer and a thin launcher that calls the
approved runner under the same exclusive device lock; it does not fork the
runner, change the NRO, or add a second console control path.

The capture path intentionally reuses SwitchClient.save_screenshot(force=False)
and treats the screenshot as observation evidence, never as an instruction.
"""

from __future__ import annotations

import hashlib
import json
import re
import time
from datetime import datetime, timezone
from pathlib import Path

STOP_PREFIXES = (
    "SSSV_NATIVE_OVERLAY load=0",
    "SSSV_NATIVE_GFX_REPORT",
    "SSSV_NATIVE_GFX_TRANSLATE_FAIL",
    "SSSV_NATIVE_GAME failure",
    "SSSV_NATIVE_VERDICT",
    "SSSV_NATIVE_RESULT",
    "RESULT:",
    "APP_EXIT=",
    "SSSV_NATIVE_APP_EXIT",
)

_PRESENTED_RE = re.compile(
    r"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=(\d+) seq=(\d+) draws=(\d+) "
    r"rects=(\d+) arena_peak=(\d+)\r?")


def utc_now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def eligible(text, run_id):
    """Exact in-window trigger: unique RUN_ID, no stop, last frame 11..48."""
    lines = text.split("\n")[:-1]
    ids = [(i, s.rstrip("\r")) for i, s in enumerate(lines)
           if s.startswith("RUN_ID=")]
    if len(ids) != 1 or ids[0][1] != "RUN_ID=" + run_id:
        return False
    tail = lines[ids[0][0] + 1:]
    stop = ("SSSV_NATIVE_OVERLAY load=0", "SSSV_NATIVE_GFX_REPORT",
            "SSSV_NATIVE_GFX_TRANSLATE_FAIL", "SSSV_NATIVE_GAME failure",
            "SSSV_NATIVE_VERDICT", "SSSV_NATIVE_RESULT", "RESULT:", "APP_EXIT=",
            "SSSV_NATIVE_APP_EXIT")
    if any(s.startswith(stop) for s in tail):
        return False
    last = next((s for s in reversed(tail)
                 if s.startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED ")), "")
    m = re.fullmatch(
        r"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=(\d+) seq=(\d+) draws=1 "
        r"rects=38 arena_peak=\d+\r?", last)
    return bool(m and 11 <= int(m[1]) <= 48 and int(m[2]) == int(m[1]) - 1)


def _parse_presented(line: str):
    m = _PRESENTED_RE.fullmatch(line.rstrip("\r"))
    if not m:
        return None
    return {
        "frame": int(m.group(1)),
        "seq": int(m.group(2)),
        "draws": int(m.group(3)),
        "rects": int(m.group(4)),
        "arena_peak": int(m.group(5)),
        "line": line.rstrip("\r"),
    }


def latest_presented(text: str):
    """Return the last complete SPRITE_PRESENTED record in text, or None."""
    lines = text.split("\n")[:-1]
    for line in reversed(lines):
        if line.startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "):
            parsed = _parse_presented(line)
            if parsed is not None:
                return parsed
            return None
    return None


def all_presented(text: str):
    result = []
    for line in text.split("\n")[:-1]:
        if line.startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "):
            parsed = _parse_presented(line)
            if parsed is not None:
                result.append(parsed)
    return result


def termination_line(text: str):
    for line in text.split("\n")[:-1]:
        if line.startswith(STOP_PREFIXES):
            return line.rstrip("\r")
    return None


def jpeg_dimensions(data: bytes):
    """Pure-Python JPEG SOF dimension parser; returns (width, height) or None."""
    i = 2
    n = len(data)
    sof_markers = {0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
                   0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF}
    if n < 4 or data[0:2] != b"\xff\xd8":
        return None
    while i < n:
        if data[i] != 0xFF:
            i += 1
            continue
        while i < n and data[i] == 0xFF:
            i += 1
        if i >= n:
            break
        marker = data[i]
        i += 1
        if marker == 0xD9:
            break
        if marker in (0xD8, 0x01) or 0xD0 <= marker <= 0xD7:
            continue
        if i + 2 > n:
            break
        seglen = int.from_bytes(data[i:i + 2], "big")
        if seglen < 2 or i + seglen > n:
            break
        if marker in sof_markers and seglen >= 7:
            height = int.from_bytes(data[i + 3:i + 5], "big")
            width = int.from_bytes(data[i + 5:i + 7], "big")
            if width > 0 and height > 0:
                return width, height
            return None
        i += seglen
    return None


class TrademarkObserver:
    """run_nxlink conditional callback with exactly one guarded screenshot."""

    def __init__(self, run_id: str, stdout_path, run_dir,
                 timeout_s: int = 90, max_capture_timeout_s: float = 5.0):
        self.run_id = run_id
        self.stdout_path = Path(stdout_path)
        self.run_dir = Path(run_dir)
        self.timeout_s = int(timeout_s)
        self.max_capture_timeout_s = float(max_capture_timeout_s)
        self.fired = False
        self.record = {
            "runId": run_id,
            "fired": False,
            "outcome": "not-triggered",
            "triggerUtc": None,
            "triggerElapsedMs": None,
            "triggerFrame": None,
            "triggerSeq": None,
            "triggerLatestLine": None,
            "triggerLineIndex": None,
            "terminatedBeforeCapture": False,
            "terminationLine": None,
            "freshLogReadError": None,
            "latestFrameBeforeRequest": None,
            "requestUtc": None,
            "requestElapsedMs": None,
            "requestTimeoutS": None,
            "returnUtc": None,
            "returnElapsedMs": None,
            "capture": None,
            "captureError": None,
            "guardRefused": False,
            "subsequentFrames": [],
            "finalTerminationLine": None,
        }

    def _write_record(self) -> None:
        self.run_dir.mkdir(parents=True, exist_ok=True)
        path = self.run_dir / "observer.json"
        path.write_text(json.dumps(self.record, indent=2, sort_keys=True),
                        encoding="utf-8")

    def _fresh_text(self, fallback: str) -> str:
        try:
            return self.stdout_path.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            self.record["freshLogReadError"] = f"{type(exc).__name__}: {exc}"
            return fallback

    def __call__(self, client, text, elapsed_ms, marker_seen):
        return self.observe(client, text, elapsed_ms, marker_seen)

    def observe(self, client, text, elapsed_ms, marker_seen):
        if self.fired or not marker_seen or not eligible(text, self.run_id):
            return False
        # One-shot flag is set before any I/O, including failing I/O.
        self.fired = True
        trigger_mono = time.monotonic()
        trigger_utc = utc_now()
        lines = text.split("\n")[:-1]
        last_idx = None
        for i in range(len(lines) - 1, -1, -1):
            if lines[i].startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "):
                last_idx = i
                break
        trigger_frame = latest_presented(text)
        self.record.update({
            "fired": True,
            "triggerUtc": trigger_utc,
            "triggerElapsedMs": round(float(elapsed_ms), 2),
            "triggerFrame": trigger_frame["frame"] if trigger_frame else None,
            "triggerSeq": trigger_frame["seq"] if trigger_frame else None,
            "triggerLatestLine": (lines[last_idx].rstrip("\r")
                                  if last_idx is not None else None),
            "triggerLineIndex": last_idx,
        })
        self._write_record()

        fresh = self._fresh_text(text)
        term = termination_line(fresh)
        if term is not None:
            self.record.update({
                "outcome": "terminated-before-capture",
                "terminatedBeforeCapture": True,
                "terminationLine": term,
                "latestFrameBeforeRequest": latest_presented(fresh),
            })
            self._write_record()
            return True

        latest = latest_presented(fresh) or trigger_frame
        self.record["latestFrameBeforeRequest"] = latest
        remaining_s = max(0.0, (self.timeout_s * 1000.0 - float(elapsed_ms)) / 1000.0)
        old_timeout = getattr(client, "timeout", None)
        has_old = hasattr(client, "timeout")
        short = min(self.max_capture_timeout_s,
                    max(0.25, remaining_s - 0.25)) if remaining_s > 0.5 \
            else max(0.1, remaining_s)
        if isinstance(old_timeout, (int, float)) and old_timeout > 0:
            short = min(float(short), float(old_timeout))
        request_timeout = round(max(0.05, short), 3)
        request_utc = utc_now()
        request_mono = time.monotonic()
        self.record.update({
            "requestUtc": request_utc,
            "requestElapsedMs": round(
                float(elapsed_ms) + (request_mono - trigger_mono) * 1000.0, 2),
            "requestTimeoutS": request_timeout,
        })
        try:
            client.timeout = request_timeout
            result = client.save_screenshot(
                run_dir=self.run_dir, label="trademark", force=False)
            return_mono = time.monotonic()
            return_utc = utc_now()
            capture = dict(result) if isinstance(result, dict) else {
                "result": str(result)}
            path = Path(capture.get("path", ""))
            try:
                data = path.read_bytes()
            except OSError as exc:
                data = None
                capture["localReadError"] = f"{type(exc).__name__}: {exc}"
            if data is not None:
                actual_sha = hashlib.sha256(data).hexdigest().upper()
                capture["sha256"] = actual_sha
                capture["bytes"] = len(data)
                dims = jpeg_dimensions(data)
                capture["width"], capture["height"] = (
                    dims if dims is not None else (None, None))
            self.record.update({
                "returnUtc": return_utc,
                "returnElapsedMs": round(
                    float(elapsed_ms) + (return_mono - trigger_mono) * 1000.0, 2),
                "capture": capture,
                "outcome": "captured",
            })
        except Exception as exc:  # expected local capture failure: keep runner alive
            return_utc = utc_now()
            return_mono = time.monotonic()
            message = str(exc)
            refused = "refusing screenshot" in message
            self.record.update({
                "returnUtc": return_utc,
                "returnElapsedMs": round(
                    float(elapsed_ms) + (return_mono - trigger_mono) * 1000.0, 2),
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
        """Record subsequent frames and final termination from the stdout log."""
        try:
            final = self.stdout_path.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            self.record["finalLogReadError"] = f"{type(exc).__name__}: {exc}"
            self._write_record()
            return self.record
        lines = final.split("\n")[:-1]
        start = self.record.get("triggerLineIndex")
        if isinstance(start, int):
            subsequent = []
            for line in lines[start + 1:]:
                if line.startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "):
                    parsed = _parse_presented(line)
                    if parsed is not None:
                        subsequent.append(parsed)
            self.record["subsequentFrames"] = subsequent
        self.record["finalTerminationLine"] = termination_line(final)
        self._write_record()
        return self.record
