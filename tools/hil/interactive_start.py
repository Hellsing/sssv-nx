#!/usr/bin/env python3
"""Separately identified interactive title-START hardware mode.

Reuses the existing production launcher validation, exclusive device lock,
nxlink runner, guarded screenshot path, bounded input injection and input
cleanup. Unlike the passive production observer, this mode waits for the
source-backed START-ready scene marker (state 3, controller connected,
D_8029A00C == 0, D_8029A020 == 0, clean pad) and issues exactly one PLUS tap,
then records the causal transition evidence, framebuffer readback evidence and
the first post-transition overlay-2 scene.

The passive production_run.py path remains unchanged (input_plan=None, no
input). No console reboot/restore is performed here; use the existing
non-restarting netloader restore after the run.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import observe_production as op  # noqa: E402
import observe_trademark as trademark  # noqa: E402
import production_run as pr  # noqa: E402

START_BUTTON_BIT = 0x1000
_FB_SYNC_RE = re.compile(r"^SSSV_NATIVE_FB_SYNC\s+(ok|fail)\b(.*)\r?$")
_FB_SYNC_OK_RE = re.compile(
    r"^source=(\S+)\s+src=(\d+)x(\d+)\s+nonzero=(\d+)\s+fnv=([0-9A-Fa-f]+)")


def is_start_ready_scene(rec: dict) -> bool:
    """Source-backed title START window minus the button being pressed.

    Mirrors overlay1_6384F0.c lines 1514-1517 and the PRESS START draw window:
    gIntroSceneState == 3, D_8029A00C == 0, D_8029A020 == 0, connected
    controller, no button already held, and the exact PRESS START branch drawn.
    """
    return (rec.get("src") == 1 and rec.get("state") == 3 and
            rec.get("overlay_state") == 1 and rec.get("ctrl") == 1 and
            rec.get("spin") == 0 and rec.get("start_ready") == 1 and
            rec.get("guard00c") == 0 and rec.get("guard020") == 0 and
            rec.get("pad") == 0 and rec.get("pwin") == 1 and
            rec.get("pdrawn") == 1 and rec.get("tcnt", 1800) < 1800 and
            rec.get("transition_pending", 0) == 0)


def _first_terminal_line(lines: list[str]):
    for line in lines:
        if line.startswith(op.TERMINAL_PREFIXES):
            return line.rstrip("\r")
    return None


class InteractiveStartObserver:
    """run_nxlink conditional callback with one source-backed START tap."""

    def __init__(self, run_id: str, stdout_path, run_dir, timeout_s: int = 150,
                 max_capture_timeout_s: float = 5.0):
        self.run_id = run_id
        self.stdout_path = Path(stdout_path)
        self.run_dir = Path(run_dir)
        self.timeout_s = int(timeout_s)
        self.max_capture_timeout_s = float(max_capture_timeout_s)
        self._processed_scene_line = -1
        self._fb_sync_ok_lines: set[int] = set()
        self._fb_sync_fail_lines: set[int] = set()
        self.record = {
            "runId": run_id,
            "mode": "interactive-start",
            "inputPlan": None,
            "inputTapped": False,
            "inputSent": None,
            "inputTapError": None,
            "events": {
                "ready": None,
                "startBitSeen": None,
                "transitionEntered": None,
                "transitionPending": None,
                "overlay2AfterTransition": None,
            },
            "fbSyncOk": [],
            "fbSyncFail": [],
            "postStartCapture": None,
            "sceneAnomalies": [],
            "finalLogIdentityValid": False,
            "finalTerminationLine": None,
            "finalSceneAnomalies": [],
            "finalSceneMalformed": False,
            "missingEvidence": [],
            "observerComplete": False,
        }

    def _write_record(self) -> None:
        try:
            self.run_dir.mkdir(parents=True, exist_ok=True)
            path = self.run_dir / "interactive.json"
            data = json.dumps(self.record, indent=2, sort_keys=True).encode("utf-8")
            tmp = path.with_name(path.name + ".tmp")
            tmp.write_bytes(data)
            os.replace(tmp, path)
        except (OSError, TypeError, ValueError) as exc:
            self.record["recordWriteError"] = f"{type(exc).__name__}: {exc}"

    def _fresh_text(self):
        try:
            return self.stdout_path.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            self.record["freshLogReadError"] = f"{type(exc).__name__}: {exc}"
            return None

    @staticmethod
    def _scene_event(rec: dict, elapsed_ms) -> dict:
        return {
            "utc": trademark.utc_now(),
            "elapsedMs": round(float(elapsed_ms), 2),
            "frame": rec.get("frame"),
            "seq": rec.get("seq"),
            "line": rec.get("line"),
            "scene": dict(rec),
        }

    def _trigger_start(self, client, rec: dict, elapsed_ms) -> None:
        # Set the one-shot guard before any I/O so a failure cannot retry.
        self.record["inputTapped"] = True
        self.record["events"]["ready"] = self._scene_event(rec, elapsed_ms)
        request_utc = trademark.utc_now()
        started = time.monotonic()
        try:
            response = client.tap(["PLUS"], 100)
            elapsed = round(
                float(elapsed_ms) + (time.monotonic() - started) * 1000.0, 2)
            ok = isinstance(response, dict) and response.get("ok") is not False
            self.record["inputSent"] = {
                "buttons": ["PLUS"],
                "durationMs": 100,
                "ok": bool(ok),
                "response": response,
                "requestUtc": request_utc,
                "elapsedMs": elapsed,
            }
            if not ok:
                self.record["inputTapError"] = "tap response not ok"
        except Exception as exc:  # HIL error is recorded, never retried
            elapsed = round(
                float(elapsed_ms) + (time.monotonic() - started) * 1000.0, 2)
            self.record["inputSent"] = {
                "buttons": ["PLUS"],
                "durationMs": 100,
                "ok": False,
                "requestUtc": request_utc,
                "elapsedMs": elapsed,
            }
            self.record["inputTapError"] = f"{type(exc).__name__}: {exc}"
        self._write_record()

    def _capture_post_start(self, client, elapsed_ms: int) -> None:
        stage = {"name": "post_start", "outcome": None, "capture": None,
                 "captureError": None}
        remaining_s = max(0.0, (self.timeout_s * 1000.0 - float(elapsed_ms)) / 1000.0)
        if remaining_s <= 1.75 + 0.25:
            stage["outcome"] = "timed-out-before-request"
            self.record["postStartCapture"] = stage
            self._write_record()
            return
        old_timeout = getattr(client, "timeout", None)
        has_old = hasattr(client, "timeout")
        short = min(self.max_capture_timeout_s,
                    max(0.25, remaining_s - 1.75))
        if isinstance(old_timeout, (int, float)) and old_timeout > 0:
            short = min(float(short), float(old_timeout))
        try:
            client.timeout = min(5.0, max(0.05, float(short)))
            result = client.save_screenshot(
                run_dir=self.run_dir, label="post_start", force=False)
            capture = dict(result) if isinstance(result, dict) else {
                "result": str(result)}
            path = Path(capture.get("path", ""))
            verified = True
            try:
                resolved = path.resolve()
                if not resolved.is_relative_to(self.run_dir.resolve()):
                    capture["localReadError"] = "path outside observer run_dir"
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
            stage["capture"] = capture
            stage["outcome"] = "captured" if verified else "capture-unverified"
        except Exception as exc:
            message = str(exc)
            stage["captureError"] = f"{type(exc).__name__}: {message}"
            stage["guardRefused"] = "refusing screenshot" in message
            stage["outcome"] = ("guard-refused" if stage["guardRefused"]
                                else "capture-error")
        finally:
            if has_old and old_timeout is not None:
                try:
                    client.timeout = old_timeout
                except Exception:
                    pass
        self.record["postStartCapture"] = stage
        self._write_record()

    def _parse_fb_sync(self, lines: list[str], start: int) -> None:
        for index in range(start, len(lines)):
            raw = lines[index].rstrip("\r")
            match = _FB_SYNC_RE.match(raw)
            if not match:
                continue
            kind, rest = match.group(1), match.group(2).strip()
            if kind == "ok":
                if index in self._fb_sync_ok_lines:
                    continue
                self._fb_sync_ok_lines.add(index)
                parsed = _FB_SYNC_OK_RE.match(rest)
                entry = {"line": raw, "lineIndex": index}
                if parsed:
                    entry.update({
                        "source": parsed.group(1),
                        "width": int(parsed.group(2)),
                        "height": int(parsed.group(3)),
                        "nonzero": int(parsed.group(4)),
                        "fnv": parsed.group(5),
                    })
                else:
                    entry["nonzero"] = 0
                self.record["fbSyncOk"].append(entry)
            else:
                if index in self._fb_sync_fail_lines:
                    continue
                self._fb_sync_fail_lines.add(index)
                self.record["fbSyncFail"].append({
                    "line": raw, "lineIndex": index,
                    "reason": rest,
                })

    def observe(self, client, text: str, elapsed_ms, marker_seen):
        if not marker_seen:
            return False
        lines = op._complete_lines(text)
        start = op._tail_after_run_id(lines, self.run_id)
        if start is None:
            return False
        self._parse_fb_sync(lines, start)
        terminal = _first_terminal_line(lines[start:])
        if terminal is not None and not self.record["inputTapped"]:
            self.record["terminatedBeforeInput"] = terminal
            self._write_record()
            return False
        records, anomalies, malformed = op._scene_stream(lines, start)
        if self.record["sceneAnomalies"] != [
                {"lineIndex": index, "kind": kind}
                for index, kind in anomalies]:
            self.record["sceneAnomalies"] = [
                {"lineIndex": index, "kind": kind}
                for index, kind in anomalies]
        if malformed:
            self.record["sceneMalformed"] = True
        events = self.record["events"]
        acted = False
        for rec in records:
            if rec["line_index"] <= self._processed_scene_line:
                continue
            self._processed_scene_line = rec["line_index"]
            if (not self.record["inputTapped"] and
                    is_start_ready_scene(rec)):
                self._trigger_start(client, rec, elapsed_ms)
                acted = True
            sent = self.record.get("inputSent") or {}
            if not (self.record["inputTapped"] and sent.get("ok")):
                continue
            if (events["startBitSeen"] is None and rec.get("src") == 1 and
                    (rec.get("pad", 0) & START_BUTTON_BIT) != 0):
                events["startBitSeen"] = self._scene_event(rec, elapsed_ms)
                acted = True
            if (events["transitionEntered"] is None and
                    rec.get("src") == 1 and rec.get("state") == 10):
                events["transitionEntered"] = self._scene_event(rec, elapsed_ms)
                acted = True
            if (events["transitionPending"] is None and
                    rec.get("src") == 1 and rec.get("state") == 10 and
                    rec.get("transition_pending") == 1):
                events["transitionPending"] = self._scene_event(rec, elapsed_ms)
                acted = True
            if (events["overlay2AfterTransition"] is None and
                    events["transitionPending"] is not None and
                    rec.get("src") == 2):
                events["overlay2AfterTransition"] = self._scene_event(
                    rec, elapsed_ms)
                acted = True
                if self.record["postStartCapture"] is None:
                    self._capture_post_start(client, elapsed_ms)
        if acted:
            self._write_record()
        return acted

    def __call__(self, client, text, elapsed_ms, marker_seen):
        return self.observe(client, text, elapsed_ms, marker_seen)

    def finalize(self):
        fresh = self._fresh_text()
        if fresh is None:
            missing = ["fresh-log-unavailable"]
            self.record["missingEvidence"] = missing
            self.record["observerComplete"] = False
            self._write_record()
            return self.record
        lines = op._complete_lines(fresh)
        start = op._tail_after_run_id(lines, self.run_id)
        self.record["finalLogIdentityValid"] = start is not None
        if start is not None:
            self.record["finalTerminationLine"] = _first_terminal_line(
                lines[start:])
            _, anomalies, malformed = op._scene_stream(lines, start)
            self.record["finalSceneAnomalies"] = [
                {"lineIndex": index, "kind": kind}
                for index, kind in anomalies]
            self.record["finalSceneMalformed"] = malformed
        else:
            self.record["finalTerminationLine"] = None
            self.record["finalSceneAnomalies"] = []
            self.record["finalSceneMalformed"] = False
        events = self.record["events"]
        sent = self.record.get("inputSent") or {}
        missing = []
        if events.get("ready") is None:
            missing.append("ready")
        if not (self.record.get("inputTapped") and sent.get("ok")):
            missing.append("input-sent")
        if self.record.get("inputTapError"):
            missing.append("input-tap-error")
        for name in ("startBitSeen", "transitionEntered",
                     "transitionPending", "overlay2AfterTransition"):
            if events.get(name) is None:
                missing.append(name)
        if not any(item.get("nonzero", 0) > 0
                   for item in self.record.get("fbSyncOk", [])):
            missing.append("fb-sync")
        if self.record.get("fbSyncFail"):
            missing.append("fb-sync-failure")
        if start is None:
            missing.append("log-identity")
        if self.record.get("finalSceneMalformed"):
            missing.append("scene-malformed")
        self.record["missingEvidence"] = missing
        self.record["observerComplete"] = (not missing)
        self._write_record()
        return self.record


def _atomic_write_json(path: Path, obj) -> None:
    data = json.dumps(obj, indent=2, sort_keys=True).encode("utf-8")
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def main(argv=None) -> int:
    args = pr.parse_args(argv)
    inputs = pr.validate_inputs(args)
    local_nro = inputs["local_nro"]
    expected = inputs["expected"]
    remote = inputs["remote"]
    log_path = inputs["log_path"]
    run_id = inputs["run_id"]
    run_dir = inputs["run_dir"]
    client = hil.SwitchClient()
    observer = InteractiveStartObserver(
        run_id, run_dir / "nxlink.stdout.log", run_dir,
        timeout_s=args.timeout)
    result = None
    error = None
    try:
        with hil.device_lock("nxlink-interactive-start"):
            try:
                result = nxr.run_nxlink(
                    client, local_nro=local_nro, remote_path=remote,
                    args=args.args, marker="", timeout_s=args.timeout,
                    log_path=log_path, expected_sha256=expected,
                    run_id=run_id, run_dir=run_dir, foreground="normal",
                    require_capture=False, wait_ready_s=0, ensure=False,
                    input_plan=None, conditional=observer,
                    post_capture=False, restore=False)
            finally:
                observer.finalize()
    except Exception as exc:  # report one run error, no second attempt
        error = f"{type(exc).__name__}: {exc}"
    sent = observer.record.get("inputSent") or {}
    input_tap_ok = bool(observer.record.get("inputTapped") and sent.get("ok"))
    inputs_cleared = bool(result and result.get("inputCleared"))
    observer_complete = bool(observer.record.get("observerComplete"))
    summary = {
        "runId": run_id,
        "mode": "interactive-start",
        "result": result,
        "error": error,
        "observer": observer.record,
        "inputTapCount": 1 if observer.record.get("inputTapped") else 0,
        "inputTapOk": input_tap_ok,
        "inputCleared": inputs_cleared,
        "inputPlanAbsent": True,
        "observerComplete": observer_complete,
    }
    try:
        run_dir.mkdir(parents=True, exist_ok=True)
        _atomic_write_json(run_dir / "interactive-summary.json", summary)
    except (OSError, TypeError, ValueError) as exc:
        summary["summaryWriteError"] = f"{type(exc).__name__}: {exc}"
    print(json.dumps(summary, indent=2, sort_keys=True))
    ok = (result is not None and result.get("verdict") == "PASS" and
          observer_complete and input_tap_ok and inputs_cleared)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
