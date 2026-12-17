#!/usr/bin/env python3
"""Native nxlink deployment and live-log runner for the sssv-nx console.

Policy (AGENTS.md, owner-mandated 2026-12-11):
  * nxlink is the default NRO deployment and launch mechanism.
  * Sphaira's NXLink receiver is the primary netloader; its UDP discovery
    handshake (not a TCP connect) is the readiness signal.
  * Game builds always deploy to the single canonical path
    /switch/sssv-game/sssv-nx.nro (overwritten per run). Probe fixtures keep
    their own /switch/sssvnx-* folders.
  * stdout/stderr are captured per run, the process is bounded and owned, and a
    unique run marker (not process exit) is the success signal.
  * A fallback is classified and recorded, never silent.

The module keeps the policy-critical helpers console-free so they can be
regression-tested offline by `switch_hil.py self-check`.
"""

from __future__ import annotations

import hashlib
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
REBOOT_NRO_SHA256 = "F38B14D08056E1E4B64D7488147456BD3CC32256891E4E61EE13278979F0C49F"
REBOOT_NRO_PATH = (hil.REPO_ROOT / "out" / "reboot" / "reboot.nro").resolve()


def is_reboot_artifact(path, data: bytes | None = None) -> bool:
    """True for the pinned recovery reboot NRO (path or content hash)."""
    try:
        resolved = Path(path).resolve()
    except (OSError, TypeError, ValueError):
        return False
    if resolved == REBOOT_NRO_PATH:
        return True
    if data is None:
        try:
            data = resolved.read_bytes()
        except OSError:
            return False
    return hashlib.sha256(data).hexdigest().upper() == REBOOT_NRO_SHA256

GAME_NRO_PATH = hil.GAME_NRO_PATH
FIXTURE_DEST_RE = re.compile(
    r"^/switch/(sssvnx-[a-z0-9-]{1,32})/([A-Za-z0-9._-]{1,80})\.nro$")
SSSV_MAX_SERIALIZED_ARGS = 255  # Sphaira args_buf[256] truncation margin
ARGS_RE = re.compile(r"^[A-Za-z0-9 _.:=/+@,-]{0,255}$")
SENSITIVE_RE = re.compile(r"(token|bearer|password|secret|authorization)", re.IGNORECASE)
SAVE_ID_RE = re.compile(r"m04-[A-Za-z0-9][A-Za-z0-9._-]{0,31}")


def validate_save_id(save_id: str) -> str:
    """Strict isolated-save identifier (mirrors switch/native/src/save_id_policy.h).

    Maps to the approved HIL isolated-save folder
    /switch/sssv-game/saves/<id>/default.sav; no path characters or aliases
    are accepted.
    """
    if (not isinstance(save_id, str) or
            not SAVE_ID_RE.fullmatch(save_id) or
            save_id.endswith(".") or ".." in save_id):
        raise NxlinkError(
            "invalid_args",
            "invalid --save-id (requires m04-[A-Za-z0-9][A-Za-z0-9._-]{0,31}, "
            "no trailing dot or '..')")
    return save_id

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
    if norm == GAME_NRO_PATH:
        return norm
    if FIXTURE_DEST_RE.fullmatch(norm):
        return norm
    raise NxlinkError(
        "invalid_destination",
        "nxlink destination must be /switch/sssv-game/sssv-nx.nro "
        "or a probe fixture /switch/sssvnx-<area>/<name>.nro, "
        f"got {norm!r}",
    )


def destination_root(remote: str) -> str:
    norm = validate_nxlink_destination(remote)
    if norm == GAME_NRO_PATH:
        return hil.GAME_ROOT
    owner = norm.split("/")[2]
    return f"/switch/{owner}/"


def validate_nxlink_args(args: str, *, allow_save_id: bool = False) -> str:
    args = args or ""
    if not isinstance(args, str):
        raise NxlinkError("invalid_args", "args must be a string")
    if len(args) > SSSV_MAX_SERIALIZED_ARGS:
        raise NxlinkError(
            "invalid_args",
            f"launch args exceed {SSSV_MAX_SERIALIZED_ARGS} bytes (got {len(args)})")
    if not ARGS_RE.fullmatch(args):
        raise NxlinkError("invalid_args", "args contain unsupported characters")
    if SENSITIVE_RE.search(args):
        raise NxlinkError("invalid_args", "args appear to carry credentials")
    for token in args.split():
        if (token == "--save-id" or token.startswith("--save-id")) and \
                not allow_save_id:
            raise NxlinkError(
                "invalid_args",
                "--save-id is only allowed for canonical game launches")
        if token.lower().startswith("--confirm-reboot"):
            raise NxlinkError(
                "invalid_args",
                "restart arguments are not allowed through the generic nxlink runner")
        if token == "--seconds" or token.startswith("--seconds="):
            if not token.startswith("--seconds="):
                raise NxlinkError("invalid_args", "--seconds requires a decimal value")
            raw = token[len("--seconds="):]
            if not re.fullmatch(r"[0-9]+", raw):
                raise NxlinkError(
                    "invalid_args",
                    f"--seconds must be an unsigned decimal integer in 60..600 (got {raw!r})",
                )
            value = int(raw, 10)
            if not 60 <= value <= 600:
                raise NxlinkError(
                    "invalid_args",
                    f"--seconds must be in 60..600 (got {raw!r})",
                )
    return args


def validate_game_launch_args(args: str, run_id: str, *,
                              require_bounded: bool = True) -> str:
    """Strict SSSV game-launch grammar shared by every nxlink caller.

    Serializes the single run-id marker if absent and enforces the 255-byte
    Sphaira argument limit on that final string. Bounded mode requires one
    --seconds=60..600 and optional --stall-seconds=2..3600; normal mode
    accepts only the run-id and an optional strict isolated --save-id=m04-*.
    Path overrides, platform-checkpoint, duplicate, malformed, unknown or
    credential-like arguments fail closed.
    """
    if not isinstance(args, str):
        raise NxlinkError("invalid_args", "launch args must be a string")
    tokens = args.split()
    seconds = None
    stall = None
    supplied_run_id = None
    supplied_save_id = None
    for token in tokens:
        if token.startswith("--seconds="):
            if not require_bounded:
                raise NxlinkError(
                    "invalid_args",
                    "normal launch does not accept test arguments")
            if seconds is not None:
                raise NxlinkError("invalid_args", "duplicate --seconds argument")
            raw = token[len("--seconds="):]
            if not re.fullmatch(r"[0-9]+", raw):
                raise NxlinkError(
                    "invalid_args",
                    "--seconds must be an unsigned decimal integer")
            seconds = int(raw, 10)
            if not 60 <= seconds <= 600:
                raise NxlinkError("invalid_args", "--seconds must be in 60..600")
        elif token == "--seconds" or token.startswith("--seconds"):
            raise NxlinkError("invalid_args", "malformed --seconds argument")
        elif token.startswith("--stall-seconds="):
            if not require_bounded:
                raise NxlinkError(
                    "invalid_args",
                    "normal launch does not accept test arguments")
            if stall is not None:
                raise NxlinkError(
                    "invalid_args", "duplicate --stall-seconds argument")
            raw = token[len("--stall-seconds="):]
            if not re.fullmatch(r"[0-9]+", raw):
                raise NxlinkError(
                    "invalid_args",
                    "--stall-seconds must be an unsigned decimal integer")
            stall = int(raw, 10)
            if not 2 <= stall <= 3600:
                raise NxlinkError(
                    "invalid_args", "--stall-seconds must be in 2..3600")
        elif token == "--stall-seconds" or token.startswith("--stall-seconds"):
            raise NxlinkError("invalid_args", "malformed --stall-seconds argument")
        elif token.startswith("--run-id="):
            if supplied_run_id is not None:
                raise NxlinkError("invalid_args", "duplicate --run-id argument")
            value = token[len("--run-id="):]
            if value != run_id:
                raise NxlinkError(
                    "invalid_args", "--run-id in args does not match run_id")
            supplied_run_id = value
        elif token.startswith("--run-id"):
            raise NxlinkError("invalid_args", "malformed --run-id argument")
        elif token.startswith("--save-id="):
            if supplied_save_id is not None:
                raise NxlinkError("invalid_args", "duplicate --save-id argument")
            supplied_save_id = validate_save_id(token[len("--save-id="):])
        elif token == "--save-id" or token.startswith("--save-id"):
            raise NxlinkError("invalid_args", "malformed --save-id argument")
        elif require_bounded:
            raise NxlinkError(
                "invalid_args", "unsupported bounded test argument")
        else:
            raise NxlinkError(
                "invalid_args",
                "normal launch does not accept test arguments")
    if require_bounded and seconds is None:
        raise NxlinkError(
            "invalid_args",
            "bounded production runs require --seconds=60..600")
    final_args = args
    if supplied_run_id is None:
        final_args = (args + " " if args else "") + f"--run-id={run_id}"
    if len(final_args) > SSSV_MAX_SERIALIZED_ARGS:
        kind = "bounded test" if require_bounded else "normal launch"
        raise NxlinkError(
            "invalid_args",
            f"{kind} args exceed {SSSV_MAX_SERIALIZED_ARGS} bytes "
            f"(got {len(final_args)})")
    return validate_nxlink_args(final_args, allow_save_id=True)


DIAGNOSTIC_EVIDENCE_PATHS = (
    hil.GAME_BOOT_LOG_PATH,
    hil.GAME_DIAG_PATH,
    hil.GAME_SNAPSHOT_LOG_PATH,
)

# The snapshot store is explicitly bounded to 256 KiB at the source. Its
# capture budget must cover the full bounded file so the head/header (schema,
# BUILD=, RUN=) is never truncated by the tail-keeping HIL reader.
DIAGNOSTIC_CAPTURE_MAX_BYTES = {
    hil.GAME_SNAPSHOT_LOG_PATH: 300000,
}
DEFAULT_DIAGNOSTIC_CAPTURE_MAX_BYTES = 65536


def capture_diagnostic_file(client, run_dir: Path, remote_path: str,
                            max_bytes: int | None = None) -> dict:
    """Retrieve one approved diagnostic file after a run (including timeout).

    Bytes are preserved exactly, even if partial/malformed; a retrieval failure
    never overwrites an existing evidence file. This does not import or relabel
    a trace: callers must still validate schema/build/run identity.
    """
    if remote_path not in DIAGNOSTIC_EVIDENCE_PATHS:
        raise NxlinkError(
            "invalid_args",
            f"only approved diagnostic logs may be captured (got {remote_path!r})",
        )
    if max_bytes is None:
        max_bytes = DIAGNOSTIC_CAPTURE_MAX_BYTES.get(
            remote_path, DEFAULT_DIAGNOSTIC_CAPTURE_MAX_BYTES)
    hil.check_remote_read(remote_path)
    run_dir = Path(run_dir).resolve()
    target = (run_dir / Path(remote_path).name).resolve()
    if not target.is_relative_to(run_dir):
        raise NxlinkError("invalid_destination", "diagnostic evidence path escaped run tree")
    try:
        read_file = getattr(client, "read_file")
        data = read_file(remote_path, max_bytes=max_bytes)
    except (hil.HilError, OSError, AttributeError) as exc:
        return {
            "path": remote_path,
            "retrieved": False,
            "error": str(exc),
        }
    if not isinstance(data, (bytes, bytearray)):
        data = bytes(data)
    else:
        data = bytes(data)
    temp = target.with_name(target.name + ".tmp")
    temp.write_bytes(data)
    temp.replace(target)
    return {
        "path": remote_path,
        "retrieved": True,
        "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest().upper(),
        "localPath": str(target),
    }


def trace_identity_matches(text: str, build_id: str, run_id: str) -> bool:
    """True only when a single non-empty BUILD= and RUN= header identifies this
    run and the file starts with a recognised diagnostic schema line."""
    if not build_id or not run_id:
        return False
    lines = [line.rstrip("\r") for line in (text or "").splitlines()]
    if not lines or lines[0] not in ("SSSV-BOOT-DIAG v1", "SSSV-DIAG v1",
                                     "SSSV-SNAP v1"):
        return False
    build_lines = [line for line in lines if line.startswith("BUILD=")]
    run_lines = [line for line in lines if line.startswith("RUN=")]
    return build_lines == [f"BUILD={build_id}"] and run_lines == [f"RUN={run_id}"]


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
    if root == hil.GAME_ROOT:
        # The game folder is deliberately non-listable through HIL and
        # Sphaira creates parent directories recursively during nxlink upload.
        return root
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


def cleanup_input(client, attempts: int = 3, delay: float = 0.25,
                  timeout_s: float | None = None) -> bool:
    """Release every button/stick. Never raises; the run records the outcome.

    Only transport-level failures are retried; deterministic policy/auth
    errors return immediately. A caller-supplied timeout_s caps each request
    and is restored afterwards so cleanup cannot stall past the run budget.
    """
    original = getattr(client, "timeout", None)
    if timeout_s is not None:
        try:
            current = float(original) if original is not None else float(timeout_s)
            client.timeout = min(current, max(0.1, float(timeout_s)))
        except (AttributeError, TypeError, ValueError):
            pass
    def release_controller() -> bool:
        """Detach the HDLS virtual pad so it is never left armed between HIL operations.

        sys-autopilot 1.6.0 caches the pad as attached and cannot recover if HID
        drops it (rc 0x1c24ca); leaving it detached between operations prevents
        foreground/controller transitions from stranding that cached handle.
        """
        detach = getattr(client, "detach_controller", None)
        if not callable(detach):
            return True
        try:
            response = detach()
        except hil.HilError:
            return False
        return isinstance(response, dict) and response.get("ok") is True

    try:
        reset_used = False
        for attempt in range(max(1, attempts)):
            cleared = False
            try:
                response = client.clear_input()
                cleared = isinstance(response, dict) and response.get("ok") is True
            except hil.TransportError as exc:
                if not reset_used and hil.is_hdls_invalid_error(exc):
                    reset_used = True
                    if release_controller():
                        return True
            except Exception:  # noqa: BLE001 - never mask the run result
                return False
            if cleared and release_controller():
                return True
            if attempt + 1 < max(1, attempts):
                time.sleep(delay)
        return False
    finally:
        if timeout_s is not None and original is not None:
            try:
                client.timeout = original
            except Exception:  # noqa: BLE001
                pass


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
               post_capture: bool = True, restore: bool | None = None,
               normal_mode: bool = False) -> dict:
    """Upload+launch one NRO over nxlink, capture live logs, verify identity.

    Caller holds the device lock. Readiness is the bounded nxlink transaction
    itself. Optional ensure and post-run restore run under the same lock.
    `require_capture` additionally requires a fresh post-exit HOME frame.
    """
    run_id = run_id or hil.new_run_id("nxlink")
    if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}", run_id):
        raise NxlinkError("invalid_args", f"run id has unsupported characters: {run_id!r}")
    if type(timeout_s) is not int or not 10 <= timeout_s <= 900:
        raise NxlinkError("invalid_args", "timeout_s must be 10..900 seconds")
    if type(wait_ready_s) is not int or not 0 <= wait_ready_s <= 60:
        raise NxlinkError("invalid_args", "wait_ready_s must be 0..60 seconds")
    if restore is None:
        restore = post_capture
    run_dir = (run_dir or (hil.RUNS_DIR / run_id)).resolve()
    if not run_dir.is_relative_to(hil.RUNS_DIR.resolve()):
        raise NxlinkError("invalid_destination", "run directory escaped the run tree")
    run_dir.mkdir(parents=True, exist_ok=True)

    local, local_hash = artifact_identity(Path(local_nro), expected_sha256)
    if is_reboot_artifact(local):
        raise NxlinkError(
            "invalid_args",
            "reboot NRO is blocked in the generic nxlink runner; "
            "restart requires the explicit manual restart gate")
    remote = validate_nxlink_destination(remote_path)
    expected_marker = f"RUN_ID={run_id}"
    if marker and marker != expected_marker:
        raise NxlinkError("invalid_args",
                          f"marker must be {expected_marker}, got {marker!r}")
    marker = expected_marker
    if remote == GAME_NRO_PATH:
        args = validate_game_launch_args(
            args or "", run_id, require_bounded=not normal_mode)
    else:
        if normal_mode:
            raise NxlinkError(
                "invalid_args",
                "normal_mode opt-in is only valid for the canonical game NRO")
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

    cfg = client.config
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
        "deployment_method": "nxlink",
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

    # A positive reply is one-shot. Never probe again between ensure and send.
    if ensure:
        ensured = ensure_netloader(client, host)
        result["ensureNetloader"] = ensured
        if not ensured["canTransfer"]:
            result["failureCategory"] = "no_netloader"
            finish()
            return result
        check("receiver_discovery", ensured["ready"], ensured["state"])
    else:
        client.verified_status()
    result["authEnforced"] = True

    if not ensure and wait_ready_s > 0:
        # Optional bounded wait for Sphaira's receiver to come up after launch.
        # Not a gate: a silent probe may mean the receiver is already in
        # acceptall(); the transaction below is still attempted.
        began_wait = time.monotonic()
        rdeadline = began_wait + wait_ready_s
        probes = 0
        ready = False
        while time.monotonic() < rdeadline:
            probes += 1
            if probe_netloader(host, timeout=min(0.5, max(0.01, rdeadline - time.monotonic())))["ready"]:
                ready = True
                break
            time.sleep(max(0, min(0.5, rdeadline - time.monotonic())))
        result["readiness"] = {"probes": probes, "ready": ready,
                               "waitedMs": round((time.monotonic() - began_wait) * 1000)}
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
    result["nxlink"]["argv"] = [argv[0], "-a", "<configured-address>", *argv[3:]]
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
            result["inputCleared"] = cleanup_input(client, timeout_s=2.0)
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
                    if not marker_seen and marker + "\n" in text and marker in text.splitlines():
                        marker_seen = True
                        plan_started = time.monotonic()
                    active = marker_seen and "APP_EXIT=" not in text
                    if active and plan_index < len(plan):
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
                    if conditional is not None and active:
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
                result["inputCleared"] = cleanup_input(client, timeout_s=2.0)
                if not result["inputCleared"]:
                    result["inputClearError"] = "clear_input failed"
        except BaseException:
            result["failureCategory"] = "process_error"
            finish()
            raise

    elapsed = (time.monotonic() - started) * 1000.0
    stdout_text = _read_text(stdout_path)
    stderr_text = _read_text(stderr_path)
    combined = stdout_text + "\n" + stderr_text
    marker_seen = marker in stdout_text.splitlines()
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

    # "Sending" alone precedes transfer completion. A failed connect / partial
    # send must never cause HOME input or reuse the hash of an older file.
    transferred = upload_started and (marker_seen or "starting server" in stdout_text.splitlines())
    remote_hash = ""
    if transferred:
        try:
            remote_digest = client.hash_file(remote)
            remote_hash = (remote_digest.get("sha256") or remote_digest.get("hash") or "").upper()
        except hil.HilError as exc:
            result["remoteHashError"] = str(exc)
    on_card_matches = remote_hash == local_hash
    self_matches = bool(self_sha and self_sha == local_hash)
    identity_ok = transferred and (on_card_matches if remote_hash else self_matches)
    result["onCardSha256"] = remote_hash
    check("on_card_identity", identity_ok,
          f"http={remote_hash or 'n/a'} self={self_sha or 'n/a'} local={local_hash}")

    category = classify_failure(
        netloader_ready=upload_started,
        output=combined,
        exit_code=proc.returncode if proc else None,
        timed_out=timed_out,
        marker_seen=marker_seen,
        on_card_matches=identity_ok,
    )
    result["failureCategory"] = category
    # Capture raw approved diagnostic evidence under the same device lock and
    # before recovery can reboot the console; a retrieval failure is recorded
    # but never prevents recovery.
    captured = []
    for diag_path in DIAGNOSTIC_EVIDENCE_PATHS:
        try:
            captured.append(capture_diagnostic_file(client, run_dir, diag_path))
        except (hil.HilError, OSError) as exc:
            captured.append({"path": diag_path, "retrieved": False, "error": str(exc)})
    result["diagnosticCapture"] = captured
    # Restoration is separate from application success. Preserve the original
    # timeout / missing marker even if the console is successfully recovered.
    if restore and identity_ok and not leaked:
        try:
            restored = restore_netloader(
                client, host, run_dir=run_dir,
                post_exit=post_capture and app_exit_clean and marker_seen,
                allow_reboot=False,
            )
        except (hil.HilError, OSError) as exc:
            restored = {"ready": False, "ok": False, "error": str(exc)}
        result["netloaderRestored"] = restored
        if restored.get("inputCleared") is False:
            result["inputCleared"] = False
        if restored.get("postExitScreenshot"):
            result["postExitScreenshot"] = restored["postExitScreenshot"]
    if "postExitScreenshot" in result:
        check("post_exit_screenshot", True, result["postExitScreenshot"]["path"])
    else:
        not_performed("post_exit_screenshot", "no verified post-exit HOME frame")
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
        required_names.add("post_exit_screenshot")
    required = [c for c in checks if c["name"] in required_names]
    if any(c["name"] == "self_hash_match" for c in checks):
        required.append(next(c for c in checks if c["name"] == "self_hash_match"))
    ok = all(c["passed"] is True for c in required) and category == "ok"
    result["verdict"] = "PASS" if ok else "FAIL"
    finish()
    return result


def ensure_netloader(client, host: str, timeout_s: int = 180) -> dict:
    """Non-restarting readiness/recovery under the caller's lock (D-79)."""
    from recovery import recover

    return recover(client, host, allow_reboot=False, timeout_s=timeout_s)


def restore_netloader(client, host: str, timeout_s: int = 180, *,
                      run_dir: Path | None = None, post_exit: bool = False,
                      allow_reboot: bool = False) -> dict:
    """Non-restarting restore. allow_reboot is accepted for compatibility only;
    D-79 forbids automatic restart, so it is never forwarded as authorization."""
    from recovery import recover

    return recover(client, host, allow_reboot=False, timeout_s=timeout_s,
                   run_dir=run_dir, post_exit=post_exit)
