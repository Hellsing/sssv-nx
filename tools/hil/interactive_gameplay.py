#!/usr/bin/env python3
"""Autonomous normal-mode gameplay observer for SSSV-NX (Session 43).

Launches the canonical production NRO with a strictly validated isolated
disposable save (``--save-id=m04-*``), waits for source-backed presented-scene
markers, takes a fresh guarded locally-verified screenshot before EVERY input,
navigates the original menus into Smashing Start (level 1), proves controller
input responses, observes at least five minutes of advancing in-level gameplay,
and exits only through the documented Minus+ZR chord.

All state predicates are derived from production markers emitted after
presentation (SCENE_PRESENTED / SCENE_DETAIL_PRESENTED / GAMEPLAY_PROGRESS).
The control-release wait is source-bounded (Smashing Start intro minimum
3441 ticks = 114.7 s; default 180 s gameplay window) and only classifies
player-not-controllable while frames/ticks keep advancing; a stopped
progress/log stream is failed promptly as a main-thread/output stall.
Live observations are metadata; finalize() re-derives all completion evidence
from the fresh final log and locally verifies every capture file. Failure
never retries an input and never restarts the console (D-79). Non-restarting
Sphaira/netloader restoration is a separate documented operator step.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import interactive_start as istart  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import observe_gameplay as og  # noqa: E402
import observe_production as op  # noqa: E402
import observe_trademark as trademark  # noqa: E402
import production_run as pr  # noqa: E402

START_BUTTON_BIT = 0x1000
A_BUTTON_BIT = 0x8000
START_TAP_MS = 100
MENU_TAP_MS = 150
ACTION_TAP_MS = 150
STICK_HOLD_MS = 1200
EXIT_BUTTONS = ["MINUS", "ZR"]
EXIT_HOLD_MS = 1800
DEFAULT_TIMEOUT_S = 600
DEFAULT_MIN_GAMEPLAY_S = 300.0
DEFAULT_BASELINE_S = 4.0
DEFAULT_SOAK_INTERVAL_S = 40.0
DEFAULT_ACTION_TIMEOUT_S = 15.0
MAX_CAPTURE_TIMEOUT_S = 5.0
# Smashing Start (level 1) fresh-save intro source bound (B1 §1.4):
# 3016 ticks (100.5 s at 30 Hz) of scripted delays/transitions to first
# unlock plus 425 ticks (14.2 s) of serial NPC slot7 synchronisation =
# 3441 ticks (114.7 s) minimum before unlock cmd 1177 (script stop is
# 3046 ticks / 101.5 s), before adding movement/camera/OSD waits
# (realistic 125-140 s). Wait 180 s of advancing gameplay before declaring
# player-not-controllable; a stopped progress/frame stream instead fails
# promptly as a stall after 12 s (~6x the 60-frame progress cadence).
CONTROL_RELEASE_SOURCE_MIN_TICKS = 3441
CONTROL_RELEASE_SOURCE_MIN_SECONDS = 114.7
DEFAULT_CONTROL_RELEASE_TIMEOUT_S = 180.0
DEFAULT_GAMEPLAY_STALL_TIMEOUT_S = 12.0

_TERMINAL_FAIL_PREFIXES = (
    "SSSV_NATIVE_FATAL",
    "SSSV_NATIVE_GFX_TRANSLATE_FAIL",
    "SSSV_NATIVE_GAME failure",
    "SSSV_NATIVE_LEVEL fail",
)
_SAVE_REPORT_RE = re.compile(
    r"^SSSV_NATIVE_SAVE_REPORT mode=isolated id=(\S+) reads=(\d+) "
    r"read_fail=(\d+) writes=(\d+) write_fail=(\d+) io_failed=(\d+) "
    r"path=(\S+)$")
_VERDICT_RE = re.compile(
    r"^SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=(\d+) "
    r"game_frames=(\d+) dma=0 rom=0$")
_PROGRESS_HEARTBEAT_RE = re.compile(
    r"^SSSV_NATIVE_PROGRESS elapsed=(-?[0-9]+) frames=([0-9]+) "
    r"game_frames=([0-9]+)\r?$")
_SOAK_PLAN = (
    ("soak_move_1", "move", (1.0, 1.0)),
    ("soak_action_1", "action", None),
    ("soak_move_2", "move", (-1.0, 1.0)),
    ("soak_action_2", "action", None),
    ("soak_move_3", "move", (1.0, -1.0)),
    ("soak_action_3", "action", None),
    ("soak_move_4", "move", (-1.0, -1.0)),
)


def _atomic_write_json(path: Path, obj) -> None:
    data = json.dumps(obj, indent=2, sort_keys=True).encode("utf-8")
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def _finite_float(value) -> bool:
    return (isinstance(value, (int, float)) and not isinstance(value, bool)
            and math.isfinite(float(value)))


def _result_elapsed_ms(result):
    """Return the runner elapsed time from the production result shape."""
    if not isinstance(result, dict):
        return None
    nxlink_result = result.get("nxlink")
    if isinstance(nxlink_result, dict):
        elapsed = nxlink_result.get("elapsedMs")
        if _finite_float(elapsed):
            return float(elapsed)
    elapsed = result.get("elapsedMs")
    if _finite_float(elapsed):
        return float(elapsed)
    return None


def default_save_id(run_id: str) -> str:
    """Derive a deterministic strict m04-* save id from the run id.

    The isolated-save id is capped at 36 chars (``m04-`` + 32 suffix chars).
    For long run ids keep a readable prefix and append a stable hash of the
    full id so distinct runs can never collapse onto the same disposable save
    folder.
    """
    raw = str(run_id or "gameplay")
    digest = hashlib.sha256(raw.encode("utf-8")).hexdigest()
    clean = re.sub(r"[^A-Za-z0-9._-]", "-", raw).lstrip("._-")
    if len(clean) > 32:
        clean = clean[:23].rstrip("._-") + "-" + digest[:8]
    suffix = re.sub(r"\.{2,}", "-", clean).rstrip("._-")
    if not suffix or not re.match(r"[A-Za-z0-9]", suffix[0]):
        suffix = "gameplay-" + digest[:8]
    if len(suffix) > 32:
        suffix = suffix[:32].rstrip("._-")
    candidate = "m04-" + suffix
    if (candidate.endswith(".") or ".." in candidate or len(suffix) > 32 or
            not re.match(r"[A-Za-z0-9]", suffix[:1] or "")):
        candidate = "m04-" + digest[:16]
    # Final fail-closed normalization; should always be valid above.
    try:
        nxr.validate_save_id(candidate)
    except nxr.NxlinkError:
        candidate = "m04-" + digest[:16]
        nxr.validate_save_id(candidate)
    return candidate


class GameplayObserver:
    """State-triggered normal-mode observer with fresh guarded captures."""

    def __init__(self, run_id: str, save_id: str, stdout_path, run_dir,
                 timeout_s: int = DEFAULT_TIMEOUT_S,
                 min_gameplay_s: float = DEFAULT_MIN_GAMEPLAY_S,
                 baseline_s: float = DEFAULT_BASELINE_S,
                 soak_interval_s: float = DEFAULT_SOAK_INTERVAL_S,
                 action_timeout_s: float = DEFAULT_ACTION_TIMEOUT_S,
                 max_capture_timeout_s: float = MAX_CAPTURE_TIMEOUT_S,
                 control_release_timeout_s: float = (
                     DEFAULT_CONTROL_RELEASE_TIMEOUT_S),
                 stall_timeout_s: float = DEFAULT_GAMEPLAY_STALL_TIMEOUT_S):
        self.run_id = run_id
        self.save_id = nxr.validate_save_id(save_id)
        self.expected_save_path = og.expected_save_path(self.save_id)
        self.stdout_path = Path(stdout_path)
        self.run_dir = Path(run_dir)
        self.timeout_s = int(timeout_s)
        self.min_gameplay_s = float(min_gameplay_s)
        self.baseline_s = float(baseline_s)
        self.soak_interval_s = float(soak_interval_s)
        self.action_timeout_s = float(action_timeout_s)
        self.max_capture_timeout_s = float(max_capture_timeout_s)
        if (not _finite_float(control_release_timeout_s) or
                not _finite_float(stall_timeout_s)):
            raise ValueError("observer timeouts must be finite and positive")
        self.control_release_timeout_s = float(control_release_timeout_s)
        self.stall_timeout_s = float(stall_timeout_s)
        if (self.control_release_timeout_s <= 0.0 or
                self.stall_timeout_s <= 0.0):
            raise ValueError("observer timeouts must be finite and positive")
        self.record = {
            "runId": run_id,
            "mode": "interactive-gameplay",
            "saveId": self.save_id,
            "expectedSavePath": self.expected_save_path,
            "inputPlan": None,
            "policy": {
                "modeLine": None,
                "saveLine": None,
                "saveWriteLine": None,
                "violations": [],
            },
            "events": {},
            "actions": [],
            "captures": [],
            "baseline": None,
            "gameplay": {
                "startElapsedMs": None,
                "exitRequestElapsedMs": None,
                "durationMs": None,
                "progressCount": 0,
                "firstProgress": None,
                "lastProgress": None,
                "baseline": None,
            },
            "saveReport": None,
            "exit": {
                "exitRequestLine": None,
                "verdictLine": None,
                "nativeResultLine": None,
                "resultLine": None,
                "appExitLine": None,
            },
            "fatal": None,
            "inputFailure": None,
            "failureClassification": None,
            "controlRelease": None,
            "stall": None,
            "sceneAnomalies": [],
            "sceneMalformed": False,
            "finalLogIdentityValid": False,
            "finalSceneAnomalies": [],
            "finalSceneMalformed": False,
            "missingEvidence": [],
            "observerComplete": False,
            "liveStallDetected": False,
        }
        self._lines = []
        self._stream = None
        self._text = ""
        self._action_in_progress = False
        self._games_started = False
        self._gameplay_start_elapsed = None
        self._baseline_complete = False
        self._baseline_reference = None
        self._gameplay_first_line_index = None
        self._baseline_last_input_line = -1
        self._baseline_clean_since_elapsed = None
        self._exit_sent = False
        self._exit_attempted = False
        self._exit_request_elapsed = None
        self._input_failure_elapsed = None
        self._soak_anchor_elapsed = None
        self._soak_index = 0
        self._last_progress_frame_seen = None
        self._last_new_progress_elapsed_ms = None
        self._last_log_text = None
        self._last_log_change_elapsed_ms = None
        self._last_heartbeat_line_index = None
        self._last_heartbeat_observed_elapsed_ms = None

    # ------------------------------------------------------------------ state
    def _write_record(self) -> None:
        try:
            self.run_dir.mkdir(parents=True, exist_ok=True)
            _atomic_write_json(self.run_dir / "gameplay.json", self.record)
        except (OSError, TypeError, ValueError) as exc:
            self.record["recordWriteError"] = f"{type(exc).__name__}: {exc}"

    def _fresh_text(self):
        try:
            return self.stdout_path.read_text(encoding="utf-8",
                                              errors="replace")
        except OSError as exc:
            self.record["freshLogReadError"] = f"{type(exc).__name__}: {exc}"
            return None

    @staticmethod
    def _lines_complete(text: str) -> list[str]:
        return op._complete_lines(text)

    def _identity_start(self, lines: list[str], run_id: str):
        return op._tail_after_run_id(lines, run_id)

    # --------------------------------------------------------------- parsing
    def _parse_stream(self, lines: list[str], start: int):
        return og.stream_gameplay(lines, start)

    def _derive_events(self, lines: list[str], start: int, stream: dict):
        scene = stream["scene"]
        detail = stream["detail"]
        progress = stream["progress"]
        events = {}
        ready = None
        for rec in scene:
            if istart.is_start_ready_scene(rec):
                ready = rec
                break
        if ready is not None:
            events["ready"] = {"line": ready["line"],
                               "line_index": ready["line_index"],
                               "frame": ready["frame"], "seq": ready["seq"],
                               "scene": ready}
        start_bit = None
        transition = None
        pending = None
        if ready is not None:
            for rec in scene:
                if rec["line_index"] <= ready["line_index"]:
                    continue
                if (start_bit is None and rec["src"] == 1 and
                        (rec.get("pad", 0) & START_BUTTON_BIT) != 0):
                    start_bit = rec
                if (start_bit is not None and transition is None and
                        rec["src"] == 1 and rec.get("state") == 10):
                    transition = rec
                if (transition is not None and pending is None and
                        rec["src"] == 1 and rec.get("state") == 10 and
                        rec.get("transition_pending") == 1):
                    pending = rec
                    break
        for name, rec in (("startBitSeen", start_bit),
                          ("transitionEntered", transition),
                          ("transitionPending", pending)):
            if rec is not None:
                events[name] = {"line": rec["line"],
                                "line_index": rec["line_index"],
                                "frame": rec["frame"], "seq": rec["seq"],
                                "scene": rec}
        overlay2_bank = next((r for r in detail if og.is_bank_select(r)), None)
        if overlay2_bank is not None:
            events["overlay2BankSelect"] = self._detail_event(overlay2_bank)
        bank_menu = next((r for r in detail
                          if og.is_bank_menu_select(r)), None)
        if bank_menu is not None:
            events["bankMenuSelect"] = self._detail_event(bank_menu)
        zone = next((r for r in detail if og.is_zone_select(r)), None)
        if zone is not None:
            events["zoneSelect"] = self._detail_event(zone)
        brief = next((r for r in detail if og.is_mission_brief(r)), None)
        if brief is not None:
            events["missionBrief"] = self._detail_event(brief)
        inlevel_brief = next((r for r in detail
                              if og.is_inlevel_mission_brief(r)), None)
        if inlevel_brief is not None:
            events["inlevelMissionBrief"] = self._detail_event(inlevel_brief)
        game_ready = next((r for r in detail
                           if og.is_gameplay_ready_detail(r)), None)
        if game_ready is not None:
            events["gameplayReady"] = self._detail_event(game_ready)
        # Once gameplay is ready, any later non-gameplay detail (including a
        # return to BANK SELECT) is an unexpected transition, even if it is a
        # valid menu screen. Pre-gameplay menu transitions (e.g. the mscreen=2
        # title->BANK SELECT frame and the mscreen=4 msub=1 loading frame)
        # are legitimate animation/loading states, not failures.
        unexpected = None
        if game_ready is not None:
            for rec in detail:
                if rec["line_index"] <= game_ready["line_index"]:
                    continue
                if not og.is_gameplay_ready_detail(rec):
                    if og.is_inlevel_mission_brief(rec):
                        continue
                    unexpected = self._detail_event(rec)
                    break
        if unexpected is not None:
            events["unexpectedMenu"] = unexpected
        first_progress = next((r for r in progress
                               if og.is_gameplay_progress_ready(r)), None)
        if first_progress is not None:
            events["firstProgress"] = self._detail_event(first_progress)
            events["lastProgress"] = self._detail_event(progress[-1])
        # Exit request line (not a terminal prefix in observe_production).
        exit_req = None
        for index in range(start, len(lines)):
            raw = op._strip_cr(lines[index])
            if raw.startswith("SSSV_NATIVE_EXIT_REQUEST "):
                exit_req = {"line": raw, "line_index": index}
                break
        if exit_req is not None:
            events["exitRequest"] = exit_req
        events["terminal"] = op._first_terminal_line(lines[start:])
        return events

    @staticmethod
    def _detail_event(rec: dict) -> dict:
        return {"line": rec["line"], "line_index": rec["line_index"],
                "frame": rec["frame"], "seq": rec["seq"], "record": dict(rec)}

    # --------------------------------------------------------------- captures
    def _verify_capture_file(self, capture: dict) -> bool:
        path = Path(capture.get("path", ""))
        try:
            resolved = path.resolve()
            if not resolved.is_relative_to(self.run_dir.resolve()):
                capture["localReadError"] = "path outside run_dir"
                return False
            data = resolved.read_bytes()
        except OSError as exc:
            capture["localReadError"] = f"{type(exc).__name__}: {exc}"
            return False
        actual = hashlib.sha256(data).hexdigest().upper()
        claimed = str(capture.get("sha256", "")).upper()
        if claimed and claimed != actual:
            capture["sha256Mismatch"] = {"claimed": claimed,
                                         "actual": actual}
            return False
        capture["sha256"] = actual
        capture["bytes"] = len(data)
        dims = trademark.jpeg_dimensions(data)
        capture["width"], capture["height"] = (
            dims if dims is not None else (None, None))
        return dims is not None

    def _capture(self, client, label: str, trigger: dict, verify_fn,
                 elapsed_ms) -> dict:
        capture = {
            "label": label,
            "outcome": "not-started",
            "triggerLine": trigger.get("line"),
            "triggerLineIndex": trigger.get("line_index"),
            "triggerFrame": trigger.get("frame"),
            "triggerSeq": trigger.get("seq"),
            "localVerified": False,
            "stateVerified": False,
            "requestUtc": trademark.utc_now(),
            "requestElapsedMs": round(float(elapsed_ms), 2),
            "sha256": None,
            "bytes": None,
            "path": None,
            "width": None,
            "height": None,
        }
        self.record["captures"].append(capture)
        remaining_ms = self.timeout_s * 1000.0 - float(elapsed_ms)
        # Guarded UDP probe (<=1.5s) plus HTTP plus post-capture recheck.
        if remaining_ms <= 3000.0:
            capture["outcome"] = "timed-out-before-request"
            return capture
        old_timeout = getattr(client, "timeout", None)
        has_old = hasattr(client, "timeout")
        short = min(self.max_capture_timeout_s,
                    max(0.25, (remaining_ms - 1750.0) / 1000.0))
        if isinstance(old_timeout, (int, float)) and old_timeout > 0:
            short = min(float(short), float(old_timeout))
        capture["requestTimeoutS"] = round(max(0.05, short), 3)
        try:
            client.timeout = capture["requestTimeoutS"]
            result = client.save_screenshot(
                run_dir=self.run_dir, label=label, force=False)
            raw = dict(result) if isinstance(result, dict) else {
                "result": str(result)}
            local_ok = self._verify_capture_file(raw)
            capture.update(raw)
            capture["localVerified"] = bool(local_ok)
            try:
                hil.require_recent_capture()
            except Exception as exc:
                capture["captureError"] = f"{type(exc).__name__}: {exc}"
                capture["guardRefused"] = True
                capture["outcome"] = "guard-refused"
                capture["stateVerified"] = False
                return capture
            # Post-capture state bracket from a fresh read of the live log.
            fresh = self._fresh_text()
            state_ok = False
            detail = None
            if fresh is not None:
                flines = self._lines_complete(fresh)
                fstart = self._identity_start(flines, self.run_id)
                if fstart is not None:
                    terminal = op._first_terminal_line(flines[fstart:])
                    fstream = self._parse_stream(flines, fstart)
                    if (terminal is None and not fstream["malformed"] and
                            not fstream["anomalies"]):
                        state_ok, detail = verify_fn(
                            flines, fstart, fstream, trigger)
                    elif terminal is not None:
                        detail = f"terminal:{terminal}"
                    elif fstream["malformed"]:
                        detail = "scene-malformed"
                    else:
                        detail = "scene-anomalies"
            capture["stateVerified"] = bool(local_ok and state_ok)
            if not local_ok:
                capture["outcome"] = "capture-unverified"
            elif not state_ok:
                capture["outcome"] = "state-changed-during-capture"
                capture["stateDetail"] = detail
            else:
                capture["outcome"] = "captured"
        except Exception as exc:  # capture failure never retries / never inputs
            message = str(exc)
            capture["captureError"] = f"{type(exc).__name__}: {message}"
            capture["guardRefused"] = "refusing screenshot" in message
            capture["outcome"] = ("guard-refused" if capture["guardRefused"]
                                  else "capture-error")
            capture["localVerified"] = False
            capture["stateVerified"] = False
        finally:
            if has_old and old_timeout is not None:
                try:
                    client.timeout = old_timeout
                except Exception:
                    pass
        return capture

    # ------------------------------------------------------------ preconditions
    def _latest_detail(self, stream):
        return stream["detail"][-1] if stream["detail"] else None

    def _latest_progress(self, stream):
        return stream["progress"][-1] if stream["progress"] else None

    def _latest_scene(self, stream):
        return stream["scene"][-1] if stream["scene"] else None

    def _action_by_name(self, name):
        for action in self.record["actions"]:
            if action["name"] == name:
                return action
        return None

    def _pending_actions(self):
        return [a for a in self.record["actions"]
                if a["status"] == "sent"]

    # ------------------------------------------------------------ actions
    def _send_action(self, client, name: str, kind: str, trigger_rec: dict,
                     verify_capture_fn, input_fn, elapsed_ms,
                     extra=None) -> bool:
        if self._action_in_progress:
            return False
        action = {
            "name": name,
            "kind": kind,
            "triggerLine": trigger_rec.get("line"),
            "triggerLineIndex": trigger_rec.get("line_index"),
            "triggerFrame": trigger_rec.get("frame"),
            "triggerSeq": trigger_rec.get("seq"),
            "preCapture": None,
            "inputSent": None,
            "postcondition": None,
            "status": "pending",
            "sentAfterLineIndex": None,
            "sentElapsedMs": None,
            "reference": None,
        }
        if extra:
            action.update(extra)
        if name == "exit":
            # One-shot: even a failed/aborted exit attempt must never retry
            # another exit tap or any other input.
            self._exit_attempted = True
        self.record["actions"].append(action)
        self._action_in_progress = True
        self._write_record()
        request_utc = trademark.utc_now()
        mono = time.monotonic()
        try:
            label = {
                "start": "pre_start",
                "bank_menu": "pre_bank_menu",
                "bank_confirm": "pre_bank_confirm",
                "zone_select": "pre_zone_select",
                "mission_brief": "pre_mission_brief",
                "stick_probe": "pre_stick",
                "inlevel_brief": "pre_inlevel_brief",
                "action_a": "pre_action_a",
                "exit": "pre_exit",
            }.get(name, f"pre_{name}")
            capture = self._capture(client, label, trigger_rec,
                                    verify_capture_fn, elapsed_ms)
            action["preCapture"] = capture
            if capture.get("outcome") != "captured":
                if name == "inlevel_brief":
                    fresh2 = self._fresh_text()
                    if fresh2 is not None:
                        flines2 = self._lines_complete(fresh2)
                        fstart2 = self._identity_start(flines2, self.run_id)
                        if (fstart2 is not None and
                                op._first_terminal_line(
                                    flines2[fstart2:]) is None):
                            fstream2 = self._parse_stream(flines2, fstart2)
                            fdetail2 = fstream2["detail"]
                            trigger_index = trigger_rec.get("line_index")
                            trigger_line = trigger_rec.get("line")
                            if (not fstream2["malformed"] and
                                    not fstream2["anomalies"] and
                                    fdetail2 and
                                    isinstance(trigger_index, int) and
                                    0 <= trigger_index < len(flines2) and
                                    op._strip_cr(
                                        flines2[trigger_index]) == trigger_line and
                                    fdetail2[-1]["line_index"] >
                                    trigger_index and
                                    og.is_gameplay_ready_detail(fdetail2[-1])):
                                action["status"] = "already-dismissed"
                                action["postcondition"] = self._detail_event(
                                    fdetail2[-1])
                                action["dismissedElapsedMs"] = round(
                                    float(elapsed_ms) +
                                    (time.monotonic() - mono) * 1000.0, 2)
                                action["evidence"] = {
                                    "dismissedBy": "transition-during-capture"}
                                self._write_record()
                                return True
                action["status"] = (
                    "capture-failed" if capture.get("outcome") not in (
                        "state-changed-during-capture", "guard-refused",
                        "timed-out-before-request")
                    else capture.get("outcome"))
                if name != "exit" and self.record["inputFailure"] is None:
                    self.record["inputFailure"] = name
                    if self._input_failure_elapsed is None:
                        self._input_failure_elapsed = float(elapsed_ms)
                self._write_record()
                return True
            # Fresh log must still satisfy the precondition immediately before
            # input (no blind input after a state change or log anomaly).
            fresh = self._fresh_text()
            pre_ok = False
            if fresh is not None:
                flines = self._lines_complete(fresh)
                fstart = self._identity_start(flines, self.run_id)
                if fstart is not None and op._first_terminal_line(
                        flines[fstart:]) is None:
                    fstream = self._parse_stream(flines, fstart)
                    if (not fstream["malformed"] and
                            not fstream["anomalies"]):
                        pre_ok, _detail = verify_capture_fn(
                            flines, fstart, fstream, trigger_rec)
            if not pre_ok:
                action["preCapture"]["stateVerified"] = False
                action["status"] = "precondition-lost-before-input"
                if name != "exit" and self.record["inputFailure"] is None:
                    self.record["inputFailure"] = name
                    if self._input_failure_elapsed is None:
                        self._input_failure_elapsed = float(elapsed_ms)
                self._write_record()
                return True
            try:
                response = input_fn(client)
                elapsed = round(
                    float(elapsed_ms) +
                    (time.monotonic() - mono) * 1000.0, 2)
                ok = isinstance(response, dict) and response.get("ok") is True
                action["inputSent"] = {
                    "kind": kind,
                    "ok": bool(ok),
                    "response": response,
                    "requestUtc": request_utc,
                    "elapsedMs": elapsed,
                }
                if not ok:
                    action["status"] = "input-failed"
                    self.record["inputFailure"] = name
                    self._input_failure_elapsed = elapsed
                    self._write_record()
                    return True
            except Exception as exc:
                elapsed = round(
                    float(elapsed_ms) +
                    (time.monotonic() - mono) * 1000.0, 2)
                action["inputSent"] = {
                    "kind": kind,
                    "ok": False,
                    "requestUtc": request_utc,
                    "elapsedMs": elapsed,
                    "error": f"{type(exc).__name__}: {exc}",
                }
                action["status"] = "input-failed"
                self.record["inputFailure"] = name
                self._input_failure_elapsed = elapsed
                self._write_record()
                return True
            lines_now = self._lines_complete(
                fresh or self._fresh_text() or "")
            action["sentAfterLineIndex"] = len(lines_now) - 1
            action["sentElapsedMs"] = elapsed
            action["status"] = "sent"
            if name == "exit":
                self._exit_sent = True
            if "gameplay_input" in (extra or {}):
                self._soak_anchor_elapsed = elapsed
            self._write_record()
            return True
        finally:
            self._action_in_progress = False

    # ------------------------------------------------- postcondition helpers
    def _verify_title_ready(self, flines, fstart, fstream, trigger_rec):
        term = op._first_terminal_line(flines[fstart:])
        if term is not None:
            return False, f"terminal:{term}"
        scene = fstream["scene"]
        if not scene:
            return False, "no-scene"
        latest = scene[-1]
        if latest["line"] != trigger_rec.get("line"):
            return False, "scene-changed"
        return bool(istart.is_start_ready_scene(latest)), None

    def _verify_detail_predicate(self, predicate):
        def verify(flines, fstart, fstream, trigger_rec):
            term = op._first_terminal_line(flines[fstart:])
            if term is not None:
                return False, f"terminal:{term}"
            detail = fstream["detail"]
            if not detail:
                return False, "no-detail"
            latest = detail[-1]
            if latest["line"] != trigger_rec.get("line"):
                return False, "detail-changed"
            return bool(predicate(latest)), None
        return verify

    def _verify_gameplay_active(self, flines, fstart, fstream, trigger_rec):
        term = op._first_terminal_line(flines[fstart:])
        if term is not None:
            return False, f"terminal:{term}"
        detail = fstream["detail"]
        progress = fstream["progress"]
        if not detail or not progress:
            return False, "missing-progress"
        if not og.is_gameplay_ready_detail(detail[-1]):
            return False, "left-gameplay-detail"
        if not og.is_gameplay_progress_ready(progress[-1]):
            return False, "left-gameplay-progress"
        if progress[-1]["line_index"] < trigger_rec.get("line_index", -1):
            return False, "progress-regressed"
        return True, None

    # ----------------------------------------------------------- observe
    def observe(self, client, text: str, elapsed_ms, marker_seen,
                allow_input: bool = True) -> bool:
        if not marker_seen:
            return False
        self._text = text
        if self._last_log_text != text:
            self._last_log_text = text
            self._last_log_change_elapsed_ms = float(elapsed_ms)
        lines = self._lines_complete(text)
        start = self._identity_start(lines, self.run_id)
        if start is None:
            return False
        self._lines = lines
        stream = self._parse_stream(lines, start)
        self._stream = stream
        events = self._derive_events(lines, start, stream)
        acted = False
        before_external = json.dumps(
            {"events": self.record["events"],
             "anomalies": self.record["sceneAnomalies"],
             "malformed": self.record["sceneMalformed"],
             "policy": self.record["policy"],
             "fatal": self.record["fatal"]},
            sort_keys=True)
        # Update policy/identity metadata.
        tail = [op._strip_cr(raw) for raw in lines[start:]]
        mode_lines = [raw for raw in tail if raw.startswith("SSSV_NATIVE_MODE ")]
        if mode_lines:
            self.record["policy"]["modeLine"] = mode_lines[0]
            expected_mode = (f"SSSV_NATIVE_MODE mode=normal seconds=0 "
                             f"stall_seconds=0 run_id={self.run_id}")
            if len(mode_lines) != 1 or mode_lines[0] != expected_mode:
                self._add_violation("mode-line-mismatch")
        save_lines = [raw for raw in tail if raw.startswith("SSSV_NATIVE_SAVE ")]
        if save_lines:
            expected_save = (f"SSSV_NATIVE_SAVE mode=isolated id={self.save_id} "
                             f"path={self.expected_save_path} ok=1")
            self.record["policy"]["saveLine"] = save_lines[0]
            if len(save_lines) != 1 or save_lines[0] != expected_save:
                self._add_violation("save-mode-mismatch")
        save_io_fail = [raw for raw in tail if raw.startswith(
            "SSSV_NATIVE_SAVE_IO ") and "ok=0" in raw]
        if save_io_fail:
            self._add_violation("save-io-failure")
        save_io_ok = [raw for raw in tail if raw.startswith(
            "SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=512")]
        if save_io_ok:
            self.record["policy"]["saveWriteLine"] = save_io_ok[0]
        for raw in tail:
            if raw.startswith(_TERMINAL_FAIL_PREFIXES):
                if self.record["fatal"] is None:
                    self.record["fatal"] = raw
        # Update events and anomalies. Store only visible events so repeated
        # identical observations are not treated as a change.
        visible_events = {k: v for k, v in events.items() if v is not None}
        if self.record["events"] != visible_events:
            self.record["events"] = visible_events
        anomaly_list = [{"lineIndex": index, "kind": kind}
                        for index, kind in stream["anomalies"]]
        self.record["sceneAnomalies"] = anomaly_list
        self.record["sceneMalformed"] = bool(stream["malformed"])
        after_external = json.dumps(
            {"events": self.record["events"],
             "anomalies": self.record["sceneAnomalies"],
             "malformed": self.record["sceneMalformed"],
             "policy": self.record["policy"],
             "fatal": self.record["fatal"]},
            sort_keys=True)
        if before_external != after_external:
            acted = True
        # Track live progress cadence/stall and exit request timing.
        ready_progress = [r for r in stream["progress"]
                          if og.is_gameplay_progress_ready(r)]
        if ready_progress:
            latest_prog = ready_progress[-1]
            if self._last_progress_frame_seen is None or (
                    latest_prog["frame"] > self._last_progress_frame_seen):
                self._last_progress_frame_seen = latest_prog["frame"]
                self._last_new_progress_elapsed_ms = float(elapsed_ms)
        heartbeat = self._latest_heartbeat(tail, start)
        if heartbeat is not None and (
                heartbeat["line_index"] != self._last_heartbeat_line_index):
            self._last_heartbeat_line_index = heartbeat["line_index"]
            self._last_heartbeat_observed_elapsed_ms = float(elapsed_ms)
        if (events.get("exitRequest") is not None and
                self._exit_request_elapsed is None):
            self._exit_request_elapsed = float(elapsed_ms)
            self.record["gameplay"]["exitRequestElapsedMs"] = (
                self._exit_request_elapsed)
            acted = True
        self._update_exit_lines(tail)
        self._confirm_sent_actions(stream, elapsed_ms, lines)
        self._update_gameplay_liveness(elapsed_ms, tail, start)
        self._check_timeouts(elapsed_ms)
        # The post-run final observe is evidence-only: run_nxlink already
        # cleaned input and recorded inputCleared before returning, so no
        # guarded tap/stick capture may start after that cleanup.
        if allow_input and self._can_act():
            acted_here = self._maybe_act(
                client, stream, events, lines, elapsed_ms)
            if (not acted_here and not self._games_started and
                    not self._exit_attempted):
                acted_here = self._maybe_generic_failure_exit(
                    client, stream, events, elapsed_ms)
            if acted_here:
                acted = True
        if acted:
            self._write_record()
        return acted

    def __call__(self, client, text, elapsed_ms, marker_seen,
                 allow_input: bool = True):
        return self.observe(client, text, elapsed_ms, marker_seen,
                            allow_input=allow_input)

    def _add_violation(self, reason: str) -> None:
        violations = self.record["policy"]["violations"]
        if reason not in violations:
            violations.append(reason)

    def _update_exit_lines(self, tail: list[str]) -> None:
        for raw in tail:
            if raw.startswith("SSSV_NATIVE_EXIT_REQUEST "):
                if self.record["exit"]["exitRequestLine"] is None:
                    self.record["exit"]["exitRequestLine"] = raw
            elif raw.startswith("SSSV_NATIVE_VERDICT "):
                if self.record["exit"]["verdictLine"] is None:
                    self.record["exit"]["verdictLine"] = raw
            elif raw.startswith("SSSV_NATIVE_RESULT "):
                if self.record["exit"]["nativeResultLine"] is None:
                    self.record["exit"]["nativeResultLine"] = raw
            elif raw.startswith("RESULT: "):
                if self.record["exit"]["resultLine"] is None:
                    self.record["exit"]["resultLine"] = raw
            elif raw.startswith("APP_EXIT="):
                if self.record["exit"]["appExitLine"] is None:
                    self.record["exit"]["appExitLine"] = raw
            elif raw.startswith("SSSV_NATIVE_SAVE_REPORT "):
                match = _SAVE_REPORT_RE.fullmatch(raw)
                if match:
                    self.record["saveReport"] = {
                        "line": raw,
                        "id": match.group(1),
                        "reads": int(match.group(2)),
                        "readFail": int(match.group(3)),
                        "writes": int(match.group(4)),
                        "writeFail": int(match.group(5)),
                        "ioFailed": int(match.group(6)),
                        "path": match.group(7),
                    }

    def _confirm_sent_actions(self, stream, elapsed_ms, lines) -> None:
        for action in self.record["actions"]:
            if action["status"] != "sent":
                continue
            sent_after = action.get("sentAfterLineIndex")
            if sent_after is None:
                continue
            name = action["name"]
            detail = stream["detail"]
            progress = stream["progress"]
            scene = stream["scene"]
            post = None
            extra = {}
            if name == "start":
                events = self._derive_events(lines,
                                             self._identity_start(
                                                 lines, self.run_id),
                                             stream)
                chain = [events.get("ready"),
                         events.get("startBitSeen"),
                         events.get("transitionEntered"),
                         events.get("transitionPending"),
                         events.get("overlay2BankSelect")]
                if all(x is not None for x in chain):
                    idx = [x["line_index"] for x in chain]
                    if (idx == sorted(idx) and len(set(idx)) == len(idx) and
                            idx[0] <= sent_after and
                            all(i > sent_after for i in idx[1:])):
                        post = chain[-1]
                        extra["causal"] = {
                            key: {"line": events[key]["line"],
                                  "line_index": events[key]["line_index"],
                                  "frame": events[key].get("frame")}
                            for key in ("ready", "startBitSeen",
                                        "transitionEntered",
                                        "transitionPending",
                                        "overlay2BankSelect")}
            elif name == "bank_menu":
                for rec in detail:
                    if (rec["line_index"] > sent_after and
                            og.is_bank_menu_select(rec)):
                        post = self._detail_event(rec)
                        break
            elif name == "bank_confirm":
                for rec in detail:
                    if rec["line_index"] > sent_after and (
                            og.is_zone_select(rec) or
                            og.is_mission_brief(rec) or
                            og.is_gameplay_ready_detail(rec)):
                        post = self._detail_event(rec)
                        break
            elif name == "zone_select":
                for rec in detail:
                    if rec["line_index"] > sent_after and (
                            og.is_mission_brief(rec) or
                            og.is_gameplay_ready_detail(rec)):
                        post = self._detail_event(rec)
                        break
            elif name == "mission_brief":
                for rec in detail:
                    if (rec["line_index"] > sent_after and
                            og.is_gameplay_ready_detail(rec)):
                        post = self._detail_event(rec)
                        break
            elif name == "inlevel_brief":
                for rec in detail:
                    if (rec["line_index"] > sent_after and
                            og.is_gameplay_ready_detail(rec)):
                        post = self._detail_event(rec)
                        break
            elif action["kind"] in ("stick", "tap_gameplay"):
                ref = action.get("reference") or {}
                new_progress = [r for r in progress
                                if r["line_index"] > sent_after and
                                r["frame"] > ref.get("frame", -1)]
                if action["kind"] == "stick":
                    for rec in new_progress:
                        if (og.progress_stick_response(rec) and
                                og.stick_response_observed(
                                    ref, new_progress[:new_progress.index(rec) + 1])):
                            post = self._detail_event(rec)
                            break
                else:
                    for index, rec in enumerate(new_progress):
                        window = new_progress[:index + 1]
                        if (rec.get("pad", 0) & A_BUTTON_BIT or
                                rec.get("ga", 0)):
                            if og.a_response_observed(ref, window):
                                post = self._detail_event(rec)
                                extra["responseSummary"] = (
                                    og.summarize_response(ref, window))
                                break
            elif name == "exit":
                events = self._derive_events(
                    lines, self._identity_start(lines, self.run_id), stream)
                exit_req = events.get("exitRequest")
                if (exit_req is not None and
                        exit_req["line_index"] > sent_after):
                    post = exit_req
            if post is not None:
                action["postcondition"] = post
                action["status"] = "confirmed"
                action["confirmedElapsedMs"] = round(float(elapsed_ms), 2)
                if extra:
                    action["evidence"] = extra

    def _check_timeouts(self, elapsed_ms) -> None:
        for action in self.record["actions"]:
            if action["status"] != "sent":
                continue
            sent = action.get("sentElapsedMs")
            if sent is None:
                continue
            if float(elapsed_ms) - float(sent) > self.action_timeout_s * 1000.0:
                action["status"] = ("exit-timeout" if action["name"] == "exit"
                                    else "response-timeout")
                action["timeoutElapsedMs"] = round(float(elapsed_ms), 2)
                if action["name"] != "exit":
                    if self.record["inputFailure"] is None:
                        self.record["inputFailure"] = action["name"]
                    if self._input_failure_elapsed is None:
                        self._input_failure_elapsed = float(elapsed_ms)

    def _can_act(self) -> bool:
        if (self._action_in_progress or self._exit_sent or
                self._exit_attempted):
            return False
        if self.record["fatal"] is not None:
            return False
        if self.record["sceneMalformed"] or self.record["sceneAnomalies"]:
            return False
        if self.record["policy"]["violations"]:
            return False
        if self.record["saveReport"] and (
                self.record["saveReport"]["ioFailed"] != 0 or
                self.record["saveReport"]["writeFail"] != 0):
            return False
        return True

    def _policy_ready(self) -> bool:
        policy = self.record["policy"]
        return (policy["modeLine"] is not None and
                policy["saveLine"] is not None and
                policy["saveWriteLine"] is not None and
                not policy["violations"])

    @staticmethod
    def _parse_heartbeat(raw: str, line_index: int):
        match = _PROGRESS_HEARTBEAT_RE.fullmatch(raw)
        if match is None:
            return None
        return {
            "line": raw,
            "line_index": line_index,
            "elapsed": int(match.group(1)),
            "frames": int(match.group(2)),
            "gameFrames": int(match.group(3)),
        }

    @classmethod
    def _latest_heartbeat(cls, tail: list[str], start: int):
        found = None
        for offset, raw in enumerate(tail):
            record = cls._parse_heartbeat(raw, start + offset)
            if record is not None:
                found = record
        return found

    def _build_stall_evidence(self, elapsed_ms: float, no_progress_ms: float,
                              tail: list[str], start: int) -> dict:
        latest = None
        if self._stream is not None:
            ready = [r for r in self._stream["progress"]
                     if og.is_gameplay_progress_ready(r)]
            if ready:
                latest = ready[-1]
        heartbeat = self._latest_heartbeat(tail, start)
        log_silent_ms = None
        if self._last_log_change_elapsed_ms is not None:
            log_silent_ms = round(max(
                0.0, float(elapsed_ms) -
                float(self._last_log_change_elapsed_ms)), 2)
        heartbeat_age_ms = None
        if (heartbeat is not None and
                self._last_heartbeat_observed_elapsed_ms is not None):
            heartbeat_age_ms = round(max(
                0.0, float(elapsed_ms) -
                float(self._last_heartbeat_observed_elapsed_ms)), 2)
        return {
            "classification": "main-thread-stall",
            "detectedElapsedMs": round(float(elapsed_ms), 2),
            "gameplayElapsedMs": round(
                float(elapsed_ms) -
                float(self._gameplay_start_elapsed or 0.0), 2),
            "stallWindowMs": round(self.stall_timeout_s * 1000.0, 2),
            "noProgressMs": round(float(no_progress_ms), 2),
            "lastProgressFrame": (latest.get("frame")
                                  if latest is not None else None),
            "lastProgressTick": (latest.get("gtick")
                                 if latest is not None else None),
            "lastProgressLineIndex": (latest.get("line_index")
                                      if latest is not None else None),
            "lastProgressElapsedMs": (
                round(float(self._last_new_progress_elapsed_ms), 2)
                if self._last_new_progress_elapsed_ms is not None else None),
            "logSilentMs": log_silent_ms,
            "lastHeartbeat": heartbeat,
            "lastHeartbeatAgeMs": heartbeat_age_ms,
            "outputStalled": (
                log_silent_ms is not None and
                log_silent_ms >= self.stall_timeout_s * 1000.0),
        }

    def _update_gameplay_liveness(self, elapsed_ms: float, tail: list[str],
                                  start: int) -> None:
        if (not self._games_started or self._exit_sent or
                self._exit_attempted or self._action_in_progress or
                self._last_new_progress_elapsed_ms is None):
            return
        no_progress_ms = (float(elapsed_ms) -
                          float(self._last_new_progress_elapsed_ms))
        if no_progress_ms < self.stall_timeout_s * 1000.0:
            return
        changed = False
        if not self.record["liveStallDetected"]:
            self.record["liveStallDetected"] = True
            changed = True
        if self.record["stall"] is None:
            self.record["stall"] = self._build_stall_evidence(
                elapsed_ms, no_progress_ms, tail, start)
            changed = True
        if self.record["inputFailure"] is None:
            self.record["inputFailure"] = "gameplay-stalled"
            self._input_failure_elapsed = float(elapsed_ms)
            changed = True
        if self.record["failureClassification"] is None:
            self.record["failureClassification"] = "main-thread-stall"
            changed = True
        if changed:
            self._write_record()

    def _reference_progress(self, stream):
        prog = [r for r in stream["progress"]
                if og.is_gameplay_progress_ready(r)]
        if not prog:
            return None
        return dict(prog[-1])

    def _maybe_act(self, client, stream, events, lines, elapsed_ms) -> bool:
        detail = stream["detail"]
        progress = stream["progress"]
        latest_detail = detail[-1] if detail else None
        start = self._identity_start(lines, self.run_id)
        if start is None:
            return False

        # Start from title/PRESS START only after isolated-save policy proof.
        if self._action_by_name("start") is None:
            if not self._policy_ready():
                return False
            ready = events.get("ready")
            if ready is None or not istart.is_start_ready_scene(
                    ready["scene"]):
                return False
            if op._first_terminal_line(lines[start:]) is not None:
                return False
            return self._send_action(
                client, "start", "tap", ready["scene"],
                self._verify_title_ready,
                lambda c: c.tap(["PLUS"], START_TAP_MS), elapsed_ms)

        # Wait for causal START -> BANK SELECT then confirm bank menu.
        start_action = self._action_by_name("start")
        if start_action["status"] != "confirmed":
            return False
        if self._action_by_name("bank_menu") is None:
            if not events.get("overlay2BankSelect"):
                return False
            if latest_detail is None or not og.is_bank_select(latest_detail):
                return False
            return self._send_action(
                client, "bank_menu", "tap", latest_detail,
                self._verify_detail_predicate(og.is_bank_select),
                lambda c: c.tap(["A"], MENU_TAP_MS), elapsed_ms)

        bank_menu = self._action_by_name("bank_menu")
        if bank_menu["status"] != "confirmed":
            return False
        if self._action_by_name("bank_confirm") is None:
            if not events.get("bankMenuSelect"):
                return False
            if latest_detail is None or not og.is_bank_menu_select(
                    latest_detail):
                return False
            return self._send_action(
                client, "bank_confirm", "tap", latest_detail,
                self._verify_detail_predicate(og.is_bank_menu_select),
                lambda c: c.tap(["A"], MENU_TAP_MS), elapsed_ms)

        bank_confirm = self._action_by_name("bank_confirm")
        if bank_confirm["status"] != "confirmed":
            return False

        # Non-fresh path: zone select then mission brief (each requires A).
        if events.get("zoneSelect") and self._action_by_name(
                "zone_select") is None:
            if latest_detail is None or not og.is_zone_select(latest_detail):
                return False
            return self._send_action(
                client, "zone_select", "tap", latest_detail,
                self._verify_detail_predicate(og.is_zone_select),
                lambda c: c.tap(["A"], MENU_TAP_MS), elapsed_ms)
        zone_action = self._action_by_name("zone_select")
        if zone_action is not None and zone_action["status"] != "confirmed":
            return False
        if events.get("missionBrief") and self._action_by_name(
                "mission_brief") is None:
            if latest_detail is None or not og.is_mission_brief(
                    latest_detail):
                return False
            return self._send_action(
                client, "mission_brief", "tap", latest_detail,
                self._verify_detail_predicate(og.is_mission_brief),
                lambda c: c.tap(["A"], MENU_TAP_MS), elapsed_ms)
        brief_action = self._action_by_name("mission_brief")
        if brief_action is not None and brief_action["status"] != "confirmed":
            return False

        # First presented gameplay frame + first guarded capture.
        if not self._games_started:
            if not events.get("gameplayReady"):
                return False
            if latest_detail is None or not og.is_gameplay_ready_detail(
                    latest_detail):
                return False
            ref = self._reference_progress(stream)
            if ref is None:
                return False
            first_capture = next(
                (c for c in self.record["captures"]
                 if c["label"] == "first_gameplay"), None)
            if first_capture is None:
                trigger = dict(ref)
                capture = self._capture(
                    client, "first_gameplay", trigger,
                    self._verify_gameplay_active, elapsed_ms)
                if capture.get("outcome") != "captured":
                    if self.record["inputFailure"] is None:
                        self.record["inputFailure"] = "first_gameplay"
                        self._input_failure_elapsed = float(elapsed_ms)
                    self._write_record()
                    return True
                self._games_started = True
                self._gameplay_start_elapsed = float(elapsed_ms)
                self.record["gameplay"]["startElapsedMs"] = round(
                    float(elapsed_ms), 2)
                self.record["gameplay"]["firstProgress"] = (
                    self._detail_event(ref))
                self._baseline_reference = ref
                self._gameplay_first_line_index = ref["line_index"]
                if og.progress_has_input(ref):
                    self._baseline_last_input_line = ref["line_index"]
                    self._baseline_clean_since_elapsed = None
                else:
                    self._baseline_last_input_line = ref["line_index"] - 1
                    self._baseline_clean_since_elapsed = float(elapsed_ms)
                self._last_new_progress_elapsed_ms = float(elapsed_ms)
                self._write_record()
                return True
            return False

        # Never send a new gameplay probe after any recorded failure (stall,
        # control timeout or failed action); only the single guarded failure
        # exit may run once its 5 s grace expires.
        if self.record["inputFailure"] is not None:
            return self._maybe_failure_exit(
                client, events, latest_detail, progress, elapsed_ms)

        # Fresh Smashing Start: LEVEL_PROGRESS_FLAG_64 triggers the original
        # in-level mission brief (mscreen=40). It is a legitimate paused
        # screen that returns to gameplay on START/A; dismiss it once with A.
        if (latest_detail is not None and
                og.is_inlevel_mission_brief(latest_detail)):
            if self._action_by_name("inlevel_brief") is not None:
                return False
            if self._pending_actions():
                return False
            return self._send_action(
                client, "inlevel_brief", "tap", latest_detail,
                self._verify_detail_predicate(og.is_inlevel_mission_brief),
                lambda c: c.tap(["A"], MENU_TAP_MS), elapsed_ms)

        gameplay_started_ms = self._gameplay_start_elapsed or 0.0
        gameplay_elapsed_ms = float(elapsed_ms) - gameplay_started_ms
        if not self._baseline_complete:
            if events.get("unexpectedMenu") is not None:
                return False
            ready_progress = [r for r in progress
                              if og.is_gameplay_progress_ready(r)]
            first_line = (self._gameplay_first_line_index
                          if self._gameplay_first_line_index is not None
                          else self._baseline_reference["line_index"])
            after_start = [r for r in ready_progress
                           if r["line_index"] >= first_line]
            # Residual menu tap input can still appear on the first gameplay
            # frames. Track the last input-bearing progress line; the
            # input-free baseline begins strictly after it.
            last_input_line = max(
                (r["line_index"] for r in after_start
                 if og.progress_has_input(r)),
                default=self._baseline_last_input_line)
            if last_input_line > self._baseline_last_input_line:
                self._baseline_last_input_line = last_input_line
                self._baseline_clean_since_elapsed = None
            clean = [r for r in after_start
                     if r["line_index"] > self._baseline_last_input_line]
            if clean:
                if self._baseline_clean_since_elapsed is None:
                    self._baseline_clean_since_elapsed = float(elapsed_ms)
                latest_clean = clean[-1]
                # Wait for the level-intro cutscene/waypoint sequence to
                # release player control (pcan=1) before probing movement.
                if latest_clean.get("pcan") != 1:
                    if self.record["inputFailure"] is None:
                        timeout_ms = self.control_release_timeout_s * 1000.0
                        if gameplay_elapsed_ms < timeout_ms:
                            return False
                        self.record["inputFailure"] = (
                            "player-not-controllable")
                        self.record["failureClassification"] = (
                            "control-release-timeout")
                        self.record["controlRelease"] = {
                            "classification": "player-not-controllable",
                            "sourceMinTicks": CONTROL_RELEASE_SOURCE_MIN_TICKS,
                            "sourceMinSeconds": (
                                CONTROL_RELEASE_SOURCE_MIN_SECONDS),
                            "timeoutSeconds": round(
                                self.control_release_timeout_s, 3),
                            "gameplayElapsedMs": round(
                                gameplay_elapsed_ms, 2),
                            "pcan": latest_clean.get("pcan"),
                            "lastFrame": latest_clean.get("frame"),
                            "lastTick": latest_clean.get("gtick"),
                            "progressAdvancing": not self.record[
                                "liveStallDetected"],
                        }
                        self._input_failure_elapsed = float(elapsed_ms)
                        self._write_record()
                    # Keep retrying the bounded failure exit on later
                    # callbacks so it fires once the 5 s grace expires.
                    return self._maybe_failure_exit(
                        client, events, latest_detail, progress, elapsed_ms)
                clean_ms = (float(elapsed_ms) -
                            float(self._baseline_clean_since_elapsed))
                if (clean_ms >= self.baseline_s * 1000.0 and
                        len(clean) >= 2):
                    baseline = {
                        "durationMs": round(clean_ms, 2),
                        "startElapsedMs": round(
                            float(self._baseline_clean_since_elapsed), 2),
                        "endElapsedMs": round(float(elapsed_ms), 2),
                        "sampleCount": len(clean),
                        "inputFree": True,
                        "lastInputLineIndex": self._baseline_last_input_line,
                        "cleanStartLineIndex":
                            self._baseline_last_input_line + 1,
                        "referenceFrame": latest_clean["frame"],
                        "referenceLineIndex": latest_clean["line_index"],
                        "pcan": latest_clean.get("pcan"),
                    }
                    self._baseline_complete = True
                    self._baseline_reference = dict(latest_clean)
                    self.record["baseline"] = baseline
                    self.record["gameplay"]["baseline"] = baseline
                    self._write_record()
                else:
                    return False
            else:
                return False

        # Fresh guarded screenshot + stick probe after the input-free baseline.
        if self._action_by_name("stick_probe") is None:
            if latest_detail is None or not og.is_gameplay_ready_detail(
                    latest_detail):
                return False
            ref = self._baseline_reference
            if ref is None:
                return False
            def input_stick(c):
                return c.stick("left", 1.0, 1.0, STICK_HOLD_MS)
            return self._send_action(
                client, "stick_probe", "stick",
                self._latest_progress(stream) or latest_detail,
                self._verify_gameplay_active, input_stick, elapsed_ms,
                extra={"reference": dict(ref), "gameplay_input": True})

        stick_action = self._action_by_name("stick_probe")
        if stick_action["status"] != "confirmed":
            return self._maybe_failure_exit(
                client, events, latest_detail, progress, elapsed_ms)
        if self._action_by_name("action_a") is None:
            if latest_detail is None or not og.is_gameplay_ready_detail(
                    latest_detail):
                return False
            ref = self._reference_progress(stream)
            if ref is None:
                return False
            return self._send_action(
                client, "action_a", "tap_gameplay",
                self._latest_progress(stream) or latest_detail,
                self._verify_gameplay_active,
                lambda c: c.tap(["A"], ACTION_TAP_MS), elapsed_ms,
                extra={"reference": dict(ref), "gameplay_input": True})
        action_a = self._action_by_name("action_a")
        if action_a["status"] != "confirmed":
            return self._maybe_failure_exit(
                client, events, latest_detail, progress, elapsed_ms)

        # Soak schedule: periodic guarded movement/action probes. Never
        # overlap a pending action and never continue input after a failure.
        self._soak_anchor_elapsed = self._soak_anchor_elapsed or (
            action_a.get("sentElapsedMs", gameplay_started_ms))
        if self._soak_index < len(_SOAK_PLAN):
            if self._pending_actions():
                return False
            if self.record["inputFailure"] is not None:
                return self._maybe_failure_exit(
                    client, events, latest_detail, progress, elapsed_ms)
            last_soak_sent = self._soak_anchor_elapsed
            if (float(elapsed_ms) - last_soak_sent >=
                    self.soak_interval_s * 1000.0 and
                    not self._exit_due(elapsed_ms, gameplay_elapsed_ms)):
                name, kind, vec = _SOAK_PLAN[self._soak_index]
                if latest_detail is None or not og.is_gameplay_ready_detail(
                        latest_detail):
                    return False
                ref = self._reference_progress(stream)
                if ref is None:
                    return False
                if kind == "move":
                    def input_soak_stick(c, v=vec):
                        return c.stick("left", v[0], v[1], STICK_HOLD_MS)
                    sent = self._send_action(
                        client, name, "stick",
                        self._latest_progress(stream) or latest_detail,
                        self._verify_gameplay_active, input_soak_stick,
                        elapsed_ms,
                        extra={"reference": dict(ref),
                               "gameplay_input": True,
                               "soakIndex": self._soak_index})
                else:
                    sent = self._send_action(
                        client, name, "tap_gameplay",
                        self._latest_progress(stream) or latest_detail,
                        self._verify_gameplay_active,
                        lambda c: c.tap(["A"], ACTION_TAP_MS), elapsed_ms,
                        extra={"reference": dict(ref),
                               "gameplay_input": True,
                               "soakIndex": self._soak_index})
                if sent and self.record["actions"] and \
                        self.record["actions"][-1].get("status") == "sent":
                    self._soak_index += 1
                return sent

        # Exit only with no unconfirmed input action pending, at/after the
        # configured in-level duration (or after a recorded input failure).
        if self._exit_due(elapsed_ms, gameplay_elapsed_ms):
            if self._pending_actions() or self._exit_attempted or \
                    self._action_by_name("exit") is not None:
                return False
            if latest_detail is None or not og.is_gameplay_ready_detail(
                    latest_detail):
                return False
            if (self._latest_progress(stream) is None or
                    not og.is_gameplay_progress_ready(
                        self._latest_progress(stream))):
                return False
            if events.get("unexpectedMenu") is not None:
                return False
            return self._send_action(
                client, "exit", "tap",
                self._latest_progress(stream) or latest_detail,
                self._verify_gameplay_active,
                lambda c: c.tap(EXIT_BUTTONS, EXIT_HOLD_MS), elapsed_ms)
        return False

    def _exit_due(self, elapsed_ms, gameplay_elapsed_ms) -> bool:
        if self.record["inputFailure"] is not None:
            base = self._input_failure_elapsed
            return (base is not None and
                    float(elapsed_ms) - base >= 5000.0)
        return gameplay_elapsed_ms >= self.min_gameplay_s * 1000.0

    def _maybe_failure_exit(self, client, events, latest_detail, progress,
                            elapsed_ms) -> bool:
        # If an action timed out, still try one clean exit after 5 s so a
        # failed run can be inspected without leaving the console hung.
        if (self.record["inputFailure"] is not None and
                self._input_failure_elapsed is not None and
                float(elapsed_ms) - self._input_failure_elapsed >= 5000.0 and
                not self._exit_attempted and not self._exit_sent and
                not self._pending_actions() and
                self._action_by_name("exit") is None):
            if latest_detail is None or not og.is_gameplay_ready_detail(
                    latest_detail):
                return False
            if not progress or not og.is_gameplay_progress_ready(progress[-1]):
                return False
            return self._send_action(
                client, "exit", "tap", progress[-1],
                self._verify_gameplay_active,
                lambda c: c.tap(EXIT_BUTTONS, EXIT_HOLD_MS), elapsed_ms)
        return False

    def _maybe_generic_failure_exit(self, client, stream, events, elapsed_ms):
        """Bound a pre-gameplay failure with one guarded app-exit chord.

        Only a known, source-backed screen is accepted; unknown/malformed
        state fails closed and leaves non-restarting operator close-app as
        the recovery path.
        """
        if (self._games_started or self._exit_attempted or self._exit_sent or
                self._action_by_name("exit") is not None or
                self._action_in_progress or self._pending_actions()):
            return False
        if (self.record["inputFailure"] is None or
                self._input_failure_elapsed is None or
                float(elapsed_ms) - self._input_failure_elapsed < 5000.0):
            return False
        detail = stream["detail"]
        progress = stream["progress"]
        if (detail and progress and
                og.is_gameplay_ready_detail(detail[-1]) and
                og.is_gameplay_progress_ready(progress[-1])):
            return self._send_action(
                client, "exit", "tap", progress[-1],
                self._verify_gameplay_active,
                lambda c: c.tap(EXIT_BUTTONS, EXIT_HOLD_MS), elapsed_ms)
        ready = events.get("ready")
        if ready is not None and istart.is_start_ready_scene(ready["scene"]):
            return self._send_action(
                client, "exit", "tap", ready["scene"],
                self._verify_title_ready,
                lambda c: c.tap(EXIT_BUTTONS, EXIT_HOLD_MS), elapsed_ms)
        if detail:
            latest = detail[-1]
            for pred in (og.is_bank_select, og.is_bank_menu_select,
                         og.is_zone_select, og.is_mission_brief):
                if pred(latest):
                    return self._send_action(
                        client, "exit", "tap", latest,
                        self._verify_detail_predicate(pred),
                        lambda c: c.tap(EXIT_BUTTONS, EXIT_HOLD_MS),
                        elapsed_ms)
        return False

    # --------------------------------------------------------------- finalize
    def finalize(self) -> dict:
        fresh = self._fresh_text()
        missing: list[str] = []
        record = self.record
        record["finalLogIdentityValid"] = False
        record["finalSceneAnomalies"] = []
        record["finalSceneMalformed"] = False
        record["events"] = {}
        record["saveReport"] = None
        record["missingEvidence"] = missing
        record["observerComplete"] = False
        if fresh is None:
            record["missingEvidence"] = ["fresh-log-unavailable"]
            self._write_record()
            return record
        lines = self._lines_complete(fresh)
        start = self._identity_start(lines, self.run_id)
        if start is None:
            record["missingEvidence"] = ["log-identity"]
            self._write_record()
            return record
        record["finalLogIdentityValid"] = True
        stream = self._parse_stream(lines, start)
        record["finalSceneAnomalies"] = [
            {"lineIndex": index, "kind": kind}
            for index, kind in stream["anomalies"]]
        record["finalSceneMalformed"] = bool(stream["malformed"])
        if stream["malformed"]:
            missing.append("scene-malformed")
        if stream["anomalies"]:
            missing.append("scene-anomalies")
        tail = [op._strip_cr(raw) for raw in lines[start:]]
        events = self._derive_events(lines, start, stream)
        record["events"] = {k: v for k, v in events.items() if v is not None}

        # Re-derive exit-action confirmation and exit time from the fresh log.
        # The runner can stop on process exit before another live observe()
        # callback; finalize must not depend on that lost callback.
        exit_actions = [a for a in record["actions"] if a["name"] == "exit"]
        exit_request_lines = [
            (start + offset, raw) for offset, raw in enumerate(tail)
            if raw.startswith("SSSV_NATIVE_EXIT_REQUEST ")]
        unique_exit_request = (
            exit_request_lines[0] if len(exit_request_lines) == 1 else None)
        if len(exit_actions) == 1:
            exit_action = exit_actions[0]
            sent = exit_action.get("inputSent")
            sent_after = exit_action.get("sentAfterLineIndex")
            if (isinstance(sent, dict) and sent.get("ok") is True and
                    isinstance(sent_after, int) and
                    unique_exit_request is not None and
                    unique_exit_request[0] > sent_after):
                exit_action["postcondition"] = {
                    "line": unique_exit_request[1],
                    "line_index": unique_exit_request[0],
                }
                exit_action["status"] = "confirmed"
                exit_action["confirmedElapsedMs"] = (
                    exit_action.get("confirmedElapsedMs") or
                    record["gameplay"].get("exitRequestElapsedMs"))
        if (record["gameplay"].get("exitRequestElapsedMs") is None and
                unique_exit_request is not None and exit_actions):
            sent_elapsed = exit_actions[-1].get("sentElapsedMs")
            if isinstance(sent_elapsed, (int, float)):
                record["gameplay"]["exitRequestElapsedMs"] = round(
                    float(sent_elapsed) + EXIT_HOLD_MS, 2)
                record["gameplay"]["exitRequestElapsedSource"] = (
                    "action-send-plus-hold-fresh-exit-request")
        elif record["gameplay"].get("exitRequestElapsedMs") is not None:
            record["gameplay"].setdefault(
                "exitRequestElapsedSource", "live-observation")

        # Policy lines from fresh log.
        expected_mode = (f"SSSV_NATIVE_MODE mode=normal seconds=0 "
                         f"stall_seconds=0 run_id={self.run_id}")
        mode_lines = [raw for raw in tail
                      if raw.startswith("SSSV_NATIVE_MODE ")]
        record["policy"]["modeLine"] = mode_lines[0] if mode_lines else None
        if len(mode_lines) != 1 or mode_lines[0] != expected_mode:
            missing.append("normal-mode-line")
        expected_save = (f"SSSV_NATIVE_SAVE mode=isolated id={self.save_id} "
                         f"path={self.expected_save_path} ok=1")
        save_lines = [raw for raw in tail
                      if raw.startswith("SSSV_NATIVE_SAVE ")]
        record["policy"]["saveLine"] = save_lines[0] if save_lines else None
        if len(save_lines) != 1 or save_lines[0] != expected_save:
            missing.append("save-policy")
        save_write = [raw for raw in tail if raw.startswith(
            "SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=512")]
        if not save_write:
            missing.append("save-policy-write")
        if any(raw.startswith("SSSV_NATIVE_SAVE_IO ") and "ok=0" in raw
               for raw in tail):
            missing.append("save-io-failure")
        save_reports = [raw for raw in tail
                        if raw.startswith("SSSV_NATIVE_SAVE_REPORT ")]
        if len(save_reports) != 1:
            missing.append("save-report")
        else:
            match = _SAVE_REPORT_RE.fullmatch(save_reports[0])
            if not match:
                missing.append("save-report")
            else:
                report = {
                    "line": save_reports[0],
                    "id": match.group(1),
                    "reads": int(match.group(2)),
                    "readFail": int(match.group(3)),
                    "writes": int(match.group(4)),
                    "writeFail": int(match.group(5)),
                    "ioFailed": int(match.group(6)),
                    "path": match.group(7),
                }
                record["saveReport"] = report
                if (report["id"] != self.save_id or
                        report["path"] != self.expected_save_path or
                        report["reads"] < 1 or report["writes"] < 1 or
                        report["writeFail"] != 0 or report["ioFailed"] != 0):
                    missing.append("save-report")
        if any(raw.startswith(_TERMINAL_FAIL_PREFIXES) for raw in tail):
            missing.append("fatal")
        if any(raw.startswith("SSSV_NATIVE_PRECHECK FAIL") for raw in tail):
            missing.append("precheck-fail")

        # Baseline / gameplay duration / progress cadence from fresh log.
        progress = stream["progress"]
        gameplay = record["gameplay"]
        gameplay["progressCount"] = len(progress)
        ready_progress = [r for r in progress
                          if og.is_gameplay_progress_ready(r)]
        if not ready_progress:
            missing.append("gameplay-progress")
        else:
            first = ready_progress[0]
            last = ready_progress[-1]
            gameplay["firstProgress"] = self._detail_event(first)
            gameplay["lastProgress"] = self._detail_event(last)
            start_elapsed = gameplay.get("startElapsedMs")
            exit_elapsed = gameplay.get("exitRequestElapsedMs")
            if start_elapsed is not None and exit_elapsed is not None:
                duration = round(float(exit_elapsed) - float(start_elapsed), 2)
                gameplay["durationMs"] = duration
            if (start_elapsed is None or exit_elapsed is None or
                    gameplay["durationMs"] is None or
                    gameplay["durationMs"] < self.min_gameplay_s * 1000.0):
                missing.append("gameplay-duration")
            frame_advance = last["frame"] - first["frame"]
            gameplay["frameAdvance"] = frame_advance
            min_advance = 3000 if self.min_gameplay_s >= 60.0 else 1
            if frame_advance < min_advance:
                missing.append("gameplay-frame-advance")
            if self.min_gameplay_s >= 60.0 and len(ready_progress) < 50:
                missing.append("gameplay-progress-count")
            max_gap = 0
            for prev, cur in zip(ready_progress, ready_progress[1:]):
                max_gap = max(max_gap, cur["frame"] - prev["frame"])
            gameplay["maxProgressFrameGap"] = max_gap
            if max_gap > 180:
                missing.append("gameplay-progress-gap")
            tick_advance = ((last["gtick"] - first["gtick"] + 32768)
                            & 0xFFFF) - 32768
            gameplay["tickAdvance"] = tick_advance
            if tick_advance <= 0 and len(ready_progress) > 1:
                missing.append("gameplay-tick-stalled")
            if record.get("liveStallDetected"):
                missing.append("gameplay-stall")
        baseline = record.get("baseline")
        if baseline is None:
            missing.append("baseline")
        else:
            if not baseline.get("inputFree"):
                missing.append("baseline-input")
            if baseline.get("durationMs", 0) < self.baseline_s * 1000.0:
                missing.append("baseline-duration")
            if baseline.get("sampleCount", 0) < 2:
                missing.append("baseline-samples")
            # Re-derive baseline samples and input-free evidence from the
            # fresh log up to the first guarded gameplay input trigger.
            first_input = next(
                (a for a in record["actions"]
                 if a.get("name") == "stick_probe"), None)
            if first_input is not None:
                trig = first_input.get("triggerLineIndex")
                last_input_line = baseline.get("lastInputLineIndex", -1)
                if isinstance(trig, int):
                    baseline_samples = [
                        r for r in ready_progress
                        if last_input_line < r["line_index"] <= trig]
                    baseline["finalSampleCount"] = len(baseline_samples)
                    if len(baseline_samples) < 2:
                        missing.append("baseline-samples")
                    if any(og.progress_has_input(r)
                           for r in baseline_samples):
                        missing.append("baseline-input")

        # Causal events re-derived from the final log.
        chain_order = ("ready", "startBitSeen", "transitionEntered",
                       "transitionPending", "overlay2BankSelect")
        chain_ok = True
        last_index = -1
        for name in chain_order:
            event = events.get(name)
            if event is None:
                missing.append(name)
                chain_ok = False
                continue
            if event["line_index"] <= last_index:
                missing.append(name)
                chain_ok = False
            last_index = event["line_index"]
        for name in ("bankMenuSelect", "gameplayReady"):
            if events.get(name) is None:
                missing.append(name)
        if events.get("zoneSelect") is not None and events.get(
                "missionBrief") is None and events.get("gameplayReady") is None:
            missing.append("missionBrief")

        # Save baseline/gameplay metadata and verify every action/capture.
        actions = record["actions"]
        by_name = {a["name"]: a for a in actions}
        exit_actions = [a for a in actions if a["name"] == "exit"]
        if len(exit_actions) != 1:
            missing.append("exit-action-count")
        required = ["start", "bank_menu", "bank_confirm", "stick_probe",
                    "action_a", "exit"]
        if events.get("zoneSelect") is not None:
            required.append("zone_select")
        if events.get("missionBrief") is not None:
            required.append("mission_brief")
        if self.min_gameplay_s >= 60.0:
            required.append("soak>=")
        for name in required:
            if name == "soak>=":
                soak = [a for a in actions
                        if a["name"].startswith("soak_")]
                if len(soak) < 1:
                    missing.append("soak-actions")
                continue
            action = by_name.get(name)
            if action is None:
                missing.append(f"action-{name}")
                continue
            self._verify_action_final(action, lines, stream, missing)
        for action in actions:
            if (action["name"].startswith("soak_") or
                    action["name"] == "inlevel_brief"):
                self._verify_action_final(action, lines, stream, missing)
        for capture in record["captures"]:
            path_text = capture.get("path")
            label = capture.get("label")
            brief_race = (
                label == "pre_inlevel_brief" and
                capture.get("outcome") == "state-changed-during-capture" and
                capture.get("localVerified") is True)
            ok = (capture.get("localVerified") is True and
                  ((capture.get("stateVerified") is True and
                    capture.get("outcome") == "captured") or brief_race) and
                  isinstance(path_text, str) and path_text != "")
            if not ok:
                missing.append(f"capture-{label}")
                continue
            path = Path(path_text)
            try:
                resolved = path.resolve()
                if not resolved.is_relative_to(self.run_dir.resolve()):
                    ok = False
                else:
                    data = resolved.read_bytes()
                    sha = hashlib.sha256(data).hexdigest().upper()
                    if sha != str(capture.get("sha256", "")).upper():
                        ok = False
                    dims = trademark.jpeg_dimensions(data)
                    if dims is None:
                        ok = False
            except OSError:
                ok = False
            if not ok:
                missing.append(f"capture-{label}-file")
            elif brief_race:
                if not self._capture_brief_transition_final_ok(
                        capture, lines, stream):
                    missing.append(f"capture-{label}-trigger")
            elif not self._capture_trigger_final_ok(capture, lines, stream):
                missing.append(f"capture-{label}-trigger")
        first_capture = next((c for c in record["captures"]
                              if c["label"] == "first_gameplay"), None)
        if not (first_capture and first_capture.get("localVerified") and
                first_capture.get("stateVerified") and
                first_capture.get("outcome") == "captured"):
            missing.append("first-gameplay-capture")

        # Exit / terminal evidence uniqueness and exact tokens.
        exit_req = [raw for raw in tail
                    if raw.startswith("SSSV_NATIVE_EXIT_REQUEST ")]
        if len(exit_req) != 1 or exit_req[0] != (
                "SSSV_NATIVE_EXIT_REQUEST reason=user-exit"):
            missing.append("exit-request")
        verdicts = [raw for raw in tail
                    if raw.startswith("SSSV_NATIVE_VERDICT ")]
        if len(verdicts) != 1 or not _VERDICT_RE.fullmatch(verdicts[0]):
            missing.append("terminal-verdict-pass-user-exit")
        native_results = [raw for raw in tail
                          if raw.startswith("SSSV_NATIVE_RESULT ")]
        if len(native_results) != 1 or native_results[0] != (
                "SSSV_NATIVE_RESULT PASS"):
            missing.append("terminal-native-result-pass")
        results = [raw for raw in tail if raw.startswith("RESULT: ")]
        if len(results) != 1 or results[0] != "RESULT: PASS":
            missing.append("terminal-result-pass")
        app_exits = [raw for raw in tail if raw.startswith("APP_EXIT=")]
        if len(app_exits) != 1 or app_exits[0] != "APP_EXIT=clean":
            missing.append("terminal-app-exit-clean")
        exit_action = (exit_actions[0] if len(exit_actions) == 1 else None)
        if exit_action is None or exit_action.get("status") != "confirmed":
            missing.append("exit-action")
        if events.get("unexpectedMenu") is not None:
            missing.append("unexpected-menu")
        if record.get("inputFailure") is not None:
            missing.append("input-response")
        stall = record.get("stall")
        if isinstance(stall, dict):
            mismatch = False
            if not ready_progress:
                mismatch = True
            else:
                last = ready_progress[-1]
                if (stall.get("lastProgressFrame") != last["frame"] or
                        stall.get("lastProgressTick") != last["gtick"] or
                        stall.get("lastProgressLineIndex") !=
                        last["line_index"]):
                    mismatch = True
            expected_window = round(self.stall_timeout_s * 1000.0, 2)
            no_progress = stall.get("noProgressMs")
            window = stall.get("stallWindowMs")
            if (stall.get("classification") != "main-thread-stall" or
                    not _finite_float(no_progress) or
                    not _finite_float(window) or
                    window != expected_window or
                    float(no_progress) < float(window)):
                mismatch = True
            heartbeat = stall.get("lastHeartbeat")
            if isinstance(heartbeat, dict):
                index = heartbeat.get("line_index")
                if (not isinstance(index, int) or index < 0 or
                        index >= len(lines)):
                    mismatch = True
                else:
                    parsed = self._parse_heartbeat(
                        op._strip_cr(lines[index]), index)
                    if parsed != heartbeat:
                        mismatch = True
            elif heartbeat is not None:
                mismatch = True
            if mismatch:
                missing.append("stall-evidence-mismatch")
        control_release = record.get("controlRelease")
        if isinstance(control_release, dict):
            expected_timeout = round(
                self.control_release_timeout_s * 1000.0, 2)
            gameplay_elapsed = control_release.get("gameplayElapsedMs")
            frame_tick_match = any(
                r["frame"] == control_release.get("lastFrame") and
                r["gtick"] == control_release.get("lastTick")
                for r in ready_progress)
            if (control_release.get("classification") !=
                    "player-not-controllable" or
                    control_release.get("sourceMinTicks") !=
                    CONTROL_RELEASE_SOURCE_MIN_TICKS or
                    control_release.get("sourceMinSeconds") !=
                    CONTROL_RELEASE_SOURCE_MIN_SECONDS or
                    control_release.get("timeoutSeconds") != round(
                        self.control_release_timeout_s, 3) or
                    control_release.get("pcan") != 0 or
                    not _finite_float(gameplay_elapsed) or
                    float(gameplay_elapsed) < expected_timeout or
                    control_release.get("progressAdvancing") is not True or
                    not frame_tick_match):
                missing.append("control-release-evidence-mismatch")
        if record.get("failureClassification") is not None:
            missing.append(record["failureClassification"])
        if record.get("fatal") is not None:
            missing.append("fatal")

        # Preserve order while removing duplicates.
        deduped = []
        for item in missing:
            if item not in deduped:
                deduped.append(item)
        record["missingEvidence"] = deduped
        record["observerComplete"] = not deduped
        self._write_record()
        return record

    def _capture_brief_transition_final_ok(self, capture: dict,
                                           lines: list[str],
                                           stream: dict) -> bool:
        index = capture.get("triggerLineIndex")
        line = capture.get("triggerLine")
        if (not isinstance(index, int) or index < 0 or index >= len(lines) or
                op._strip_cr(lines[index]) != line):
            return False
        rec = next((r for r in stream["detail"]
                    if r["line_index"] == index), None)
        if rec is None or not og.is_inlevel_mission_brief(rec):
            return False
        return any(r["line_index"] > index and
                   og.is_gameplay_ready_detail(r)
                   for r in stream["detail"])

    def _capture_trigger_final_ok(self, capture: dict, lines: list[str],
                                  stream: dict) -> bool:
        """Re-verify a capture's trigger record against the fresh final log."""
        index = capture.get("triggerLineIndex")
        line = capture.get("triggerLine")
        if (not isinstance(index, int) or index < 0 or index >= len(lines) or
                op._strip_cr(lines[index]) != line):
            return False
        label = capture.get("label")
        if label == "pre_start":
            rec = next((r for r in stream["scene"]
                        if r["line_index"] == index), None)
            return rec is not None and istart.is_start_ready_scene(rec)
        menu_preds = {
            "pre_bank_menu": og.is_bank_select,
            "pre_bank_confirm": og.is_bank_menu_select,
            "pre_zone_select": og.is_zone_select,
            "pre_mission_brief": og.is_mission_brief,
            "pre_inlevel_brief": og.is_inlevel_mission_brief,
        }
        if label in menu_preds:
            rec = next((r for r in stream["detail"]
                        if r["line_index"] == index), None)
            return rec is not None and bool(menu_preds[label](rec))
        if label == "first_gameplay" or (isinstance(label, str) and
                                         label.startswith("pre_")):
            prog = next((r for r in stream["progress"]
                         if r["line_index"] == index), None)
            if prog is None or not og.is_gameplay_progress_ready(prog):
                return False
            details = [r for r in stream["detail"]
                       if r["line_index"] <= index]
            return bool(details) and og.is_gameplay_ready_detail(details[-1])
        return False

    def _verify_action_final(self, action: dict, lines: list[str],
                             stream: dict, missing: list[str]) -> None:
        name = action["name"]
        if name == "inlevel_brief" and action.get(
                "status") == "already-dismissed":
            capture = action.get("preCapture") or {}
            if (capture.get("outcome") != "state-changed-during-capture" or
                    capture.get("localVerified") is not True):
                missing.append(f"capture-pre-{name}")
            trigger_index = action.get("triggerLineIndex")
            trigger_line = action.get("triggerLine")
            if (trigger_index is None or trigger_index < 0 or
                    trigger_index >= len(lines) or
                    op._strip_cr(lines[trigger_index]) != trigger_line):
                missing.append(f"action-{name}-trigger")
            else:
                trig = next((r for r in stream["detail"]
                             if r["line_index"] == trigger_index), None)
                if trig is None or not og.is_inlevel_mission_brief(trig):
                    missing.append(f"action-{name}-trigger")
            post = action.get("postcondition")
            if (not isinstance(post, dict) or
                    not isinstance(post.get("line_index"), int) or
                    post["line_index"] <= (trigger_index or -1) or
                    post["line_index"] >= len(lines) or
                    op._strip_cr(lines[post["line_index"]]) != post.get("line")):
                missing.append(f"action-{name}-postcondition")
                return
            post_rec = next((r for r in stream["detail"]
                             if r["line_index"] == post["line_index"]), None)
            if post_rec is None or not og.is_gameplay_ready_detail(post_rec):
                missing.append(f"action-{name}-postcondition")
            return
        if action.get("status") != "confirmed":
            missing.append(f"action-{name}-confirmed")
            return
        sent = action.get("inputSent")
        if not isinstance(sent, dict) or sent.get("ok") is not True:
            missing.append(f"action-{name}-input")
            return
        capture = action.get("preCapture") or {}
        if (capture.get("outcome") != "captured" or
                capture.get("localVerified") is not True or
                capture.get("stateVerified") is not True):
            missing.append(f"capture-pre-{name}")
        # Precondition trigger line must exist verbatim in the final log.
        trigger_index = action.get("triggerLineIndex")
        trigger_line = action.get("triggerLine")
        if (trigger_index is None or trigger_index < 0 or
                trigger_index >= len(lines) or
                op._strip_cr(lines[trigger_index]) != trigger_line):
            missing.append(f"action-{name}-trigger")
        post = action.get("postcondition")
        if not isinstance(post, dict) or post.get("line_index") is None:
            missing.append(f"action-{name}-postcondition")
            return
        post_index = post["line_index"]
        sent_after = action.get("sentAfterLineIndex")
        if (sent_after is None or post_index <= sent_after or
                post_index >= len(lines) or
                op._strip_cr(lines[post_index]) != post.get("line")):
            missing.append(f"action-{name}-postcondition")
            return
        if name == "start":
            causal = action.get("evidence", {}).get("causal", {})
            prev = -1
            for key in ("ready", "startBitSeen", "transitionEntered",
                        "transitionPending", "overlay2BankSelect"):
                item = causal.get(key)
                if item is None or item["line_index"] <= prev or \
                        item["line_index"] > post_index:
                    missing.append(f"action-{name}-causal")
                    break
                if op._strip_cr(lines[item["line_index"]]) != item["line"]:
                    missing.append(f"action-{name}-causal")
                    break
                prev = item["line_index"]
        elif name in ("bank_menu", "bank_confirm", "zone_select",
                      "mission_brief", "inlevel_brief"):
            found = next((r for r in stream["detail"]
                          if r["line_index"] == post_index), None)
            if found is None:
                missing.append(f"action-{name}-postcondition")
            elif name == "bank_menu" and not og.is_bank_menu_select(found):
                missing.append(f"action-{name}-postcondition")
            elif name == "bank_confirm" and not (
                    og.is_zone_select(found) or og.is_mission_brief(found) or
                    og.is_gameplay_ready_detail(found)):
                missing.append(f"action-{name}-postcondition")
            elif name == "zone_select" and not (
                    og.is_mission_brief(found) or
                    og.is_gameplay_ready_detail(found)):
                missing.append(f"action-{name}-postcondition")
            elif name == "mission_brief" and not og.is_gameplay_ready_detail(
                    found):
                missing.append(f"action-{name}-postcondition")
            elif name == "inlevel_brief" and not og.is_gameplay_ready_detail(
                    found):
                missing.append(f"action-{name}-postcondition")
        elif name in ("stick_probe", "action_a") or name.startswith("soak_"):
            post_rec = next((r for r in stream["progress"]
                             if r["line_index"] == post_index), None)
            ref = action.get("reference") or {}
            ref_rec = next((r for r in stream["progress"]
                            if r["line_index"] == ref.get("line_index")),
                           None)
            if (post_rec is None or ref_rec is None or
                    not og.is_gameplay_progress_ready(post_rec) or
                    not og.is_gameplay_progress_ready(ref_rec) or
                    ref_rec.get("line") != ref.get("line") or
                    ref_rec.get("frame") != ref.get("frame") or
                    ref_rec.get("seq") != ref.get("seq")):
                missing.append(f"action-{name}-response-evidence")
                return
            ready_window = [
                r for r in stream["progress"]
                if (ref_rec["frame"] < r["frame"] <= post_rec["frame"] and
                    og.is_gameplay_progress_ready(r))]
            if action["kind"] == "stick":
                if not og.stick_response_observed(ref_rec, ready_window):
                    missing.append(f"action-{name}-response-evidence")
            else:
                if not og.a_response_observed(ref_rec, ready_window):
                    missing.append(f"action-{name}-response-evidence")
        elif name == "exit":
            event = next((v for v in [self.record["events"].get(
                "exitRequest")] if v), None)
            if event is None or event["line_index"] != post_index or \
                    not op._strip_cr(lines[post_index]).startswith(
                        "SSSV_NATIVE_EXIT_REQUEST reason=user-exit"):
                missing.append("action-exit-postcondition")
            response = (sent.get("response")
                        if isinstance(sent.get("response"), dict) else {})
            if ("buttons" in response and
                    response.get("buttons") != EXIT_BUTTONS):
                missing.append("action-exit-chord")
            if ("durationMs" in response and
                    (not isinstance(response.get("durationMs"), (int, float))
                     or float(response["durationMs"]) < EXIT_HOLD_MS)):
                missing.append("action-exit-chord")


def parse_args(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--nro", required=True)
    parser.add_argument("--expected-sha256", required=True)
    parser.add_argument("--remote", default=pr.DEFAULT_REMOTE)
    parser.add_argument("--log-path", default=pr.DEFAULT_LOG_PATH)
    parser.add_argument("--timeout", type=int, default=DEFAULT_TIMEOUT_S)
    parser.add_argument("--run-id", default="")
    parser.add_argument("--save-id", default="")
    return parser.parse_args(argv)


def validate_inputs(args):
    run_id = args.run_id or hil.new_run_id("nxlink-gameplay")
    save_id = args.save_id or default_save_id(run_id)
    try:
        nxr.validate_save_id(save_id)
    except nxr.NxlinkError as exc:
        raise hil.HilError(str(exc)) from exc
    args.save_id = save_id
    args.run_id = run_id
    args.args = f"--save-id={save_id}"
    inputs = pr.validate_inputs(args, require_bounded=False)
    # Shared grammar validates the exact final args string with run-id too.
    final = nxr.validate_game_launch_args(args.args, run_id,
                                          require_bounded=False)
    inputs["save_id"] = save_id
    inputs["args"] = args.args
    inputs["validated_args"] = final
    return inputs


def main(argv=None) -> int:
    try:
        args = parse_args(argv)
        inputs = validate_inputs(args)
    except (hil.HilError, SystemExit, ValueError) as exc:
        print(json.dumps({"mode": "interactive-gameplay",
                          "error": f"{type(exc).__name__}: {exc}"},
                         indent=2, sort_keys=True))
        return 2
    local_nro = inputs["local_nro"]
    expected = inputs["expected"]
    remote = inputs["remote"]
    log_path = inputs["log_path"]
    run_id = inputs["run_id"]
    save_id = inputs["save_id"]
    run_dir = inputs["run_dir"]
    save_remote = og.expected_save_path(save_id)
    client = hil.SwitchClient()
    observer = GameplayObserver(
        run_id, save_id, run_dir / "nxlink.stdout.log", run_dir,
        timeout_s=args.timeout)
    result = None
    error = None
    save_hash_before = None
    save_hash_after = None

    def probe_hash(path):
        fn = getattr(client, "hash_file", None)
        if not callable(fn):
            return {"performed": False, "reason": "hash_file unavailable"}
        try:
            data = fn(path)
            return {"performed": True, "response": data}
        except Exception as exc:
            return {"performed": True,
                    "error": f"{type(exc).__name__}: {exc}"}

    try:
        with hil.device_lock("nxlink-interactive-gameplay"):
            save_hash_before = probe_hash(save_remote)
            try:
                result = nxr.run_nxlink(
                    client, local_nro=local_nro, remote_path=remote,
                    args=inputs["args"], marker="", timeout_s=args.timeout,
                    log_path=log_path, expected_sha256=expected,
                    run_id=run_id, run_dir=run_dir, foreground="normal",
                    require_capture=False, wait_ready_s=0, ensure=False,
                    input_plan=None, conditional=observer,
                    post_capture=False, restore=False, normal_mode=True)
            finally:
                try:
                    final_elapsed = _result_elapsed_ms(result)
                    final_text = observer._fresh_text()
                    if final_elapsed is not None and final_text is not None:
                        observer.observe(client, final_text,
                                         final_elapsed, True,
                                         allow_input=False)
                except Exception as exc:
                    observer.record["finalObserveError"] = (
                        f"{type(exc).__name__}: {exc}")
                try:
                    nxlink_result = (result.get("nxlink")
                                     if isinstance(result, dict) else None)
                    if (isinstance(nxlink_result, dict) and
                            nxlink_result.get("timedOut") is True and
                            observer.record.get("failureClassification")
                            is None and
                            observer.record.get("inputFailure") is None):
                        observer.record["failureClassification"] = "timeout"
                except Exception as exc:
                    observer.record["timeoutClassifyError"] = (
                        f"{type(exc).__name__}: {exc}")
                observer.finalize()
            save_hash_after = probe_hash(save_remote)
    except Exception as exc:
        error = f"{type(exc).__name__}: {exc}"
    observer_complete = bool(observer.record.get("observerComplete"))
    inputs_cleared = bool(result and result.get("inputCleared"))
    input_plan_absent = bool(
        isinstance(result, dict) and result.get("inputPlan") == [])
    summary = {
        "runId": run_id,
        "mode": "interactive-gameplay",
        "saveId": save_id,
        "expectedSavePath": save_remote,
        "result": result,
        "error": error,
        "observer": observer.record,
        "inputCleared": inputs_cleared,
        "inputPlanAbsent": input_plan_absent,
        "observerComplete": observer_complete,
        "isolatedSaveHashBefore": save_hash_before,
        "isolatedSaveHashAfter": save_hash_after,
        "restorePerformed": False,
        "restoreRequired": True,
        "failureRecoveryRequired": not (
            result is not None and result.get("verdict") == "PASS" and
            observer_complete),
    }
    try:
        run_dir.mkdir(parents=True, exist_ok=True)
        _atomic_write_json(run_dir / "interactive-gameplay-summary.json",
                           summary)
    except (OSError, TypeError, ValueError) as exc:
        summary["summaryWriteError"] = f"{type(exc).__name__}: {exc}"
    print(json.dumps(summary, indent=2, sort_keys=True))
    ok = (result is not None and result.get("verdict") == "PASS" and
          observer_complete and inputs_cleared and input_plan_absent and
          error is None)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
