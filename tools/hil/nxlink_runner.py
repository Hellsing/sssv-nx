#!/usr/bin/env python3
"""Native nxlink deployment and live-log runner for the SSSVRecomp-NX console.

Policy (AGENTS.md, owner-mandated 2026-12-11):
  * nxlink is the default NRO deployment and launch mechanism.
  * Sphaira's NXLink receiver is the primary netloader; TCP 28280 must accept.
  * The console-side path is explicit and approved (/switch/sssvnx-*).
  * stdout/stderr are captured per run, the process is bounded and owned, and a
    unique run marker (not process exit) is the success signal.
  * A fallback is classified and recorded, never silent.

The module keeps the policy-critical helpers console-free so they can be
regression-tested offline by `switch_hil.py self-check`.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402

NETLOADER_PORT = 28280
NXLINK_CLIENT_PORT = 28771
DEFAULT_NXLINK = r"C:\devkitPro\tools\bin\nxlink.exe"

DEST_RE = re.compile(r"^/switch/(sssvnx-[a-z0-9-]{1,32})/([A-Za-z0-9._-]{1,80})\.nro$")
ARGS_RE = re.compile(r"^[A-Za-z0-9 _.:=/+@,-]{0,512}$")
SENSITIVE_RE = re.compile(r"(token|bearer|password|secret|authorization)", re.IGNORECASE)

FALLBACK_CATEGORIES = (
    "no_netloader",
    "port_in_use",
    "connect_failed",
    "upload_failed",
    "launch_failed",
    "no_marker",
    "timeout",
    "artifact_mismatch",
    "stale_marker",
    "invalid_destination",
    "invalid_args",
    "process_error",
    "ok",
)


class NxlinkError(hil.HilError):
    """A classified nxlink failure. `category` is stable for run records."""

    def __init__(self, category: str, message: str, detail: dict | None = None):
        if category not in FALLBACK_CATEGORIES:
            category = "process_error"
        self.category = category
        self.detail = detail or {}
        super().__init__(message)


# --------------------------------------------------------------------------- policy helpers

def resolve_nxlink() -> str:
    for candidate in (os.environ.get("NXLINK_EXE"),
                      DEFAULT_NXLINK,
                      shutil.which("nxlink"),
                      shutil.which("nxlink.exe")):
        if candidate and Path(candidate).is_file():
            return str(candidate)
    raise NxlinkError("process_error", "nxlink executable not found (devkitPro tools/bin)")


def select_deployment_method(spec: dict | None) -> str:
    """Default is nxlink. Only an explicit, reviewed key selects a fallback."""
    if not isinstance(spec, dict):
        return "nxlink"
    method = str(spec.get("deployment_method") or "nxlink").strip().lower()
    if method in ("nxlink", "legacy-file-browser", "hil-upload"):
        return method
    raise NxlinkError("invalid_destination", f"unknown deployment method: {method!r}")


def validate_nxlink_destination(remote: str) -> str:
    if not isinstance(remote, str) or not remote:
        raise NxlinkError("invalid_destination", "empty console-side destination")
    try:
        norm = hil.check_remote_write(remote)  # rejects traversal/backslash/denied
    except hil.HilError as exc:
        raise NxlinkError("invalid_destination", str(exc)) from exc
    m = DEST_RE.fullmatch(norm)
    if not m:
        raise NxlinkError(
            "invalid_destination",
            "nxlink destination must be /switch/sssvnx-<area>/<name>.nro, "
            f"got {norm!r}",
        )
    return norm


def destination_root(remote: str) -> str:
    norm = validate_nxlink_destination(remote)
    owner = norm.split("/")[2]
    return f"/switch/{owner}/"


def validate_nxlink_args(args: str) -> str:
    args = args or ""
    if not isinstance(args, str):
        raise NxlinkError("invalid_args", "args must be a string")
    if not ARGS_RE.fullmatch(args):
        raise NxlinkError("invalid_args", "args contain unsupported characters")
    if SENSITIVE_RE.search(args):
        raise NxlinkError("invalid_args", "args appear to carry credentials")
    return args


def marker_is_stale(previous_text: str, marker: str) -> bool:
    if not marker:
        return False
    return re.search(rf"(?<![A-Za-z0-9._-]){re.escape(marker)}(?![A-Za-z0-9._-])",
                     previous_text or "") is not None


def classify_failure(*, netloader_ready: bool, output: str, exit_code: int | None,
                     timed_out: bool, marker_seen: bool, on_card_matches: bool = True,
                     launched: bool = True) -> str:
    text = (output or "").lower()
    if not netloader_ready:
        return "no_netloader"
    if "address already in use" in text or "bind" in text and "failed" in text:
        return "port_in_use"
    if timed_out:
        return "timeout"
    if not on_card_matches:
        return "artifact_mismatch"
    if "connection to" in text and "failed" in text:
        return "connect_failed"
    if exit_code not in (0, None) and not marker_seen:
        return "upload_failed"
    if marker_seen:
        return "ok"
    if not launched:
        return "launch_failed"
    return "no_marker"


def artifact_identity(local_nro: Path, expected_sha256: str | None) -> tuple[str, str]:
    local_nro = Path(local_nro)
    if not local_nro.is_file():
        raise NxlinkError("artifact_mismatch", f"local artifact missing: {local_nro}")
    digest = hil.sha256_file(local_nro)
    if expected_sha256 and digest != expected_sha256.upper():
        raise NxlinkError("artifact_mismatch",
                          f"local hash {digest} != expected {expected_sha256.upper()}")
    return str(local_nro.resolve()), digest


# --------------------------------------------------------------------------- console probes

def probe_netloader(host: str, timeout: float = 3.0) -> dict:
    host = hil.valid_host(host)
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(timeout)
    try:
        rc = s.connect_ex((host, NETLOADER_PORT))
    finally:
        s.close()
    return {"ready": rc == 0, "port": NETLOADER_PORT, "connectResult": rc}


def require_destination_root(client, remote: str, light: bool = False) -> str:
    root = destination_root(remote)
    try:
        if light:
            # A small known file avoids a directory scan while Sphaira is in the
            # foreground; the recursive-create semantics still apply.
            client.read_file(root + "README.TXT", max_bytes=64)
        else:
            client.list_dir(root)
    except hil.HilError as exc:
        message = str(exc)
        if light and not ("HTTP 404" in message or "not found" in message.lower()):
            raise NxlinkError("process_error",
                              f"destination precheck could not reach the console: {root}: {message}")
        if light:
            try:
                client.list_dir(root)
                return root
            except hil.HilError as exc2:
                message = str(exc2)
        if "HTTP 404" in message or "not found" in message.lower():
            raise NxlinkError("invalid_destination",
                              f"destination root is missing: {root}: {message}")
        # A transport failure is not evidence that the directory is absent.
        raise NxlinkError("process_error",
                          f"destination precheck could not reach the console: {root}: {message}")
    return root


def _read_text(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def _terminate_owned(proc: subprocess.Popen, grace: float = 5.0) -> bool:
    """Terminate only the process object owned by this run.

    Returns True when the process is gone (or was already gone), False when it
    survived terminate+kill and must be reported as leaked.
    """
    if proc is None or proc.poll() is not None:
        return True
    try:
        proc.terminate()
        proc.wait(timeout=grace)
        return True
    except subprocess.TimeoutExpired:
        pass
    if proc.poll() is None:
        proc.kill()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            return False
    return proc.poll() is not None


def cleanup_input(client) -> bool:
    """Release every button/stick. Never raises; the run records the outcome."""
    try:
        client.clear_input()
        return True
    except hil.HilError:
        return False


def run_bounded(argv: list[str], timeout_s: int, stdout_path: Path,
                stderr_path: Path) -> dict:
    """Run one subprocess with captured output and a hard timeout."""
    stdout_path.parent.mkdir(parents=True, exist_ok=True)
    with open(stdout_path, "wb") as out, open(stderr_path, "wb") as err:
        proc = subprocess.Popen(argv, stdout=out, stderr=err, stdin=subprocess.DEVNULL)
        started = time.monotonic()
        timed_out = False
        try:
            proc.wait(timeout=timeout_s)
        except subprocess.TimeoutExpired:
            timed_out = True
            _terminate_owned(proc)
        elapsed = (time.monotonic() - started) * 1000.0
    return {
        "pid": proc.pid,
        "exit": proc.returncode,
        "timedOut": timed_out,
        "elapsedMs": round(elapsed, 2),
        "stdout": _read_text(stdout_path),
        "stderr": _read_text(stderr_path),
    }


# --------------------------------------------------------------------------- runner

def run_nxlink(client, *, local_nro: str | Path, remote_path: str, args: str = "",
               marker: str = "", timeout_s: int = 120, log_path: str | None = None,
               expected_sha256: str | None = None, run_id: str | None = None,
               nxlink_exe: str | None = None,
               run_dir: Path | None = None, foreground: str = "normal") -> dict:
    """Upload+launch one NRO over nxlink, capture live logs, verify identity.

    Caller holds the device lock. The netloader must be active for any launch;
    that same state makes a screenshot unsafe, so pre-launch/foreground captures
    are recorded as NOT PERFORMED rather than passed. All input cleanup happens
    here in a finally block; the caller restores the netloader afterwards.
    """
    run_id = run_id or hil.new_run_id("nxlink")
    run_dir = (run_dir or (hil.RUNS_DIR / run_id)).resolve()
    if not run_dir.is_relative_to(hil.RUNS_DIR.resolve()):
        raise NxlinkError("invalid_destination", "run directory escaped the run tree")
    run_dir.mkdir(parents=True, exist_ok=True)

    local, local_hash = artifact_identity(Path(local_nro), expected_sha256)
    remote = validate_nxlink_destination(remote_path)
    if not marker:
        marker = f"RUN_ID={run_id}"
    if not marker.startswith("RUN_ID="):
        raise NxlinkError("invalid_args", "marker must begin with RUN_ID=")
    # The default marker is emitted by the app only when it receives --run-id.
    supplied = re.search(r"--run-id=([A-Za-z0-9._-]{1,64})", args or "")
    if supplied and supplied.group(1) != run_id:
        raise NxlinkError("invalid_args",
                          f"args carry --run-id={supplied.group(1)} but run_id is {run_id}")
    if not supplied:
        args = (args + " " if args else "") + f"--run-id={run_id}"
    args = validate_nxlink_args(args)
    nxlink_exe = nxlink_exe or resolve_nxlink()
    result_path = run_dir / "result.json"

    cfg = hil.load_config()
    host = hil.valid_host(cfg.host or cfg.mdns)

    checks: list[dict] = []

    def check(name: str, passed: bool, detail="") -> bool:
        checks.append({"name": name, "passed": bool(passed), "detail": detail})
        return bool(passed)

    def not_performed(name: str, detail: str) -> None:
        checks.append({"name": name, "passed": None,
                       "status": "NOT_PERFORMED", "detail": detail})

    result = {
        "runId": run_id,
        "startedUtc": hil.utc_now(),
        "deploymentMethod": "nxlink",
        "fallbackReason": None,
        "localArtifact": local,
        "localSha256": local_hash,
        "remotePath": remote,
        "runMarker": marker,
        "checks": checks,
        "verdict": "FAIL",
        "nxlink": {},
        "foreground": foreground,
    }

    def finish() -> None:
        result["completedUtc"] = hil.utc_now()
        result_path.write_text(json.dumps(result, indent=2, sort_keys=True),
                               encoding="utf-8")
        result["resultPath"] = str(result_path)

    netloader = probe_netloader(host)
    check("netloader_ready", netloader["ready"], json.dumps(netloader))
    if not netloader["ready"]:
        result["failureCategory"] = "no_netloader"
        finish()
        raise NxlinkError("no_netloader",
                          f"netloader is not accepting on TCP {NETLOADER_PORT}")

    # The netloader is necessarily active from here on. Do not capture: that
    # state has wedged the HTTP thread. Verification is post-hoc (on-card
    # SHA-256 and the app's own SELF_SHA256) instead of a pass-by-deferral.
    not_performed("destination_approved",
                  "netloader active (TCP 28280 capture/HTTP hazard); verified by on-card self-hash")
    not_performed("pre_launch_screenshot",
                  "netloader active (TCP 28280 capture hazard); capture before arming it")
    not_performed("foreground_screenshot",
                  "netloader active; the launched app replaces the netloader before a safe capture")
    not_performed("stale_marker_absent",
                  "netloader active; unique run id plus on-card self-check used instead")

    argv = [nxlink_exe, "-a", host, "-s", "-p", remote, local]
    if args:
        argv += ["--args", args]
    result["nxlink"]["argv"] = argv
    result["nxlink"]["host"] = host
    result["nxlink"]["nxlinkExe"] = nxlink_exe

    stdout_path = run_dir / "nxlink.stdout.log"
    stderr_path = run_dir / "nxlink.stderr.log"
    started = time.monotonic()
    marker_seen = False
    result_line = None
    proc = None
    timed_out = False
    leaked = False

    try:
        with open(stdout_path, "wb") as out, open(stderr_path, "wb") as err:
            try:
                proc = subprocess.Popen(argv, stdout=out, stderr=err,
                                        stdin=subprocess.DEVNULL)
                result["nxlink"]["pid"] = proc.pid
                deadline = started + timeout_s
                while time.monotonic() < deadline:
                    text = _read_text(stdout_path)
                    if marker in text:
                        marker_seen = True
                    if proc.poll() is not None:
                        break
                    time.sleep(0.25)
                timed_out = proc.poll() is None
                if timed_out:
                    leaked = not _terminate_owned(proc)
            finally:
                result["inputCleared"] = cleanup_input(client)
                if not result["inputCleared"]:
                    result["inputClearError"] = "clear_input failed"
    except OSError as exc:
        result["nxlink"]["spawnError"] = str(exc)
        finish()
        raise NxlinkError("process_error", f"nxlink could not be started: {exc}")

    elapsed = (time.monotonic() - started) * 1000.0
    time.sleep(0.5)  # let the log file settle after process exit

    stdout_text = _read_text(stdout_path)
    stderr_text = _read_text(stderr_path)
    combined = stdout_text + "\n" + stderr_text
    marker_seen = marker in stdout_text
    result_re = re.compile(r"^RESULT:\s*(PASS|FAIL)\b")
    for line in stdout_text.splitlines() + stderr_text.splitlines():
        m = result_re.match(line.strip())
        if m:
            result_line = line.strip()
    result["resultLine"] = result_line
    result["nxlink"].update({
        "exit": proc.returncode if proc else None,
        "timedOut": timed_out,
        "processLeaked": leaked,
        "elapsedMs": round(elapsed, 2),
        "stdoutLog": str(stdout_path),
        "stderrLog": str(stderr_path),
    })
    check("nxlink_exited", proc is not None and proc.poll() is not None,
          f"exit={proc.returncode if proc else None}")
    check("run_marker_seen", marker_seen, marker)
    passed_line = bool(result_line and result_re.match(result_line)
                       and result_re.match(result_line).group(1) == "PASS")
    check("app_result_pass", passed_line, result_line or "no RESULT line")

    self_sha = ""
    for line in stdout_text.splitlines():
        if line.strip().startswith("SELF_SHA256="):
            self_sha = line.strip().split("=", 1)[1].strip().upper()
    result["selfSha256"] = self_sha
    if self_sha:
        check("self_hash_match", self_sha == local_hash, f"{self_sha} vs {local_hash}")

    try:
        remote_hash = client.hash_file(remote).get("sha256", "").upper()
    except hil.HilError as exc:
        remote_hash = ""
        result["remoteHashError"] = str(exc)
    on_card_matches = remote_hash == local_hash
    self_matches = bool(self_sha and self_sha == local_hash)
    result["onCardSha256"] = remote_hash
    check("on_card_identity", on_card_matches or self_matches,
          f"http={remote_hash or 'n/a'} self={self_sha or 'n/a'} local={local_hash}")

    try:
        post = client.save_screenshot(run_dir, label="post-exit")
        result["postExitScreenshot"] = post
        check("post_exit_screenshot", True, post["path"])
    except hil.HilError as exc:
        if "refusing screenshot" in str(exc):
            not_performed("post_exit_screenshot",
                          "netloader still active after the run; capture unsafe")
        else:
            check("post_exit_screenshot", False, str(exc))

    category = classify_failure(
        netloader_ready=True,
        output=combined,
        exit_code=proc.returncode if proc else None,
        timed_out=timed_out,
        marker_seen=marker_seen,
        on_card_matches=on_card_matches,
    )
    result["failureCategory"] = category
    required_names = {"netloader_ready", "nxlink_exited", "run_marker_seen",
                      "app_result_pass", "on_card_identity"}
    required = [c for c in checks if c["name"] in required_names]
    if any(c["name"] == "self_hash_match" for c in checks):
        required.append(next(c for c in checks if c["name"] == "self_hash_match"))
    ok = all(c["passed"] is True for c in required) and category == "ok"
    result["verdict"] = "PASS" if ok else "FAIL"
    finish()
    return result


def restore_netloader(client, host: str, timeout_s: int = 30,
                      capture: bool = True) -> dict:
    """Best-effort return to a verified Sphaira NXLink-ready state.

    Assumes the first HOME tile is Sphaira and stores the receiver state. The
    caller must verify the result; this function never claims success without
    a TCP 28280 accept.
    """
    before = probe_netloader(host)
    if before["ready"]:
        return {"ready": True, "alreadyReady": True, "probe": before}
    if capture:
        shot = client.save_screenshot(label="restore-netloader")
        hil.record_capture(shot["path"])
    try:
        client.clear_input()
        client.tap(["HOME"], 80)
        time.sleep(2.0)
        client.tap(["A"], 80)
        deadline = time.time() + timeout_s
        while time.time() < deadline:
            probe = probe_netloader(host, timeout=2.0)
            if probe["ready"]:
                return {"ready": True, "alreadyReady": False, "probe": probe}
            time.sleep(1.0)
    finally:
        try:
            client.clear_input()
        except hil.HilError:
            pass
    return {"ready": False, "alreadyReady": False, "probe": probe_netloader(host)}
