"""Owner-authorized, bounded Switch recovery. Caller holds hil.device_lock.

The authenticated service clock identifies a reboot. A positive NXLink reply
ends navigation immediately. Only the remaining UI transitions (not exported
by B01) use local screenshots. Never replay a restart on a lost HTTP reply.
"""

from __future__ import annotations

import json
import subprocess
import time
from pathlib import Path

import hil_switch as hil
import nxlink_runner as nxr
from hil_screen import classify

REBOOT_NRO = hil.REPO_ROOT / "out" / "reboot" / "reboot.nro"
REBOOT_REMOTE = "/switch/sssvnx-hil/reboot.nro"
REBOOT_SHA256 = "F38B14D08056E1E4B64D7488147456BD3CC32256891E4E61EE13278979F0C49F"
LAST_WAKE_PATH = hil.OUT_ROOT / "state" / "last-wake.json"
POLL_S = 0.25
NO_FRAME = {"black", "unavailable"}
HOME = {"home", "active"}
# HTTP is unavailable while Horizon boots and while Wi-Fi reconnects. Wait
# for the service before treating the console as unreachable; keep enough of
# the operation deadline to unlock and prepare Sphaira afterwards.
SERVICE_WAIT_S = 120.0
SERVICE_RESERVE_S = 20.0
FALLBACK_BOOT_RESERVE_S = 100.0
BOOT_SETTLE_UPTIME_S = 120
CAPTURE_TIMEOUT_S = 5.0


class Recovery:
    """One operation, one deadline. Automatic modes never restart (D-79);
    only an explicitly owner-authorized manual restart mode may reboot."""

    def __init__(self, client, timeout_s: int, *, run_dir: Path | None = None):
        if type(timeout_s) is not int or not 1 <= timeout_s <= 600:
            raise hil.HilError("recovery timeout must be 1..600 seconds")
        self.client = client
        self.host = hil.valid_host(client.config.host or client.config.mdns)
        self.started = time.monotonic()
        self.deadline = self.started + timeout_s
        self.folder = run_dir or hil.RUNS_DIR / hil.new_run_id("recovery")
        self.actions = []
        self.result = {
            "runId": self.folder.name, "at": hil.utc_now(), "ok": False,
            "ready": False, "canTransfer": False, "physicalActionRequired": False,
            "state": "checking-service", "steps": self.actions,
            "resultPath": str(self.folder / ("restore.json" if run_dir else "result.json")),
        }
        self.dirty = False
        self.boot_settling = False
        self.owner_authorized = False
        self.input_warm = False

    def _remaining(self) -> float:
        remaining = self.deadline - time.monotonic()
        if remaining <= 0:
            raise hil.HilError("recovery deadline reached")
        return remaining

    def _pause(self, seconds: float) -> None:
        time.sleep(min(seconds, self._remaining()))

    def _limit(self, seconds: float) -> None:
        self.client.timeout = min(seconds, self._remaining())

    def _event(self, **data) -> None:
        self.actions.append({"ms": round((time.monotonic() - self.started) * 1000), **data})

    def _reset_input_device(self) -> bool:
        """Bounded recovery for a dropped/stale HDLS virtual pad (rc 0x1c24ca)."""
        detach = getattr(self.client, "detach_controller", None)
        if not callable(detach):
            return False
        self._limit(2)
        try:
            response = detach()
        except hil.TransportError as exc:
            self._event(inputResetTransportError=type(exc).__name__)
            return False
        if isinstance(response, dict) and response.get("ok") is True:
            self._event(inputReset="detached")
            self.input_warm = False
            return True
        self._event(inputResetRejected=True)
        return False

    def _warm_input(self) -> None:
        """Attach the HDLS virtual pad and let HID register it before a tap.

        Every cleanup now detaches the virtual pad so sys-autopilot 1.6.0
        cannot keep a stale cached handle. A button report sent immediately
        after that cold attach can be lost (observed with the sess-29 HOME
        escape), so attach with a neutral zero-duration stick state and settle
        before the first tap in this recovery operation.
        """
        if self.input_warm:
            return
        self.input_warm = True
        stick = getattr(self.client, "stick", None)
        if not callable(stick):
            return
        reset_used = False
        while True:
            self._limit(2)
            try:
                response = stick("left", 0.0, 0.0, 0)
                break
            except hil.TransportError as exc:
                if not reset_used and hil.is_hdls_invalid_error(exc):
                    reset_used = True
                    self.input_warm = False
                    if self._reset_input_device():
                        self.input_warm = True
                        continue
                return
        if isinstance(response, dict) and response.get("ok") is True:
            self.dirty = True
            self._event(inputWarm="neutral-stick")
            self._pause(1.0)

    def _tap(self, button: str) -> bool:
        self._warm_input()
        reset_used = False
        while True:
            self._limit(2)
            self.dirty = True
            self._event(tap=button)
            try:
                response = self.client.tap([button], 80)
            except hil.TransportError as exc:
                self._event(tapTransportError=type(exc).__name__)
                # rc 0x1c24ca is returned by hid when the HDLS virtual pad is
                # stale/dropped; the failed state update never delivered the
                # button, so one detach + lazy re-attach is safe. Generic
                # transport errors may already have delivered the POST and are
                # never blindly replayed.
                if not reset_used and hil.is_hdls_invalid_error(exc):
                    reset_used = True
                    if self._reset_input_device():
                        continue
                return False
            if response.get("ok") is not True:
                raise hil.HilError("input not acknowledged")
            return True

    def _status(self, status: dict) -> None:
        self.result.update({key: status.get(key) for key in (
            "version", "firmware", "atmosphere", "uptimeSeconds", "batteryPercent", "charging"
        )})
        self.result["authEnforced"] = True

    def _probe(self, timeout: float = 0.6) -> bool:
        probe = nxr.probe_netloader(self.host, timeout=min(timeout, self._remaining()))
        self.result["probe"] = probe
        self._event(discovery=probe["status"])
        if probe["ready"]:
            self.result.update(state="netloader-ready", ok=True, ready=True, canTransfer=True,
                               alreadyReady=not self.dirty)
            return True
        if probe["status"] != "silent":
            raise hil.HilError(f"discovery unavailable: {probe['status']}")
        return False

    def _frame(self, label: str) -> str:
        self._limit(CAPTURE_TIMEOUT_S)
        try:
            # Discovery was already checked or the service has just restarted.
            # A second guard probe would consume the receiver's one-shot reply.
            shot = self.client.save_screenshot(self.folder, label=label, force=True)
        except hil.TransportError as exc:
            # Boot and Wi-Fi transitions reset connections; the next frame or
            # status poll retries within the bounded deadline.
            self._event(screen="unavailable", transportError=type(exc).__name__)
            self.result["lastTransportError"] = type(exc).__name__
            return "unavailable"
        except hil.HilError as exc:
            if "0xe0ce" not in str(exc):
                raise
            self._event(screen="unavailable")
            return "unavailable"
        screen = classify(shot)
        self._event(screen=screen, path=shot["path"])
        if label == "post-exit" and screen in HOME:
            self.result["postExitScreenshot"] = shot
        self.result["screenshot"] = shot
        return screen

    def _observe(self, label: str, *, leaving: str = "", attempts: int | None = None,
                 timeout_s: float | None = None) -> str:
        """Allow animations and unavailable frames to settle, never repeat a tap.

        Without timeout_s, stop after `attempts` frames (default 2). With
        timeout_s, keep observing until the screen is actionable or the bounded
        window expires (used after a reboot while the HOME menu loads); at
        least one frame is attempted whenever the deadline still allows it.
        """
        if attempts is None and timeout_s is None:
            attempts = 2
        screen = "unavailable"
        limit = None
        if timeout_s is not None:
            limit = min(self.deadline, time.monotonic() + max(0.0, timeout_s))
        i = 0
        while True:
            if i or leaving:
                if limit is not None:
                    left = limit - time.monotonic()
                    if left <= 0:
                        if i == 0 and time.monotonic() < self.deadline:
                            pass  # still allow one frame if the deadline permits
                        else:
                            break
                    else:
                        self._pause(min(0.35, left))
                else:
                    self._pause(0.35)
            if limit is not None and i > 0 and time.monotonic() >= limit:
                break
            if time.monotonic() >= self.deadline:
                break
            screen = self._frame(label)
            i += 1
            if screen != leaving and screen not in NO_FRAME and screen != "unknown":
                break
            if limit is not None:
                if time.monotonic() >= limit:
                    break
            elif attempts is not None and i >= attempts:
                break
        self.result["screen"] = screen
        return screen

    def _wait_boot(self, previous: int | None, start: float) -> None:
        self.result.update(state="waiting-for-new-boot", authEnforced=False)
        polls = 0
        offline = previous is None
        while True:
            tick = time.monotonic()
            self._limit(0.6)
            polls += 1
            try:
                # The last request is the authenticated /status. No extra
                # round trip, discovery, disk write or capture before unlock.
                status = self.client.verified_status()
            except hil.TransportError:
                offline = True
            else:
                uptime = status["uptimeSeconds"]
                # A very young old instance may return with a *higher* uptime.
                # Its new boot must then fall strictly inside the observed gap,
                # allowing for /status reporting whole seconds.
                reset = previous is not None and uptime < previous
                during_gap = offline and uptime + 1 < tick - start
                if uptime < 60 and (reset or during_gap):
                    self._status(status)
                    self.result.update(bootPolls=polls, state="unlocking")
                    dispatch_ms = round((time.monotonic() - self.started) * 1000)
                    self.result["unlockTapAccepted"] = self._tap("ZR")
                    self.result["unlockDispatchMs"] = dispatch_ms - round(
                        (start - self.started) * 1000)
                    return
            self._pause(max(0, POLL_S - (time.monotonic() - tick)))

    def _require_restart_authorization(self) -> None:
        if self.owner_authorized is not True:
            raise hil.HilError(
                "restart requires fresh explicit owner authorization (D-79)")

    def _restart_http(self) -> None:
        self._require_restart_authorization()
        previous = self.result["uptimeSeconds"]
        self.result.update(method="http-power-restart", previousUptimeSeconds=previous)
        self._limit(2)
        start = time.monotonic()
        try:
            if self.client.restart().get("ok") is not True:
                raise hil.HilError("restart was rejected")
            self.result["acknowledged"] = True
        except hil.TransportError:
            self.result["acknowledged"] = False
        self._wait_boot(previous, start)

    def _restart_nro(self) -> None:
        """Last resort when HTTP is down. The native send tests even silent receivers."""
        self._require_restart_authorization()
        local, digest = nxr.artifact_identity(REBOOT_NRO, REBOOT_SHA256)
        remote = nxr.validate_nxlink_destination(REBOOT_REMOTE)
        self.result.update(method="nxlink-reboot-nro", deployment_method="nxlink",
                           fallbackReason="HTTP transport unavailable", localSha256=digest)
        argv = [nxr.resolve_nxlink(), "-a", self.host, "-p", remote, local,
                "--args", "--confirm-reboot=owner-authorized"]
        start = time.monotonic()
        try:
            sent = subprocess.run(argv, capture_output=True, text=True,
                                  timeout=min(20, self._remaining()))
        except subprocess.TimeoutExpired as exc:
            raise hil.HilError("nxlink recovery timed out") from exc
        if sent.returncode:
            category = nxr.classify_failure(netloader_ready=False, output=sent.stdout + sent.stderr,
                                            exit_code=sent.returncode, timed_out=False, marker_seen=False)
            self.result.update(state="recovery-transfer-failed", failureCategory=category)
            if category == "connect_failed":
                self.result.update(physicalActionRequired=True,
                                   action="Check console power and LAN; both control paths failed.")
            raise hil.HilError(f"recovery NRO: {category}")
        self._wait_boot(None, start)

    def _boot(self, *, via_nxlink: bool, window: int) -> str:
        if via_nxlink:
            self._restart_nro()
        else:
            self._restart_http()
        if via_nxlink:
            # The service is already answering here; verify the on-card
            # recovery artifact before spending the UI observation window.
            digest = ""
            for attempt in range(3):
                try:
                    self._limit(4)
                    digest = self.client.hash_file(REBOOT_REMOTE).get("sha256", "").upper()
                    break
                except hil.TransportError:
                    if attempt == 2:
                        raise
                    self._pause(0.35)
            self.result["onCardSha256"] = digest
            if digest != REBOOT_SHA256:
                raise hil.HilError("recovery NRO on-card identity mismatch")
        self.deadline = min(self.deadline, time.monotonic() + window)
        screen = self._observe("unlock", leaving="boot", timeout_s=window)
        return screen

    def _unlock(self, screen: str) -> str:
        if screen == "start":
            # Verified Entrance Screen: the UI explicitly requires A. ZR or
            # other buttons are not guaranteed to advance it.
            self._tap("A")
            screen = self._observe("unlock", leaving="start", attempts=8,
                                   timeout_s=10)
        if screen == "guard":
            # This prompt specifically requires three identical taps. ZR has
            # no confirm action if the prompt disappears during the sequence.
            failed = False
            for i in range(3):
                if i:
                    self._pause(0.12)
                if not self._tap("ZR"):
                    failed = True
                    break
            screen = self._observe("unlock", leaving="guard", attempts=7,
                                   timeout_s=10 if failed else None)
        return screen

    def _close(self, screen: str) -> str:
        if screen == "active":
            self._tap("X")
            screen = self._observe("close-dialog", leaving="active", attempts=4)
        if screen in {"dialog", "crash"}:
            self._tap("A")
            screen = self._observe("close-after", leaving=screen, attempts=8)
        return screen

    def _close_sssv(self) -> None:
        """Opt-in close only. No fallback from an unidentified or unreadable frame."""
        screen = self._unlock(self._frame("before"))
        if screen == "unknown":
            # Exact live JPEG fingerprints of frozen game frames, computed
            # locally by save_screenshot. Session 30/31 produced the first;
            # Session 34 (m04a-frame562-20261216-s34, CmdType61 fix) produced
            # the second; Session 43 (nxlink-20261217-s43-gameplay-r2 timed out
            # in the Smashing Start intro cutscene) produced the third; Session
            # 45 (nxlink-20261217-s45-render-diag-r1 diagnostic run stalled in
            # the same intro cutscene with added diagnostics) produced the
            # fourth. Both captures must match the SAME fingerprint.
            rendered_frames = {
                (28153, "A7AC8D8F5830B553CBAAF662D345B357A4733A410DBDDD6F3120D360897E7161"),
                (25812, "CA1AAA94B3ED3B714899659203E1D74776E8E2030F2910DCB8B9FEBA15130D41"),
                (27974, "2E988765589B24CE6264AFF730BDD7A24AF1BC1B07F4D782C8BF758BEF87CA01"),
                (28063, "1C07DF9D6D04CD935D73C7464E188BA1A91700DAB9DC9B925F3EA58A889A32CB"),
            }

            def frame_key(shot: dict):
                if not shot.get("path"):
                    return None
                return (shot.get("bytes"), shot.get("sha256"))

            first = self.result.get("screenshot") or {}
            first_key = frame_key(first)
            if first_key not in rendered_frames:
                self.result.update(state="screen-unverified", screen=screen, ok=False)
                return
            first_at = time.monotonic()
            if self.deadline - first_at < 0.5:
                self.result.update(
                    state="screen-unverified", screen=screen, ok=False,
                    error="recovery deadline reached before confirmation capture")
                return
            self._pause(0.5)
            while time.monotonic() - first_at < 0.5:
                left = self.deadline - time.monotonic()
                if left <= 0:
                    break
                self._pause(min(0.5 - (time.monotonic() - first_at), left))
            if time.monotonic() - first_at < 0.5:
                self.result.update(
                    state="screen-unverified", screen=screen, ok=False,
                    error="recovery deadline reached before confirmation capture")
                return
            confirm = self._frame("sssv-confirm")
            second = self.result.get("screenshot") or {}
            if (confirm != "unknown" or frame_key(second) != first_key
                    or first["path"] == second["path"]):
                self.result.update(state="screen-unverified", screen=confirm, ok=False)
                return
            self._event(screen="sssv-rendered", sha256=second["sha256"],
                        captures=[first["path"], second["path"]])
            # Observe the outcome even if the response was lost. Never loop
            # back through the normal unreadable-frame HOME escape.
            self._tap("HOME")
            screen = self._observe("after-home", leaving="unknown", attempts=6)
            screen = self._close(screen)
        elif screen == "sphaira":
            # Retain the normal verified non-restarting close path for a
            # recognized Sphaira foreground after the one-shot probe was silent.
            self._tap("HOME")
            screen = self._observe("close-before", leaving="sphaira", attempts=5)
            screen = self._close(self._unlock(screen))
        else:
            screen = self._close(screen)
        self.result.update(screen=screen, state="closed" if screen == "home" else screen,
                           ok=screen == "home")

    def _launch(self, screen: str) -> None:
        if screen == "home":
            self._tap("A")
            until = min(self.deadline, time.monotonic() + 8)
            while time.monotonic() < until:
                self._pause(0.35)
                if self._probe():
                    return
            screen = self._observe("after-launch")
        if screen == "sphaira":
            # Only the next bounded native send can confirm acceptall().
            self.result.update(state="sphaira-visible", ok=True, canTransfer=True)
            return
        self.result["state"] = "screen-unverified"
        raise hil.HilError(f"cannot establish receiver from {screen}")

    def _navigate(self, screen: str, mode: str, window: int) -> None:
        if mode == "keep-alive":
            if screen not in HOME:
                raise hil.HilError("keep-alive stopped outside HOME")
            self._tap("B")
            self.result.update(state="home", ok=True)
            return
        if mode == "unlock":
            screen = self._unlock(screen)
            self.result.update(state=screen, ok=screen in HOME or screen == "sphaira")
            return
        if mode == "close" and screen == "sphaira":
            self._tap("HOME")
            screen = self._observe("close-before", leaving="sphaira", attempts=5)
        elif mode != "restart" and screen in NO_FRAME:
            if mode == "ready" and self.boot_settling:
                # The HTTP service can answer before qlaunch has drawn the
                # Entrance Screen. Wait for the UI instead of treating that
                # as a stalled application and pressing HOME/restarting.
                screen = self._observe(
                    "boot-settle", leaving=screen,
                    timeout_s=min(20.0, max(0.0, self.deadline - time.monotonic())))
                self.boot_settling = False
            if screen in NO_FRAME:
                # One foreground escape, only after unreadable frames. No
                # blind X/A, no HOME retries and no restart from unreadable
                # frames under the owner's D-79 no-restart directive.
                self._tap("HOME")
                screen = self._observe("after-home", leaving=screen, attempts=5,
                                       timeout_s=5)
                if screen in NO_FRAME:
                    self.result.update(
                        state="screen-unverified", ok=False, ready=False,
                        canTransfer=False, physicalActionRequired=False)
                    raise hil.HilError(
                        "cannot establish foreground from unreadable frames (restart prohibited)")
        screen = self._close(self._unlock(screen))
        if mode != "restart" and screen in NO_FRAME:
            # Waking to the Entrance Screen and confirming it can resume a
            # still-hung black foreground NRO. One bounded foreground escape
            # is allowed; unreadable frames never authorize a restart.
            self._tap("HOME")
            screen = self._observe("after-unlock-home", leaving=screen, attempts=5,
                                   timeout_s=5)
            if screen in NO_FRAME:
                self.result.update(
                    state="screen-unverified", ok=False, ready=False,
                    canTransfer=False, physicalActionRequired=False)
                raise hil.HilError(
                    "cannot establish foreground from unreadable frames (restart prohibited)")
            screen = self._close(screen)
        if mode == "close":
            self.result.update(state="closed" if screen == "home" else screen, ok=screen == "home")
            return
        self._launch(screen)

    def _start(self, mode: str, window: int, post_exit: bool) -> None:
        if mode == "nxlink-reboot":
            screen = self._boot(via_nxlink=True, window=window)
            return self._navigate(screen, "restart", window)
        # A console that was just powered on may be sitting on the Entrance
        # Screen before Wi-Fi has finished reconnecting. Wait for the
        # authenticated service instead of immediately trying a fallback.
        # When a restart is allowed, reserve enough budget for the nxlink
        # fallback and its boot/unlock window instead of consuming it here.
        total = max(0.0, self.deadline - self.started)
        reserve = min(SERVICE_RESERVE_S, max(0.0, total * 0.25))
        if self.owner_authorized and mode == "restart":
            reserve = max(reserve, min(FALLBACK_BOOT_RESERVE_S, max(0.0, total * 0.75)))
        wait_until = min(self.deadline, time.monotonic() + min(
            SERVICE_WAIT_S,
            max(0.0, self.deadline - time.monotonic() - reserve)))
        status = None
        last_transport: hil.TransportError | None = None
        while True:
            self._limit(3)
            try:
                status = self.client.verified_status()
                break
            except hil.TransportError as exc:
                last_transport = exc
            if time.monotonic() >= wait_until:
                break
            self._pause(min(0.5, max(0.0, wait_until - time.monotonic())))
        if status is None:
            if mode == "restart" and self.owner_authorized:
                screen = self._boot(via_nxlink=True, window=window)
                return self._navigate(screen, "restart", window)
            raise last_transport or hil.HilError("console service did not become reachable")
        self._status(status)
        uptime = status.get("uptimeSeconds")
        self.boot_settling = type(uptime) is int and uptime < BOOT_SETTLE_UPTIME_S
        if mode == "restart":
            screen = self._boot(via_nxlink=False, window=window)
        elif mode == "close-sssv":
            if self._probe():
                # Do not disturb a live receiver or mark it as a verified close.
                self.result.update(ok=False, canTransfer=False)
                return
            return self._close_sssv()
        elif self._probe():
            if mode == "close":
                self.result.update(ok=False, ready=False, canTransfer=False)
                self._tap("HOME")
                screen = self._observe("close-before", leaving="sphaira", attempts=5)
                screen = self._close(screen)
                self.result.update(state=screen, ok=screen == "home")
            return
        else:
            screen = self._observe("post-exit" if post_exit else "before")
        self._navigate(screen, mode, window)

    def run(self, mode: str = "ready", *, allow_reboot: bool = False,
            owner_authorized: bool = False, window: int = 30,
            post_exit: bool = False) -> dict:
        if mode in ("restart", "nxlink-reboot") and owner_authorized is not True:
            raise hil.HilError(
                "restart requires fresh explicit owner authorization (D-79)")
        self.owner_authorized = bool(
            owner_authorized and mode in ("restart", "nxlink-reboot"))
        original_timeout = self.client.timeout
        self.result["method"] = mode
        self.result["restartAuthorized"] = self.owner_authorized
        if mode not in ("restart", "nxlink-reboot") and allow_reboot:
            self.result["restartSuppressed"] = True
        try:
            self._start(mode, window, post_exit)
        except (hil.HilError, OSError) as exc:
            self.result.update(ok=False, error=str(exc))
        finally:
            if self.dirty:
                self.client.timeout = 2
                cleared = nxr.cleanup_input(self.client, timeout_s=2.0)
                self.result["inputCleared"] = cleared
                if not cleared:
                    self.result.update(ok=False, ready=False, canTransfer=False, cleanupError="input clear failed")
            self.client.timeout = original_timeout
        self.result["elapsedMs"] = round((time.monotonic() - self.started) * 1000)
        self.folder.mkdir(parents=True, exist_ok=True)
        LAST_WAKE_PATH.parent.mkdir(parents=True, exist_ok=True)
        text = json.dumps(self.result, indent=2, sort_keys=True)
        Path(self.result["resultPath"]).write_text(text, encoding="utf-8")
        LAST_WAKE_PATH.write_text(text, encoding="utf-8")
        return self.result


def recover(client, host: str, allow_reboot: bool = False, *, timeout_s: int = 180,
            run_dir: Path | None = None, post_exit: bool = False) -> dict:
    """Automatic/non-restarting recovery. Never calls the restart backends."""
    flow = Recovery(client, timeout_s, run_dir=run_dir)
    if host != flow.host:
        raise hil.HilError("recovery must target the configured console")
    return flow.run(allow_reboot=allow_reboot, owner_authorized=False,
                    post_exit=post_exit)


def _require_owner(owner_authorized: bool) -> None:
    if owner_authorized is not True:
        raise hil.HilError(
            "restart requires fresh explicit owner authorization (D-79)")


def restart_http(client, timeout_s: int = 180, *, owner_authorized: bool = False) -> dict:
    _require_owner(owner_authorized)
    return Recovery(client, timeout_s).run("restart", allow_reboot=True,
                                          owner_authorized=True)


def reboot_unlock(client, timeout_s: int = 120, capture_timeout_s: int = 20,
                  *, owner_authorized: bool = False) -> dict:
    _require_owner(owner_authorized)
    return Recovery(client, timeout_s).run("restart", window=capture_timeout_s,
                                          allow_reboot=True, owner_authorized=True)


def restart_via_nxlink(client, host: str, timeout_s: int = 180,
                       *, owner_authorized: bool = False) -> dict:
    _require_owner(owner_authorized)
    flow = Recovery(client, timeout_s)
    if host != flow.host:
        raise hil.HilError("recovery must target the configured console")
    return flow.run("nxlink-reboot", owner_authorized=True)


def restart_and_launch_sphaira(client, host: str, boot_timeout_s: int = 150,
                               launch_window_s: int = 45,
                               *, owner_authorized: bool = False) -> dict:
    _require_owner(owner_authorized)
    flow = Recovery(client, boot_timeout_s)
    if host != flow.host:
        raise hil.HilError("recovery must target the configured console")
    return flow.run("restart", window=launch_window_s, allow_reboot=True,
                    owner_authorized=True)


def unlock_console(client, capture_timeout_s: int = 20) -> dict:
    return Recovery(client, capture_timeout_s).run("unlock", allow_reboot=False)


def close_foreground_app(client, *, sssv_frame: bool = False) -> dict:
    mode = "close-sssv" if sssv_frame is True else "close"
    return Recovery(client, 30).run(mode, allow_reboot=False)


def keep_alive(client, interval_s: int = 20, duration_s: int = 1800) -> dict:
    if not 5 <= interval_s <= 60 or not 1 <= duration_s <= 1800:
        raise hil.HilError("keep-alive interval must be 5..60s and duration 1..1800s")
    end = time.monotonic() + duration_s
    taps = 0
    while time.monotonic() < end:
        with hil.device_lock("keep-alive", wait_seconds=0):
            result = Recovery(client, 10).run("keep-alive", allow_reboot=False)
        if result["state"] != "home" or not result["ok"]:
            return {**result, "taps": taps}
        taps += 1
        time.sleep(max(0, min(interval_s, end - time.monotonic())))
    return {"ok": True, "state": "completed", "taps": taps}
