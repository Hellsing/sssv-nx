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
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import observe_production as obs  # noqa: E402

DEFAULT_REMOTE = "/switch/sssvnx-hil/sssvnx-native-prod-s36.nro"
DEFAULT_ARGS = "--seconds=60 --stall-seconds=30"
DEFAULT_LOG_PATH = "/switch/sssvnx-game/native-diag.log"
DEFAULT_TIMEOUT = 90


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


def main(argv=None) -> int:
    args = parse_args(argv)
    local_nro = (hil.REPO_ROOT / args.nro).resolve()
    if not local_nro.is_relative_to(hil.REPO_ROOT.resolve()):
        raise hil.HilError("nro must stay inside the repository")
    if local_nro.suffix.lower() != ".nro":
        raise hil.HilError("only .nro artifacts may be launched")
    expected = args.expected_sha256.strip().upper()
    if not re.fullmatch(r"[0-9A-F]{64}", expected):
        raise hil.HilError("expected SHA-256 must be 64 hex characters")
    if hil.sha256_file(local_nro) != expected:
        raise hil.HilError("expected SHA-256 does not match local NRO")
    remote = nxr.validate_nxlink_destination(args.remote)
    run_id = args.run_id or hil.new_run_id("nxlink")
    if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}", run_id):
        raise hil.HilError("run id has unsupported characters")
    run_dir = (hil.RUNS_DIR / run_id).resolve()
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
                    log_path=args.log_path, expected_sha256=expected,
                    run_id=run_id, foreground="normal", require_capture=False,
                    wait_ready_s=0, ensure=False, input_plan=None,
                    conditional=observer, post_capture=False, restore=False)
            finally:
                observer.finalize()
    except Exception as exc:  # report runner error without a second attempt
        error = f"{type(exc).__name__}: {exc}"
    summary = {
        "runId": run_id,
        "result": result,
        "error": error,
        "observer": observer.record,
    }
    try:
        run_dir.mkdir(parents=True, exist_ok=True)
        (run_dir / "production-summary.json").write_text(
            json.dumps(summary, indent=2, sort_keys=True), encoding="utf-8")
    except OSError as exc:
        summary["summaryWriteError"] = f"{type(exc).__name__}: {exc}"
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if result is not None and result.get("verdict") == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
