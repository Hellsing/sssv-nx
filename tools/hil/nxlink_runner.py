#!/usr/bin/env python3
"""Native nxlink deployment and live-log runner for the SSSVRecomp-NX console.

Policy (AGENTS.md, owner-mandated 2026-12-11):
  * nxlink is the default NRO deployment and launch mechanism.
  * Sphaira's NXLink receiver is the primary netloader; its UDP discovery
    handshake (not a TCP connect) is the readiness signal.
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

NETLOADER_PORT = hil.NETLOADER_PORT
NXLINK_CLIENT_PORT = hil.NXLINK_CLIENT_PORT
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
    if re.search(r"(^|\s)--seconds=0(?=\s|$)", args):
        raise NxlinkError(
            "invalid_args",
            "--seconds=0 (no-watchdog) is operator-only and is not allowed through the HIL runner",
        )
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
    if timed_out:
        return "timeout"
    if "bind listen socket" in text or "address already in use" in text:
        return "port_in_use"
    if re.search(r"connection to \d+\.\d+\.\d+\.\d+ failed", text):
        return "connect_failed"
    if re.search(r"insufficient space|insufficient memory|failed to create file", text):
        return "upload_failed"
    if not netloader_ready:
        return "no_netloader"
    if not on_card_matches:
        return "artifact_mismatch"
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
    """Best-effort readiness signal (UDP discovery, never a TCP connect).

    See hil.probe_netloader_udp. Two cautions:
      * A raw TCP connect to 28280 fires Sphaira's Connected callback and its
        recvall() spins forever on the subsequent EOF.
      * Sphaira answers this discovery only while its thread is in poll().
        After one reply it blocks in acceptall() until a TCP transaction, so a
        second probe returns no reply even though the receiver is healthy.
        Never use this as a hard gate for a deployment: the bounded native
        nxlink transaction is the authoritative readiness test.
    """
    return hil.probe_netloader_udp(host, timeout=timeout)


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
        finally:
            if proc.poll() is None:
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

def normalize_input_plan(input_plan, timeout_s: int) -> list[dict]:
    """Validate and normalize the bounded nxlink input plan.

    Pure host-side validation so the self-check can exercise it without
    hardware. Raises NxlinkError for every malformed field.
    """
    if input_plan is None:
        return []
    if not isinstance(input_plan, list) or len(input_plan) > 16:
        raise NxlinkError("invalid_args", "input_plan must be a list of <=16 entries")
    plan: list[dict] = []
    for entry in input_plan:
        if not isinstance(entry, dict):
            raise NxlinkError("invalid_args", "input_plan entries must be objects")
        unknown = set(entry) - {"afterMs", "tap", "stick", "durationMs"}
        if unknown:
            raise NxlinkError("invalid_args",
                              f"input_plan entry has unknown keys: {sorted(unknown)}")
        has_tap = "tap" in entry
        has_stick = "stick" in entry
        if has_tap == has_stick:
            raise NxlinkError("invalid_args",
                              "input_plan entry must contain exactly one of tap/stick")
        raw_after = entry.get("afterMs", 0)
        if type(raw_after) is not int:
            raise NxlinkError("invalid_args", "input_plan afterMs must be an integer")
        after_ms = raw_after
        if after_ms < 0 or after_ms > max(60_000, timeout_s * 1000):
            raise NxlinkError("invalid_args", "input_plan afterMs out of range")
        duration_ms = None
        if "durationMs" in entry:
            try:
                duration_ms = hil.clamp_duration(entry["durationMs"])
            except hil.HilError as exc:
                raise NxlinkError("invalid_args", str(exc)) from exc
        if has_tap:
            if not isinstance(entry["tap"], list) or not entry["tap"]:
                raise NxlinkError("invalid_args", "input_plan tap must be a non-empty list")
            try:
                hil.validate_buttons(entry["tap"])
            except hil.HilError as exc:
                raise NxlinkError("invalid_args", str(exc)) from exc
        else:
            stick = entry["stick"]
            if not isinstance(stick, dict):
                raise NxlinkError("invalid_args", "input_plan stick must be an object")
            if stick.get("side") not in ("left", "right"):
                raise NxlinkError("invalid_args", "input_plan stick side invalid")
            for axis in ("x", "y"):
                value = stick.get(axis)
                if not isinstance(value, (int, float)) or not -1.0 <= float(value) <= 1.0:
                    raise NxlinkError("invalid_args", "input_plan stick axes must be -1..1")
        normalized = {
            "afterMs": after_ms,
            **({"tap": list(entry["tap"])} if has_tap else {"stick": dict(entry["stick"])}),
        }
        if duration_ms is not None:
            normalized["durationMs"] = duration_ms
        plan.append(normalized)
    plan.sort(key=lambda item: item["afterMs"])
    return plan


def run_nxlink(client, *, local_nro: str | Path, remote_path: str, args: str = "",
               marker: str = "", timeout_s: int = 120, log_path: str | None = None,
               expected_sha256: str | None = None, run_id: str | None = None,
               nxlink_exe: str | None = None,
               run_dir: Path | None = None, foreground: str = "normal",
               require_capture: bool = False, wait_ready_s: int = 0,
               ensure: bool = False,
               input_plan: list[dict] | None = None,
               conditional=None,
               post_capture: bool = True) -> dict:
    """Upload+launch one NRO over nxlink, capture live logs, verify identity.

    Caller holds the device lock. Readiness is the bounded nxlink transaction
    itself; there is no pre-probe. All input cleanup and child termination
    happen in finally blocks; the caller restores the netloader afterwards.
    `require_capture` makes the in-run and post-exit screenshots part of the
    verdict (used by the operational acceptance cycles).
    """
    run_id = run_id or hil.new_run_id("nxlink")
    if not re.fullmatch(r"[A-Za-z0-9._-]{1,64}", run_id):
        raise NxlinkError("invalid_args", f"run id has unsupported characters: {run_id!r}")
    run_dir = (run_dir or (hil.RUNS_DIR / run_id)).resolve()
    if not run_dir.is_relative_to(hil.RUNS_DIR.resolve()):
        raise NxlinkError("invalid_destination", "run directory escaped the run tree")
    run_dir.mkdir(parents=True, exist_ok=True)

    local, local_hash = artifact_identity(Path(local_nro), expected_sha256)
    remote = validate_nxlink_destination(remote_path)
    expected_marker = f"RUN_ID={run_id}"
    if marker and marker != expected_marker:
        raise NxlinkError("invalid_args",
                          f"marker must be {expected_marker}, got {marker!r}")
    marker = expected_marker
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

    # Optional scheduled game input. This reuses the same /input/* client and
    # the same exclusive device lock as every other HIL operation; it is not a
    # second hardware path. Entries are applied only after the app's RUN_ID
    # marker is seen, so nothing is injected into the netloader or a dialog.
    plan = normalize_input_plan(input_plan, timeout_s)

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
        "inputPlan": plan,
        "inputsApplied": [],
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

    # Readiness is established by the actual nxlink transaction below. Do not
    # pre-probe: Sphaira's UDP discovery is answered only once per poll cycle;
    # after a reply it blocks in acceptall() and a second probe is a false
    # negative. A TCP readiness probe is forbidden (it wedges the receiver).
    not_performed("netloader_preprobe",
                  "skipped: readiness is the actual nxlink transaction (UDP discovery is one-shot)")

    if ensure:
        try:
            ensured = ensure_netloader(client, host, timeout_s=max(wait_ready_s, 90))
        except hil.HilError as exc:
            result["ensureNetloader"] = {"ready": False, "error": str(exc)}
            result["inputCleared"] = cleanup_input(client)
            result["failureCategory"] = "process_error"
            finish()
            raise NxlinkError("process_error", f"ensure_netloader failed: {exc}") from exc
        result["ensureNetloader"] = ensured
        if not ensured.get("ready"):
            result["inputCleared"] = cleanup_input(client)
            result["failureCategory"] = "no_netloader"
            finish()
            raise NxlinkError("no_netloader",
                              "Sphaira's NXLink receiver did not come up")
        check("netloader_ensured", ensured.get("ready") is True,
              f"attempts={ensured.get('attempts')} elapsedMs={ensured.get('elapsedMs')}")

    if wait_ready_s > 0:
        # Optional bounded wait for Sphaira's receiver to come up after launch.
        # Not a gate: a silent probe may mean the receiver is already in
        # acceptall(); the transaction below is still attempted.
        rdeadline = time.monotonic() + wait_ready_s
        probes = 0
        ready = False
        while time.monotonic() < rdeadline:
            probes += 1
            if probe_netloader(host, timeout=0.5).get("ready"):
                ready = True
                break
            time.sleep(0.5)
        result["readiness"] = {"probes": probes, "ready": ready,
                               "waitedMs": wait_ready_s * 1000}
        check("receiver_discovery", ready,
              f"UDP discovery after {probes} probe(s)")

    # The netloader is necessarily active from here on. Do not capture: that
    # state has wedged the HTTP thread. Verification is post-hoc (on-card
    # SHA-256 and the app's own SELF_SHA256) instead of a pass-by-deferral.
    not_performed("destination_approved",
                  "netloader active (capture/HTTP hazard); verified by on-card self-hash")
    not_performed("pre_launch_screenshot",
                  "netloader active (capture hazard); capture before arming it")
    not_performed("foreground_screenshot",
                  "netloader active; the launched app replaces the netloader before a safe capture")
    if log_path:
        try:
            previous = client.read_file(log_path, max_bytes=1024 * 1024)
            previous_text = (previous.decode("utf-8", "replace")
                             if isinstance(previous, bytes) else str(previous))
        except hil.HilError as exc:
            previous_text = ""
            result["logBaselineError"] = str(exc)
        if marker_is_stale(previous_text, marker):
            result["failureCategory"] = "stale_marker"
            finish()
            raise NxlinkError("stale_marker",
                              f"run marker already present in {log_path} before launch")
        check("stale_marker_absent", True, log_path)
    else:
        not_performed("stale_marker_absent", "no durable log supplied")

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
    hold_seen = False
    in_run_shot = None

    try:
        out = open(stdout_path, "wb")
        err = open(stderr_path, "wb")
    except OSError as exc:
        result["nxlink"]["spawnError"] = str(exc)
        finish()
        raise NxlinkError("process_error", f"log files could not be opened: {exc}")

    with out, err:
        try:
            proc = subprocess.Popen(argv, stdout=out, stderr=err,
                                    stdin=subprocess.DEVNULL)
        except OSError as exc:
            result["nxlink"]["spawnError"] = str(exc)
            result["inputCleared"] = cleanup_input(client)
            finish()
            raise NxlinkError("process_error", f"nxlink could not be started: {exc}")
        result["nxlink"]["pid"] = proc.pid
        plan_index = 0
        plan_started = None
        plan_errors: list[str] = []
        try:
            try:
                deadline = started + timeout_s
                while time.monotonic() < deadline:
                    if proc.poll() is not None:
                        break
                    text = _read_text(stdout_path)
                    if marker in text:
                        marker_seen = True
                        if plan_started is None:
                            plan_started = time.monotonic()
                    if plan_started is not None:
                        elapsed_ms = (time.monotonic() - plan_started) * 1000.0
                        while plan_index < len(plan) and elapsed_ms >= plan[plan_index]["afterMs"]:
                            entry = plan[plan_index]
                            try:
                                if "tap" in entry:
                                    applied = client.tap(entry["tap"], entry.get("durationMs", 100))
                                else:
                                    stick = entry["stick"]
                                    applied = client.stick(
                                        stick["side"], float(stick["x"]), float(stick["y"]),
                                        entry.get("durationMs", stick.get("durationMs", 250)))
                                result["inputsApplied"].append({
                                    "afterMs": entry["afterMs"],
                                    "entry": entry,
                                    "response": applied,
                                })
                            except hil.HilError as exc:
                                plan_errors.append(
                                    f"afterMs={entry['afterMs']}: {exc}")
                            plan_index += 1
                    if not hold_seen and "HOLD_START=" in text:
                        # The launched app is foreground and has replaced the
                        # netloader, so this capture is not the Sphaira hazard.
                        hold_seen = True
                        shot = None
                        last_err = ""
                        for attempt in range(3):
                            try:
                                shot = client.save_screenshot(run_dir, label="in-run")
                                break
                            except hil.HilError as exc:
                                last_err = str(exc)
                                if "refusing screenshot" in last_err:
                                    break
                                time.sleep(0.4)
                        if shot is not None:
                            in_run_shot = shot
                            result["inRunScreenshot"] = shot
                            check("in_run_screenshot", True, shot["path"])
                        elif "refusing screenshot" in last_err:
                            not_performed("in_run_screenshot", last_err)
                        else:
                            check("in_run_screenshot", False, last_err)
                    if conditional is not None:
                        # Optional state-triggered input hook for a bounded run.
                        # The callback observes the same live log text and may
                        # call the same client input methods; it runs inside the
                        # runner's loop and therefore inside the exclusive
                        # device lock. It must be idempotent and bounded.
                        try:
                            conditional(client, text,
                                        (time.monotonic() - started) * 1000.0,
                                        marker_seen)
                        except hil.HilError as exc:
                            plan_errors.append(f"conditional: {exc}")
                    if proc.poll() is not None:
                        break
                    time.sleep(0.25)
                timed_out = proc.poll() is None
            finally:
                if proc.poll() is None:
                    leaked = not _terminate_owned(proc)
                result["inputCleared"] = cleanup_input(client)
                if not result["inputCleared"]:
                    result["inputClearError"] = "clear_input failed"
        except BaseException:
            result["failureCategory"] = "process_error"
            finish()
            raise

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
    upload_started = re.search(r"(?m)^Sending .+, \d+ bytes\s*$", stdout_text) is not None
    check("netloader_ready", upload_started,
          "nxlink upload started (actual bounded transaction)")
    check("run_marker_seen", marker_seen, marker)
    passed_line = bool(result_line and result_re.match(result_line)
                       and result_re.match(result_line).group(1) == "PASS")
    check("app_result_pass", passed_line, result_line or "no RESULT line")
    app_exit_clean = any(line.strip() == "APP_EXIT=clean"
                         for line in stdout_text.splitlines())
    check("app_exit_clean", app_exit_clean,
          "APP_EXIT=clean present after the result" if app_exit_clean
          else "missing APP_EXIT=clean (teardown incomplete, crashed or hung)")

    self_sha = ""
    for line in stdout_text.splitlines():
        if line.strip().startswith("SELF_SHA256="):
            self_sha = line.strip().split("=", 1)[1].strip().upper()
    result["selfSha256"] = self_sha
    if self_sha:
        check("self_hash_match", self_sha == local_hash, f"{self_sha} vs {local_hash}")

    try:
        remote_digest = client.hash_file(remote)
        remote_hash = (remote_digest.get("sha256")
                       or remote_digest.get("hash") or "").upper()
    except hil.HilError as exc:
        remote_hash = ""
        result["remoteHashError"] = str(exc)
    on_card_matches = remote_hash == local_hash
    self_matches = bool(self_sha and self_sha == local_hash)
    identity_ok = on_card_matches or self_matches
    result["onCardSha256"] = remote_hash
    check("on_card_identity", identity_ok,
          f"http={remote_hash or 'n/a'} self={self_sha or 'n/a'} local={local_hash}")

    post = None
    post_err = ""
    if not post_capture:
        not_performed("post_exit_screenshot",
                      "post-capture disabled by caller (diagnostic gate run)")
    else:
        for attempt in range(8):
            try:
                post = client.save_screenshot(run_dir, label="post-exit")
                break
            except hil.HilError as exc:
                post_err = str(exc)
                if "refusing screenshot" in post_err:
                    break
                if attempt == 2:
                    # The app has closed its socket; nudge the HOME menu render so
                    # the capture service can recover from the app transition.
                    try:
                        client.tap(["HOME"], 80)
                    except hil.HilError:
                        pass
                time.sleep(0.5)
    if post is not None:
        result["postExitScreenshot"] = post
        check("post_exit_screenshot", True, post["path"])
    elif not post_capture:
        pass  # recorded as NOT_PERFORMED above
    elif "refusing screenshot" in post_err:
        not_performed("post_exit_screenshot",
                      "netloader still active after the run; capture unsafe")
    else:
        check("post_exit_screenshot", False, post_err)

    category = classify_failure(
        netloader_ready=upload_started,
        output=combined,
        exit_code=proc.returncode if proc else None,
        timed_out=timed_out,
        marker_seen=marker_seen,
        on_card_matches=identity_ok,
    )
    result["failureCategory"] = category
    if plan:
        result["inputPlanErrors"] = plan_errors
        check("input_plan_applied",
              plan_index == len(plan) and not plan_errors,
              f"applied={plan_index}/{len(plan)} errors={plan_errors}")
    check("input_cleared", result.get("inputCleared") is True,
          "clear_input after the run")
    required_names = {"netloader_ready", "nxlink_exited", "run_marker_seen",
                      "app_result_pass", "app_exit_clean", "on_card_identity",
                      "input_cleared"}
    if plan:
        required_names.add("input_plan_applied")
    if require_capture:
        # The post-exit HOME frame is the required fresh-screenshot evidence.
        # An in-run capture of a console-framebuffer app is attempted and
        # recorded, but this platform returns 0xe0ce for it; it cannot be a
        # hard requirement without misclassifying a valid transaction.
        required_names |= {"post_exit_screenshot"}
    required = [c for c in checks if c["name"] in required_names]
    if any(c["name"] == "self_hash_match" for c in checks):
        required.append(next(c for c in checks if c["name"] == "self_hash_match"))
    ok = all(c["passed"] is True for c in required) and category == "ok"
    result["verdict"] = "PASS" if ok else "FAIL"
    finish()
    return result


def _capture_is_usable(shot: dict) -> bool:
    """A capture is usable only if it has real content, not a black frame."""
    try:
        stats = hil.image_stats(Path(shot["path"]))
    except (hil.HilError, OSError, KeyError):
        return False
    return (stats.get("distinctColors", 0) > 1
            and stats.get("darkFraction", 1.0) < 0.995)


def ensure_netloader(client, host: str, timeout_s: int = 90) -> dict:
    """Bounded, evidence-driven Sphaira NXLink bring-up.

    Safety contract:
    - At most one HOME press is used to leave a foreground app; the old
      16-press loop is gone because repeated HOME presses trip the same-button
      dialog guard.
    - Every input decision is preceded by a capture. A black/unverifiable frame
      returns `screen-unverified`; it never blind-taps.
    - A (confirm/launch) is only pressed after a verified non-black frame, and
      X is only followed by A when the post-X capture was verified.
    - The UDP discovery answer remains the success gate. A silent probe is not
      proof of absence, so a silent result only ends the attempt; it never
      proves failure by itself.
    - `timeout_s` bounds the whole routine, and input is always cleared.
    """
    started = time.monotonic()
    deadline = started + max(15, int(timeout_s))
    attempts = 0
    last_shot = None
    try:
        probe = probe_netloader(host, timeout=1.0)
        if probe.get("ready"):
            return {"ready": True, "alreadyReady": True, "probe": probe}

        # Reach a capturable frame. 0xe0ce means a foreground app owns the
        # panel; one HOME is enough. Do not repeat it.
        for capture_attempt in range(2):
            if time.monotonic() >= deadline:
                break
            try:
                last_shot = client.save_screenshot(label="ensure-screen", force=True)
                break
            except hil.HilError as exc:
                if "0xe0ce" in str(exc) and capture_attempt == 0:
                    client.tap(["HOME"], 80)
                    time.sleep(1.0)
                    continue
                return {"ready": False, "state": "capture-failed",
                        "error": str(exc),
                        "elapsedMs": int((time.monotonic() - started) * 1000)}
        if last_shot is None:
            return {"ready": False, "state": "screen-unverified",
                    "elapsedMs": int((time.monotonic() - started) * 1000)}
        if not _capture_is_usable(last_shot):
            return {"ready": False, "state": "screen-unverified",
                    "screenshot": last_shot,
                    "elapsedMs": int((time.monotonic() - started) * 1000)}

        # X opens the close dialog only when a title is active. Confirm it only
        # when the post-X capture is usable; otherwise A is the launch press.
        for attempt in range(3):
            if time.monotonic() >= deadline:
                break
            attempts = attempt + 1
            client.tap(["X"], 80)
            time.sleep(0.5)
            try:
                shot = client.save_screenshot(label="ensure-x", force=True)
            except hil.HilError as exc:
                if "0xe0ce" in str(exc):
                    break
                raise
            if _capture_is_usable(shot):
                client.tap(["A"], 80)   # confirm close dialog
                time.sleep(0.8)
            client.tap(["A"], 80)       # launch the selected tile

            probe_deadline = min(deadline, time.monotonic() + 10)
            while time.monotonic() < probe_deadline:
                probe = probe_netloader(host, timeout=0.7)
                if probe.get("ready"):
                    return {"ready": True, "attempts": attempts,
                            "elapsedMs": int((time.monotonic() - started) * 1000),
                            "probe": probe,
                            "screenshot": last_shot}
                time.sleep(0.35)

            if time.monotonic() >= deadline:
                break
            client.tap(["HOME"], 80)
            time.sleep(0.6)

        return {"ready": False, "attempts": attempts,
                "state": "no-netloader",
                "elapsedMs": int((time.monotonic() - started) * 1000)}
    finally:
        try:
            client.clear_input()
        except hil.HilError:
            pass


def restore_netloader(client, host: str, timeout_s: int = 30,
                      capture: bool = True) -> dict:
    """Best-effort return to a verified Sphaira NXLink-ready state.

    Assumes the first HOME tile is Sphaira and stores the receiver state. The
    caller must verify the result; this function never claims success without
    an answering UDP discovery probe.
    """
    before = probe_netloader(host)
    if before["ready"]:
        return {"ready": True, "alreadyReady": True, "probe": before}
    probe = before
    if capture:
        try:
            shot = client.save_screenshot(label="restore-netloader")
            hil.record_capture(shot["path"])
        except hil.HilError as exc:
            if "0xe0ce" in str(exc):
                # A foreground app owns the panel; do not inject blind input.
                return {"ready": False, "alreadyReady": False,
                        "state": "foreground-unverified", "error": str(exc)}
    try:
        client.clear_input()
        # B is the safe wake/back button. Never use HOME here: repeated HOME
        # taps can trigger the system's same-button-three-times guard.
        client.tap(["B"], 80)
        time.sleep(1.0)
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
