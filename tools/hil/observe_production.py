#!/usr/bin/env python3
"""Multi-stage in-window screenshot observer for production native builds.

Reuses the existing trademark trigger predicate and guarded screenshot rules
from observe_trademark.py, and runs only through the existing nxlink_runner
conditional callback under the exclusive device lock. It does not add a new
hardware-control path and never takes a post-exit/HOME screenshot.

Scene identity comes exclusively from the production read-only marker emitted
by the native renderer after the presentation path returned success:

  SSSV_NATIVE_SCENE_PRESENTED frame=.. seq=.. src=.. state=.. ...

The marker carries a producer-side snapshot captured on thread 7 for the exact
frame context that built the display list. Sprite counts, overlay load lines,
and PROGRESS elapsed values are never used as scene identity.

Stages:
  * trademark       exact pre-existing frame 11..48 draws=1 rects=38 predicate
  * overlay2_intro  presented overlay-2 scene with level=36 (DMA_INTRO), id=0
  * post_intro      presented post-intro broadcast scene (state 1/2/9) after a
                    presented overlay-2 level-36 scene (completion/continuation
                    evidence beyond the former frame-562 failure)
  * newscaster      presented newscaster scene (overlay-1 state 2, no spin)
  * title_screen    presented actual title scene (overlay-1 state 3, no spin)
  * press_start     presented title scene with PRESS START eligibility, a
                    connected controller, and the exact draw branch taken
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import time
from pathlib import Path

import observe_trademark as trademark

STAGES = ("trademark", "overlay2_intro", "post_intro", "newscaster",
          "title_screen", "press_start")
SCENE_STAGES = ("overlay2_intro", "post_intro", "newscaster",
                "title_screen", "press_start")

# Any of these lines ends the in-game observation window for every stage.
TERMINAL_PREFIXES = (
    "SSSV_NATIVE_FATAL",
    "SSSV_NATIVE_GFX_REPORT",
    "SSSV_NATIVE_GFX_TRANSLATE_FAIL",
    "SSSV_NATIVE_GAME failure",
    "SSSV_NATIVE_LEVEL fail",
    "SSSV_NATIVE_VERDICT",
    "SSSV_NATIVE_RESULT",
    "RESULT:",
    "APP_EXIT=",
    "SSSV_NATIVE_APP_EXIT",
    "SSSV_NATIVE_PRECHECK",
)

_SCENE_RE = re.compile(
    r"^SSSV_NATIVE_SCENE_PRESENTED frame=(\d+) seq=(\d+) src=(\d+) "
    r"state=(\d+) overlay_state=(\d+) ctrl=(\d+) tcnt=(\d+) pwin=(\d+) "
    r"pdrawn=(\d+) spin=(\d+) nidx=(\d+) timer=(\d+) level=(\d+) "
    r"overlay_id=(\d+) progress=(\d+) input_mode=(\d+) attract=(\d+) "
    r"camui=(\d+) menu0=(\d+) init=(\d+) c0426=(\d+) "
    r"ready=(\d+) pad=(\d+) g00c=(\d+) g020=(\d+) pending=(\d+)\r?$")


def _complete_lines(text: str) -> list[str]:
    return text.split("\n")[:-1]


def _strip_cr(line: str) -> str:
    return line.rstrip("\r")


def _tail_after_run_id(lines: list[str], run_id: str):
    if not run_id:
        return None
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


def _parse_scene(line: str):
    m = _SCENE_RE.fullmatch(_strip_cr(line))
    if not m:
        return None
    values = [int(m.group(i)) for i in range(1, 27)]
    if values[0] < 1 or values[2] not in (0, 1, 2):
        return None
    return {
        "line": _strip_cr(line),
        "frame": values[0],
        "seq": values[1],
        "src": values[2],
        "state": values[3],
        "overlay_state": values[4],
        "ctrl": values[5],
        "tcnt": values[6],
        "pwin": values[7],
        "pdrawn": values[8],
        "spin": values[9],
        "nidx": values[10],
        "timer": values[11],
        "level": values[12],
        "overlay_id": values[13],
        "progress": values[14],
        "input_mode": values[15],
        "attract": values[16],
        "camui": values[17],
        "menu0": values[18],
        "init": values[19],
        "c0426": values[20],
        "start_ready": values[21],
        "pad": values[22],
        "guard00c": values[23],
        "guard020": values[24],
        "transition_pending": values[25],
    }


def _scene_stream(lines: list[str], start: int):
    """Return (valid_records, anomalies, malformed).

    Complete scene records must be strictly increasing in both frame and seq;
    exact duplicates and stale/out-of-order records are ignored as evidence
    (and recorded as anomalies) so they cannot create a second transition or
    override the latest valid scene.
    """
    records = []
    anomalies = []
    malformed = False
    last_frame = None
    last_seq = None
    seen = set()
    for i in range(start, len(lines)):
        raw = _strip_cr(lines[i])
        if not raw.startswith("SSSV_NATIVE_SCENE_PRESENTED"):
            continue
        rec = _parse_scene(raw)
        if rec is None:
            malformed = True
            anomalies.append((i, "malformed"))
            continue
        key = (rec["frame"], rec["seq"])
        if (key in seen or
                (last_frame is not None and
                 (rec["frame"] <= last_frame or rec["seq"] <= last_seq))):
            anomalies.append((i, "stale-or-duplicate"))
            continue
        seen.add(key)
        last_frame = rec["frame"]
        last_seq = rec["seq"]
        rec["line_index"] = i
        records.append(rec)
    return records, anomalies, malformed


def _is_overlay2_intro(rec) -> bool:
    return (rec["src"] == 2 and rec["level"] == 36 and
            rec["overlay_id"] == 0)


def _is_title_scene(rec) -> bool:
    return (rec["src"] == 1 and rec["state"] == 3 and rec["spin"] == 0 and
            rec["overlay_state"] == 1)


def _is_press_start_drawn(rec) -> bool:
    return (_is_title_scene(rec) and rec["pwin"] == 1 and
            rec["ctrl"] == 1 and rec["pdrawn"] == 1 and rec["tcnt"] < 1800)


def _is_newscaster_scene(rec) -> bool:
    return (rec["src"] == 1 and rec["state"] == 2 and rec["spin"] == 0 and
            rec["overlay_state"] == 1)


def _is_post_intro_broadcast(rec) -> bool:
    return (rec["src"] == 1 and rec["state"] in (1, 2, 9) and
            rec["spin"] == 0 and rec["overlay_state"] == 1)


def _is_trademark_scene(rec) -> bool:
    return (rec["src"] == 1 and rec["state"] == 0 and rec["spin"] == 0 and
            rec["overlay_state"] == 1)


def _scene_trigger(rec: dict, **extra) -> dict:
    result = {
        "triggerLine": rec["line"],
        "triggerLineIndex": rec["line_index"],
        "triggerFrame": rec["frame"],
        "triggerSeq": rec["seq"],
        "scene": dict(rec),
    }
    result.update(extra)
    return result


def _stage_matches_latest(stage_name: str, records: list[dict]) -> bool:
    if not records:
        return False
    latest = records[-1]
    if stage_name == "overlay2_intro":
        return _is_overlay2_intro(latest)
    if stage_name == "post_intro":
        return (_is_post_intro_broadcast(latest) and
                any(_is_overlay2_intro(r) and
                    r["line_index"] < latest["line_index"] for r in records))
    if stage_name == "newscaster":
        return _is_newscaster_scene(latest)
    if stage_name == "title_screen":
        return _is_title_scene(latest)
    if stage_name == "press_start":
        return _is_press_start_drawn(latest)
    return False


def detect_stages(text: str, run_id: str) -> dict:
    """Return every stage whose exact trigger currently matches complete text."""
    lines = _complete_lines(text)
    found = {}
    start = _tail_after_run_id(lines, run_id)
    if start is None:
        return found
    if _has_terminal_after_run_id(lines, start) is not None:
        return found

    records, anomalies, malformed = _scene_stream(lines, start)

    # Trademark keeps the exact pre-existing frame 11..48 draw predicate AND
    # requires an authoritative presented scene marker (overlay-1 state 0,
    # overlay_state 1, no spin) recorded before the triggering sprite frame.
    # A missing marker never falls back to the sprite heuristic.
    if not records:
        return found
    if trademark.eligible(text, run_id):
        last_idx = None
        for i in range(len(lines) - 1, start - 1, -1):
            if lines[i].startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "):
                last_idx = i
                break
        latest_presented = trademark.latest_presented(text)
        scene_ok = (not malformed and
                    _is_trademark_scene(records[-1]) and
                    last_idx is not None and
                    records[-1]["line_index"] < last_idx)
        if scene_ok and latest_presented is not None:
            info = {
                "triggerLine": latest_presented["line"],
                "triggerLineIndex": last_idx,
                "triggerFrame": latest_presented["frame"],
                "triggerSeq": latest_presented["seq"],
                "triggerDraws": latest_presented["draws"],
                "triggerRects": latest_presented["rects"],
                "sceneEvidence": "scene-marker+exact-trademark-window",
                "scene": dict(records[-1]),
            }
            found["trademark"] = info

    if malformed:
        return found

    latest = records[-1]
    if _is_overlay2_intro(latest):
        found["overlay2_intro"] = _scene_trigger(latest)
    if _is_post_intro_broadcast(latest):
        proof = None
        for rec in reversed(records[:-1]):
            if _is_overlay2_intro(rec):
                proof = rec
                break
        if proof is not None:
            found["post_intro"] = _scene_trigger(
                latest,
                overlay2ProofLine=proof["line"],
                overlay2ProofLineIndex=proof["line_index"],
                overlay2ProofFrame=proof["frame"],
                overlay2ProofSeq=proof["seq"])
    if _is_newscaster_scene(latest):
        found["newscaster"] = _scene_trigger(latest)
    if _is_title_scene(latest):
        found["title_screen"] = _scene_trigger(
            latest,
            pressStartEligible=bool(latest["pwin"] == 1),
            controllerConnected=bool(latest["ctrl"] == 1),
            pressStartDrawn=bool(latest["pdrawn"] == 1),
            titleCounter=latest["tcnt"])
    if _is_press_start_drawn(latest):
        found["press_start"] = _scene_trigger(
            latest,
            pressStartEligible=True,
            controllerConnected=True,
            pressStartDrawn=True,
            titleCounter=latest["tcnt"])
    return found


class ProductionObserver:
    """run_nxlink conditional callback with bounded per-stage captures."""

    def __init__(self, run_id: str, stdout_path, run_dir,
                 timeout_s: int = 150, max_capture_timeout_s: float = 5.0,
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
                    "terminatedDuringCapture": False,
                    "transitionedDuringCapture": False,
                    "freshLogIdentityInvalid": False,
                    "sceneVerified": False,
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
            "finalLogIdentityValid": False,
            "finalSceneAnomalies": [],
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

    def _fresh_text(self):
        try:
            return self.stdout_path.read_text(encoding="utf-8",
                                              errors="replace")
        except OSError as exc:
            self.record["freshLogReadError"] = f"{type(exc).__name__}: {exc}"
            return None

    @staticmethod
    def _anomaly_list(anomalies):
        return [{"lineIndex": index, "kind": kind}
                for index, kind in anomalies]

    def _validate_fresh(self, stage_name: str, fresh: str,
                        trigger_index: int | None, trigger_line: str | None):
        """Return (status, detail, lines, anomalies).

        statuses: ok, identity-invalid, mismatch, terminated, transitioned,
        scene-invalid. Stale/duplicate scene records are not evidence; they
        are persisted as anomalies on the stage record.
        """
        lines = _complete_lines(fresh)
        start = _tail_after_run_id(lines, self.run_id)
        if start is None:
            return "identity-invalid", None, lines, []
        if (trigger_index is None or trigger_index < start or
                trigger_index >= len(lines) or
                _strip_cr(lines[trigger_index]) != trigger_line):
            return "mismatch", None, lines, []
        term = _has_terminal_after_run_id(lines, start)
        if term is not None:
            return "terminated", term, lines, []
        records, anomalies, malformed = _scene_stream(lines, start)
        anomaly_list = self._anomaly_list(anomalies)
        if malformed:
            return "scene-invalid", None, lines, anomaly_list
        for rec in records:
            if rec["line_index"] > trigger_index:
                return "transitioned", rec["line"], lines, anomaly_list
        if stage_name == "trademark":
            # The authoritative scene must be an overlay-1 state 0 record
            # (overlay_state 1, no spin) before the trigger frame. Source
            # state 0 draws the trademark only while its timer is in
            # 11..248; timer 249..260 is a blank gap without a new scene
            # marker. Reject fresh logs whose latest presented sprite frame
            # reached 248, and reject any later scene marker above.
            if not records:
                return "scene-invalid", None, lines, anomaly_list
            latest = records[-1]
            if not (_is_trademark_scene(latest) and
                    latest["line_index"] < trigger_index):
                return "scene-invalid", latest["line"], lines, anomaly_list
            presented = trademark.latest_presented(fresh)
            if presented is None or int(presented["frame"]) >= 248:
                return "scene-invalid", None, lines, anomaly_list
            return "ok", None, lines, anomaly_list
        if not records or records[-1]["line_index"] != trigger_index:
            return "scene-invalid", None, lines, anomaly_list
        if not _stage_matches_latest(stage_name, records):
            return "scene-invalid", records[-1]["line"], lines, anomaly_list
        return "ok", None, lines, anomaly_list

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
        trigger_line = trigger.pop("triggerLine", None)
        trigger_index = trigger.pop("triggerLineIndex", None)
        stage.update({
            "triggerUtc": trigger_utc,
            "triggerElapsedMs": round(float(elapsed_ms), 2),
            "triggerLine": trigger_line,
            "triggerLineIndex": trigger_index,
        })
        for key, value in trigger.items():
            stage[key] = value
        self._write_record()

        fresh = self._fresh_text()
        if fresh is None:
            stage.update({
                "outcome": "fresh-log-unavailable",
                "freshLogUnavailable": True,
                "sceneVerified": False,
            })
            self._write_record()
            return True

        status, detail, _lines, anomalies = self._validate_fresh(
            stage_name, fresh, trigger_index, trigger_line)
        stage["freshLogAnomaliesBeforeCapture"] = anomalies
        if status != "ok":
            self._record_pre_capture_failure(stage, status, detail, fresh)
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
                "sceneVerified": False,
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
            capture["sceneVerified"] = False

            # Post-capture bracket: a scene transition or application
            # termination overlapping the asynchronous capture means the JPEG
            # cannot be qualified as a verified capture of the trigger scene.
            fresh_after = self._fresh_text()
            post_status = "fresh-log-unavailable"
            post_detail = None
            post_anomalies = []
            if fresh_after is not None:
                post_status, post_detail, _, post_anomalies = \
                    self._validate_fresh(
                        stage_name, fresh_after, trigger_index, trigger_line)
            scene_ok = (post_status == "ok")
            capture["sceneVerified"] = bool(verified and scene_ok)
            stage.update({
                "returnUtc": return_utc,
                "returnElapsedMs": round(
                    float(elapsed_ms) + (return_mono - trigger_mono) * 1000.0,
                    2),
                "capture": capture,
                "freshLogAnomaliesAfterCapture": post_anomalies,
            })
            if not verified:
                stage.update({
                    "outcome": "capture-unverified",
                    "sceneVerified": False,
                })
            elif not scene_ok:
                self._record_post_capture_failure(
                    stage, post_status, post_detail)
            else:
                stage.update({
                    "outcome": "captured",
                    "sceneVerified": True,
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
                "sceneVerified": False,
            })
        finally:
            if has_old and isinstance(old_timeout, (int, float)):
                client.timeout = old_timeout
        self._write_record()
        return True

    def _record_pre_capture_failure(self, stage, status, detail, fresh):
        if status == "identity-invalid":
            stage.update({
                "outcome": "fresh-log-identity-invalid",
                "freshLogIdentityInvalid": True,
                "sceneVerified": False,
            })
        elif status == "mismatch":
            stage.update({
                "outcome": "fresh-log-mismatch",
                "sceneVerified": False,
            })
        elif status == "terminated":
            stage.update({
                "outcome": "terminated-before-capture",
                "terminatedBeforeCapture": True,
                "terminationLine": detail,
                "latestFrameBeforeRequest": trademark.latest_presented(fresh),
                "sceneVerified": False,
            })
        elif status == "transitioned":
            stage.update({
                "outcome": "transitioned-before-capture",
                "transitionedBeforeCapture": True,
                "transitionLine": detail,
                "latestFrameBeforeRequest": trademark.latest_presented(fresh),
                "sceneVerified": False,
            })
        else:
            stage.update({
                "outcome": "scene-invalid-before-capture",
                "sceneVerified": False,
            })
        self._write_record()

    def _record_post_capture_failure(self, stage, status, detail):
        if status == "terminated":
            stage.update({
                "outcome": "terminated-during-capture",
                "terminatedDuringCapture": True,
                "terminationLine": detail,
                "sceneVerified": False,
            })
        elif status == "transitioned":
            stage.update({
                "outcome": "transitioned-during-capture",
                "transitionedDuringCapture": True,
                "transitionLine": detail,
                "sceneVerified": False,
            })
        elif status in ("scene-invalid", "mismatch"):
            stage.update({
                "outcome": "scene-invalid-during-capture",
                "transitionLine": detail,
                "sceneVerified": False,
            })
        elif status == "identity-invalid":
            stage.update({
                "outcome": "fresh-log-identity-invalid",
                "freshLogIdentityInvalid": True,
                "sceneVerified": False,
            })
        else:
            stage.update({
                "outcome": "scene-verification-unavailable",
                "sceneVerified": False,
            })

    def finalize(self):
        try:
            final = self.stdout_path.read_text(encoding="utf-8",
                                               errors="replace")
        except OSError as exc:
            self.record["finalLogReadError"] = f"{type(exc).__name__}: {exc}"
            self._write_record()
            return self.record
        lines = _complete_lines(final)
        start = _tail_after_run_id(lines, self.run_id)
        self.record["finalLogIdentityValid"] = start is not None
        if start is not None:
            self.record["finalTerminationLine"] = _first_terminal_line(
                lines[start:])
            _, final_anomalies, _ = _scene_stream(lines, start)
            self.record["finalSceneAnomalies"] = self._anomaly_list(
                final_anomalies)
        else:
            self.record["finalTerminationLine"] = None
            self.record["finalSceneAnomalies"] = []
        self._write_record()
        return self.record
