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
SSSV_MAX_SERIALIZED_ARGS = 255  # Sphaira args_buf[256] truncation margin


def validate_bounded_args(args: str, run_id: str) -> None:
    """Validate the explicit bounded native-test argument grammar.

    Mirrors switch/native/src/native_args.c for the bounded production path and
    keeps the total serialized host argument string below Sphaira's 256-byte
    buffer. Unknown/duplicate/conflicting/override arguments fail closed instead
    of silently becoming an untimed run or a truncated argument list.
    """
    if not isinstance(args, str):
        raise hil.HilError("bounded test args must be a string")
    tokens = args.split()
    seconds = None
    stall = None
    supplied_run_id = None
    for token in tokens:
        if token.startswith("--seconds="):
            if seconds is not None:
                raise hil.HilError("duplicate --seconds argument")
            raw = token[len("--seconds="):]
            if not re.fullmatch(r"[0-9]+", raw):
                raise hil.HilError("--seconds must be an unsigned decimal integer")
            seconds = int(raw, 10)
            if not 60 <= seconds <= 600:
                raise hil.HilError("--seconds must be in 60..600")
        elif token == "--seconds" or token.startswith("--seconds"):
            raise hil.HilError("malformed --seconds argument")
        elif token.startswith("--stall-seconds="):
            if stall is not None:
                raise hil.HilError("duplicate --stall-seconds argument")
            raw = token[len("--stall-seconds="):]
            if not re.fullmatch(r"[0-9]+", raw):
                raise hil.HilError("--stall-seconds must be an unsigned decimal integer")
            stall = int(raw, 10)
            if not 2 <= stall <= 3600:
                raise hil.HilError("--stall-seconds must be in 2..3600")
        elif token == "--stall-seconds" or token.startswith("--stall-seconds"):
            raise hil.HilError("malformed --stall-seconds argument")
        elif token.startswith("--run-id="):
            if supplied_run_id is not None:
                raise hil.HilError("duplicate --run-id argument")
            value = token[len("--run-id="):]
            if value != run_id:
                raise hil.HilError("--run-id in args does not match run_id")
            supplied_run_id = value
        elif token.startswith("--run-id"):
            raise hil.HilError("malformed --run-id argument")
        elif token.startswith("-") or token:
            raise hil.HilError(f"unsupported bounded test argument: {token[:32]}")
    if seconds is None:
        raise hil.HilError("bounded production runs require --seconds=60..600")
    final_args = args
    if supplied_run_id is None:
        final_args = (args + " " if args else "") + f"--run-id={run_id}"
    if len(final_args) > SSSV_MAX_SERIALIZED_ARGS:
        raise hil.HilError(
            f"bounded test args exceed {SSSV_MAX_SERIALIZED_ARGS} bytes "
            f"(got {len(final_args)})")


def validate_normal_args(args: str, run_id: str) -> None:
    """Normal launch accepts no SSSV test controls, only the runner run-id."""
    if not isinstance(args, str):
        raise hil.HilError("normal launch args must be a string")
    supplied_run_id = None
    for token in args.split():
        if token.startswith("--run-id="):
            if supplied_run_id is not None:
                raise hil.HilError("duplicate --run-id argument")
            value = token[len("--run-id="):]
            if value != run_id:
                raise hil.HilError("--run-id in args does not match run_id")
            supplied_run_id = value
        else:
            raise hil.HilError(
                f"normal launch does not accept test arguments: {token[:32]}")
    final_args = args
    if supplied_run_id is None:
        final_args = (args + " " if args else "") + f"--run-id={run_id}"
    if len(final_args) > SSSV_MAX_SERIALIZED_ARGS:
        raise hil.HilError(
            f"normal launch args exceed {SSSV_MAX_SERIALIZED_ARGS} bytes "
            f"(got {len(final_args)})")


def parse_args(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--nro", required=True)
    parser.add_argument("--expected-sha256", required=True)
    parser.add_argument("--remote", default=DEFAULT_REMOTE)
    parser.add_argument("--args", default=DEFAULT_ARGS)
    parser.add_argument("--log-path", default=DEFAULT_LOG_PATH)
    parser.add_argument("--timeout", type=int, default=DEFAULT_TIMEOUT)
    parser.add_argument("--run-id", default="")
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
    client = hil.SwitchClient()
    observer = obs.ProductionObserver(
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
    stages_captured = [
        name for name in obs.STAGES
        if observer.record["stages"][name]["outcome"] == "captured"
        and observer.record["stages"][name].get("sceneVerified") is True
    ]
    missing_stages = [
        name for name in obs.STAGES
        if name not in stages_captured
    ]
    final_identity_valid = (
        observer.record.get("finalLogIdentityValid") is True)
    summary = {
        "runId": run_id,
        "result": result,
        "error": error,
        "observer": observer.record,
        "stagesCaptured": stages_captured,
        "missingStages": missing_stages,
        "finalLogIdentityValid": final_identity_valid,
        "observerComplete": (not missing_stages and final_identity_valid),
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
