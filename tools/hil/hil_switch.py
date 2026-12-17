"""sssv-nx hardware-in-the-loop client library.

Talks to the Switch control sysmodule (sys-autopilot) over its LAN REST API.
Standard library only. No secrets are stored in this file: the bearer token and
console address live outside the repo (%LOCALAPPDATA%/sssvnx-hil)
or in the HIL_SWITCH_HOST / HIL_SWITCH_TOKEN environment variables.

Safety model (enforced here, not by prompting):
  * The playable game lives in /switch/sssv-game/: only the canonical NRO
    /switch/sssv-game/sssv-nx.nro, the ROM, and isolated save folders may be
    written there. Probe fixtures keep their own /switch/sssvnx-* folders.
  * Reads are limited to project artifacts plus named diagnostic files; the
    game folder is not listable and ROM/save data stay write-only.
  * The sysmodule's own config (which holds the bearer token) is never readable.
  * Path traversal, absolute escapes and backslashes are rejected.
  * Only one physical-device operation may run at a time (filesystem lock).
  * Input durations and sequence lengths are bounded.
"""

from __future__ import annotations

import base64
import contextlib
import hashlib
import http.client
import json
import os
import random
import re
import socket
import string
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path

# --------------------------------------------------------------------------- paths

REPO_ROOT = Path(__file__).resolve().parents[2]
OUT_ROOT = REPO_ROOT / "out" / "hil"


def _local_secrets_dir() -> Path:
    """Credentials live outside the OneDrive sync root by design."""
    base = os.environ.get("LOCALAPPDATA") or os.environ.get("XDG_CONFIG_HOME")
    if base:
        return Path(base) / "sssvnx-hil"
    return Path.home() / ".local" / "share" / "sssvnx-hil"


SECRETS_DIR = _local_secrets_dir()
LEGACY_SECRETS_DIR = OUT_ROOT / "secrets"
CONFIG_PATH = SECRETS_DIR / "hil-config.json"
RUNS_DIR = OUT_ROOT / "runs"
STATE_DIR = OUT_ROOT / "state"
LOCK_PATH = STATE_DIR / "device.lock"
LAST_CAPTURE_PATH = STATE_DIR / "last-capture.json"
APPS_DIR = OUT_ROOT / "apps"

# --------------------------------------------------------------------------- policy

# Canonical game folder and files. Mirrors switch/native/src/sssvnx_paths.h.
GAME_ROOT = "/switch/sssv-game/"
GAME_NRO_PATH = "/switch/sssv-game/sssv-nx.nro"
GAME_ROM_PATH = "/switch/sssv-game/rom.z64"
GAME_SAVE_PATH = "/switch/sssv-game/saves/sssv.n64.us.1.0.bin"
GAME_NATIVE_SAVE_PATH = "/switch/sssv-game/default.sav"
GAME_DIAG_PATH = "/switch/sssv-game/native-diag.log"
GAME_BOOT_LOG_PATH = "/switch/sssv-game/native-boot.log"
GAME_SNAPSHOT_LOG_PATH = "/switch/sssv-game/native-snapshot.log"

WRITE_PREFIXES = (
    "/switch/sssvnx-nvk-smoke/",
    "/switch/sssvnx-mem-probe/",
    "/switch/sssvnx-smoke/",
    "/switch/sssvnx-hil/",
    "/switch/sssvnx-rt64-vk/",
    "/switch/sssvnx-perf/",
    "/switch/sssvnx-t05b/",
    GAME_ROOT,
)

READ_PREFIXES = tuple(
    prefix for prefix in WRITE_PREFIXES if prefix != GAME_ROOT
) + (
    "/atmosphere/crash_reports/",
    "/atmosphere/fatal_reports/",
    "/atmosphere/fatal_errors/",
)

READ_FILES = (
    "/SmokeTest-trace.log",
    "/nvk-v01-caps.log",
    "/mem_probe.log",
    "/rt64-vk.log",
    "/switch/sssvnx-t05b/rt64-frame.log",
    "/rt64-frame-t05b.log",
    "/nxlink-accept.log",
    "/set-sleep.log",
    "/config/sys-autopilot/log.txt",
    "/config/sphaira/log.txt",
    "/config/sphaira/config.ini",
    # M04A N08: durable native startup diagnostic logs (exact files only; the
    # game folder remains non-listable, and ROM/save paths remain denied).
    GAME_DIAG_PATH,
    GAME_BOOT_LOG_PATH,
    GAME_SNAPSHOT_LOG_PATH,
    # The NRO identity may be read for diagnostics (the ROM and saves may not).
    GAME_NRO_PATH,
)

# Never readable even under an approved prefix: ROM images and save data.
DENY_READ_SUFFIXES = (".z64",)
DENY_READ_PREFIXES = (GAME_ROOT + "saves/",)
DENY_READ_FILES = (GAME_NATIVE_SAVE_PATH,)

# Never readable: the sysmodule config contains the bearer token.
DENY_FILES = ("/config/sys-autopilot/config.ini", "/config/sys-autopilot/tokens.txt")

VALID_BUTTONS = {
    "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "PLUS", "MINUS",
    "UP", "DOWN", "LEFT", "RIGHT", "LSTICK", "RSTICK", "HOME", "CAPTURE",
    "START", "SELECT", "DUP", "DDOWN", "DLEFT", "DRIGHT",
}

MAX_TAPS_PER_CALL = 16
MAX_DURATION_MS = 2000
MAX_UPLOAD_BYTES = 64 * 1024 * 1024
MAX_READ_BYTES = 1024 * 1024
MAX_STEP_WAIT_MS = 10_000
MAX_CAPTURE_AGE_S = 120
# Longer than the longest bounded operation, so a live lock is never stolen.
LOCK_STALE_SECONDS = 1800


class HilError(RuntimeError):
    """Raised for policy violations and transport failures."""


class TransportError(HilError):
    """No usable HTTP connection. A policy or authentication error is not this."""


class TransientError(TransportError):
    """A retryable service response (5xx or malformed/empty JSON)."""


class NotConfigured(HilError):
    """The console endpoint has not been configured yet."""


HDLS_INVALID_RC = "0x1c24ca"


def is_hdls_invalid_error(exc) -> bool:
    """True when hid rejected an HDLS virtual-pad update (stale/dropped pad)."""
    return HDLS_INVALID_RC in str(exc).lower()


# --------------------------------------------------------------------------- helpers

def utc_now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def new_run_id(prefix: str = "run") -> str:
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S")
    suffix = "".join(random.choice(string.ascii_lowercase + string.digits) for _ in range(4))
    safe = re.sub(r"[^A-Za-z0-9._-]", "_", str(prefix or "run")).strip("._")[:64] or "run"
    return f"{safe}-{stamp}-{suffix}"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def record_capture(path: str) -> None:
    STATE_DIR.mkdir(parents=True, exist_ok=True)
    LAST_CAPTURE_PATH.write_text(json.dumps({"at": time.time(), "path": path}), encoding="utf-8")


def require_recent_capture() -> None:
    """Enforce 'screenshot before input' in code, not in prompt text."""
    if not LAST_CAPTURE_PATH.exists():
        raise HilError("no screenshot yet; capture and inspect the screen before injecting input")
    try:
        age = time.time() - float(json.loads(LAST_CAPTURE_PATH.read_text(encoding="utf-8"))["at"])
    except (OSError, ValueError, KeyError, TypeError):
        raise HilError("capture state unreadable; take a screenshot first")
    if not 0 <= age <= MAX_CAPTURE_AGE_S:
        raise HilError(
            f"last screenshot is {age:.0f}s old; capture the screen again before injecting input"
        )


def _normalize_remote(path: str) -> str:
    if not isinstance(path, str) or not path:
        raise HilError("empty remote path")
    if "\x00" in path or "\\" in path:
        raise HilError(f"illegal character in remote path: {path!r}")
    p = path if path.startswith("/") else "/" + path
    parts = []
    for seg in p.split("/"):
        if seg in ("", "."):
            continue
        if seg == "..":
            raise HilError(f"path traversal rejected: {path!r}")
        parts.append(seg)
    norm = "/" + "/".join(parts)
    if norm in DENY_FILES:
        raise HilError(f"path is explicitly denied: {norm}")
    return norm


def _fat_alias_path(norm: str) -> str:
    """Canonical FAT/exFAT view: case-fold and strip trailing dots/spaces on
    every component, because Windows-hosted FAT/exFAT resolves them aliases."""
    parts = []
    for seg in norm.strip("/").split("/"):
        if not seg:
            continue
        canonical = seg.casefold().rstrip(". ")
        if not canonical:
            raise HilError(f"invalid FAT filename alias in path: {norm!r}")
        parts.append(canonical)
    return "/" + "/".join(parts)


def check_remote_write(path: str) -> str:
    norm = _normalize_remote(path)
    if not any(norm.startswith(pfx) for pfx in WRITE_PREFIXES):
        raise HilError(f"write outside approved project paths: {norm}")
    if norm.endswith("/"):
        raise HilError("write target must be a file path")
    # The production save is owner data. Only an isolated save identity
    # (saves/m04-* or saves/save-diag-*) may be written through HIL. Compare
    # case-insensitively (the console SD card is FAT/exFAT) and ignore trailing
    # dots/spaces per component, which FAT resolves to the same path.
    canonical = _fat_alias_path(norm)
    protected_save = GAME_SAVE_PATH
    protected_diags = (GAME_DIAG_PATH, GAME_BOOT_LOG_PATH, GAME_SNAPSHOT_LOG_PATH)
    if canonical == GAME_NATIVE_SAVE_PATH or canonical.startswith(GAME_NATIVE_SAVE_PATH + "."):
        raise HilError("the native save path is read-only through HIL")
    if canonical == protected_save or canonical.startswith(protected_save + "."):
        raise HilError(
            "the production save path is read-only through HIL; use an isolated m04-* or save-diag-* folder"
        )
    # Native startup diagnostic logs are console-written evidence; HIL only
    # reads them (and cannot pre-seed or tamper with them).
    if canonical in protected_diags:
        raise HilError("the native startup diagnostic log is read-only through HIL")
    if canonical == GAME_ROOT.rstrip("/"):
        raise HilError("write target must be a file path")
    if canonical.startswith(GAME_ROOT):
        saves_prefix = GAME_ROOT + "saves/"
        if canonical.startswith(saves_prefix):
            rest = canonical[len(saves_prefix):]
            first = rest.split("/", 1)[0]
            if not (first.startswith("m04-") or first.startswith("save-diag-")):
                raise HilError(
                    "only isolated m04-* or save-diag-* save folders may be written through HIL"
                )
        elif canonical not in (GAME_NRO_PATH, GAME_ROM_PATH):
            raise HilError(
                "under /switch/sssv-game/ only the canonical NRO "
                "/switch/sssv-game/sssv-nx.nro, the ROM, and isolated saves may be written"
            )
    return norm


def check_remote_read(path: str) -> str:
    norm = _normalize_remote(path)
    canonical = _fat_alias_path(norm)
    if canonical.endswith(DENY_READ_SUFFIXES) or any(
        canonical.startswith(prefix.casefold()) for prefix in DENY_READ_PREFIXES
    ) or canonical in DENY_READ_FILES:
        raise HilError(f"path is write-only (ROM or save data): {norm}")
    if norm in READ_FILES:
        return norm
    if any(norm.startswith(pfx) for pfx in READ_PREFIXES):
        return norm
    raise HilError(f"read outside approved diagnostic paths: {norm}")


def check_remote_dir(path: str) -> str:
    """Approve a directory listing under an approved prefix.

    _normalize_remote drops the trailing slash, so a directory must be tested
    with one appended; otherwise every listing of an approved root is refused.
    """
    norm = _normalize_remote(path)
    if not any((norm + "/").startswith(pfx) for pfx in READ_PREFIXES):
        raise HilError(f"directory listing outside approved paths: {norm}")
    return norm


def validate_buttons(buttons) -> list:
    if not isinstance(buttons, (list, tuple)) or not buttons:
        raise HilError("buttons must be a non-empty list")
    out = []
    for b in buttons:
        if not isinstance(b, str):
            raise HilError("button names must be strings")
        up = b.strip().upper()
        if up not in VALID_BUTTONS:
            raise HilError(f"unknown button: {b!r}")
        out.append(up)
    return out


def clamp_duration(ms) -> int:
    if ms is None:
        return 100
    try:
        v = int(ms)
    except (TypeError, ValueError):
        raise HilError("durationMs must be an integer")
    if v < 0 or v > MAX_DURATION_MS:
        raise HilError(f"durationMs out of range 0..{MAX_DURATION_MS}")
    return v


# --------------------------------------------------------------------------- config

@dataclass
class HilConfig:
    host: str = ""
    port: int = 4150
    token: str = ""
    mdns: str = "sssvnx-dev.local"
    notes: str = ""

    @property
    def base_url(self) -> str:
        if not self.host:
            raise NotConfigured(
                f"Switch address not configured. Set 'host' in {CONFIG_PATH} after the "
                "console boots, or set HIL_SWITCH_HOST."
            )
        host = valid_host(self.host)
        return f"http://{host}:{self.port}"


def valid_host(host: str) -> str:
    host = (host or "").strip()
    if not re.fullmatch(r"[A-Za-z0-9_.:-]+", host):
        raise HilError(f"invalid console host: {host!r}")
    return host


# --------------------------------------------------------------------------- netloader readiness

NETLOADER_PORT = 28280
NXLINK_CLIENT_PORT = 28771
NXLINK_DISCOVERY = b"nxboot"
NXLINK_DISCOVERY_REPLY = b"bootnx"


def probe_netloader_udp(host: str, timeout: float = 2.0) -> dict:
    """Best-effort NXLink readiness probe using the official UDP discovery.

    Do NOT replace this with a TCP connect to 28280. Sphaira's receiver emits
    its `Connected` callback immediately after `accept()` and then blocks in
    `recvall()` reading the filename length; the installed `recvall()` treats a
    zero-length read (peer closed) as progress, so a connect+close probe spins
    that thread forever and produces the observed "NXLink | Verbunden" freeze.
    A TCP connect can also succeed from the listen backlog while the receiver
    thread is wedged, which makes it a false-positive readiness signal.

    `switch-tools` nxlink discovers the console by sending the 6-byte UDP
    payload "nxboot" to 28280 and waiting for "bootnx" on UDP 28771.

    The result is tri-state and deliberately not a hard gate:
      * status "ready": Sphaira's thread was in poll() and answered. It then
        blocks in acceptall() until a TCP transaction, so a second probe is
        silent even though the receiver is healthy. A positive reply means
        Sphaira is foreground, which is why the screenshot guard refuses then.
      * status "silent": no reply. This is NOT evidence that the receiver is
        absent; it may be idle in acceptall(). It is safe to capture because
        no TCP session exists to wedge the receiver.
      * status "local_port_busy": another probe owns UDP 28771. Treat as
        unknown, never as readiness.
    The bounded native nxlink transaction is the authoritative readiness test.
    """
    host = valid_host(host)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.bind(("", NXLINK_CLIENT_PORT))
    except OSError as exc:
        s.close()
        return {"ready": False, "status": "local_port_busy",
                "transport": "udp-discovery", "port": NETLOADER_PORT,
                "detail": str(exc)}
    try:
        s.settimeout(timeout)
        s.sendto(NXLINK_DISCOVERY, (host, NETLOADER_PORT))
        data, peer = s.recvfrom(256)
    except (TimeoutError, OSError) as exc:
        return {"ready": False, "status": "silent",
                "transport": "udp-discovery", "port": NETLOADER_PORT,
                "detail": str(exc) or "no reply"}
    finally:
        s.close()
    try:
        source_ok = peer[0] == socket.gethostbyname(host)
    except OSError:
        source_ok = False
    ok = data == NXLINK_DISCOVERY_REPLY and source_ok
    return {"ready": ok, "status": "ready" if ok else "unexpected_reply",
            "transport": "udp-discovery", "port": NETLOADER_PORT,
            "reply": data[:8].hex(), "sourceOk": source_ok}


def load_config() -> HilConfig:
    cfg = HilConfig()
    legacy_cfg = LEGACY_SECRETS_DIR / "hil-config.json"
    legacy_token = LEGACY_SECRETS_DIR / "sys-autopilot.token"
    if legacy_cfg.exists() or legacy_token.exists():
        raise HilError(
            f"legacy secrets path {LEGACY_SECRETS_DIR} exists. Move it to {SECRETS_DIR} "
            "and delete it: credentials must live outside the sync root."
        )
    if CONFIG_PATH.exists():
        raw = json.loads(CONFIG_PATH.read_text(encoding="utf-8-sig"))
        cfg.host = str(raw.get("host", "") or "")
        cfg.port = int(raw.get("port", 4150) or 4150)
        cfg.token = str(raw.get("token", "") or "")
        cfg.mdns = str(raw.get("mdns", "sssvnx-dev.local") or "")
        cfg.notes = str(raw.get("notes", "") or "")
    if os.environ.get("HIL_SWITCH_HOST"):
        cfg.host = os.environ["HIL_SWITCH_HOST"]
    if os.environ.get("HIL_SWITCH_TOKEN"):
        cfg.token = os.environ["HIL_SWITCH_TOKEN"]
    if not cfg.token:
        token_file = SECRETS_DIR / "sys-autopilot.token"
        if token_file.exists():
            cfg.token = token_file.read_text(encoding="utf-8").strip()
    return cfg


# --------------------------------------------------------------------------- lock

def _pid_alive(pid) -> bool:
    """Conservative liveness test: only report dead when that is provable."""
    try:
        pid = int(pid)
    except (TypeError, ValueError):
        return False
    if pid <= 0:
        return False
    if os.name == "nt":
        import ctypes
        SYNCHRONIZE = 0x00100000
        QUERY_LIMITED = 0x1000
        handle = ctypes.windll.kernel32.OpenProcess(SYNCHRONIZE | QUERY_LIMITED, False, pid)
        if not handle:
            # 87 = ERROR_INVALID_PARAMETER: no such process. Anything else
            # (e.g. access denied) is treated as alive on purpose.
            return ctypes.windll.kernel32.GetLastError() != 87
        try:
            return ctypes.windll.kernel32.WaitForSingleObject(handle, 0) != 0  # 0 == signalled (exited)
        finally:
            ctypes.windll.kernel32.CloseHandle(handle)
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


@contextlib.contextmanager
def device_lock(owner: str = "hil", wait_seconds: int = 30):
    """Exclusive physical-device ownership across processes."""
    LOCK_PATH.parent.mkdir(parents=True, exist_ok=True)
    deadline = time.monotonic() + wait_seconds
    acquired = False
    while True:
        try:
            fd = os.open(str(LOCK_PATH), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            os.write(fd, json.dumps({"owner": owner, "pid": os.getpid(), "at": utc_now()}).encode())
            os.close(fd)
            acquired = True
            break
        except FileExistsError:
            try:
                age = time.time() - LOCK_PATH.stat().st_mtime
                holder = json.loads(LOCK_PATH.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                age, holder = 0, {}
            # Only break a lock whose owner process is gone AND which is old.
            if age > LOCK_STALE_SECONDS and not _pid_alive(holder.get("pid")):
                with contextlib.suppress(OSError):
                    LOCK_PATH.unlink()
                continue
            if time.monotonic() >= deadline:
                who = holder.get("owner", "?")
                raise HilError(
                    f"device busy: lock held by {who} for {age:.0f}s. "
                    "Another operation owns the console."
                )
            time.sleep(0.5)
    try:
        yield
    finally:
        if acquired:
            # Release only our own lock, never one another process re-acquired.
            with contextlib.suppress(OSError, ValueError):
                holder = json.loads(LOCK_PATH.read_text(encoding="utf-8"))
                if holder.get("pid") == os.getpid() and holder.get("owner") == owner:
                    LOCK_PATH.unlink()


# --------------------------------------------------------------------------- client

@dataclass
class HilResult:
    ok: bool
    action: str
    data: dict = field(default_factory=dict)
    error: str = ""
    run_id: str = ""

    def to_json(self) -> str:
        return json.dumps(self.__dict__, indent=2, sort_keys=True)


class _RefuseRedirects(urllib.request.HTTPRedirectHandler):
    """Following a redirect would send the bearer token to another origin."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):  # noqa: D401
        raise HilError(f"console API returned a redirect ({code}); refusing to follow it")


class SwitchClient:
    def __init__(self, config: HilConfig | None = None, timeout: float = 15.0):
        self.config = config or load_config()
        self.timeout = timeout
        # Console traffic is LAN-only, including during rapid post-boot polling.
        self._opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), _RefuseRedirects())

    # -- low level ---------------------------------------------------------
    def _request(self, method: str, path: str, body: bytes | None = None,
                 content_type: str = "application/json", raw: bool = False,
                 *, check_unauthorized: bool = False):
        url = self.config.base_url + path
        req = urllib.request.Request(url, data=body, method=method)
        if self.config.token and not check_unauthorized:
            req.add_header("Authorization", f"Bearer {self.config.token}")
        if body is not None and content_type:
            req.add_header("Content-Type", content_type)
        try:
            with self._opener.open(req, timeout=self.timeout) as resp:
                if check_unauthorized:
                    raise HilError(f"authentication check failed: expected 401, got {resp.status}")
                if path == "/status" and resp.status != 200:
                    raise HilError(f"unexpected status response: HTTP {resp.status}")
                data = resp.read(MAX_UPLOAD_BYTES if not raw else MAX_READ_BYTES * 8)
                if raw:
                    return data, resp.headers.get("Content-Type", "")
                text = data.decode("utf-8-sig", "replace").strip()
                return json.loads(text or "{}")
        except urllib.error.HTTPError as exc:
            if check_unauthorized and exc.code == 401:
                exc.close()
                return
            detail = ""
            with contextlib.suppress(Exception):
                detail = exc.read().decode("utf-8", "replace")[:400]
            if exc.code >= 500:
                raise TransientError(f"HTTP {exc.code} from {path}: {detail}") from exc
            raise HilError(f"HTTP {exc.code} from {path}: {detail}") from exc
        except urllib.error.URLError as exc:
            # Never echo the resolved console address into model-visible text.
            raise TransportError(f"cannot reach the console: {type(exc.reason).__name__}") from exc
        except (OSError, http.client.HTTPException) as exc:
            raise TransportError(f"console connection failed: {type(exc).__name__}") from exc
        except json.JSONDecodeError as exc:
            raise TransientError(f"invalid JSON from {path}") from exc

    # -- capabilities ------------------------------------------------------
    def status(self) -> dict:
        status = self._request("GET", "/status")
        if not isinstance(status, dict) or type(status.get("uptimeSeconds")) is not int \
                or status["uptimeSeconds"] < 0:
            raise TransientError("missing or invalid service uptime")
        return status

    def verified_status(self) -> dict:
        """Check both sides of the auth boundary, reusing the authenticated status."""
        if not self.config.token:
            raise NotConfigured("console credentials are not configured")
        self._request("GET", "/status", check_unauthorized=True)
        return self.status()

    def screenshot_bytes(self) -> bytes:
        data, ctype = self._request("GET", "/screenshot", raw=True)
        if not data:
            raise HilError("empty screenshot response")
        if "image" not in (ctype or "").lower():
            raise HilError(f"unexpected screenshot content-type: {ctype!r}")
        return data

    def save_screenshot(self, run_dir: Path | None = None, label: str = "screen",
                        force: bool = False,
                        guard_timeout_s: float = 1.5) -> dict:
        if not force:
            # Advisory guard only. It refuses when the receiver positively
            # answers discovery (Sphaira is foreground; a capture returns
            # 0xe0ce). A silent probe is not proof of absence: Sphaira may be
            # idle in acceptall(). That is safe to capture because no TCP
            # session exists, and the old wedge came from a TCP connect+close.
            if isinstance(guard_timeout_s, bool) or \
                    not isinstance(guard_timeout_s, (int, float)):
                raise HilError("guard_timeout_s must be a positive number <= 1.5")
            guard_timeout = float(guard_timeout_s)
            if not (0.0 < guard_timeout <= 1.5) or guard_timeout != guard_timeout:
                raise HilError("guard_timeout_s must be a positive number <= 1.5")
            try:
                host = valid_host(self.config.host or self.config.mdns)
                probe = probe_netloader_udp(host, timeout=guard_timeout)
                if probe.get("status") == "ready":
                    raise HilError(
                        "refusing screenshot while Sphaira's netloader is active "
                        "(known capture hazard); use the discovery probe for state, "
                        "or pass force"
                    )
            except HilError as exc:
                if "refusing" in str(exc):
                    raise
                # A probe failure is not evidence that Sphaira is absent; let the
                # capture path report its own error.
                pass
        run_dir = (run_dir or (RUNS_DIR / new_run_id("shot"))).resolve()
        if not run_dir.is_relative_to(RUNS_DIR.resolve()):
            raise HilError("screenshot directory outside the run tree")
        safe = re.sub(r"[^A-Za-z0-9._-]", "_", str(label or "screen")).strip("._")[:64] or "screen"
        run_dir.mkdir(parents=True, exist_ok=True)
        data = self.screenshot_bytes()
        stamp = datetime.now(timezone.utc).strftime("%H%M%S-%f")
        path = (run_dir / f"{safe}-{stamp}.jpg").resolve()
        if not path.is_relative_to(run_dir):
            raise HilError("screenshot path escaped the run directory")
        path.write_bytes(data)
        record_capture(str(path))
        return {
            "path": str(path),
            "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest().upper(),
            "capturedUtc": utc_now(),
        }

    def tap(self, buttons, duration_ms: int = 100) -> dict:
        payload = {"buttons": validate_buttons(buttons), "durationMs": clamp_duration(duration_ms)}
        return self._request("POST", "/input/tap", json.dumps(payload).encode())

    def sequence(self, taps) -> dict:
        if not isinstance(taps, list) or not taps:
            raise HilError("taps must be a non-empty list")
        if len(taps) > MAX_TAPS_PER_CALL:
            raise HilError(f"at most {MAX_TAPS_PER_CALL} taps per call")
        clean = []
        for t in taps:
            if not isinstance(t, dict):
                raise HilError("each tap must be an object")
            wait = t.get("waitMs", 60)
            try:
                wait = int(wait)
            except (TypeError, ValueError):
                raise HilError("waitMs must be an integer")
            clean.append({
                "buttons": validate_buttons(t.get("buttons")),
                "durationMs": clamp_duration(t.get("durationMs", 100)),
                "waitMs": max(0, min(wait, MAX_STEP_WAIT_MS)),
            })
        # The documented REST surface has one tap endpoint, not a batch one.
        # Drive the sequence client-side so every call uses a documented route.
        results = []
        for item in clean:
            results.append(self.tap(item["buttons"], item["durationMs"]))
            time.sleep(max(0, item["waitMs"]) / 1000.0)
        return {"taps": len(results), "results": results}

    def stick(self, side: str, x: float, y: float, duration_ms: int = 250) -> dict:
        if side not in ("left", "right"):
            raise HilError("side must be 'left' or 'right'")
        for v in (x, y):
            if not isinstance(v, (int, float)) or not -1.0 <= float(v) <= 1.0:
                raise HilError("stick x/y must be numbers in -1..1")
        payload = {"side": side, "x": float(x), "y": float(y),
                   "durationMs": clamp_duration(duration_ms)}
        return self._request("POST", "/input/stick", json.dumps(payload).encode())

    def clear_input(self) -> dict:
        return self._request("POST", "/input/clear", b"{}")

    def detach_controller(self) -> dict:
        """Drop the sys-autopilot HDLS virtual pad so the next input lazily re-attaches it.

        Recovery-only: an HDLS handle rejected with rc 0x1c24ca stays marked attached in
        sys-autopilot 1.6.0, blocking every later /input/* call until detach/reattach.
        """
        return self._request("POST", "/controller/detach", b"{}")

    def restart(self) -> dict:
        """Authenticated sys-autopilot power restart (owner-authorized recovery)."""
        return self._request("POST", "/power/restart", b"{}")

    def list_dir(self, path: str) -> dict:
        norm = check_remote_dir(path)
        return self._request("GET", "/files?path=" + urllib.parse.quote(norm + "/", safe="/"))

    def read_file(self, path: str, offset: int | None = None, max_bytes: int = 65536) -> bytes:
        norm = check_remote_read(path)
        q = "/files?path=" + urllib.parse.quote(norm, safe="/")
        if offset is not None:
            q += f"&offset={int(offset)}"
        data, _ = self._request("GET", q, raw=True)
        # Logs are read from the tail: a static marker near the end of a large
        # file must still be found, and stale head text must not satisfy a check.
        if len(data) > max_bytes:
            data = data[-max_bytes:]
        return data

    def hash_file(self, path: str, expected: str | None = None) -> dict:
        # A hash is metadata, not content. Allow it on any approved write path
        # so an uploaded ROM can be verified without making its bytes readable.
        norm = check_remote_write(path)
        q = "/files/hash?path=" + urllib.parse.quote(norm, safe="/")
        if expected:
            q += "&expected=" + urllib.parse.quote(expected)
        return self._request("GET", q)

    def upload_bytes(self, data: bytes, remote_path: str,
                     expected_sha256: str | None = None) -> dict:
        """Hash once in memory, upload those bytes, then require a matching remote hash."""
        remote = check_remote_write(remote_path)
        size = len(data)
        if size > MAX_UPLOAD_BYTES:
            raise HilError(f"file too large for the harness ({size} bytes)")
        local_hash = hashlib.sha256(data).hexdigest().upper()
        if expected_sha256 and expected_sha256.upper() != local_hash:
            raise HilError(f"artifact hash mismatch: {local_hash} != {expected_sha256.upper()}")
        q = "/files?path=" + urllib.parse.quote(remote, safe="/")
        self._request("PUT", q, data, content_type="application/octet-stream")
        verify = self.hash_file(remote)
        remote_hash = (verify.get("sha256") or verify.get("hash") or "").upper()
        if not remote_hash:
            raise HilError("console did not report a hash; the upload cannot be verified")
        if remote_hash != local_hash:
            raise HilError(f"upload hash mismatch: local {local_hash} remote {remote_hash}")
        return {"remote": remote, "bytes": size, "sha256": local_hash, "verified": True}

    def upload_file(self, local_path: Path, remote_path: str,
                    expected_sha256: str | None = None) -> dict:
        local_path = Path(local_path)
        if not local_path.is_file():
            raise HilError(f"local file missing: {local_path}")
        return self.upload_bytes(local_path.read_bytes(), remote_path, expected_sha256)


# --------------------------------------------------------------------------- image analysis

IMAGE_STATS = Path(__file__).with_name("image_stats.ps1")


def image_stats(path: Path) -> dict:
    """Deterministic pixel statistics via .NET System.Drawing (no Python imaging deps)."""
    proc = subprocess.run(
        ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(IMAGE_STATS),
         "-Path", str(path)],
        capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60,
    )
    if proc.returncode != 0:
        raise HilError(f"image_stats failed: {(proc.stderr or proc.stdout or '').strip()[:400]}")
    if not proc.stdout:
        raise HilError("image_stats produced no output")
    return json.loads(proc.stdout.lstrip("\ufeff"))
