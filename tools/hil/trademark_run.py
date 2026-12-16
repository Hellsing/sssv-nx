#!/usr/bin/env python3
"""Thin approved-interface launcher for one bounded trademark observation.

Uses only hil.device_lock, nxlink_runner.run_nxlink, and the existing
SwitchClient. The observer is passed as run_nxlink's conditional callback; the
runner keeps its own identity, verdict, timeout, cleanup and log capture. The
launcher targets the single canonical game NRO path with a locally audited
candidate (session-21 launcher updated to the canonical build/output naming).
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import observe_trademark as obs  # noqa: E402

LOCAL_NRO = "out/native/build-sssv-nx/sssv-nx.nro"
EXPECTED_SHA256 = "6118FA91C62E0C4574CA2C02A4A7D2891AE69FB09DEEA50BE2D684EF99F88911"
REMOTE_PATH = "/switch/sssv-game/sssv-nx.nro"
ARGS = "--seconds=60 --stall-seconds=30"
LOG_PATH = "/switch/sssv-game/native-diag.log"
TIMEOUT_S = 90


def main() -> int:
    local_nro = (hil.REPO_ROOT / LOCAL_NRO).resolve()
    if not local_nro.is_relative_to(hil.REPO_ROOT.resolve()):
        raise hil.HilError("nro must stay inside the repository")
    if local_nro.suffix.lower() != ".nro":
        raise hil.HilError("only .nro artifacts may be launched")
    remote = nxr.validate_nxlink_destination(REMOTE_PATH)
    run_id = hil.new_run_id("nxlink")
    run_dir = (hil.RUNS_DIR / run_id).resolve()
    client = hil.SwitchClient()
    observer = obs.TrademarkObserver(
        run_id, run_dir / "nxlink.stdout.log", run_dir, timeout_s=TIMEOUT_S)
    result = None
    error = None
    try:
        with hil.device_lock("nxlink-run"):
            try:
                result = nxr.run_nxlink(
                    client, local_nro=local_nro, remote_path=remote,
                    args=ARGS, marker="", timeout_s=TIMEOUT_S,
                    log_path=LOG_PATH, expected_sha256=EXPECTED_SHA256,
                    run_id=run_id, foreground="normal", require_capture=False,
                    wait_ready_s=0, ensure=False, input_plan=None,
                    conditional=observer, post_capture=True, restore=False)
            finally:
                observer.finalize()
    except Exception as exc:  # report runner error without a second attempt
        error = f"{type(exc).__name__}: {exc}"
    summary = {
        "runId": run_id,
        "result": result,
        "error": error,
        "observer": json.loads(
            (run_dir / "observer.json").read_text(encoding="utf-8"))
        if (run_dir / "observer.json").is_file() else None,
    }
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if result is not None and result.get("verdict") == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
