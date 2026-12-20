#!/usr/bin/env python3
"""Safe interactive startup/title/config-menu-only HIL observer.

Normal-mode launch (no bounded test arguments) with a fresh isolated save id.
Every input is one-shot, preceded by a fresh guarded locally-verified
screenshot and a fresh-log state precondition, and followed by an observed
state postcondition emitted by the application's bounded GUI markers
(SSSV_NATIVE_GUI_STATE / _SETTINGS / _CONFIRM).

Safety boundaries (D-79 and project launch/save policies):
* Never sends PLUS/START at the title (BANK SELECT / save-slot / gameplay are
  forbidden); the only inputs are RSTICK, DPAD directions, A, B and the single
  documented MINUS+ZR exit chord.
* Fail closed on any gameplay/overlay-2 marker, policy violation, log anomaly
  or failed/uncertain input; never retries a failed input and never restarts
  the console.
* Does not restore Sphaira itself (caller uses the established non-restarting
  restore after the run).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import interactive_gameplay as ig  # noqa: E402
import interactive_start as istart  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import observe_production as op  # noqa: E402
import observe_trademark as trademark  # noqa: E402
import production_run as pr  # noqa: E402

EXIT_BUTTONS = ["MINUS", "ZR"]
EXIT_HOLD_MS = 1800
MENU_TAP_MS = 150
ACTION_TIMEOUT_S = 15.0
MAX_CAPTURE_TIMEOUT_S = 5.0
DEFAULT_TIMEOUT_S = 210
ALLOWED_BUTTONS = {"RSTICK", "DDOWN", "DUP", "DLEFT", "DRIGHT", "A", "B"}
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
_PLAYBACK_FORBIDDEN_PREFIXES = (
    "SSSV_NATIVE_GAMEPLAY_PROGRESS",
    "SSSV_NATIVE_STARFIELD_PRESENTED",
    "SSSV_NATIVE_GAMEPLAY_READY",
)
_STEP_RECORD_FIELDS = (
    "name", "kind", "captureLabel", "buttons", "durationMs", "status",
    "preCapture", "triggerLine", "triggerLineIndex", "sentAfterLineIndex",
    "sentElapsedMs", "inputSent", "postcondition", "confirmedElapsedMs",
)
SETTING_KEYS = ("version", "master", "music", "sfx", "muted", "fps", "mode",
                "deadzone", "scale", "opacity", "diag", "rebuild")
SCENARIOS = (
    "warm", "menu", "rebuild-cancel-confirm", "verify-rebuilt",
    "warm-after-rebuild", "settings-change", "settings-verify",
    "settings-final-verify",
)


def _atomic_write_json(path: Path, obj) -> None:
    data = json.dumps(obj, indent=2, sort_keys=True).encode("utf-8")
    tmp = path.with_name(f"{path.name}.tmp.{os.getpid()}")
    try:
        with open(tmp, "wb") as fh:
            fh.write(data)
            fh.flush()
            try:
                os.fsync(fh.fileno())
            except OSError:
                pass
        os.replace(tmp, path)
    finally:
        try:
            if tmp.exists():
                tmp.unlink()
        except OSError:
            pass


def _tokens(raw: str, prefix: str) -> dict:
    out: dict[str, str] = {}
    for token in raw[len(prefix):].split():
        if "=" in token:
            key, value = token.split("=", 1)
            out[key] = value
    return out


def _int(value, default=None):
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def _parse_state_line(raw: str, index: int):
    d = _tokens(raw, "SSSV_NATIVE_GUI_STATE ")
    if not d:
        return None
    d["_line"] = raw
    d["_line_index"] = index
    return d


def _parse_settings_line(raw: str, index: int):
    d = _tokens(raw, "SSSV_NATIVE_GUI_SETTINGS ")
    if not d:
        return None
    out = {"_line": raw, "_line_index": index}
    for key in SETTING_KEYS:
        if key in d:
            out[key] = _int(d[key], d[key])
    return out


def _parse_confirm_line(raw: str, index: int):
    d = _tokens(raw, "SSSV_NATIVE_GUI_CONFIRM ")
    if not d:
        return None
    d["_line"] = raw
    d["_line_index"] = index
    return d


def _settings_subset(settings: dict, expected: dict) -> bool:
    keys = [key for key in (expected or {}) if not key.startswith("_")]
    if not keys:
        return False
    for key in keys:
        if key not in settings or settings.get(key) != expected.get(key):
            return False
    return True


def _clean_settings(settings: dict) -> dict:
    return {key: settings[key] for key in SETTING_KEYS if key in settings}


def _public_step(step: dict) -> dict:
    return {key: step.get(key) for key in _STEP_RECORD_FIELDS}


def _is_intro_scene_tokens(tokens: dict) -> bool:
    return (str(tokens.get("src")) == "2" and
            str(tokens.get("state")) == "0" and
            str(tokens.get("overlay_id")) == "0" and
            str(tokens.get("level")) in ("0", "36"))


def _is_intro_scene_record(rec: dict) -> bool:
    return (rec.get("src") == 2 and rec.get("state") == 0 and
            rec.get("overlay_id") == 0 and rec.get("level") in (0, 36))


def validate_state_path(path: Path) -> Path:
    resolved = Path(path).resolve()
    root = Path(hil.REPO_ROOT).resolve()
    if not resolved.is_relative_to(root):
        raise hil.HilError("state file must stay inside the repository")
    if resolved.suffix.lower() != ".json":
        raise hil.HilError("state file must have a .json suffix")
    if resolved.is_symlink() or (resolved.exists() and not resolved.is_file()):
        raise hil.HilError("state file must be a regular file")
    return resolved


def load_state_file(path: Path, require_changed: bool = True) -> dict:
    p = Path(path)
    if p.is_symlink() or not p.is_file():
        raise hil.HilError("state file is missing or not a regular file")
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise hil.HilError(
            f"state file unreadable: {type(exc).__name__}: {exc}") from exc
    if not isinstance(data, dict):
        raise hil.HilError("state file must contain a JSON object")
    for key in ("originalSettings", "changedSettings"):
        block = data.get(key)
        if not isinstance(block, dict):
            raise hil.HilError(f"state file missing {key} object")
        for setting in SETTING_KEYS:
            value = block.get(setting)
            if isinstance(value, bool) or not isinstance(value, int):
                raise hil.HilError(
                    f"state file {key}.{setting} must be an integer")
    if data.get("masterDirection") not in ("left", "right"):
        raise hil.HilError("state file masterDirection must be left or right")
    # The recorded save id is provenance for the change run; the verify
    # launch uses its own fresh isolated save id.
    recorded_save = data.get("saveId")
    if not isinstance(recorded_save, str) or not recorded_save:
        raise hil.HilError("state file saveId must be a non-empty string")
    try:
        nxr.validate_save_id(recorded_save)
    except nxr.NxlinkError as exc:
        raise hil.HilError(f"state file saveId invalid: {exc}") from exc
    if require_changed:
        orig = data["originalSettings"]
        changed = data["changedSettings"]
        for setting in ("master", "muted", "fps", "diag"):
            if orig.get(setting) == changed.get(setting):
                raise hil.HilError(
                    f"state file changedSettings.{setting} was not changed")
    return data


def _strip_line(raw: str) -> str:
    return op._strip_cr(raw)


class MenuObserver:
    """State-triggered controller-only configuration menu observer."""

    def __init__(self, run_id: str, save_id: str, scenario: str,
                 stdout_path, run_dir, timeout_s: int = DEFAULT_TIMEOUT_S,
                 state_file=None, expect_source: str = "archive",
                 expect_settings=None, expect_restored=None):
        self.run_id = run_id
        self.save_id = nxr.validate_save_id(save_id)
        self.expected_save_path = ig.og.expected_save_path(self.save_id)
        self.scenario = scenario
        self.stdout_path = Path(stdout_path)
        self.run_dir = Path(run_dir)
        self.timeout_s = int(timeout_s)
        self.max_capture_timeout_s = MAX_CAPTURE_TIMEOUT_S
        self.action_timeout_s = ACTION_TIMEOUT_S
        self.state_file = Path(state_file) if state_file else None
        self.expect_source = expect_source
        self.expect_settings = dict(expect_settings or {})
        self.expect_restored = dict(expect_restored or {})
        self.record = {
            "runId": run_id,
            "mode": "interactive-menu",
            "scenario": scenario,
            "saveId": self.save_id,
            "expectedSavePath": self.expected_save_path,
            "inputPlan": None,
            "policy": {"modeLine": None, "saveLine": None, "violations": []},
            "originalSettings": None,
            "changedSettings": None,
            "restoredSettings": None,
            "steps": [],
            "captures": [],
            "actions": [],
            "fatal": None,
            "inputFailure": None,
            "failureClassification": None,
            "saveReport": None,
            "exit": {"exitRequestLine": None, "verdictLine": None,
                     "nativeResultLine": None, "resultLine": None,
                     "appExitLine": None},
            "finalLogIdentityValid": False,
            "finalViolations": [],
            "missingEvidence": [],
            "observerComplete": False,
            "restorePerformed": False,
            "restoreRequired": True,
        }
        self._last_text = None
        self._last_elapsed_ms = None
        self._plan = None
        self._cursor = 0
        self._pending = None
        self._action_in_progress = False
        self._exit_sent = False
        self._exit_attempted = False
        self._input_failure_elapsed = None
        self._title_seen = False
        self._last_settings = None
        self._original_settings = None
        self._state_file_loaded = None
        self._recorded_steps = []
        if self.state_file is not None:
            self.record["stateFile"] = str(self.state_file)
        if scenario in ("settings-verify", "settings-final-verify"):
            if self.state_file is None:
                raise hil.HilError(
                    f"scenario {scenario} requires --state-file")
            try:
                self._state_file_loaded = load_state_file(
                    self.state_file, require_changed=True)
            except hil.HilError as exc:
                self.record["stateFileError"] = str(exc)
                raise
        elif scenario == "settings-change":
            if self.state_file is None:
                raise hil.HilError(
                    "scenario settings-change requires --state-file")
            if self.state_file.is_symlink() or self.state_file.exists():
                raise hil.HilError(
                    "settings-change refuses to overwrite an existing state file")

    # ------------------------------------------------------------- records
    def _sync_record_steps(self) -> None:
        self.record["steps"] = [_public_step(step)
                                for step in self._recorded_steps]

    def _record_step(self, step: dict) -> bool:
        if step not in self._recorded_steps:
            self._recorded_steps.append(step)
            return True
        return False

    def _write_record(self) -> None:
        self._sync_record_steps()
        try:
            self.run_dir.mkdir(parents=True, exist_ok=True)
            _atomic_write_json(self.run_dir / "menu.json", self.record)
        except (OSError, TypeError, ValueError) as exc:
            self.record["recordWriteError"] = f"{type(exc).__name__}: {exc}"

    def _fresh_text(self):
        try:
            return self.stdout_path.read_text(encoding="utf-8",
                                              errors="replace")
        except OSError as exc:
            self.record["freshLogReadError"] = f"{type(exc).__name__}: {exc}"
            return None

    def _add_violation(self, reason: str) -> None:
        violations = self.record["policy"]["violations"]
        if reason not in violations:
            violations.append(reason)

    # -------------------------------------------------------------- parsing
    def _build_context(self, lines: list[str], start: int) -> dict:
        tail = [_strip_line(raw) for raw in lines[start:]]
        ctx = {
            "lines": lines, "start": start, "tail": tail,
            "states": [], "settings": [], "confirms": [],
            "modeLines": [], "saveLines": [], "saveIoFails": [],
            "assetsReady": None, "assetsMounted": False,
            "saveReport": None, "exitRequest": None, "verdict": None,
            "nativeResult": None, "result": None, "appExit": None,
            "fatal": None, "terminal": op._first_terminal_line(lines[start:]),
            "violations": [],
        }
        for offset, raw in enumerate(tail):
            index = start + offset
            if raw.startswith("SSSV_NATIVE_GUI_STATE "):
                d = _parse_state_line(raw, index)
                if d is not None:
                    ctx["states"].append(d)
            elif raw.startswith("SSSV_NATIVE_GUI_SETTINGS "):
                d = _parse_settings_line(raw, index)
                if d is not None:
                    ctx["settings"].append(d)
            elif raw.startswith("SSSV_NATIVE_GUI_CONFIRM "):
                d = _parse_confirm_line(raw, index)
                if d is not None:
                    ctx["confirms"].append(d)
            elif raw.startswith("SSSV_NATIVE_MODE "):
                ctx["modeLines"].append((index, raw))
            elif raw.startswith("SSSV_NATIVE_SAVE "):
                ctx["saveLines"].append((index, raw))
            elif raw.startswith("SSSV_NATIVE_SAVE_IO ") and "ok=0" in raw:
                ctx["saveIoFails"].append((index, raw))
            elif raw.startswith("SSSV_NATIVE_ASSETS_READY "):
                d = _tokens(raw, "SSSV_NATIVE_ASSETS_READY ")
                d["_line"] = raw
                d["_line_index"] = index
                ctx["assetsReady"] = d
            elif raw.startswith("SSSV_NATIVE_ASSETS_MOUNTED "):
                ctx["assetsMounted"] = True
            elif raw.startswith("SSSV_NATIVE_SAVE_REPORT "):
                match = _SAVE_REPORT_RE.fullmatch(raw)
                if match:
                    ctx["saveReport"] = {
                        "line": raw, "line_index": index,
                        "id": match.group(1),
                        "reads": int(match.group(2)),
                        "read_fail": int(match.group(3)),
                        "writes": int(match.group(4)),
                        "write_fail": int(match.group(5)),
                        "io_failed": int(match.group(6)),
                        "path": match.group(7)}
            elif raw.startswith("SSSV_NATIVE_SCENE_DETAIL_PRESENTED "):
                tokens = _tokens(raw, "SSSV_NATIVE_SCENE_DETAIL_PRESENTED ")
                if not _is_intro_scene_tokens(tokens):
                    ctx["violations"].append("gameplay-marker")
            elif raw.startswith("SSSV_NATIVE_EXIT_REQUEST "):
                ctx["exitRequest"] = {"line": raw, "line_index": index}
            elif raw.startswith("SSSV_NATIVE_VERDICT "):
                ctx["verdict"] = {"line": raw, "line_index": index}
            elif raw.startswith("SSSV_NATIVE_RESULT "):
                ctx["nativeResult"] = {"line": raw, "line_index": index}
            elif raw.startswith("RESULT: "):
                ctx["result"] = {"line": raw, "line_index": index}
            elif raw.startswith("APP_EXIT="):
                ctx["appExit"] = {"line": raw, "line_index": index}
            if raw.startswith(_TERMINAL_FAIL_PREFIXES) and ctx["fatal"] is None:
                ctx["fatal"] = raw
            if raw.startswith(_PLAYBACK_FORBIDDEN_PREFIXES):
                ctx["violations"].append("gameplay-marker")
        scene_records, anomalies, malformed = op._scene_stream(lines, start)
        ctx["scenes"] = scene_records
        ctx["sceneAnomalies"] = anomalies
        ctx["sceneMalformed"] = malformed
        if malformed:
            ctx["violations"].append("scene-malformed")
        if anomalies:
            ctx["violations"].append("scene-anomalies")
        for rec in scene_records:
            if (rec.get("state") == 10 or
                    (rec.get("src") == 2 and not _is_intro_scene_record(rec))):
                ctx["violations"].append("gameplay-transition")
                break
        return ctx

    def _parse(self, text: str):
        lines = op._complete_lines(text)
        start = op._tail_after_run_id(lines, self.run_id)
        if start is None:
            return None, None
        return lines, self._build_context(lines, start)

    @staticmethod
    def _latest(items):
        return items[-1] if items else None

    def _policy_ready(self, ctx: dict) -> bool:
        mode_lines = ctx["modeLines"]
        save_lines = ctx["saveLines"]
        expected_mode = (f"SSSV_NATIVE_MODE mode=normal seconds=0 "
                         f"stall_seconds=0 run_id={self.run_id}")
        expected_save = (f"SSSV_NATIVE_SAVE mode=isolated id={self.save_id} "
                         f"path={self.expected_save_path} ok=1")
        return (len(mode_lines) == 1 and mode_lines[0][1] == expected_mode and
                len(save_lines) == 1 and save_lines[0][1] == expected_save and
                not ctx["saveIoFails"])

    def _title_ready(self, ctx: dict):
        for rec in ctx["scenes"]:
            if istart.is_start_ready_scene(rec):
                return {"line": rec["line"], "line_index": rec["line_index"],
                        "frame": rec["frame"], "seq": rec["seq"],
                        "kind": "title"}
        return None

    def _assets_ready_trigger(self, ctx: dict, expected_source: str):
        ready = ctx["assetsReady"]
        if ready is None:
            return None
        if expected_source not in ("any", ready.get("source")):
            return None
        if not ctx["assetsMounted"]:
            return None
        return {"line": ready["_line"], "line_index": ready["_line_index"],
                "kind": "assets"}

    def _latest_settings_at(self, ctx: dict, after_index: int = -1):
        for item in reversed(ctx["settings"]):
            if item["_line_index"] > after_index:
                return item
        return None

    def _confirm_after(self, ctx: dict, name: str, result: str,
                       after_index: int):
        for item in ctx["confirms"]:
            if (item["_line_index"] > after_index and
                    item.get("name") == name and
                    item.get("result") == result):
                return {"line": item["_line"], "line_index": item["_line_index"],
                        "kind": "confirm"}
        return None

    # ------------------------------------------------------------- captures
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
            capture["sha256Mismatch"] = {"claimed": claimed, "actual": actual}
            return False
        capture["sha256"] = actual
        capture["bytes"] = len(data)
        dims = trademark.jpeg_dimensions(data)
        capture["width"], capture["height"] = (
            dims if dims is not None else (None, None))
        return dims is not None

    def _capture(self, client, label: str, predicate, trigger: dict,
                 elapsed_ms) -> dict:
        capture = {
            "label": label, "outcome": "not-started",
            "triggerLine": trigger.get("line"),
            "triggerLineIndex": trigger.get("line_index"),
            "triggerFrame": trigger.get("frame"),
            "triggerSeq": trigger.get("seq"),
            "localVerified": False, "stateVerified": False,
            "requestUtc": trademark.utc_now(),
            "requestElapsedMs": round(float(elapsed_ms), 2),
            "sha256": None, "bytes": None, "path": None,
            "width": None, "height": None,
        }
        self.record["captures"].append(capture)
        remaining_ms = self.timeout_s * 1000.0 - float(elapsed_ms)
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
            hil.require_recent_capture()
            fresh = self._fresh_text()
            state_ok = False
            detail = None
            if fresh is not None:
                lines, ctx = self._parse(fresh)
                if ctx is not None:
                    if (ctx["terminal"] is None and
                            not ctx["violations"] and not ctx["fatal"]):
                        state_ok = bool(predicate(ctx))
                        if not state_ok:
                            detail = "precondition-changed"
                    else:
                        detail = "terminal-or-violation"
            capture["stateVerified"] = bool(local_ok and state_ok)
            if not local_ok:
                capture["outcome"] = "capture-unverified"
            elif not state_ok:
                capture["outcome"] = "state-changed-during-capture"
                capture["stateDetail"] = detail
            else:
                capture["outcome"] = "captured"
        except Exception as exc:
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

    # --------------------------------------------------------------- plan
    def _state_wait(self, **expected):
        def wait(ctx):
            st = self._latest(ctx["states"])
            if st is None:
                return False, None
            for key, value in expected.items():
                if str(st.get(key)) != str(value):
                    return False, None
            return True, {"line": st["_line"],
                          "line_index": st["_line_index"],
                          "kind": "state"}
        return wait

    def _title_wait(self):
        def wait(ctx):
            title = self._title_ready(ctx)
            if title is None:
                return False, None
            return True, title
        return wait

    def _settings_wait(self, expected: dict, after_index=-1):
        def wait(ctx):
            item = self._latest_settings_at(ctx, after_index)
            if item is None or not _settings_subset(item, expected):
                return False, None
            return True, {"line": item["_line"],
                          "line_index": item["_line_index"],
                          "kind": "settings"}
        return wait

    def _step(self, name, kind, capture_label, wait, buttons=None,
              duration_ms=MENU_TAP_MS, expect=None):
        return {
            "name": name, "kind": kind, "captureLabel": capture_label,
            "wait": wait, "buttons": list(buttons or []),
            "durationMs": duration_ms, "expect": expect,
            "status": "pending", "preCapture": None, "inputSent": None,
            "postcondition": None, "triggerLine": None,
            "triggerLineIndex": None, "sentAfterLineIndex": None,
            "sentElapsedMs": None,
        }

    def _expect_state(self, **expected):
        def expect(ctx, sent_after):
            st = self._latest(ctx["states"])
            if st is None or st["_line_index"] <= sent_after:
                return None
            for key, value in expected.items():
                if str(st.get(key)) != str(value):
                    return None
            return {"line": st["_line"], "line_index": st["_line_index"],
                    "kind": "state"}
        return expect

    def _expect_settings_change(self, key: str, old_value):
        def expect(ctx, sent_after):
            item = self._latest_settings_at(ctx, sent_after)
            if item is None or item.get(key) == old_value:
                return None
            return {"line": item["_line"], "line_index": item["_line_index"],
                    "kind": "settings"}
        return expect

    def _expect_settings_value(self, key: str, new_value):
        def expect(ctx, sent_after):
            item = self._latest_settings_at(ctx, sent_after)
            if item is None or item.get(key) != new_value:
                return None
            return {"line": item["_line"], "line_index": item["_line_index"],
                    "kind": "settings"}
        return expect

    def _expect_settings_equal(self, expected: dict):
        def expect(ctx, sent_after):
            item = self._latest_settings_at(ctx, sent_after)
            if item is None or not _settings_subset(item, expected):
                return None
            return {"line": item["_line"], "line_index": item["_line_index"],
                    "kind": "settings"}
        return expect

    def _expect_confirm(self, name: str, result: str):
        def expect(ctx, sent_after):
            hit = self._confirm_after(ctx, name, result, sent_after)
            if hit is None:
                return None
            return hit
        return expect

    def _expect_exit(self):
        def expect(ctx, sent_after):
            req = ctx["exitRequest"]
            if req is None or req["line_index"] <= sent_after:
                return None
            if req["line"] != "SSSV_NATIVE_EXIT_REQUEST reason=user-exit":
                return None
            return {"line": req["line"], "line_index": req["line_index"],
                    "kind": "exit"}
        return expect

    def _add_common_start(self):
        source = self.expect_source
        if self.scenario == "verify-rebuilt":
            source = "rebuilt"
        elif self.scenario == "warm-after-rebuild":
            source = "archive"
        self._plan.append(self._step(
            "startup_title", "capture", "startup_title",
            wait=self._combined_wait(
                self._title_wait(), lambda ctx: self._policy_ctx(ctx),
                self._source_wait(source))))

    def _policy_ctx(self, ctx):
        if not self._policy_ready(ctx):
            return False, None
        if ctx["fatal"] is not None or ctx["violations"]:
            return False, None
        # The startup screen must be hidden; title scene must be presented.
        st = self._latest(ctx["states"])
        if st is not None and st.get("visible") == "1" and st.get("screen") in (
                "no-rom", "error"):
            return False, None
        return True, {"line": ctx["saveLines"][0][1],
                      "line_index": ctx["saveLines"][0][0], "kind": "policy"}

    def _source_wait(self, source):
        def wait(ctx):
            trig = self._assets_ready_trigger(ctx, source)
            return (trig is not None), trig
        return wait

    def _combined_wait(self, *waits):
        def wait(ctx):
            last = None
            for w in waits:
                ok, trig = w(ctx)
                if not ok:
                    return False, None
                last = trig
            return True, last
        return wait

    def _plan_failed(self, reason: str | None = None) -> bool:
        if reason:
            self.record["blockingError"] = reason
        self._plan = None
        return False

    def _write_state_file(self, payload: dict) -> None:
        parent = self.state_file.parent
        if self.state_file.is_symlink() or (
                self.state_file.exists() and
                not self.state_file.is_file()):
            raise OSError("state file is not a regular file")
        parent.mkdir(parents=True, exist_ok=True)
        _atomic_write_json(self.state_file, payload)

    def _build_plan(self, ctx: dict) -> bool:
        if self._plan is not None:
            return True
        if self.record.get("blockingError"):
            return False
        if not ctx["settings"]:
            return False
        original = dict(ctx["settings"][0])
        if any(key not in original for key in SETTING_KEYS):
            return self._plan_failed("incomplete-settings-marker")
        if self.scenario == "rebuild-cancel-confirm" and \
                original.get("rebuild") != 0:
            self._add_violation("rebuild-already-scheduled")
            return self._plan_failed()
        if self.scenario == "settings-change":
            if self.state_file is None or self.state_file.exists():
                return self._plan_failed("state-file-unavailable")
        if self.scenario in ("settings-verify", "settings-final-verify"):
            if not self._state_file_loaded:
                return self._plan_failed("state-file-unavailable")
        self._original_settings = original
        self.record["originalSettings"] = _clean_settings(original)
        plan = []
        self._plan = plan
        self._add_common_start()
        if self.scenario == "warm":
            self._add_exit_step()
        elif self.scenario in ("verify-rebuilt", "warm-after-rebuild",
                               "settings-final-verify"):
            self._add_exit_step()
        elif self.scenario == "settings-verify":
            expected_state = self._state_file_loaded
            changed = expected_state["changedSettings"]
            restored = expected_state["originalSettings"]
            direction = expected_state["masterDirection"]
            self._plan_change_actions(
                direction=direction,
                expect_changed=changed, expect_restored=restored,
                restoring=True, capture_prefix="restore")
            self._add_exit_step()
        elif self.scenario == "settings-change":
            changed, direction = self._compute_changed(original)
            cleaned_changed = _clean_settings(changed)
            self.record["changedSettings"] = cleaned_changed
            self.record["masterDirection"] = direction
            try:
                self._write_state_file({
                    "originalSettings": _clean_settings(original),
                    "changedSettings": {},
                    "masterDirection": direction,
                    "saveId": self.save_id,
                    "phase": "planned",
                })
            except (OSError, TypeError, ValueError) as exc:
                self.record["stateFileError"] = (
                    f"{type(exc).__name__}: {exc}")
                return self._plan_failed("state-file-write-failed")
            self._plan_change_actions(
                direction=direction, expect_changed=changed,
                expect_restored=None, restoring=False,
                capture_prefix="change")
            self._add_exit_step()
        elif self.scenario == "menu":
            self._plan_menu(original)
        elif self.scenario == "rebuild-cancel-confirm":
            self._plan_rebuild(original)
        else:
            return self._plan_failed("unknown-scenario")
        names = [step["name"] for step in plan]
        if len(set(names)) != len(names):
            return self._plan_failed("duplicate-plan-step")
        for step in plan:
            allowed = set(EXIT_BUTTONS) if step["kind"] == "exit" else set(
                ALLOWED_BUTTONS)
            if any(button not in allowed for button in step["buttons"]):
                return self._plan_failed("forbidden-plan-button")
        return True

    # ----------------------------------------------------- scenario planers
    def _compute_changed(self, original: dict):
        changed = dict(original)
        direction = "left" if (original.get("master", 100) > 0) else "right"
        changed["master"] = original.get("master", 100) + (
            -1 if direction == "left" else 1)
        changed["muted"] = 1 - original.get("muted", 0)
        changed["fps"] = 1 - original.get("fps", 0)
        changed["diag"] = 1 - original.get("diag", 0)
        return changed, direction

    def _add_exit_step(self):
        self._plan.append(self._step(
            "exit", "exit", "pre_exit",
            wait=self._policy_title_wait(),
            buttons=EXIT_BUTTONS, duration_ms=EXIT_HOLD_MS,
            expect=self._expect_exit()))

    def _policy_title_wait(self):
        def wait(ctx):
            if not self._policy_ready(ctx) or ctx["fatal"] or ctx["violations"]:
                return False, None
            title = self._title_ready(ctx)
            if title is None:
                return False, None
            st = self._latest(ctx["states"])
            if st is not None and st.get("visible") == "1":
                return False, None
            return True, title
        return wait

    def _append_tap(self, name, buttons, wait, expect,
                    duration_ms=MENU_TAP_MS):
        self._plan.append(self._step(
            name, "tap", f"pre_{name}", wait=wait, buttons=buttons,
            duration_ms=duration_ms, expect=expect))

    def _append_capture(self, name, wait):
        self._plan.append(self._step(name, "capture", name, wait=wait))

    def _append_open_menu_and_capture(self, expected_cat="AUDIO"):
        self._append_tap(
            "open_menu", ["RSTICK"],
            wait=self._combined_wait(
                self._policy_title_wait(),
                self._state_wait(visible="0")),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat=expected_cat, region="sidebar"))
        self._append_capture(
            "cat_audio",
            wait=self._state_wait(visible="1", screen="menu",
                                  cat=expected_cat, region="sidebar"))

    def _plan_rebuild(self, original):
        self._append_open_menu_and_capture()
        for idx, cat in enumerate(("GRAPHICS", "CONTROLS", "INTERFACE",
                                   "GAMEDATA")):
            prev = ("AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE")[idx]
            self._append_tap(
                f"nav_{cat}", ["DDOWN"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat=prev, region="sidebar"),
                expect=self._expect_state(visible="1", screen="menu",
                                          cat=cat, region="sidebar"))
        self._append_capture(
            "cat_gamedata",
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GAMEDATA", region="sidebar"))
        self._append_tap(
            "enter_gamedata", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GAMEDATA", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GAMEDATA", region="content"))
        self._append_tap(
            "open_rebuild_cancel", ["A"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GAMEDATA", region="content", modal="none"),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="cancel"))
        self._append_capture(
            "modal_rebuild_cancel",
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="cancel"))
        self._append_tap(
            "cancel_rebuild_b", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild"),
            expect=self._expect_confirm("rebuild", "cancelled"))
        self._append_tap(
            "reopen_rebuild_confirm", ["A"],
            wait=self._combined_wait(
                self._state_wait(visible="1", screen="menu",
                                 cat="GAMEDATA", region="content",
                                 modal="none"),
                self._settings_wait({"rebuild": original.get("rebuild", 0)})),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="cancel"))
        self._append_tap(
            "modal_focus_confirm", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="cancel"),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="confirm"))
        self._append_capture(
            "modal_rebuild_confirm",
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="confirm"))
        self._append_tap(
            "accept_rebuild", ["A"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="confirm"),
            expect=self._expect_confirm("rebuild", "accepted"))
        self._append_capture(
            "after_rebuild_accept",
            wait=self._combined_wait(
                self._state_wait(visible="1", screen="menu", modal="none"),
                self._settings_wait({"rebuild": 1})))
        self._append_tap(
            "close_menu_r3", ["RSTICK"],
            wait=self._state_wait(visible="1", screen="menu", modal="none"),
            expect=self._expect_state(visible="0", screen="hidden"))
        self._add_exit_step()

    def _plan_change_actions(self, direction, expect_changed, expect_restored,
                             restoring, capture_prefix):
        if direction not in ("left", "right"):
            raise hil.HilError("invalid master direction")
        inverse = "right" if direction == "left" else "left"
        delta = -1 if direction == "left" else 1
        master0 = expect_changed["master"]
        if restoring:
            # Current startup master is the changed value; undo by inverse.
            after_master = expect_restored["master"]
            target = expect_restored
        else:
            after_master = expect_changed["master"]
            target = expect_changed
        self._append_open_menu_and_capture()
        self._append_tap(
            "enter_audio", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="content"))
        self._append_tap(
            f"{capture_prefix}_master",
            ["DLEFT" if (direction if not restoring else inverse) == "left"
             else "DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="0"),
            expect=self._expect_settings_value("master", after_master))
        self._append_tap(
            f"{capture_prefix}_audio_down1", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="0"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="1"))
        self._append_tap(
            f"{capture_prefix}_audio_down2", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="1"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="2"))
        self._append_tap(
            f"{capture_prefix}_audio_down3", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="2"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="3"))
        if restoring:
            # Current is changed muted; expected restored is original.
            old_muted = (expect_restored or {}).get("muted", 0)
            # Toggle changes changed -> original; wait for target value.
            self._append_tap(
                f"{capture_prefix}_mute", ["A"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="3"),
                expect=self._expect_settings_value("muted", old_muted))
        else:
            old_muted = self._original_settings.get("muted", 0)
            self._append_tap(
                f"{capture_prefix}_mute", ["A"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="3"),
                expect=self._expect_settings_change("muted", old_muted))
        self._append_tap(
            f"{capture_prefix}_audio_back", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="sidebar"))
        self._append_tap(
            f"{capture_prefix}_to_graphics", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GRAPHICS", region="sidebar"))
        self._append_tap(
            f"{capture_prefix}_enter_graphics", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GRAPHICS", region="content", item="0"))
        old_fps = (expect_restored if restoring else self._original_settings).get("fps", 0)
        if restoring:
            self._append_tap(
                f"{capture_prefix}_fps", ["A"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="GRAPHICS", region="content", item="0"),
                expect=self._expect_settings_value("fps", old_fps))
        else:
            self._append_tap(
                f"{capture_prefix}_fps", ["A"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="GRAPHICS", region="content", item="0"),
                expect=self._expect_settings_change("fps", old_fps))
        self._append_tap(
            f"{capture_prefix}_graphics_back", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="content"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GRAPHICS", region="sidebar"))
        self._append_tap(
            f"{capture_prefix}_to_controls", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="CONTROLS", region="sidebar"))
        self._append_tap(
            f"{capture_prefix}_to_interface", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="CONTROLS", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="INTERFACE", region="sidebar"))
        self._append_tap(
            f"{capture_prefix}_enter_interface", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="INTERFACE", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="INTERFACE", region="content", item="0"))
        self._append_tap(
            f"{capture_prefix}_interface_down1", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="INTERFACE", region="content", item="0"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="INTERFACE", region="content", item="1"))
        self._append_tap(
            f"{capture_prefix}_interface_down2", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="INTERFACE", region="content", item="1"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="INTERFACE", region="content", item="2"))
        old_diag = (expect_restored if restoring else self._original_settings).get("diag", 0)
        if restoring:
            self._append_tap(
                f"{capture_prefix}_diag", ["A"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="INTERFACE", region="content", item="2"),
                expect=self._expect_settings_value("diag", old_diag))
        else:
            self._append_tap(
                f"{capture_prefix}_diag", ["A"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="INTERFACE", region="content", item="2"),
                expect=self._expect_settings_change("diag", old_diag))
        self._append_tap(
            f"{capture_prefix}_interface_back", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="INTERFACE", region="content"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="INTERFACE", region="sidebar"))
        self._append_tap(
            f"{capture_prefix}_close_r3", ["RSTICK"],
            wait=self._combined_wait(
                self._state_wait(visible="1", screen="menu",
                                 cat="INTERFACE", region="sidebar"),
                self._settings_wait(target if restoring else expect_changed)),
            expect=self._expect_state(visible="0", screen="hidden"))

    def _plan_menu(self, original: dict):
        self._append_open_menu_and_capture()
        # AUDIO: adjust master/music/SFX down and back, toggle mute twice.
        self._append_tap(
            "enter_audio", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="0"))
        for key, item_idx in (("master", 0), ("music", 1), ("sfx", 2)):
            if item_idx > 0:
                self._append_tap(
                    f"audio_down_{item_idx}", ["DDOWN"],
                    wait=self._state_wait(visible="1", screen="menu",
                                          cat="AUDIO", region="content",
                                          item=str(item_idx - 1)),
                    expect=self._expect_state(visible="1", screen="menu",
                                              cat="AUDIO", region="content",
                                              item=str(item_idx)))
            value0 = original.get(key, 100)
            down = "DLEFT" if value0 > 0 else "DRIGHT"
            up = "DRIGHT" if value0 > 0 else "DLEFT"
            target = value0 - 1 if value0 > 0 else value0 + 1
            self._append_tap(
                f"audio_{key}_dec", [down],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat="AUDIO", region="content",
                                      item=str(item_idx)),
                expect=self._expect_settings_value(key, target))
            self._append_tap(
                f"audio_{key}_inc", [up],
                wait=self._combined_wait(
                    self._state_wait(visible="1", screen="menu",
                                     cat="AUDIO", region="content",
                                     item=str(item_idx)),
                    self._settings_wait({key: target})),
                expect=self._expect_settings_value(key, value0))
        self._append_tap(
            "audio_down_mute", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="2"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="content", item="3"))
        self._append_tap(
            "audio_mute_on", ["A"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="3"),
            expect=self._expect_settings_change("muted", original.get("muted", 0)))
        self._append_tap(
            "audio_mute_off", ["A"],
            wait=self._combined_wait(
                self._state_wait(visible="1", screen="menu",
                                 cat="AUDIO", region="content", item="3"),
                self._settings_wait({"muted": 1 - original.get("muted", 0)})),
            expect=self._expect_settings_value("muted", original.get("muted", 0)))
        self._append_tap(
            "audio_back", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="content", item="3"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="AUDIO", region="sidebar"))
        # GRAPHICS: capture and toggle FPS twice.
        self._append_tap(
            "to_graphics", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="AUDIO", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GRAPHICS", region="sidebar"))
        self._append_capture(
            "cat_graphics",
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="sidebar"))
        self._append_tap(
            "enter_graphics", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GRAPHICS", region="content", item="0"))
        self._append_tap(
            "graphics_fps_on", ["A"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="content", item="0"),
            expect=self._expect_settings_change("fps", original.get("fps", 0)))
        self._append_tap(
            "graphics_fps_off", ["A"],
            wait=self._combined_wait(
                self._state_wait(visible="1", screen="menu",
                                 cat="GRAPHICS", region="content", item="0"),
                self._settings_wait({"fps": 1 - original.get("fps", 0)})),
            expect=self._expect_settings_value("fps", original.get("fps", 0)))
        self._append_tap(
            "graphics_back", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="content", item="0"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GRAPHICS", region="sidebar"))
        # CONTROLS: capture, enter, scroll with D-pad Down, back.
        self._append_tap(
            "to_controls", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GRAPHICS", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="CONTROLS", region="sidebar"))
        self._append_capture(
            "cat_controls",
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="CONTROLS", region="sidebar"))
        self._append_tap(
            "enter_controls", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="CONTROLS", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="CONTROLS", region="content", item="0"))
        self._append_tap(
            "controls_down_restore", ["DDOWN"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="CONTROLS", region="content", item="0"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="CONTROLS", region="content", item="1"))
        # At the last item a further Down scrolls the content when it has
        # more below the focus point, or wraps back to item 0 when already
        # at the end (the real default-scale CONTROLS layout). Accept either
        # observed controller outcome.
        def scroll_increased(ctx, sent_after, trigger_scroll):
            for st in reversed(ctx["states"]):
                if st["_line_index"] <= sent_after:
                    break
                if (st.get("cat") != "CONTROLS" or
                        st.get("region") != "content"):
                    continue
                if _int(st.get("scroll"), 0) > trigger_scroll:
                    return {"line": st["_line"],
                            "line_index": st["_line_index"],
                            "kind": "state"}
                if st.get("item") == "0":
                    return {"line": st["_line"],
                            "line_index": st["_line_index"],
                            "kind": "state"}
            return None
        # Capture current scroll in wait closure state via mutable holder.
        holder = {"scroll": 0}
        def controls_scroll_wait(ctx):
            st = self._latest(ctx["states"])
            if (st is None or st.get("cat") != "CONTROLS" or
                    st.get("region") != "content" or st.get("item") != "1"):
                return False, None
            holder["scroll"] = _int(st.get("scroll"), 0)
            return True, {"line": st["_line"],
                          "line_index": st["_line_index"], "kind": "state"}
        self._append_tap(
            "controls_scroll_down", ["DDOWN"],
            wait=controls_scroll_wait,
            expect=lambda ctx, sent_after: scroll_increased(
                ctx, sent_after, holder["scroll"]))
        self._append_capture(
            "controls_scrolled",
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="CONTROLS", region="content"))
        self._append_tap(
            "controls_back", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="CONTROLS", region="content"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="CONTROLS", region="sidebar"))
        # INTERFACE, GAME DATA, ABOUT, SETTINGS category captures.
        prev = "CONTROLS"
        for cat in ("INTERFACE", "GAMEDATA", "ABOUT", "SETTINGS"):
            self._append_tap(
                f"to_{cat.lower()}", ["DDOWN"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat=prev, region="sidebar"),
                expect=self._expect_state(visible="1", screen="menu",
                                          cat=cat, region="sidebar"))
            self._append_capture(
                f"cat_{cat.lower()}",
                wait=self._state_wait(visible="1", screen="menu",
                                      cat=cat, region="sidebar"))
            prev = cat
        # ABOUT scroll check after re-entering it is skipped here; the
        # dedicated host harness covers read-only scroll and the CONTROLS
        # scroll step above exercises controller scrolling on hardware.
        # Return to GAME DATA for modal navigation/cancel/R3 checks.
        for cat_from, cat_to in (("SETTINGS", "ABOUT"),
                                 ("ABOUT", "GAMEDATA")):
            self._append_tap(
                f"back_to_{cat_to.lower()}_up", ["DUP"],
                wait=self._state_wait(visible="1", screen="menu",
                                      cat=cat_from, region="sidebar"),
                expect=self._expect_state(visible="1", screen="menu",
                                          cat=cat_to, region="sidebar"))
        self._append_tap(
            "enter_gamedata_modal", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GAMEDATA", region="sidebar"),
            expect=self._expect_state(visible="1", screen="menu",
                                      cat="GAMEDATA", region="content"))
        self._append_tap(
            "open_rebuild_dialog", ["A"],
            wait=self._state_wait(visible="1", screen="menu",
                                  cat="GAMEDATA", region="content",
                                  modal="none"),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="cancel"))
        self._append_capture(
            "modal_rebuild_cancel_focus",
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="cancel"))
        self._append_tap(
            "modal_right", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="cancel"),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="confirm"))
        self._append_capture(
            "modal_rebuild_confirm_focus",
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="confirm"))
        self._append_tap(
            "modal_left", ["DLEFT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="confirm"),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="cancel"))
        self._append_tap(
            "modal_cancel_b", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="cancel"),
            expect=self._expect_confirm("rebuild", "cancelled"))
        self._append_tap(
            "reopen_for_r3_cancel", ["A"],
            wait=self._combined_wait(
                self._state_wait(visible="1", screen="menu",
                                 cat="GAMEDATA", region="content",
                                 modal="none"),
                self._settings_wait({"rebuild": original.get("rebuild", 0)})),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="cancel"))
        self._append_tap(
            "modal_focus_confirm_for_r3", ["DRIGHT"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="cancel"),
            expect=self._expect_state(visible="1", screen="menu",
                                      modal="rebuild", modal_focus="confirm"))
        self._append_tap(
            "r3_cancels_modal_and_closes", ["RSTICK"],
            wait=self._state_wait(visible="1", screen="menu",
                                  modal="rebuild", modal_focus="confirm"),
            expect=self._expect_confirm("rebuild", "cancelled"))
        self._append_capture(
            "menu_closed_after_r3",
            wait=self._combined_wait(
                self._state_wait(visible="0", screen="hidden"),
                self._settings_wait({"rebuild": original.get("rebuild", 0)})))
        # Reopen with R3, then close with B from sidebar; clean return to title.
        self._append_tap(
            "reopen_after_r3", ["RSTICK"],
            wait=self._state_wait(visible="0", screen="hidden"),
            expect=self._expect_state(visible="1", screen="menu",
                                      region="sidebar"))
        self._append_tap(
            "close_menu_b", ["B"],
            wait=self._state_wait(visible="1", screen="menu",
                                  region="sidebar"),
            expect=self._expect_state(visible="0", screen="hidden"))
        self._append_capture(
            "title_after_menu",
            wait=self._combined_wait(
                self._state_wait(visible="0", screen="hidden"),
                self._title_wait(),
                self._settings_wait({
                    "master": original.get("master", 100),
                    "music": original.get("music", 100),
                    "sfx": original.get("sfx", 100),
                    "muted": original.get("muted", 0),
                    "fps": original.get("fps", 0),
                    "diag": original.get("diag", 0),
                    "rebuild": original.get("rebuild", 0)})))
        self._add_exit_step()

    # ------------------------------------------------------------ observe
    @staticmethod
    def _buttons_allowed(buttons, kind: str) -> bool:
        allowed = set(EXIT_BUTTONS) if kind == "exit" else set(ALLOWED_BUTTONS)
        return bool(buttons) and all(button in allowed for button in buttons)

    def _can_act(self, ctx: dict) -> bool:
        if self._action_in_progress or self._exit_sent or self._exit_attempted:
            return False
        if self.record["inputFailure"] is not None:
            return False
        if self.record.get("blockingError"):
            return False
        if ctx["terminal"] is not None:
            return False
        if ctx["fatal"] is not None or ctx["violations"]:
            return False
        if self.record["policy"]["violations"]:
            return False
        if not self._policy_ready(ctx):
            return False
        return True

    def _fail_input(self, name: str, elapsed_ms: float, reason: str) -> None:
        if self.record["inputFailure"] is None:
            self.record["inputFailure"] = name
            self._input_failure_elapsed = float(elapsed_ms)
        self.record["failureClassification"] = reason

    def _check_pending(self, ctx: dict, elapsed_ms: float) -> None:
        if self._pending is None:
            return
        step = self._pending
        sent_after = step.get("sentAfterLineIndex")
        if sent_after is not None and step.get("expect") is not None:
            post = step["expect"](ctx, sent_after)
            if post is not None:
                step["postcondition"] = post
                step["status"] = "confirmed"
                step["confirmedElapsedMs"] = round(float(elapsed_ms), 2)
                self._pending = None
                self._cursor += 1
                return
        sent_ms = step.get("sentElapsedMs")
        if (sent_ms is not None and
                float(elapsed_ms) - float(sent_ms) >
                self.action_timeout_s * 1000.0):
            if step["name"] == "exit":
                step["status"] = "exit-timeout"
            else:
                step["status"] = "response-timeout"
                self._fail_input(step["name"], elapsed_ms, "response-timeout")
            self._pending = None

    def _capture_and_send(self, client, step, ctx, elapsed_ms) -> bool:
        name = step["name"]
        if self._action_in_progress:
            return False
        self._action_in_progress = True
        try:
            ok, trigger = step["wait"](ctx)
            if not ok or trigger is None:
                return False
            step["triggerLine"] = trigger.get("line")
            step["triggerLineIndex"] = trigger.get("line_index")
            generation = (len(ctx["states"]), len(ctx["settings"]),
                          len(ctx["confirms"]))
            if step["kind"] == "capture":
                capture = self._capture(
                    client, step["captureLabel"],
                    lambda fresh: self._wait_gen_predicate(step, fresh, generation),
                    trigger, elapsed_ms)
                step["preCapture"] = capture
                if capture.get("outcome") != "captured":
                    step["status"] = "capture-failed"
                    self._fail_input(name, elapsed_ms, "capture-failed")
                    return True
                step["status"] = "confirmed"
                step["postcondition"] = {
                    "line": trigger.get("line"),
                    "line_index": trigger.get("line_index"),
                    "kind": trigger.get("kind"),
                }
                self._cursor += 1
                return True
            if step["kind"] == "exit":
                if self._exit_attempted:
                    return False
                self._exit_attempted = True
            capture = self._capture(
                client, step["captureLabel"],
                lambda fresh: self._wait_gen_predicate(step, fresh, generation),
                trigger, elapsed_ms)
            step["preCapture"] = capture
            if capture.get("outcome") != "captured":
                step["status"] = "capture-failed"
                if step["kind"] == "exit":
                    self.record["failureClassification"] = "exit-capture-failed"
                else:
                    self._fail_input(name, elapsed_ms, "capture-failed")
                return True
            # Fresh precondition check immediately before input.
            fresh = self._fresh_text()
            pre_ok = False
            if fresh is not None:
                lines, fctx = self._parse(fresh)
                if (fctx is not None and fctx["terminal"] is None and
                        fctx["fatal"] is None and not fctx["violations"] and
                        self._policy_ready(fctx)):
                    ok2, _ = step["wait"](fctx)
                    pre_ok = bool(ok2)
            if not pre_ok:
                step["status"] = "precondition-lost-before-input"
                if step["kind"] != "exit":
                    self._fail_input(name, elapsed_ms,
                                     "precondition-lost")
                return True
            # Last-moment read immediately before the tap: the baseline line
            # index must be captured before input, not from an earlier read.
            fresh2 = self._fresh_text()
            pre2_ok = False
            if fresh2 is not None:
                lines2, fctx2 = self._parse(fresh2)
                if (fctx2 is not None and fctx2["terminal"] is None and
                        fctx2["fatal"] is None and not fctx2["violations"] and
                        self._policy_ready(fctx2)):
                    ok3, _ = step["wait"](fctx2)
                    pre2_ok = bool(ok3)
            if not pre2_ok:
                step["status"] = "precondition-lost-before-input"
                if step["kind"] != "exit":
                    self._fail_input(name, elapsed_ms,
                                     "precondition-lost")
                return True
            buttons = list(step["buttons"])
            if not self._buttons_allowed(buttons, step["kind"]):
                step["status"] = "forbidden-input"
                self._fail_input(name, elapsed_ms, "forbidden-input")
                return True
            request_utc = trademark.utc_now()
            mono = time.monotonic()
            try:
                response = client.tap(buttons, step.get("durationMs", MENU_TAP_MS))
                elapsed = round(float(elapsed_ms) +
                                (time.monotonic() - mono) * 1000.0, 2)
                good = isinstance(response, dict) and response.get("ok") is True
                step["inputSent"] = {
                    "kind": "exit" if step["kind"] == "exit" else "tap",
                    "buttons": buttons, "durationMs": step.get("durationMs"),
                    "ok": bool(good), "response": response,
                    "requestUtc": request_utc, "elapsedMs": elapsed,
                }
                if not good:
                    step["status"] = "input-failed"
                    self._fail_input(name, elapsed_ms, "input-failed")
                    return True
            except Exception as exc:
                elapsed = round(float(elapsed_ms) +
                                (time.monotonic() - mono) * 1000.0, 2)
                step["inputSent"] = {
                    "kind": "tap", "buttons": buttons,
                    "durationMs": step.get("durationMs"), "ok": False,
                    "requestUtc": request_utc, "elapsedMs": elapsed,
                    "error": f"{type(exc).__name__}: {exc}",
                }
                step["status"] = "input-failed"
                self._fail_input(name, elapsed_ms, "input-failed")
                return True
            lines_now = op._complete_lines(fresh2)
            step["sentAfterLineIndex"] = len(lines_now) - 1
            step["sentElapsedMs"] = elapsed
            step["status"] = "sent"
            if step["kind"] == "exit":
                self._exit_sent = True
                self.record["exitRequestSent"] = {
                    "buttons": buttons, "durationMs": step.get("durationMs"),
                    "sentElapsedMs": elapsed}
            self._pending = step
            return True
        finally:
            self._action_in_progress = False

    def _wait_gen_predicate(self, step, ctx, generation) -> bool:
        ok, _ = step["wait"](ctx)
        if not ok:
            return False
        return (len(ctx["states"]), len(ctx["settings"]),
                len(ctx["confirms"])) == generation

    def _failure_exit_allowed(self, ctx) -> bool:
        return bool(
            ctx is not None and ctx["terminal"] is None and
            ctx["fatal"] is None and not ctx["violations"] and
            self._policy_ready(ctx) and
            not self.record["policy"]["violations"] and
            not self.record.get("blockingError"))

    def _maybe_failure_exit(self, client, ctx, elapsed_ms) -> bool:
        if (self.record["inputFailure"] is None or
                self._input_failure_elapsed is None or
                self._exit_attempted or self._exit_sent or
                self._action_in_progress or self._pending is not None or
                not self._failure_exit_allowed(ctx)):
            return False
        if float(elapsed_ms) - float(self._input_failure_elapsed) < 5000.0:
            return False
        self._exit_attempted = True
        trigger = {"line": ctx["tail"][-1] if ctx["tail"] else "",
                   "line_index": len(ctx["lines"]) - 1, "kind": "failure-exit"}
        self._action_in_progress = True
        try:
            capture = self._capture(
                client, "pre_failure_exit",
                self._failure_exit_allowed,
                trigger, elapsed_ms)
            if capture.get("outcome") != "captured":
                self.record["failureExit"] = {
                    "status": "capture-not-confirmed",
                    "captureOutcome": capture.get("outcome")}
                return True
            fresh = self._fresh_text()
            if fresh is None:
                self.record["failureExit"] = {"status": "fresh-log-unavailable"}
                return True
            _, fresh_ctx = self._parse(fresh)
            if not self._failure_exit_allowed(fresh_ctx):
                self.record["failureExit"] = {
                    "status": "precondition-lost-before-exit"}
                return True
            if not self._buttons_allowed(EXIT_BUTTONS, "exit"):
                self.record["failureExit"] = {"status": "forbidden-buttons"}
                return True
            try:
                response = client.tap(EXIT_BUTTONS, EXIT_HOLD_MS)
                self.record["failureExit"] = {
                    "buttons": EXIT_BUTTONS, "durationMs": EXIT_HOLD_MS,
                    "ok": isinstance(response, dict) and response.get("ok") is True,
                    "response": response,
                }
                if isinstance(response, dict) and response.get("ok") is True:
                    self._exit_sent = True
            except Exception as exc:
                self.record["failureExit"] = {
                    "ok": False, "error": f"{type(exc).__name__}: {exc}"}
        finally:
            self._action_in_progress = False
        return True

    def observe(self, client, text: str, elapsed_ms, marker_seen,
                allow_input: bool = True) -> bool:
        if not marker_seen:
            return False
        self._last_text = text
        self._last_elapsed_ms = float(elapsed_ms)
        lines, ctx = self._parse(text)
        if ctx is None:
            return False
        before = json.dumps(self.record["policy"], sort_keys=True)
        if ctx["fatal"] is not None and self.record["fatal"] is None:
            self.record["fatal"] = ctx["fatal"]
        mode_lines = ctx["modeLines"]
        if mode_lines:
            self.record["policy"]["modeLine"] = mode_lines[0][1]
            expected_mode = (f"SSSV_NATIVE_MODE mode=normal seconds=0 "
                             f"stall_seconds=0 run_id={self.run_id}")
            if len(mode_lines) != 1 or mode_lines[0][1] != expected_mode:
                self._add_violation("mode-line-mismatch")
        save_lines = ctx["saveLines"]
        if save_lines:
            self.record["policy"]["saveLine"] = save_lines[0][1]
            expected_save = (f"SSSV_NATIVE_SAVE mode=isolated id={self.save_id} "
                             f"path={self.expected_save_path} ok=1")
            if len(save_lines) != 1 or save_lines[0][1] != expected_save:
                self._add_violation("save-mode-mismatch")
        if ctx["saveIoFails"]:
            self._add_violation("save-io-failure")
        for violation in ctx["violations"]:
            self._add_violation(violation)
        if ctx["saveReport"] is not None:
            self.record["saveReport"] = ctx["saveReport"]
        for key, field in (("exitRequest", "exitRequestLine"),
                           ("verdict", "verdictLine"),
                           ("nativeResult", "nativeResultLine"),
                           ("result", "resultLine"),
                           ("appExit", "appExitLine")):
            if ctx[key] is not None and self.record["exit"][field] is None:
                self.record["exit"][field] = ctx[key]["line"]
        if ctx["settings"]:
            self._last_settings = ctx["settings"][-1]
        if ctx["assetsReady"] is not None:
            self.record["assetsReady"] = {
                k: v for k, v in ctx["assetsReady"].items()
                if not k.startswith("_")}
        if ctx["assetsMounted"]:
            self.record["assetsMounted"] = True
        title = self._title_ready(ctx)
        if title is not None and not self._title_seen:
            self._title_seen = True
            self.record["titleReady"] = title
        acted = False
        if self._plan is None:
            if not self._build_plan(ctx):
                self._write_record()
                return False
            self._write_record()
            acted = True
        if self._pending is not None:
            self._check_pending(ctx, elapsed_ms)
            if self._pending is None:
                acted = True
        if not self._can_act(ctx):
            if (allow_input and self.record["inputFailure"] is not None and
                    self._exit_attempted is False):
                if self._maybe_failure_exit(client, ctx, elapsed_ms):
                    acted = True
            if (json.dumps(self.record["policy"], sort_keys=True) != before):
                acted = True
            if acted:
                self._write_record()
            return acted
        if allow_input and self._pending is None and \
                not self._action_in_progress:
            if self._cursor < len(self._plan):
                step = self._plan[self._cursor]
                ok, _ = step["wait"](ctx)
                if not ok:
                    if self._record_step(step):
                        acted = True
                else:
                    self._record_step(step)
                    sent = self._capture_and_send(client, step, ctx,
                                                  elapsed_ms)
                    if sent:
                        acted = True
            elif self.record["inputFailure"] is not None:
                if self._maybe_failure_exit(client, ctx, elapsed_ms):
                    acted = True
        if acted:
            self._write_record()
        return acted

    def __call__(self, client, text, elapsed_ms, marker_seen,
                 allow_input: bool = True):
        return self.observe(client, text, elapsed_ms, marker_seen,
                            allow_input=allow_input)

    # ------------------------------------------------------------- finalize
    def finalize(self) -> dict:
        fresh = self._fresh_text()
        record = self.record
        missing: list[str] = []
        record["finalLogIdentityValid"] = False
        record["finalViolations"] = []
        record["missingEvidence"] = missing
        record["observerComplete"] = False
        if fresh is None:
            record["missingEvidence"] = ["fresh-log-unavailable"]
            self._write_record()
            return record
        lines, ctx = self._parse(fresh)
        if ctx is None:
            record["missingEvidence"] = ["log-identity"]
            self._write_record()
            return record
        record["finalLogIdentityValid"] = True
        record["finalViolations"] = list(ctx["violations"])
        # Final evidence is re-derived from the fresh log only; stale live
        # observations must never contradict it.
        record["fatal"] = ctx["fatal"]
        record["saveReport"] = report = ctx["saveReport"]
        record["assetsReady"] = (
            {k: v for k, v in ctx["assetsReady"].items()
             if not k.startswith("_")}
            if ctx["assetsReady"] is not None else None)
        record["assetsMounted"] = bool(ctx["assetsMounted"])
        record["titleReady"] = self._title_ready(ctx)
        record["exit"] = {
            "exitRequestLine": (ctx["exitRequest"]["line"]
                                if ctx["exitRequest"] else None),
            "verdictLine": (ctx["verdict"]["line"]
                            if ctx["verdict"] else None),
            "nativeResultLine": (ctx["nativeResult"]["line"]
                                 if ctx["nativeResult"] else None),
            "resultLine": (ctx["result"]["line"] if ctx["result"] else None),
            "appExitLine": (ctx["appExit"]["line"]
                            if ctx["appExit"] else None),
        }
        record["policy"]["modeLine"] = (
            ctx["modeLines"][0][1] if ctx["modeLines"] else None)
        record["policy"]["saveLine"] = (
            ctx["saveLines"][0][1] if ctx["saveLines"] else None)
        combined_violations = list(record["policy"]["violations"])
        for violation in ctx["violations"]:
            if violation not in combined_violations:
                combined_violations.append(violation)
        record["policy"]["violations"] = combined_violations
        for violation in combined_violations:
            missing.append(f"policy-{violation}")
        if record.get("recordWriteError"):
            missing.append("record-write")
        if record.get("stateFileError"):
            missing.append("state-file")
        if record.get("blockingError"):
            missing.append("blocking-error")
        # Policy/identity.
        expected_mode = (f"SSSV_NATIVE_MODE mode=normal seconds=0 "
                         f"stall_seconds=0 run_id={self.run_id}")
        if len(ctx["modeLines"]) != 1 or ctx["modeLines"][0][1] != expected_mode:
            missing.append("normal-mode-line")
        expected_save = (f"SSSV_NATIVE_SAVE mode=isolated id={self.save_id} "
                         f"path={self.expected_save_path} ok=1")
        save_ok = (len(ctx["saveLines"]) == 1 and
                   ctx["saveLines"][0][1] == expected_save and
                   not ctx["saveIoFails"])
        if not save_ok:
            missing.append("isolated-save-line")
        report = ctx["saveReport"]
        if report is None:
            missing.append("save-report")
        else:
            if (report["id"] != self.save_id or
                    report["path"] != self.expected_save_path or
                    report["write_fail"] != 0 or report["io_failed"] != 0):
                missing.append("save-report-clean")
        if ctx["fatal"] is not None:
            missing.append("fatal")
        if ctx["violations"]:
            missing.append("gameplay-policy")
        # Assets mount/source.
        if ctx["assetsReady"] is None:
            missing.append("assets-ready")
        else:
            source = ctx["assetsReady"].get("source")
            expected = self.expect_source
            if self.scenario == "verify-rebuilt":
                expected = "rebuilt"
            elif self.scenario == "warm-after-rebuild":
                expected = "archive"
            if expected not in ("any", source):
                missing.append(f"assets-source-{expected}")
        if not ctx["assetsMounted"]:
            missing.append("assets-mounted")
        # Title scene.
        title = self._title_ready(ctx)
        if title is None:
            missing.append("title-ready")
        else:
            record["finalTitleReady"] = title
        # Every step must be confirmed with captured pre-state and verified
        # trigger/postcondition at exact lines in the final fresh log.
        recorded_names = {item.get("name") for item in record["steps"]}
        steps_to_check = list(self._plan) if self._plan else list(
            record["steps"])
        for step in steps_to_check:
            name = step["name"]
            if step.get("status") != "confirmed":
                missing.append(f"step-{name}-confirmed")
                continue
            if name not in recorded_names:
                missing.append(f"step-{name}-confirmed")
                continue
            capture = step.get("preCapture") or {}
            if (capture.get("outcome") != "captured" or
                    capture.get("localVerified") is not True or
                    capture.get("stateVerified") is not True):
                missing.append(f"capture-{name}")
            trigger_index = step.get("triggerLineIndex")
            trigger_line = step.get("triggerLine")
            if (not isinstance(trigger_index, int) or trigger_index < 0 or
                    trigger_index >= len(lines) or
                    _strip_line(lines[trigger_index]) != trigger_line):
                missing.append(f"trigger-{name}")
            post = step.get("postcondition")
            if (not isinstance(post, dict) or
                    not isinstance(post.get("line_index"), int)):
                missing.append(f"postcondition-{name}")
                continue
            post_index = post["line_index"]
            if (post_index < 0 or post_index >= len(lines) or
                    _strip_line(lines[post_index]) != post.get("line")):
                missing.append(f"postcondition-{name}")
                continue
            if step["kind"] == "capture":
                continue
            sent = step.get("inputSent")
            if not isinstance(sent, dict) or sent.get("ok") is not True:
                missing.append(f"input-{name}")
                continue
            sent_after = step.get("sentAfterLineIndex")
            if sent_after is None or post_index <= sent_after:
                missing.append(f"postcondition-{name}")
                continue
            prefix = {
                "state": "SSSV_NATIVE_GUI_STATE ",
                "settings": "SSSV_NATIVE_GUI_SETTINGS ",
                "confirm": "SSSV_NATIVE_GUI_CONFIRM ",
                "exit": "SSSV_NATIVE_EXIT_REQUEST ",
            }.get(post.get("kind"))
            if prefix is None or not post["line"].startswith(prefix):
                missing.append(f"postcondition-{name}")
            if name == "exit":
                if (post["line"] !=
                        "SSSV_NATIVE_EXIT_REQUEST reason=user-exit"):
                    missing.append("action-exit-chord")
                buttons = sent.get("buttons") if isinstance(sent, dict) else None
                if buttons != EXIT_BUTTONS:
                    missing.append("action-exit-buttons")
        # Capture files must still exist inside run_dir and match their hashes.
        for capture in record["captures"]:
            if capture.get("outcome") != "captured":
                continue
            if not self._verify_capture_file(capture):
                missing.append(f"capture-file-{capture.get('label')}")
            elif capture.get("localVerified") is not True:
                missing.append(f"capture-file-{capture.get('label')}")
        # Exit tokens.
        if ctx["exitRequest"] is None:
            missing.append("exit-request")
        elif ctx["exitRequest"]["line"] != "SSSV_NATIVE_EXIT_REQUEST reason=user-exit":
            missing.append("exit-request")
        verdict_re = re.compile(
            r"^SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=\d+ "
            r"game_frames=\d+ dma=\d+ rom=\d+$")
        if ctx["verdict"] is None or not verdict_re.fullmatch(ctx["verdict"]["line"]):
            missing.append("verdict-pass-user-exit")
        if (ctx["nativeResult"] is None or
                ctx["nativeResult"]["line"] != "SSSV_NATIVE_RESULT PASS"):
            missing.append("native-result-pass")
        if ctx["result"] is None or ctx["result"]["line"] != "RESULT: PASS":
            missing.append("result-pass")
        if (ctx["appExit"] is None or
                ctx["appExit"]["line"] != "APP_EXIT=clean"):
            missing.append("app-exit-clean")
        if record.get("inputFailure") is not None:
            missing.append("input-response")
        if len(ctx["modeLines"]) != 1:
            missing.append("single-mode-line")
        # Scenario-specific evidence.
        settings_head = ctx["settings"][0] if ctx["settings"] else None
        settings_last = ctx["settings"][-1] if ctx["settings"] else None
        if settings_head is not None:
            record["finalFirstSettings"] = {
                k: v for k, v in settings_head.items()
                if not k.startswith("_")}
        if settings_last is not None:
            record["finalLastSettings"] = {
                k: v for k, v in settings_last.items()
                if not k.startswith("_")}
        if self.scenario in ("warm", "warm-after-rebuild"):
            if ctx["assetsReady"] is None or ctx["assetsReady"].get("source") != "archive":
                missing.append("warm-source-archive")
            if ctx["assetsMounted"] is not True:
                missing.append("assets-mounted")
            if settings_last is not None and settings_last.get("rebuild") != 0:
                missing.append("rebuild-request-clear")
        elif self.scenario == "verify-rebuilt":
            if ctx["assetsReady"] is None or ctx["assetsReady"].get("source") != "rebuilt":
                missing.append("verify-rebuilt-source")
            if settings_last is not None and settings_last.get("rebuild") != 0:
                missing.append("rebuild-request-cleared")
        elif self.scenario == "rebuild-cancel-confirm":
            if self._confirm_after(ctx, "rebuild", "cancelled", -1) is None:
                missing.append("rebuild-cancel-marker")
            if self._confirm_after(ctx, "rebuild", "accepted", -1) is None:
                missing.append("rebuild-accept-marker")
            if settings_last is None or settings_last.get("rebuild") != 1:
                missing.append("rebuild-scheduled-settings")
        elif self.scenario == "menu":
            if settings_head is not None and settings_last is not None:
                orig = record.get("originalSettings") or {}
                if not _settings_subset(settings_last, orig):
                    missing.append("menu-settings-restored")
            else:
                missing.append("menu-settings-markers")
            if self._confirm_after(ctx, "rebuild", "cancelled", -1) is None:
                missing.append("menu-modal-cancel")
            if self._confirm_after(ctx, "rebuild", "accepted", -1) is not None:
                missing.append("menu-unexpected-accepted")
            if settings_last is not None and settings_last.get("rebuild") != 0:
                missing.append("menu-rebuild-unchanged")
            labels = {c.get("label") for c in record["captures"]
                      if c.get("outcome") == "captured"}
            for label in ("startup_title", "cat_audio", "cat_graphics",
                          "cat_controls", "cat_interface", "cat_gamedata",
                          "cat_about", "cat_settings",
                          "modal_rebuild_cancel_focus",
                          "modal_rebuild_confirm_focus",
                          "title_after_menu"):
                if label not in labels:
                    missing.append(f"capture-{label}")
        elif self.scenario == "settings-change":
            orig = record.get("originalSettings") or {}
            changed = record.get("changedSettings") or {}
            if settings_last is None:
                missing.append("changed-settings-marker")
            else:
                if not _settings_subset(settings_last, changed):
                    missing.append("changed-settings-not-observed")
                for key in ("master", "muted", "fps", "diag"):
                    if orig.get(key) == changed.get(key):
                        missing.append(f"no-change-{key}")
        elif self.scenario == "settings-verify":
            expected_state = self._state_file_loaded or {}
            changed = expected_state.get("changedSettings") or {}
            orig = expected_state.get("originalSettings") or {}
            if not orig or not changed:
                missing.append("state-file-incomplete")
            if settings_head is None or not _settings_subset(settings_head, changed):
                missing.append("startup-changed-settings")
            if settings_last is None or not _settings_subset(settings_last, orig):
                missing.append("restored-original-settings")
            if settings_last is not None:
                record["restoredSettings"] = _clean_settings(settings_last)
            record["expectedChangedSettings"] = changed
            record["expectedOriginalSettings"] = orig
        elif self.scenario == "settings-final-verify":
            expected_state = self._state_file_loaded or {}
            orig = expected_state.get("originalSettings") or {}
            if not orig:
                missing.append("state-file-incomplete")
            if settings_head is None or not _settings_subset(settings_head, orig):
                missing.append("final-original-settings-not-persisted")
            if settings_last is None or not _settings_subset(settings_last, orig):
                missing.append("final-original-settings")
        if settings_head is not None:
            if self.expect_settings and not _settings_subset(settings_head,
                                                             self.expect_settings):
                missing.append("expected-startup-settings")
        else:
            missing.append("gui-settings-marker")
        deduped = []
        for item in missing:
            if item not in deduped:
                deduped.append(item)
        # Persist the restore record only after the settings-change run is
        # fully verified; failed/interrupted runs keep the planned placeholder.
        if (self.scenario == "settings-change" and not deduped and
                self.state_file is not None and settings_last is not None and
                all(key in settings_last for key in SETTING_KEYS)):
            observed_changed = _clean_settings(settings_last)
            try:
                self._write_state_file({
                    "originalSettings": record["originalSettings"],
                    "changedSettings": observed_changed,
                    "masterDirection": record["masterDirection"],
                    "saveId": self.save_id,
                    "phase": "completed",
                })
                record["changedSettings"] = observed_changed
                record["stateFileWritten"] = True
            except (OSError, TypeError, ValueError) as exc:
                record["stateFileError"] = f"{type(exc).__name__}: {exc}"
                record["stateFileWritten"] = False
                deduped.append("state-file-write")
        record["missingEvidence"] = deduped
        record["finalExit"] = {
            k: (v["line"] if isinstance(v, dict) else v)
            for k, v in ctx.items()
            if k in ("exitRequest", "verdict", "nativeResult", "result",
                     "appExit") and v is not None
        }
        record["finalCaptureLabels"] = [
            c.get("label") for c in record["captures"]
            if c.get("outcome") == "captured"]
        record["audioReport"] = [
            line for line in ctx["tail"] if line.startswith("SSSV_NATIVE_AUDIO")
            or line.startswith("SSSV_NATIVE_AUDIO_REPORT")
            or line.startswith("SSSV_NATIVE_AUDIO_SOURCES")
        ]
        record["observerComplete"] = not deduped
        if record.get("recordWriteError"):
            record["observerComplete"] = False
        self._write_record()
        if self.record.get("recordWriteError"):
            self.record["observerComplete"] = False
            if "record-write" not in self.record["missingEvidence"]:
                self.record["missingEvidence"].append("record-write")
        return record


def parse_args(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--nro", required=True)
    parser.add_argument("--expected-sha256", required=True)
    parser.add_argument("--scenario", choices=SCENARIOS, default="warm")
    parser.add_argument("--remote", default=pr.DEFAULT_REMOTE)
    parser.add_argument("--log-path", default=pr.DEFAULT_LOG_PATH)
    parser.add_argument("--timeout", type=int, default=DEFAULT_TIMEOUT_S)
    parser.add_argument("--run-id", default="")
    parser.add_argument("--save-id", default="")
    parser.add_argument("--state-file", default="")
    parser.add_argument("--expect", action="append", default=[],
                        help="expected startup setting key=value (verify modes)")
    parser.add_argument("--expect-source", default="archive",
                        choices=("archive", "rebuilt", "any"))
    return parser.parse_args(argv)


def _parse_kv_list(items):
    out = {}
    for item in items or []:
        for part in str(item).split(","):
            if not part:
                continue
            if "=" not in part:
                raise hil.HilError(f"expected key=value, got {part!r}")
            key, value = part.split("=", 1)
            key = key.strip()
            if key not in SETTING_KEYS:
                raise hil.HilError(f"unknown setting key {key!r}")
            out[key] = int(value) if re.fullmatch(r"-?[0-9]+", value.strip()) else value
    return out


def _used_save_ids(runs_root: Path) -> set:
    used = pr.used_save_ids(runs_root)
    if runs_root.is_dir():
        for path in runs_root.glob("*/interactive-menu-summary.json"):
            try:
                data = json.loads(path.read_text(encoding="utf-8"))
            except (OSError, ValueError) as exc:
                raise hil.HilError(
                    f"cannot verify menu save freshness: {path}: {exc}") from exc
            save_id = data.get("saveId") if isinstance(data, dict) else None
            if isinstance(save_id, str) and save_id:
                used.add(save_id)
    return used


def validate_inputs(args):
    run_id = args.run_id or hil.new_run_id("nxlink-menu")
    save_id = args.save_id or ig.default_save_id(run_id)
    try:
        nxr.validate_save_id(save_id)
    except nxr.NxlinkError as exc:
        raise hil.HilError(str(exc)) from exc
    if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}", run_id):
        raise hil.HilError("run id has unsupported characters")
    if save_id in _used_save_ids(Path(hil.RUNS_DIR).resolve()):
        raise hil.HilError(
            f"save id {save_id!r} was already recorded by an earlier run; "
            "use a fresh m04-* save id")
    args.run_id = run_id
    args.save_id = save_id
    args.args = f"--save-id={save_id}"
    inputs = pr.validate_inputs(args, require_bounded=False)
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
        expect_settings = _parse_kv_list(args.expect)
        run_id = inputs["run_id"]
        save_id = inputs["save_id"]
        run_dir = inputs["run_dir"]
        state_file = Path(args.state_file) if args.state_file else None
        if args.scenario == "settings-change" and state_file is None:
            state_file = run_dir / "menu-state.json"
        if args.scenario in ("settings-change", "settings-verify",
                             "settings-final-verify"):
            if state_file is None:
                raise hil.HilError(
                    f"scenario {args.scenario} requires --state-file")
            state_file = validate_state_path(state_file)
            if args.scenario == "settings-change":
                if state_file.exists():
                    raise hil.HilError(
                        "settings-change refuses to overwrite an existing "
                        "state file")
                state_file.parent.mkdir(parents=True, exist_ok=True)
            else:
                load_state_file(state_file, require_changed=True)
        observer = MenuObserver(
            run_id, save_id, args.scenario, run_dir / "nxlink.stdout.log",
            run_dir, timeout_s=args.timeout, state_file=state_file,
            expect_source=args.expect_source,
            expect_settings=expect_settings)
    except (hil.HilError, SystemExit, ValueError) as exc:
        print(json.dumps({"mode": "interactive-menu",
                          "error": f"{type(exc).__name__}: {exc}"},
                         indent=2, sort_keys=True))
        return 2
    local_nro = inputs["local_nro"]
    expected = inputs["expected"]
    remote = inputs["remote"]
    log_path = inputs["log_path"]
    client = hil.SwitchClient()
    result = None
    error = None
    try:
        with hil.device_lock("nxlink-interactive-menu"):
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
                    final_elapsed = ig._result_elapsed_ms(result)
                    final_text = observer._fresh_text()
                    if final_elapsed is not None and final_text is not None:
                        observer.observe(client, final_text, final_elapsed,
                                         True, allow_input=False)
                except Exception as exc:
                    observer.record["finalObserveError"] = (
                        f"{type(exc).__name__}: {exc}")
                try:
                    nxlink_result = (result.get("nxlink")
                                     if isinstance(result, dict) else None)
                    if (isinstance(nxlink_result, dict) and
                            nxlink_result.get("timedOut") is True and
                            observer.record.get("failureClassification") is None
                            and observer.record.get("inputFailure") is None):
                        observer.record["failureClassification"] = "timeout"
                except Exception as exc:
                    observer.record["timeoutClassifyError"] = (
                        f"{type(exc).__name__}: {exc}")
                observer.finalize()
    except Exception as exc:
        error = f"{type(exc).__name__}: {exc}"
    observer_complete = bool(observer.record.get("observerComplete"))
    inputs_cleared = bool(result and result.get("inputCleared"))
    input_plan_absent = bool(
        isinstance(result, dict) and result.get("inputPlan") == [])
    summary = {
        "runId": run_id,
        "mode": "interactive-menu",
        "scenario": args.scenario,
        "saveId": save_id,
        "result": result,
        "error": error,
        "observer": observer.record,
        "inputCleared": inputs_cleared,
        "inputPlanAbsent": input_plan_absent,
        "observerComplete": observer_complete,
        "restorePerformed": False,
        "restoreRequired": True,
        "failureRecoveryRequired": not (
            result is not None and result.get("verdict") == "PASS" and
            observer_complete),
        "stateFile": str(state_file) if state_file is not None else None,
    }
    try:
        run_dir.mkdir(parents=True, exist_ok=True)
        _atomic_write_json(run_dir / "interactive-menu-summary.json", summary)
    except (OSError, TypeError, ValueError) as exc:
        summary["summaryWriteError"] = f"{type(exc).__name__}: {exc}"
        observer_complete = False
    serialization_failed = False
    try:
        payload = json.dumps(summary, indent=2, sort_keys=True)
    except (TypeError, ValueError) as exc:
        serialization_failed = True
        payload = json.dumps({
            "runId": run_id, "mode": "interactive-menu",
            "scenario": args.scenario,
            "error": f"summary serialization failed: {type(exc).__name__}: {exc}",
            "observerComplete": False,
        }, indent=2, sort_keys=True)
    print(payload)
    ok = (result is not None and result.get("verdict") == "PASS" and
          observer_complete and inputs_cleared and input_plan_absent and
          error is None and not serialization_failed)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
