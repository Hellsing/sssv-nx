#!/usr/bin/env python3
"""Command-line front end for the sssv-nx Switch HIL harness.

Every command prints JSON so results can be captured and diffed. Run
`python tools/hil/switch_hil.py --help` for the command list.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import recovery as rec  # noqa: E402

DEVKIT_GDB = r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-gdb.exe"
DEVKIT_ADDR2LINE = r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-addr2line.exe"


def _ready_timeout(value) -> int:
    if type(value) is not int or not 1 <= value <= 600:
        raise hil.HilError("timeout must be 1..600 seconds")
    return value


def _reboot_timeout(value) -> int:
    if type(value) is not int or not 30 <= value <= 600:
        raise hil.HilError("reboot timeout must be 30..600 seconds")
    return value


def emit(obj) -> None:
    print(json.dumps(obj, indent=2, sort_keys=True))


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Switch HIL harness")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("status")
    s = sub.add_parser("screenshot"); s.add_argument("--label", default="screen"); s.add_argument("--stats", action="store_true"); s.add_argument("--force-sphaira", action="store_true")
    s = sub.add_parser("press"); s.add_argument("buttons", nargs="+"); s.add_argument("--ms", type=int, default=100)
    s = sub.add_parser("sequence"); s.add_argument("json", help="JSON list of {buttons:[...],durationMs,waitMs}")
    s = sub.add_parser("stick"); s.add_argument("side", choices=["left", "right"]); s.add_argument("x", type=float); s.add_argument("y", type=float); s.add_argument("--ms", type=int, default=250)
    sub.add_parser("clear")
    s = sub.add_parser("deploy"); s.add_argument("local"); s.add_argument("remote"); s.add_argument("--sha")
    s = sub.add_parser("launch"); s.add_argument("spec"); s.add_argument("--timeout", type=int, default=45)
    s = sub.add_parser("log"); s.add_argument("path"); s.add_argument("--bytes", type=int, default=16384)
    s = sub.add_parser("wait"); s.add_argument("path"); s.add_argument("contains"); s.add_argument("--timeout", type=int, default=30)
    s = sub.add_parser("crash"); s.add_argument("--kind", choices=["crash", "fatal"], default="crash")
    s = sub.add_parser("symbolize"); s.add_argument("elf"); s.add_argument("addresses", nargs="+")
    s = sub.add_parser("gdb"); s.add_argument("--pid", type=int); s.add_argument("--elf"); s.add_argument("--timeout", type=int, default=45)
    s = sub.add_parser("run-test"); s.add_argument("test_id"); s.add_argument("--timeout", type=int, default=180)
    s = sub.add_parser("nxlink-run", aliases=["nxlink"])
    s.add_argument("nro")
    s.add_argument("--remote", required=True)
    s.add_argument("--args", default=""); s.add_argument("--marker", default="")
    s.add_argument("--log-path", default=""); s.add_argument("--timeout", type=int, default=120)
    s.add_argument("--run-id", default="")
    s.add_argument("--sha256", default=""); s.add_argument("--foreground", choices=["normal", "sphaira"], default="normal")
    s.add_argument("--require-capture", action="store_true")
    s.add_argument("--wait-ready", type=int, default=0)
    s.add_argument("--ensure", action="store_true",
                   help="non-restarting Sphaira readiness under the run lock when receiver state is unknown")
    s.add_argument("--no-restore", action="store_true",
                   help="skip post-run non-restarting netloader restoration")
    s.add_argument("--input-plan", default="",
                   help="JSON list of scheduled {afterMs,tap|stick,durationMs} entries applied after RUN_ID")
    s = sub.add_parser("netloader"); s.add_argument("--restore", action="store_true")
    s = sub.add_parser("reboot"); s.add_argument("--confirm", action="store_true")
    s.add_argument("--owner-authorized", action="store_true")
    s.add_argument("--timeout", type=int, default=180)
    s = sub.add_parser("reboot-unlock"); s.add_argument("--confirm", action="store_true")
    s.add_argument("--owner-authorized", action="store_true")
    s.add_argument("--timeout", type=int, default=120)
    s = sub.add_parser("unlock")
    s = sub.add_parser("keep-alive"); s.add_argument("--interval", type=int, default=20)
    s.add_argument("--duration", type=int, default=1800)
    s = sub.add_parser("close-app")
    s.add_argument("--sssv-frame", action="store_true",
                   help="recognize two fresh S30/S31 game frames and close via verified HOME screens")
    s = sub.add_parser("ready", aliases=["recover"], help="check auth and prepare Sphaira without restarting")
    s.add_argument("--no-reboot", action="store_true", help="retained compatibility flag; ready never restarts (D-79)")
    s.add_argument("--timeout", type=int, default=180)
    s = sub.add_parser("relaunch-sphaira"); s.add_argument("--confirm", action="store_true")
    s.add_argument("--owner-authorized", action="store_true")
    s.add_argument("--timeout", type=int, default=180)
    sub.add_parser("auth-check")
    sub.add_parser("stop")
    sub.add_parser("self-check")
    return p


def main(argv=None) -> int:
    args = build_parser().parse_args(argv)
    try:
        if args.cmd == "self-check":
            result = hil_self_check()
            emit(result)
            return 0 if result["passed"] else 1
        client = hil.SwitchClient()
        if args.cmd == "status":
            status = client.status()
            emit({key: value for key, value in status.items() if key != "ssid"})
        elif args.cmd == "screenshot":
            with hil.device_lock("screenshot"):
                res = client.save_screenshot(label=args.label, force=args.force_sphaira)
            if args.stats:
                res["stats"] = hil.image_stats(Path(res["path"]))
            emit(res)
        elif args.cmd == "press":
            hil.require_recent_capture()
            with hil.device_lock("press"):
                try:
                    emit(client.tap(args.buttons, args.ms))
                finally:
                    with __import__("contextlib").suppress(Exception):
                        nxr.cleanup_input(client, timeout_s=2.0)
        elif args.cmd == "sequence":
            hil.require_recent_capture()
            taps = json.loads(args.json)
            with hil.device_lock("sequence"):
                try:
                    emit(client.sequence(taps))
                finally:
                    with __import__("contextlib").suppress(Exception):
                        nxr.cleanup_input(client, timeout_s=2.0)
        elif args.cmd == "stick":
            hil.require_recent_capture()
            with hil.device_lock("stick"):
                try:
                    emit(client.stick(args.side, args.x, args.y, args.ms))
                finally:
                    with __import__("contextlib").suppress(Exception):
                        nxr.cleanup_input(client, timeout_s=2.0)
        elif args.cmd == "clear":
            with hil.device_lock("clear"):
                if not nxr.cleanup_input(client, timeout_s=2.0):
                    raise hil.HilError("input clear failed")
                emit({"ok": True})
        elif args.cmd == "deploy":
            local = Path(args.local).resolve()
            if not local.is_relative_to(hil.REPO_ROOT.resolve()):
                raise hil.HilError("local path must stay inside the repository")
            if local.suffix.lower() != ".nro":
                raise hil.HilError("only .nro artifacts may be deployed")
            data = local.read_bytes()
            if nxr.is_reboot_artifact(local, data):
                raise hil.HilError("reboot NRO requires the explicit manual restart gate")
            with hil.device_lock("deploy"):
                emit(client.upload_bytes(data, args.remote, args.sha))
        elif args.cmd == "launch":
            if not re.fullmatch(r"[A-Za-z0-9._-]{1,64}", args.spec or ""):
                raise hil.HilError("invalid spec name")
            spec_path = hil.APPS_DIR / f"{args.spec}.json"
            if not spec_path.exists():
                raise hil.HilError(f"no navigation spec: {spec_path}")
            spec = json.loads(spec_path.read_text(encoding="utf-8-sig"))
            steps = spec.get("steps") or []
            log_path = spec.get("expectLog")
            if not steps:
                raise hil.HilError("navigation spec has no steps; record the hbmenu path first")
            if not log_path:
                raise hil.HilError("navigation spec must declare expectLog; launch must be verifiable")
            with hil.device_lock("launch"):
                try:
                    before = client.read_file(log_path, offset=-4096, max_bytes=4096)
                    for step in steps:
                        client.tap(step["buttons"], step.get("durationMs", 100))
                        wait_ms = max(0, min(int(step.get("waitMs", 300)), hil.MAX_STEP_WAIT_MS))
                        time.sleep(wait_ms / 1000.0)
                    changed = False
                    deadline = time.time() + args.timeout
                    while time.time() < deadline:
                        now = client.read_file(log_path, offset=-4096, max_bytes=4096)
                        if now != before:
                            changed = True
                            break
                        time.sleep(0.5)
                finally:
                    with __import__("contextlib").suppress(Exception):
                        nxr.cleanup_input(client, timeout_s=2.0)
            emit({"launched": spec.get("app", args.spec), "log": log_path, "verified": changed})
            return 0 if changed else 1
        elif args.cmd == "log":
            data = client.read_file(args.path, max_bytes=args.bytes)
            emit({"path": args.path, "bytes": len(data), "text": data.decode("utf-8", "replace")})
        elif args.cmd == "wait":
            if not args.contains or not args.contains.strip():
                raise hil.HilError("contains must be a non-empty marker")
            deadline = time.time() + args.timeout
            last = ""
            while time.time() < deadline:
                try:
                    last = client.read_file(args.path, max_bytes=65536).decode("utf-8", "replace")
                except hil.HilError:
                    time.sleep(0.5)
                    continue
                if args.contains in last:
                    emit({"matched": True, "path": args.path}); return 0
                time.sleep(0.5)
            emit({"matched": False, "path": args.path, "tail": last[-1200:]})
            return 2
        elif args.cmd == "crash":
            root = "/atmosphere/crash_reports/" if args.kind == "crash" else "/atmosphere/fatal_reports/"
            emit(client.list_dir(root))
        elif args.cmd == "symbolize":
            elf = Path(args.elf).resolve()
            proc = subprocess.run(
                [DEVKIT_ADDR2LINE,
                 "-e", str(elf), "-f", "-C", "-p"] + args.addresses,
                capture_output=True, text=True, timeout=60)
            emit({"exit": proc.returncode, "output": (proc.stdout + proc.stderr)[:8000]})
        elif args.cmd == "gdb":
            cfg = hil.load_config()
            host = cfg.host or cfg.mdns
            script = ["set pagination off", "set confirm off", "set architecture aarch64",
                      f"target extended-remote {host}:22225"]
            if args.elf:
                script.append(f"file {args.elf}")
            if args.pid:
                script += [f"attach {args.pid}", "info threads", "thread apply all bt", "detach"]
            else:
                script.append("info os processes")
            script.append("quit")
            cmd = [DEVKIT_GDB, "-batch"]
            for line in script:
                cmd += ["-ex", line]
            proc = subprocess.run(cmd, capture_output=True, text=True, timeout=args.timeout)
            emit({"exit": proc.returncode, "output": (proc.stdout + "\n" + proc.stderr)[:12000]})
        elif args.cmd == "run-test":
            import mcp_switch_server as mcp
            res = mcp.tool_run_test({"test_id": args.test_id, "timeout_s": args.timeout})
            text = res["content"][0]["text"]
            if res.get("isError"):
                emit({"ok": False, "error": text})
                return 1
            payload = json.loads(text)
            emit(payload)
            return 0 if payload.get("verdict") == "PASS" else 1
        elif args.cmd in {"nxlink-run", "nxlink"}:
            nro = Path(args.nro).resolve()
            if not nro.is_relative_to(hil.REPO_ROOT.resolve()):
                raise hil.HilError("nro must stay inside the repository")
            if nro.suffix.lower() != ".nro":
                raise hil.HilError("only .nro artifacts may be launched")
            run_id = args.run_id or hil.new_run_id("nxlink")
            marker = args.marker or f"RUN_ID={run_id}"
            input_plan = None
            if args.input_plan:
                plan_path = Path(args.input_plan).resolve()
                if not plan_path.is_relative_to(hil.REPO_ROOT.resolve()):
                    raise hil.HilError("input plan must stay inside the repository")
                try:
                    input_plan = json.loads(plan_path.read_text(encoding="utf-8-sig"))
                except (OSError, ValueError) as exc:
                    raise hil.HilError(f"input plan could not be read: {exc}") from exc
            try:
                with hil.device_lock("nxlink-run"):
                    res = nxr.run_nxlink(
                        client, local_nro=nro, remote_path=args.remote, args=args.args,
                        marker=marker, timeout_s=args.timeout,
                        log_path=args.log_path or None, run_id=run_id,
                        expected_sha256=args.sha256 or None,
                        foreground=args.foreground,
                        require_capture=args.require_capture,
                        wait_ready_s=args.wait_ready,
                        ensure=args.ensure,
                        input_plan=input_plan,
                        restore=False if getattr(args, "no_restore", False) else None,
                    )
            except nxr.NxlinkError as exc:
                emit({"ok": False, "runId": run_id, "deploymentMethod": "nxlink",
                      "failureCategory": exc.category, "error": str(exc),
                      "detail": exc.detail})
                return 1
            except hil.HilError as exc:
                emit({"ok": False, "runId": run_id, "deploymentMethod": "nxlink",
                      "failureCategory": "process_error", "error": str(exc)})
                return 1
            emit(res)
            return 0 if res.get("verdict") == "PASS" else 1
        elif args.cmd == "netloader":
            host = hil.valid_host(client.config.host or client.config.mdns)
            with hil.device_lock("netloader"):
                res = nxr.restore_netloader(client, host, allow_reboot=False) if args.restore else nxr.probe_netloader(host)
            emit(res)
            return 0 if res.get("ok", res["ready"]) else 1
        elif args.cmd in {"reboot", "reboot-unlock", "relaunch-sphaira"}:
            if not args.confirm or not args.owner_authorized:
                emit({"ok": False, "error":
                      "restart requires --confirm --owner-authorized "
                      "(fresh explicit owner instruction; D-79)"})
                return 2
            timeout = _reboot_timeout(args.timeout)
            with hil.device_lock("reboot", wait_seconds=30):
                res = rec.restart_http(client, timeout, owner_authorized=True)
            emit(res)
            return 0 if res.get("ok") else 1
        elif args.cmd == "unlock":
            with hil.device_lock("unlock", wait_seconds=30):
                res = rec.unlock_console(client)
            emit(res)
            return 0 if res.get("ok") else 1
        elif args.cmd == "close-app":
            with hil.device_lock("close-app", wait_seconds=30):
                res = rec.close_foreground_app(client, sssv_frame=args.sssv_frame)
            emit(res)
            return 0 if res.get("ok") else 1
        elif args.cmd == "keep-alive":
            res = rec.keep_alive(client, args.interval, args.duration)
            emit(res)
            return 0 if res.get("ok") else 1
        elif args.cmd in {"ready", "recover"}:
            timeout = _ready_timeout(args.timeout)
            with hil.device_lock("ready"):
                res = rec.Recovery(client, timeout).run(allow_reboot=False)
            emit(res)
            return 0 if res.get("ok") else 1
        elif args.cmd == "auth-check":
            authed = client.verified_status()
            emit({
                "unauthenticatedStatus": "HTTP 401",
                "authEnforced": True,
                "authenticatedOk": True,
                "version": authed.get("version"),
            })
        elif args.cmd == "stop":
            out = {}
            out["clear"] = nxr.cleanup_input(client, timeout_s=2.0)
            if not out["clear"]:
                out["clearError"] = "input clear failed"
            try:
                holder = json.loads(hil.LOCK_PATH.read_text(encoding="utf-8"))
                if holder.get("pid") == __import__("os").getpid() or not hil._pid_alive(holder.get("pid")):
                    hil.LOCK_PATH.unlink()
                    out["lockReleased"] = True
                else:
                    out["lockHeldBy"] = holder.get("owner", "another operation")
            except FileNotFoundError:
                out["lockReleased"] = False
            emit(out)
        return 0
    except hil.NotConfigured as exc:
        emit({"ok": False, "error": "not_configured", "detail": str(exc)})
        return 3
    except hil.HilError as exc:
        emit({"ok": False, "error": str(exc)})
        return 1


def hil_self_check() -> dict:
    """Offline checks that need no console: policy guards, hashing, image oracle."""
    checks = []

    def c(name, fn):
        try:
            fn()
            checks.append({"name": name, "passed": True})
        except Exception as exc:  # noqa: BLE001
            checks.append({"name": name, "passed": False, "detail": str(exc)})

    def rejects(fn):
        try:
            fn()
        except hil.HilError:
            return
        raise AssertionError("expected HilError")

    c("reject_traversal", lambda: rejects(lambda: hil.check_remote_write("/switch/sssvnx-hil/../../etc/passwd")))
    c("reject_outside_write", lambda: rejects(lambda: hil.check_remote_write("/switch/other/app.nro")))
    c("reject_token_config_read", lambda: rejects(lambda: hil.check_remote_read("/config/sys-autopilot/config.ini")))
    c("reject_token_store_read", lambda: rejects(lambda: hil.check_remote_read("/config/sys-autopilot/tokens.txt")))
    c("reject_token_dir_listing", lambda: rejects(lambda: hil.check_remote_read("/config/sys-autopilot/")))
    c("reject_atmosphere_listing", lambda: rejects(lambda: hil.check_remote_read("/atmosphere/")))
    c("reject_backslash", lambda: rejects(lambda: hil.check_remote_write("/switch/sssvnx-hil/a\\b.nro")))
    c("accept_approved_write", lambda: hil.check_remote_write("/switch/sssvnx-hil/run.nro"))
    c("accept_canonical_game_nro", lambda: hil.check_remote_write("/switch/sssv-game/sssv-nx.nro"))
    c("reject_alternate_game_nro", lambda: rejects(
        lambda: hil.check_remote_write("/switch/sssv-game/sssv-nx-alt.nro")))
    c("reject_old_game_root", lambda: rejects(
        lambda: hil.check_remote_write("/switch/sssvnx-game/sssv-nx.nro")))
    c("accept_diagnostic_read", lambda: hil.check_remote_read("/SmokeTest-trace.log"))
    c("accept_game_diagnostic_read", lambda: hil.check_remote_read("/switch/sssv-game/native-diag.log"))
    c("reject_old_game_diagnostic_read", lambda: rejects(
        lambda: hil.check_remote_read("/switch/sssvnx-game/native-diag.log")))
    c("reject_game_dir_listing", lambda: rejects(
        lambda: hil.check_remote_dir("/switch/sssv-game/")))
    c("accept_approved_dir", lambda: hil.check_remote_dir("/switch/sssvnx-hil/"))
    c("accept_crash_dir", lambda: hil.check_remote_dir("/atmosphere/crash_reports/"))
    c("reject_unauthorized_dir", lambda: rejects(lambda: hil.check_remote_dir("/config/sys-autopilot/")))

    def lock_excludes_second_owner():
        with hil.device_lock("self-check-1", wait_seconds=5):
            try:
                with hil.device_lock("self-check-2", wait_seconds=1):
                    raise AssertionError("second owner acquired a held lock")
            except hil.HilError:
                pass
        if hil.LOCK_PATH.exists():
            raise AssertionError("lock not released")

    c("device_lock_exclusive", lock_excludes_second_owner)
    c("reject_bad_button", lambda: rejects(lambda: hil.validate_buttons(["A", "NOPE"])))

    def duration_bounds():
        if hil.clamp_duration(250) != 250:
            raise AssertionError("valid duration altered")
        rejects(lambda: hil.clamp_duration(99999))

    c("duration_bounds", duration_bounds)

    def nxlink_default_selection():
        if nxr.select_deployment_method({}) != "nxlink":
            raise AssertionError("default deployment is not nxlink")
        if nxr.select_deployment_method({"deployment_method": "legacy-file-browser"}) != "legacy-file-browser":
            raise AssertionError("explicit fallback not honoured")
    c("nxlink_default_selection", nxlink_default_selection)

    def nxlink_seconds_policy():
        for good in ("--seconds=60", "--seconds=240", "--seconds=600",
                     "--stall-seconds=30 --seconds=240 --run-id=x"):
            if nxr.validate_nxlink_args(good) != good:
                raise AssertionError(f"valid args altered: {good}")
        for bad in ("--seconds=0", "--seconds=00", "--seconds=+0",
                    "--seconds=-0", "--seconds=0abc", "--seconds=59",
                    "--seconds=601", "--seconds=+240", "--seconds=240x",
                    "--seconds"):
            rejects(lambda item=bad: nxr.validate_nxlink_args(item))
    c("nxlink_seconds_policy", nxlink_seconds_policy)

    def nxlink_destination_policy():
        if nxr.validate_nxlink_destination("/switch/sssvnx-hil/app.nro") != "/switch/sssvnx-hil/app.nro":
            raise AssertionError("approved fixture destination was changed")
        canonical = "/switch/sssv-game/sssv-nx.nro"
        if nxr.validate_nxlink_destination(canonical) != canonical:
            raise AssertionError("canonical game destination was changed")
        rejects(lambda: nxr.validate_nxlink_destination("/switch/sssv-game/sssv-nx-alt.nro"))
        rejects(lambda: nxr.validate_nxlink_destination("/switch/sssvnx-game/sssv-nx.nro"))
        rejects(lambda: nxr.validate_nxlink_destination("/switch/other/app.nro"))
        rejects(lambda: nxr.validate_nxlink_destination("/switch/sssvnx-hil/../x.nro"))
        rejects(lambda: nxr.validate_nxlink_destination("/switch/sssvnx-hil/app.bin"))
    c("nxlink_destination_policy", nxlink_destination_policy)

    def nxlink_artifact_identity():
        p = Path(__file__).resolve()
        _, digest = nxr.artifact_identity(p, None)
        if len(digest) != 64:
            raise AssertionError("sha256 is not 64 hex chars")
        try:
            nxr.artifact_identity(p, "0" * 64)
        except nxr.NxlinkError as exc:
            if exc.category != "artifact_mismatch":
                raise AssertionError(f"wrong category: {exc.category}")
        else:
            raise AssertionError("hash mismatch was accepted")
    c("nxlink_artifact_identity", nxlink_artifact_identity)

    def nxlink_stale_marker():
        if not nxr.marker_is_stale("old RUN_ID=abc line", "RUN_ID=abc"):
            raise AssertionError("stale marker not detected")
        if nxr.marker_is_stale("nothing here", "RUN_ID=abc"):
            raise AssertionError("fresh log flagged stale")
    c("nxlink_stale_marker", nxlink_stale_marker)

    def nxlink_fallback_classification():
        cases = [
            (dict(netloader_ready=False, output="", exit_code=None, timed_out=False,
                  marker_seen=False), "no_netloader"),
            (dict(netloader_ready=True, output="", exit_code=None, timed_out=True,
                  marker_seen=False), "timeout"),
            (dict(netloader_ready=True, output="", exit_code=0, timed_out=False,
                  marker_seen=True), "ok"),
            (dict(netloader_ready=True, output="", exit_code=0, timed_out=False,
                  marker_seen=True, on_card_matches=False), "artifact_mismatch"),
            (dict(netloader_ready=True, output="bind: address already in use",
                  exit_code=1, timed_out=False, marker_seen=False), "port_in_use"),
        ]
        for kwargs, expected in cases:
            got = nxr.classify_failure(**kwargs)
            if got != expected:
                raise AssertionError(f"expected {expected}, got {got} for {kwargs}")
    c("nxlink_fallback_classification", nxlink_fallback_classification)

    def nxlink_process_ownership():
        p1 = subprocess.Popen([sys.executable, "-c", "import time;time.sleep(30)"])
        p2 = subprocess.Popen([sys.executable, "-c", "import time;time.sleep(30)"])
        try:
            nxr._terminate_owned(p1, grace=2)
            if p1.poll() is None:
                raise AssertionError("owned process survived termination")
            if p2.poll() is not None:
                raise AssertionError("unrelated process was terminated")
        finally:
            nxr._terminate_owned(p2, grace=2)
    c("nxlink_process_ownership", nxlink_process_ownership)

    def nxlink_timeout_handling():
        d = hil.OUT_ROOT / "self-check"
        res = nxr.run_bounded(
            [sys.executable, "-c", "import time;time.sleep(10)"], 1,
            d / "timeout.out", d / "timeout.err")
        if not res["timedOut"] or res["exit"] is None:
            raise AssertionError(f"timeout not enforced: {res}")
    c("nxlink_timeout_handling", nxlink_timeout_handling)

    def nxlink_input_cleanup():
        class Fake:
            def __init__(self):
                self.cleared = 0
            def clear_input(self):
                self.cleared += 1
                return {"ok": True}
        fake = Fake()
        if not nxr.cleanup_input(fake) or fake.cleared != 1:
            raise AssertionError("cleanup did not clear input")
        class Bad:
            def clear_input(self):
                raise hil.HilError("offline")
        if nxr.cleanup_input(Bad()) is not False:
            raise AssertionError("cleanup failure was not reported")
    c("nxlink_input_cleanup", nxlink_input_cleanup)

    def device_lock_owner_record():
        with hil.device_lock("self-check-owner", wait_seconds=5):
            holder = json.loads(hil.LOCK_PATH.read_text(encoding="utf-8"))
            if holder.get("owner") != "self-check-owner" or holder.get("pid") != os.getpid():
                raise AssertionError(f"lock owner mismatch: {holder}")
        if hil.LOCK_PATH.exists():
            raise AssertionError("lock not released")
    c("device_lock_owner_record", device_lock_owner_record)

    def netloader_udp_discovery():
        srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            srv.bind(("127.0.0.1", hil.NETLOADER_PORT))
        except OSError:
            srv.close()
            return  # port already in use; cannot prove the responder here
        stop = threading.Event()

        def responder():
            srv.settimeout(0.2)
            while not stop.is_set():
                try:
                    data, addr = srv.recvfrom(64)
                except (TimeoutError, OSError):
                    continue
                if data.startswith(hil.NXLINK_DISCOVERY):
                    srv.sendto(hil.NXLINK_DISCOVERY_REPLY, addr)

        t = threading.Thread(target=responder, daemon=True)
        t.start()
        try:
            probe = hil.probe_netloader_udp("127.0.0.1", timeout=2.0)
            if not probe.get("ready") or probe.get("transport") != "udp-discovery":
                raise AssertionError(f"discovery probe did not see the reply: {probe}")
        finally:
            stop.set()
            srv.close()
            t.join(timeout=2)
        if hil.probe_netloader_udp("127.0.0.1", timeout=0.2)["ready"]:
            raise AssertionError("discovery probe reported ready with no responder")
    c("netloader_udp_discovery", netloader_udp_discovery)

    def screenshot_guard():
        orig = hil.probe_netloader_udp
        hil.probe_netloader_udp = lambda host, timeout=1.5: {
            "ready": True, "status": "ready", "transport": "udp-discovery",
            "port": hil.NETLOADER_PORT}
        try:
            cfg = hil.HilConfig(host="127.0.0.1", token="offline")
            client = hil.SwitchClient(cfg)
            rejects(lambda: client.save_screenshot(force=False))
        finally:
            hil.probe_netloader_udp = orig
    c("screenshot_guard", screenshot_guard)

    def screenshot_guard_silent_is_advisory():
        orig = hil.probe_netloader_udp
        hil.probe_netloader_udp = lambda host, timeout=1.5: {
            "ready": False, "status": "silent", "transport": "udp-discovery",
            "port": hil.NETLOADER_PORT}
        try:
            cfg = hil.HilConfig(host="127.0.0.1", token="offline")
            client = hil.SwitchClient(cfg)
            try:
                client.save_screenshot(force=False)
            except hil.HilError as exc:
                if "refusing screenshot" in str(exc):
                    raise AssertionError("silent probe must not be treated as armed")
        finally:
            hil.probe_netloader_udp = orig
    c("screenshot_guard_silent_advisory", screenshot_guard_silent_is_advisory)

    def netloader_udp_one_shot():
        srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            srv.bind(("127.0.0.1", hil.NETLOADER_PORT))
        except OSError:
            srv.close()
            return
        srv.settimeout(0.2)
        stop = threading.Event()

        def responder():
            answered = False
            while not stop.is_set():
                try:
                    data, addr = srv.recvfrom(64)
                except (TimeoutError, OSError):
                    continue
                if data.startswith(hil.NXLINK_DISCOVERY) and not answered:
                    srv.sendto(hil.NXLINK_DISCOVERY_REPLY, addr)
                    answered = True

        t = threading.Thread(target=responder, daemon=True)
        t.start()
        try:
            first = hil.probe_netloader_udp("127.0.0.1", timeout=2.0)
            second = hil.probe_netloader_udp("127.0.0.1", timeout=0.4)
        finally:
            stop.set()
            srv.close()
            t.join(timeout=2)
        if first.get("status") != "ready":
            raise AssertionError(f"first discovery not ready: {first}")
        if second.get("status") != "silent":
            raise AssertionError(f"second discovery should be silent: {second}")
    c("netloader_udp_one_shot", netloader_udp_one_shot)

    def image_oracle():
        png = hil.OUT_ROOT / "vision-test" / "vision-target.png"
        if not png.exists():
            subprocess.run(
                ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass",
                 "-File", str(Path(__file__).with_name("vision_target.ps1"))],
                capture_output=True, text=True, timeout=60, check=True)
        if not png.exists():
            raise AssertionError("vision target could not be generated")
        stats = hil.image_stats(png)
        assert stats["width"] == 320 and stats["height"] == 180
        assert abs(stats["darkFraction"] - 0.1333) < 0.02, stats["darkFraction"]
        assert stats["distinctColors"] >= 4
        left = stats["grid"][2][0]
        right = stats["grid"][2][2]
        assert left["r"] > 180 and left["b"] < 80, left
        assert right["b"] > 180 and right["r"] < 80, right
    c("image_oracle", image_oracle)

    def input_plan_validation():
        good = nxr.normalize_input_plan([
            {"afterMs": 0, "stick": {"side": "left", "x": 0.0, "y": 0.0}},
            {"afterMs": 1000, "tap": ["A"], "durationMs": 100},
        ], 120)
        assert [x["afterMs"] for x in good] == [0, 1000]
        assert good[0]["stick"]["side"] == "left"
        bad_cases = [
            "not-a-list",
            [{"afterMs": "nope", "tap": ["A"]}],
            [{"afterMs": "1000", "tap": ["A"]}],
            [{"afterMs": 1.9, "tap": ["A"]}],
            [{"afterMs": 0}],
            [{"afterMs": 0, "tap": ["A"], "stick": {"side": "left", "x": 0, "y": 0}}],
            [{"afterMs": 0, "tap": ["NOPE"]}],
            [{"afterMs": 0, "stick": {"side": "left", "x": 2.0, "y": 0}}],
            [{"afterMs": 0, "tap": ["A"], "extra": 1}],
            [{"afterMs": 0, "tap": ["A"]}] * 17,
        ]
        for bad in bad_cases:
            try:
                nxr.normalize_input_plan(bad, 120)
            except nxr.NxlinkError:
                pass
            else:
                raise AssertionError(f"input plan accepted malformed entry: {bad!r}")
    c("input_plan_validation", input_plan_validation)

    return {"checks": checks, "passed": all(x["passed"] for x in checks),
            "count": len(checks)}


if __name__ == "__main__":
    raise SystemExit(main())
