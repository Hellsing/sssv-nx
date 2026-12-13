#!/usr/bin/env python3
"""State-guided M04 title-gate run.

This runner exists because the title transition must be exercised while the
original PRESS START gate is actually open. A fixed-time Start plan is not
evidence: the intro scene is long and the original game ignores Start in the
states before the title on a not-yet-completed save.

The script uses only the existing HIL client and nxlink runner:

  * the same exclusive device lock as every other console operation;
  * the same native nxlink deployment and live stdout capture;
  * the same /input client for the Start taps.

It watches the application's own corrected TITLE_DIAG log and taps Start on
two state transitions:

  INTRO_SKIP_READY  (intro 0, scene >= 300, EEPROM unk8 low bit clear)
  TITLE_GATE_OPEN   (intro 3, D_8029A00C == 0, D_8029A020 == 0)

A disposable save identity may be uploaded first. The remote path is required
to live under /switch/sssvnx-game/saves/m04-*/; the production save path is
rejected before any write.

The application is left to its own bounded watchdog for a controlled quit.
Every action is recorded in <run>/title_gate_summary.json.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[1]
HIL_DIR = REPO_ROOT / "tools" / "hil"
sys.path.insert(0, str(HIL_DIR))

import hil_switch as hil  # noqa: E402
import nxlink_runner  # noqa: E402

SAVE_SIZE = 512
PRODUCTION_SAVE_SUFFIX = "/switch/sssvnx-game/saves/sssv.n64.us.1.0.bin"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nro", required=True, help="local diagnostic NRO")
    parser.add_argument("--remote", required=True,
                        help="console-side NRO path under /switch/sssvnx-*")
    parser.add_argument("--run-id", required=True)
    parser.add_argument("--seconds", type=int, default=480,
                        help="application watchdog seconds")
    parser.add_argument("--timeout", type=int, default=540,
                        help="host nxlink transaction timeout seconds")
    parser.add_argument("--save-local", help="disposable 512-byte save to upload")
    parser.add_argument("--save-remote", help="isolated remote save path")
    parser.add_argument("--save-folder", help="application --save-folder value")
    parser.add_argument("--expected-nro-sha256")
    parser.add_argument("--screen-skip", choices=["on", "off"], default=None,
                        help="pass --perf-screen-skip=on/off for the M04 A/B")
    parser.add_argument("--render-to-ram", choices=["on", "off"], default=None,
                        help="pass --perf-render-to-ram=on/off for the controlled diagnostic")
    parser.add_argument("--single-pass", choices=["on", "off"], default=None,
                        help="pass --perf-single-pass=on/off for the M04 single-pass candidate")
    parser.add_argument("--idle-work", choices=["on", "off"], default=None,
                        help="pass --perf-idle-work=on/off for the RT64 idle-work control")
    parser.add_argument("--trace-transition", choices=["on", "off"], default=None,
                        help="pass --trace-transition=on/off for the bounded title-exit "
                             "transition trace (runtime patch 0006; default off)")
    parser.add_argument("--no-start", action="store_true",
                        help="measure the title state without the state-guided Start taps")
    parser.add_argument("--no-netloader-restore", action="store_true")
    parser.add_argument("--no-ensure", action="store_true",
                        help="netloader was verified ready immediately before this run")
    args = parser.parse_args()

    nro = Path(args.nro).resolve()
    if not nro.is_file():
        raise SystemExit(f"NRO missing: {nro}")
    if nro.suffix.lower() != ".nro":
        raise SystemExit("--nro must be an .nro artifact")
    if not nro.is_relative_to(REPO_ROOT.resolve()):
        raise SystemExit("--nro must stay inside the repository")
    if not re.fullmatch(r"[A-Za-z0-9._-]{1,64}", args.run_id) or args.run_id in (".", ".."):
        raise SystemExit("--run-id must match [A-Za-z0-9._-]{1,64} and not be . or ..")
    nro_sha = sha256_file(nro)
    if args.expected_nro_sha256 and nro_sha != args.expected_nro_sha256.upper():
        raise SystemExit(
            f"NRO SHA-256 mismatch: local={nro_sha} expected={args.expected_nro_sha256.upper()}"
        )
    if args.seconds < 60 or args.seconds > 600:
        raise SystemExit("--seconds must be 60..600")
    if args.timeout < args.seconds:
        raise SystemExit("--timeout must be >= --seconds")

    save_data = None
    save_sha = None
    if args.save_local:
        save_path = Path(args.save_local).resolve()
        if not save_path.is_file():
            raise SystemExit(f"save missing: {save_path}")
        save_data = save_path.read_bytes()
        if len(save_data) != SAVE_SIZE:
            raise SystemExit(f"save must be exactly {SAVE_SIZE} bytes, got {len(save_data)}")
        save_sha = hashlib.sha256(save_data).hexdigest().upper()
        if not args.save_remote or not args.save_folder:
            raise SystemExit("--save-local requires --save-remote and --save-folder")
        remote = args.save_remote.replace("\\", "/")
        if not remote.startswith("/switch/sssvnx-game/saves/m04-"):
            raise SystemExit(
                "isolated save must live under /switch/sssvnx-game/saves/m04-*/"
            )
        if remote == PRODUCTION_SAVE_SUFFIX:
            raise SystemExit("refusing to write the production save path")
        expected = f"/switch/sssvnx-game/saves/{args.save_folder}/sssv.n64.us.1.0.bin"
        if remote != expected:
            raise SystemExit(
                f"remote save must match the application folder: expected {expected}"
            )
    elif args.save_remote or args.save_folder:
        raise SystemExit("--save-remote/--save-folder require --save-local")

    # Match every frozen M03/M04 run: no diagnostic readback, and no
    # first-task grace. The grace is a 15 s gate that can force-exit while the
    # first RT64 pipeline compile is still running (observed in
    # m04-title-gate-20261212-1: VI/gfx threads alive, guest polls frozen,
    # forced=1 grace=1). The watchdog still bounds the whole run.
    run_args = f"--seconds={args.seconds} --no-readback --task-grace=0"
    if args.save_folder:
        run_args += f" --save-folder={args.save_folder}"
    if args.screen_skip:
        run_args += f" --perf-screen-skip={args.screen_skip}"
    if args.render_to_ram:
        run_args += f" --perf-render-to-ram={args.render_to_ram}"
    if args.single_pass:
        run_args += f" --perf-single-pass={args.single_pass}"
    if args.idle_work:
        run_args += f" --perf-idle-work={args.idle_work}"
    if args.trace_transition:
        run_args += f" --trace-transition={args.trace_transition}"

    # The frozen M04 plans start with a neutral stick at t=0. That call creates
    # the sys-autopilot hiddbg virtual FullKey pad before the game reaches its
    # single osContInit, so detection does not depend on a physical handheld
    # source being attached. It is also the only input the plan applies; the
    # state-guided taps remain in the conditional callback.
    input_plan = [{
        "afterMs": 0,
        "stick": {"side": "left", "x": 0.0, "y": 0.0},
        "durationMs": 100,
    }]
    print(f"run_id={args.run_id} nro={nro.name} sha256={nro_sha}")
    print(f"args={run_args}")

    config = hil.load_config()
    host = hil.valid_host(config.host or config.mdns)
    client = hil.SwitchClient(config)

    actions: list[dict] = []
    phases = {"skip": False, "title": False, "menu": False, "overlay": False,
              "menu_action": False, "menu_confirm": False}
    marks = {"skip_ms": None, "menu_seen_ms": None, "overlay_ms": None, "title_len": None}
    summary = {
        "runId": args.run_id,
        "nro": str(nro),
        "nroSha256": nro_sha,
        "args": run_args,
        "saveRemote": args.save_remote,
        "saveSha256": save_sha,
        "actions": actions,
        "result": None,
        "netloaderRestored": None,
        "inputCleared": None,
    }

    def conditional(c, text: str, elapsed_ms: float, marker_seen: bool) -> None:
        if args.no_start or not marker_seen:
            return

        # First Start: only on the completed-intro save and only after the
        # first newsflash gate (scene >= 300). The original game ignores Start
        # earlier than that.
        if not phases["skip"] and "INTRO_SKIP_READY" in text:
            phases["skip"] = True
            c.tap(["PLUS"], 600)
            marks["skip_ms"] = elapsed_ms
            actions.append({
                "phase": "intro-skip",
                "atMs": round(elapsed_ms, 1),
                "tap": ["PLUS"],
                "durationMs": 600,
                "marker": "INTRO_SKIP_READY",
            })

        # Decisive Start: only while the genuine title gate is open. Wait for
        # the skip tap to be released and the logo-spin transition to finish
        # before the second press, so the two events stay distinct.
        if not phases["title"] and "TITLE_GATE_OPEN" in text:
            skip_ms = marks["skip_ms"]
            if skip_ms is None or (elapsed_ms - skip_ms) >= 8000:
                phases["title"] = True
                marks["title_len"] = len(text)
                c.tap(["PLUS"], 600)
                actions.append({
                    "phase": "title-start",
                    "atMs": round(elapsed_ms, 1),
                    "tap": ["PLUS"],
                    "durationMs": 600,
                    "marker": "TITLE_GATE_OPEN",
                })

        if not phases["menu"] and "MENU_ENTERED" in text:
            phases["menu"] = True
            marks["menu_seen_ms"] = elapsed_ms
            actions.append({
                "phase": "menu-entered",
                "atMs": round(elapsed_ms, 1),
                "marker": "MENU_ENTERED",
            })

        # The MENU_ENTERED marker is dead on this build (menu0 stays 0 at the
        # game-select overlay). Drive the original game-select screen from the
        # overlay transition that follows the title Start, not the early
        # attract overlay (which also logs cur=0). Two bounded A taps match the
        # observed owner path: select the first save, then confirm. The state is
        # never patched.
        title_len = marks.get("title_len")
        suffix = text[title_len:] if title_len is not None else ""
        if (phases["title"] and not phases["overlay"]
                and "TITLE_OVERLAY" in suffix and "cur=0" in suffix):
            phases["overlay"] = True
            marks["overlay_ms"] = elapsed_ms
            actions.append({
                "phase": "overlay-0",
                "atMs": round(elapsed_ms, 1),
                "marker": "TITLE_OVERLAY cur=0 after title",
            })

        overlay_ms = marks["overlay_ms"]
        if (phases["overlay"] and not phases["menu_action"] and overlay_ms is not None
                and (elapsed_ms - overlay_ms) >= 6000):
            phases["menu_action"] = True
            c.tap(["A"], 300)
            actions.append({
                "phase": "menu-select",
                "atMs": round(elapsed_ms, 1),
                "tap": ["A"],
                "durationMs": 300,
                "marker": "overlay-0+6s",
            })

        if (phases["menu_action"] and not phases["menu_confirm"] and overlay_ms is not None
                and (elapsed_ms - overlay_ms) >= 9000):
            phases["menu_confirm"] = True
            c.tap(["A"], 300)
            actions.append({
                "phase": "menu-confirm",
                "atMs": round(elapsed_ms, 1),
                "tap": ["A"],
                "durationMs": 300,
                "marker": "overlay-0+9s",
            })

    try:
        with hil.device_lock("m04-title-gate"):
            if save_data is not None:
                uploaded = client.upload_bytes(save_data, args.save_remote, save_sha)
                summary["saveUpload"] = uploaded
                print(f"save_upload={uploaded}")

            result = nxlink_runner.run_nxlink(
                client,
                local_nro=nro,
                remote_path=args.remote,
                args=run_args,
                timeout_s=args.timeout,
                run_id=args.run_id,
                expected_sha256=nro_sha,
                ensure=not args.no_ensure,
                conditional=conditional,
                post_capture=False,
                input_plan=input_plan,
            )
            summary["result"] = {
                "verdict": result.get("verdict"),
                "failureCategory": result.get("failureCategory"),
                "resultPath": result.get("resultPath"),
                "inputsApplied": result.get("inputsApplied"),
                "inputCleared": result.get("inputCleared"),
            }
            print(f"verdict={result.get('verdict')} "
                  f"category={result.get('failureCategory')} "
                  f"result={result.get('resultPath')}")

            if not args.no_netloader_restore:
                try:
                    restored = nxlink_runner.ensure_netloader(client, host, timeout_s=90)
                    summary["netloaderRestored"] = restored
                    print(f"netloader_restore={restored}")
                except hil.HilError as exc:
                    summary["netloaderRestored"] = {"ready": False, "error": str(exc)}
                    print(f"netloader_restore_error={exc}")
    finally:
        try:
            # The main transaction lock has been released here; cleanup is
            # still a physical-input operation, so take the lock again.
            with hil.device_lock("m04-title-gate-cleanup", wait_seconds=30):
                summary["inputCleared"] = client.clear_input()
        except Exception as exc:  # cleanup must never mask the run result
            summary["inputCleared"] = {"cleared": False, "error": str(exc)}
        run_dir = hil.RUNS_DIR / args.run_id
        run_dir.mkdir(parents=True, exist_ok=True)
        summary_path = run_dir / "title_gate_summary.json"
        summary_path.write_text(json.dumps(summary, indent=2, sort_keys=True),
                                encoding="utf-8")
        print(f"summary={summary_path}")

    return 0 if (summary.get("result") or {}).get("verdict") == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
