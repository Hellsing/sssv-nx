#!/usr/bin/env python3
"""NXLink normal-mode launch observer (NOT the physical manual Sphaira launch).

Launches the canonical production NRO with no SSSV test arguments (the runner
only appends ``--run-id=``), verifies the native app reports normal mode with
no deadline/stall window, passively observes the authoritative presented scene
markers through the trademark, title screen and PRESS START, then holds the
documented Minus+ZR exit shortcut once (after a fresh guarded screenshot) and
requires a clean user-exit result and APP_EXIT=clean before the external host
timeout. The exclusive device lock, canonical path, SHA-256 identity and input
cleanup are owned by the HIL layer. This launcher does not restore Sphaira or
close a hung foreground app itself: after every run the operator must perform
the documented non-restarting restore (and close-app if failureRecoveryRequired
is true). Never restart the console (D-79).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import observe_production as op  # noqa: E402
import observe_trademark as trademark  # noqa: E402
import production_run as pr  # noqa: E402

EXIT_BUTTONS = ["MINUS", "ZR"]
EXIT_HOLD_MS = 1800  # 20 main-loop polls with frame hitch margin; under 2 s HIL cap
VERDICT_RE = re.compile(
    r"SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=[0-9]+ "
    r"game_frames=[0-9]+ dma=[0-9]+ rom=[0-9]+")


def _atomic_write_json(path: Path, obj) -> None:
    data = json.dumps(obj, indent=2, sort_keys=True).encode("utf-8")
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


class NormalLaunchObserver:
    """Conditional callback for one normal-mode launch and clean combo exit."""

    def __init__(self, run_id: str, stdout_path, run_dir, timeout_s: int = 150):
        self.run_id = run_id
        self.stdout_path = Path(stdout_path)
        self.run_dir = Path(run_dir)
        self.timeout_s = int(timeout_s)
        self._tapped = False
        self._processed_line = -1
        self.record = {
            "runId": run_id,
            "mode": "normal-launch",
            "inputPlan": None,
            "inputSent": None,
            "inputTapped": False,
            "inputTapError": None,
            "preTapCapture": None,
            "modeLine": None,
            "sceneEvents": {
                "trademark": None,
                "titleScreen": None,
                "pressStart": None,
            },
            "exitRequestLine": None,
            "verdictLine": None,
            "nativeResultLine": None,
            "resultLine": None,
            "appExitLine": None,
            "finalLogIdentityValid": False,
            "finalSceneAnomalies": [],
            "finalSceneMalformed": False,
            "missingEvidence": [],
            "observerComplete": False,
        }

    def _write_record(self) -> None:
        try:
            self.run_dir.mkdir(parents=True, exist_ok=True)
            path = self.run_dir / "normal-launch.json"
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
    def _find_line(lines, prefix):
        for index, raw in enumerate(lines):
            line = op._strip_cr(raw)
            if line.startswith(prefix):
                return index, line
        return None, None

    def _expected_mode_line(self) -> str:
        run_id = self.run_id if self.run_id else "unset"
        return ("SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 "
                "run_id=" + run_id)

    def observe(self, client, text: str, elapsed_ms, marker_seen):
        if not marker_seen:
            return False
        lines = op._complete_lines(text)
        start = op._tail_after_run_id(lines, self.run_id)
        if start is None:
            return False
        if op._first_terminal_line(lines[start:]) is not None:
            return False
        records, _anomalies, malformed = op._scene_stream(lines, start)
        if malformed:
            self.record["sceneMalformed"] = True
        acted = False
        mode_line = None
        for i in range(start, len(lines)):
            raw = op._strip_cr(lines[i])
            if raw.startswith("SSSV_NATIVE_MODE "):
                mode_line = raw
                break
        if mode_line is not None and self.record["modeLine"] != mode_line:
            self.record["modeLine"] = mode_line
            acted = True
        for rec in records:
            if rec["line_index"] <= self._processed_line:
                continue
            self._processed_line = rec["line_index"]
            event = {
                "triggerLine": rec["line"],
                "triggerLineIndex": rec["line_index"],
                "triggerFrame": rec["frame"],
                "triggerSeq": rec["seq"],
                "scene": dict(rec),
            }
            if (self.record["sceneEvents"]["trademark"] is None and
                    op._is_trademark_scene(rec)):
                self.record["sceneEvents"]["trademark"] = event
                acted = True
            if (self.record["sceneEvents"]["titleScreen"] is None and
                    op._is_title_scene(rec)):
                self.record["sceneEvents"]["titleScreen"] = event
                acted = True
            if (self.record["sceneEvents"]["pressStart"] is None and
                    op._is_press_start_drawn(rec)):
                self.record["sceneEvents"]["pressStart"] = event
                acted = True
        if (self.record["sceneEvents"]["pressStart"] is not None and
                not self._tapped and
                self.record["modeLine"] == self._expected_mode_line()):
            self._tapped = True
            request_utc = trademark.utc_now()
            try:
                # Screenshot-before-input is mandatory: capture through the
                # guarded HIL path and require the fresh capture record.
                capture = client.save_screenshot(
                    run_dir=self.run_dir, label="pre-exit-input", force=False)
                self.record["preTapCapture"] = capture
                hil.require_recent_capture()
                fresh = self._fresh_text()
                if fresh is not None:
                    fresh_lines = op._complete_lines(fresh)
                    fresh_start = op._tail_after_run_id(fresh_lines, self.run_id)
                    if (fresh_start is not None and
                            op._first_terminal_line(
                                fresh_lines[fresh_start:]) is not None):
                        raise RuntimeError("terminal line before exit tap")
                response = client.tap(EXIT_BUTTONS, EXIT_HOLD_MS)
                self.record["inputTapped"] = True
                ok = isinstance(response, dict) and response.get("ok") is True
                self.record["inputSent"] = {
                    "buttons": list(EXIT_BUTTONS),
                    "durationMs": EXIT_HOLD_MS,
                    "ok": bool(ok),
                    "response": response,
                    "requestUtc": request_utc,
                    "elapsedMs": round(float(elapsed_ms), 2),
                }
                if not ok:
                    self.record["inputTapError"] = "tap response not ok"
            except Exception as exc:
                self.record["inputSent"] = {
                    "buttons": list(EXIT_BUTTONS),
                    "durationMs": EXIT_HOLD_MS,
                    "ok": False,
                    "requestUtc": request_utc,
                    "elapsedMs": round(float(elapsed_ms), 2),
                }
                self.record["inputTapError"] = f"{type(exc).__name__}: {exc}"
            self._write_record()
            acted = True
        if acted:
            self._write_record()
        return acted

    def __call__(self, client, text, elapsed_ms, marker_seen):
        return self.observe(client, text, elapsed_ms, marker_seen)

    def finalize(self):
        # Every final evidence field is re-derived only from the fresh final
        # log; nothing observed from the live stream can survive on its own.
        self.record["finalLogIdentityValid"] = False
        self.record["modeLine"] = None
        self.record["exitRequestLine"] = None
        self.record["verdictLine"] = None
        self.record["nativeResultLine"] = None
        self.record["resultLine"] = None
        self.record["appExitLine"] = None
        self.record["finalSceneAnomalies"] = []
        self.record["finalSceneMalformed"] = False
        self.record["sceneEvents"] = {
            "trademark": None,
            "titleScreen": None,
            "pressStart": None,
        }
        fresh = self._fresh_text()
        missing = []
        if fresh is None:
            self.record["missingEvidence"] = ["fresh-log-unavailable"]
            self.record["observerComplete"] = False
            self._write_record()
            return self.record
        lines = op._complete_lines(fresh)
        start = op._tail_after_run_id(lines, self.run_id)
        self.record["finalLogIdentityValid"] = start is not None
        mode_ok = False
        if start is not None:
            records, anomalies, malformed = op._scene_stream(lines, start)
            self.record["finalSceneAnomalies"] = [
                {"lineIndex": index, "kind": kind}
                for index, kind in anomalies]
            self.record["finalSceneMalformed"] = malformed
            tail = [op._strip_cr(raw) for raw in lines[start:]]
            mode_lines = [raw for raw in tail if raw.startswith("SSSV_NATIVE_MODE ")]
            if mode_lines:
                self.record["modeLine"] = mode_lines[0]
            mode_ok = (len(mode_lines) == 1 and
                       mode_lines[0] == self._expected_mode_line())
            exit_lines = [raw for raw in tail
                          if raw.startswith("SSSV_NATIVE_EXIT_REQUEST ")]
            if exit_lines:
                self.record["exitRequestLine"] = exit_lines[0]
            verdict_lines = [raw for raw in tail
                             if raw.startswith("SSSV_NATIVE_VERDICT ")]
            if verdict_lines:
                self.record["verdictLine"] = verdict_lines[0]
            native_result_lines = [raw for raw in tail
                                   if raw.startswith("SSSV_NATIVE_RESULT ")]
            if native_result_lines:
                self.record["nativeResultLine"] = native_result_lines[0]
            result_lines = [raw for raw in tail if raw.startswith("RESULT: ")]
            if result_lines:
                self.record["resultLine"] = result_lines[0]
            app_exit_lines = [raw for raw in tail if raw.startswith("APP_EXIT=")]
            if app_exit_lines:
                self.record["appExitLine"] = app_exit_lines[0]
            # Re-derive scene events exclusively from the final fresh log.
            for rec in records:
                if (self.record["sceneEvents"]["trademark"] is None and
                        op._is_trademark_scene(rec)):
                    self.record["sceneEvents"]["trademark"] = op._scene_trigger(rec)
                if (self.record["sceneEvents"]["titleScreen"] is None and
                        op._is_title_scene(rec)):
                    self.record["sceneEvents"]["titleScreen"] = op._scene_trigger(rec)
                if (self.record["sceneEvents"]["pressStart"] is None and
                        op._is_press_start_drawn(rec)):
                    self.record["sceneEvents"]["pressStart"] = op._scene_trigger(rec)
        if start is None:
            missing.append("log-identity")
        if not mode_ok:
            missing.append("normal-mode-line")
        sent = self.record.get("inputSent") or {}
        if not (self.record.get("inputTapped") and sent.get("ok")):
            missing.append("exit-input-sent")
        if self.record.get("inputTapError"):
            missing.append("exit-input-error")
        for key in ("trademark", "titleScreen", "pressStart"):
            if not self.record["sceneEvents"].get(key):
                missing.append(key)
        exit_lines = [op._strip_cr(raw) for raw in lines[start:]] \
            if start is not None else []
        exit_lines = [raw for raw in exit_lines
                      if raw.startswith("SSSV_NATIVE_EXIT_REQUEST ")]
        if (len(exit_lines) != 1 or
                exit_lines[0] != "SSSV_NATIVE_EXIT_REQUEST reason=user-exit"):
            missing.append("user-exit-line")
        verdict_tail = [op._strip_cr(raw) for raw in lines[start:]] \
            if start is not None else []
        verdict_lines = [raw for raw in verdict_tail
                         if raw.startswith("SSSV_NATIVE_VERDICT ")]
        if (len(verdict_lines) != 1 or
                not VERDICT_RE.fullmatch(verdict_lines[0])):
            missing.append("verdict-pass-user-exit")
        native_result_lines = [raw for raw in verdict_tail
                               if raw.startswith("SSSV_NATIVE_RESULT ")]
        if (len(native_result_lines) != 1 or
                native_result_lines[0] != "SSSV_NATIVE_RESULT PASS"):
            missing.append("native-result-pass")
        if (self.record.get("resultLine") != "RESULT: PASS" or
                (start is not None and sum(
                    1 for raw in lines[start:]
                    if op._strip_cr(raw).startswith("RESULT: ")) != 1)):
            missing.append("result-pass")
        if (self.record.get("appExitLine") != "APP_EXIT=clean" or
                (start is not None and sum(
                    1 for raw in lines[start:]
                    if op._strip_cr(raw).startswith("APP_EXIT=")) != 1)):
            missing.append("app-exit-clean")
        if self.record.get("finalSceneMalformed"):
            missing.append("scene-malformed")
        self.record["missingEvidence"] = missing
        self.record["observerComplete"] = not missing
        self._write_record()
        return self.record


def parse_args(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--nro", required=True)
    parser.add_argument("--expected-sha256", required=True)
    parser.add_argument("--remote", default=pr.DEFAULT_REMOTE)
    parser.add_argument("--log-path", default=pr.DEFAULT_LOG_PATH)
    parser.add_argument("--timeout", type=int, default=150)
    parser.add_argument("--run-id", default="")
    return parser.parse_args(argv)


def main(argv=None) -> int:
    args = parse_args(argv)
    # Normal launch deliberately exposes no --args option; the nxlink runner
    # appends only the single validated --run-id identity marker.
    args.args = ""
    inputs = pr.validate_inputs(args, require_bounded=False)
    local_nro = inputs["local_nro"]
    expected = inputs["expected"]
    remote = inputs["remote"]
    log_path = inputs["log_path"]
    run_id = inputs["run_id"]
    run_dir = inputs["run_dir"]
    client = hil.SwitchClient()
    observer = NormalLaunchObserver(
        run_id, run_dir / "nxlink.stdout.log", run_dir,
        timeout_s=args.timeout)
    result = None
    error = None
    try:
        with hil.device_lock("nxlink-normal-launch"):
            try:
                result = nxr.run_nxlink(
                    client, local_nro=local_nro, remote_path=remote,
                    args="", marker="", timeout_s=args.timeout,
                    log_path=log_path, expected_sha256=expected,
                    run_id=run_id, run_dir=run_dir, foreground="normal",
                    require_capture=False, wait_ready_s=0, ensure=False,
                    input_plan=None, conditional=observer,
                    post_capture=False, restore=False, normal_mode=True)
            finally:
                observer.finalize()
    except Exception as exc:
        error = f"{type(exc).__name__}: {exc}"
    ok = (result is not None and result.get("verdict") == "PASS" and
          observer.record.get("observerComplete") is True)
    summary = {
        "runId": run_id,
        "mode": "normal-launch",
        "result": result,
        "error": error,
        "observer": observer.record,
        "observerComplete": observer.record.get("observerComplete") is True,
        "restorePerformed": False,
        "restoreRequired": True,
        "failureRecoveryRequired": not ok,
    }
    try:
        run_dir.mkdir(parents=True, exist_ok=True)
        _atomic_write_json(run_dir / "normal-launch-summary.json", summary)
    except (OSError, TypeError, ValueError) as exc:
        summary["summaryWriteError"] = f"{type(exc).__name__}: {exc}"
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
