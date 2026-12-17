#!/usr/bin/env python3
"""Thin launcher for one bounded production run with in-window observations.

Uses only hil.device_lock, nxlink_runner.run_nxlink, the existing SwitchClient
and ProductionObserver. The generic runner keeps its own identity, verdict,
timeout, cleanup and log capture; no post-exit screenshot is accepted or
requested. This launcher never reads or restarts/reboots the console.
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
import observe_production as obs  # noqa: E402

DEFAULT_REMOTE = "/switch/sssv-game/sssv-nx.nro"
DEFAULT_ARGS = "--seconds=120 --stall-seconds=30"
DEFAULT_LOG_PATH = "/switch/sssv-game/native-diag.log"
DEFAULT_TIMEOUT = 150
SSSV_MAX_SERIALIZED_ARGS = nxr.SSSV_MAX_SERIALIZED_ARGS
INTRO_SECONDS_MIN = 106
INTRO_SECONDS_MAX = 112
_SAVE_REPORT_RE = re.compile(
    r"^SSSV_NATIVE_SAVE_REPORT mode=isolated id=([A-Za-z0-9._-]+)"
    r"(?: .*)? path=/switch/sssv-game/saves/([A-Za-z0-9._-]+)/default\.sav$")


def used_save_ids(runs_root: Path) -> set[str]:
    """Return save ids recorded by prior completed runs in this checkout."""
    used = set()
    if not runs_root.is_dir():
        return used
    for summary in runs_root.glob("*/production-summary.json"):
        try:
            data = json.loads(summary.read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            raise hil.HilError(
                f"cannot verify intro save freshness: {summary}: {exc}") from exc
        save_id = data.get("saveId") if isinstance(data, dict) else None
        if isinstance(save_id, str) and save_id:
            used.add(save_id)
    return used


def isolated_save_report_ok(run_dir: Path, save_id) -> bool:
    """Verify the fresh app log reported the exact isolated save identity."""
    if not isinstance(save_id, str) or not save_id:
        return False
    try:
        lines = (Path(run_dir) / "nxlink.stdout.log").read_text(
            encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return False
    reports = []
    for line in lines:
        match = _SAVE_REPORT_RE.match(line.strip())
        if match is not None:
            reports.append((match.group(1), match.group(2)))
    return bool(reports) and all(
        report_id == save_id and path_id == save_id
        for report_id, path_id in reports)


def validate_bounded_args(args: str, run_id: str) -> None:
    """Validate the explicit bounded native-test argument grammar.

    Delegates to nxlink_runner.validate_game_launch_args, which mirrors
    switch/native/src/native_args.c for the bounded production path and keeps
    the total serialized host argument string below Sphaira's 256-byte buffer.
    The HIL layer is intentionally stricter than the native parser (seconds
    60..600, no path overrides or platform-checkpoint). Unknown, duplicate,
    conflicting or malformed arguments fail closed.
    """
    try:
        nxr.validate_game_launch_args(args, run_id, require_bounded=True)
    except nxr.NxlinkError as exc:
        raise hil.HilError(str(exc)) from exc


def validate_normal_args(args: str, run_id: str) -> None:
    """Normal launch accepts no SSSV test controls, only the runner run-id."""
    try:
        nxr.validate_game_launch_args(args, run_id, require_bounded=False)
    except nxr.NxlinkError as exc:
        raise hil.HilError(str(exc)) from exc


def parse_args(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--nro", required=True)
    parser.add_argument("--expected-sha256", required=True)
    parser.add_argument("--remote", default=DEFAULT_REMOTE)
    parser.add_argument("--args", default=DEFAULT_ARGS)
    parser.add_argument("--log-path", default=DEFAULT_LOG_PATH)
    parser.add_argument("--timeout", type=int, default=DEFAULT_TIMEOUT)
    parser.add_argument("--run-id", default="")
    parser.add_argument("--profile", choices=("production", "intro"),
                        default="production")
    return parser.parse_args(argv)


def validate_inputs(args, *, require_bounded: bool = True):
    if type(args.timeout) is not int or not 10 <= args.timeout <= 900:
        raise hil.HilError("timeout must be 10..900 seconds")
    local_nro = (hil.REPO_ROOT / args.nro).resolve()
    if not local_nro.is_relative_to(hil.REPO_ROOT.resolve()):
        raise hil.HilError("nro must stay inside the repository")
    if local_nro.suffix.lower() != ".nro":
        raise hil.HilError("only .nro artifacts may be launched")
    if not local_nro.is_file():
        raise hil.HilError(f"local NRO missing: {local_nro}")
    expected = args.expected_sha256.strip().upper()
    if not re.fullmatch(r"[0-9A-F]{64}", expected):
        raise hil.HilError("expected SHA-256 must be 64 hex characters")
    if hil.sha256_file(local_nro) != expected:
        raise hil.HilError("expected SHA-256 does not match local NRO")
    remote = nxr.validate_nxlink_destination(args.remote)
    if remote != nxr.GAME_NRO_PATH:
        raise hil.HilError(
            "production deployment must use the single canonical NRO path "
            f"{nxr.GAME_NRO_PATH} (got {remote!r}); per-run game NRO copies "
            "are not allowed")
    if args.log_path not in nxr.DIAGNOSTIC_EVIDENCE_PATHS:
        raise hil.HilError(
            "log path must be an approved diagnostic log: "
            + ", ".join(nxr.DIAGNOSTIC_EVIDENCE_PATHS))
    log_path = hil.check_remote_read(args.log_path)
    run_id = args.run_id or hil.new_run_id("nxlink")
    if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}", run_id):
        raise hil.HilError("run id has unsupported characters")
    if require_bounded:
        validate_bounded_args(args.args, run_id)
    else:
        validate_normal_args(args.args, run_id)
    profile = getattr(args, "profile", "production")
    if profile not in ("production", "intro"):
        raise hil.HilError(f"unknown profile: {profile!r}")
    save_id = None
    if profile == "intro":
        tokens = args.args.split()
        seconds_values = [
            int(token.split("=", 1)[1]) for token in tokens
            if token.startswith("--seconds=")]
        if (len(seconds_values) != 1 or
                not (INTRO_SECONDS_MIN <= seconds_values[0]
                     <= INTRO_SECONDS_MAX)):
            raise hil.HilError(
                "intro profile requires one bounded "
                f"--seconds={INTRO_SECONDS_MIN}..{INTRO_SECONDS_MAX} window "
                "ending during the title PRESS START window (observed title "
                "entry ~87 s; the fresh final scene record must still show "
                "pwin=1 and tcnt<1800)")
        save_values = [
            token.split("=", 1)[1] for token in tokens
            if token.startswith("--save-id=")]
        if len(save_values) != 1:
            raise hil.HilError(
                "intro profile requires one isolated --save-id=m04-* save "
                "identity (fresh save directory; the app save report must "
                "match it)")
        try:
            save_id = nxr.validate_save_id(save_values[0])
        except nxr.NxlinkError as exc:
            raise hil.HilError(str(exc)) from exc
        if save_id in used_save_ids(hil.RUNS_DIR.resolve()):
            raise hil.HilError(
                f"intro save id {save_id!r} was already recorded by an earlier "
                "run; use a fresh m04-* save id")
    runs_root = hil.RUNS_DIR.resolve()
    run_dir = (hil.RUNS_DIR / run_id).resolve()
    if not run_dir.is_relative_to(runs_root) or run_dir == runs_root:
        raise hil.HilError("run directory escaped the run tree")
    if run_dir.exists():
        raise hil.HilError(f"run directory already exists: {run_dir}")
    return {
        "local_nro": local_nro,
        "expected": expected,
        "remote": remote,
        "log_path": log_path,
        "run_id": run_id,
        "run_dir": run_dir,
        "profile": profile,
        "save_id": save_id,
    }


def _atomic_write_json(path: Path, obj) -> None:
    data = json.dumps(obj, indent=2, sort_keys=True).encode("utf-8")
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def main(argv=None) -> int:
    args = parse_args(argv)
    inputs = validate_inputs(args)
    local_nro = inputs["local_nro"]
    expected = inputs["expected"]
    remote = inputs["remote"]
    log_path = inputs["log_path"]
    run_id = inputs["run_id"]
    run_dir = inputs["run_dir"]
    profile = inputs["profile"]
    save_id = inputs["save_id"]
    client = hil.SwitchClient()
    observer_cls = (obs.IntroObserver if profile == "intro"
                    else obs.ProductionObserver)
    observer = observer_cls(
        run_id, run_dir / "nxlink.stdout.log", run_dir,
        timeout_s=args.timeout)
    result = None
    error = None
    try:
        with hil.device_lock("nxlink-run"):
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
    except Exception as exc:  # report runner error without a second attempt
        error = f"{type(exc).__name__}: {exc}"
    stage_names = getattr(observer, "stages", obs.STAGES)
    stages_captured = [
        name for name in stage_names
        if observer.record["stages"][name]["outcome"] == "captured"
        and observer.record["stages"][name].get("sceneVerified") is True
    ]
    missing_stages = [
        name for name in stage_names
        if name not in stages_captured
    ]
    final_identity_valid = (
        observer.record.get("finalLogIdentityValid") is True)
    intro_checks = None
    if profile == "intro":
        intro_checks = {
            "sequence": observer.record.get("introSequenceValid") is True,
            "finalTitleState": (
                observer.record.get("finalTitleStateValid") is True),
            "noInput": observer.record.get("noInputValid") is True,
            "noStartOrGameplay": (
                observer.record.get("noStartOrGameplayValid") is True),
            "noInputPlan": bool(
                result is not None and
                result.get("inputPlan") == [] and
                result.get("inputsApplied") == []),
            "isolatedSave": isolated_save_report_ok(run_dir, save_id),
        }
    checks_valid = (intro_checks is None or all(intro_checks.values()))
    summary = {
        "runId": run_id,
        "profile": profile,
        "saveId": save_id,
        "result": result,
        "error": error,
        "observer": observer.record,
        "introChecks": intro_checks,
        "stagesCaptured": stages_captured,
        "missingStages": missing_stages,
        "finalLogIdentityValid": final_identity_valid,
        "observerComplete": (
            not missing_stages and final_identity_valid and checks_valid),
    }
    try:
        run_dir.mkdir(parents=True, exist_ok=True)
        _atomic_write_json(run_dir / "production-summary.json", summary)
    except (OSError, TypeError, ValueError) as exc:
        summary["summaryWriteError"] = f"{type(exc).__name__}: {exc}"
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if (result is not None and
                 result.get("verdict") == "PASS" and
                 summary["observerComplete"]) else 1


if __name__ == "__main__":
    raise SystemExit(main())
