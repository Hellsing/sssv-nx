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


class Recovery:
    """One operation, one deadline, at most one reboot and one HOME press."""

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

    def _tap(self, button: str) -> None:
        self._limit(2)
        self.dirty = True
        self._event(tap=button)
        if self.client.tap([button], 80).get("ok") is not True:
            raise hil.HilError("input not acknowledged")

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
        self._limit(3)
        try:
            # Discovery was already checked or the service has just restarted.
            # A second guard probe would consume the receiver's one-shot reply.
            shot = self.client.save_screenshot(self.folder, label=label, force=True)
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

    def _observe(self, label: str, *, leaving: str = "", attempts: int = 2) -> str:
        """Allow animations and unavailable frames to settle, never repeat a tap."""
        for i in range(attempts):
            if i or leaving:
                self._pause(0.35)
            screen = self._frame(label)
            if screen != leaving and screen not in NO_FRAME and screen != "unknown":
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
                    self._tap("ZR")  # cannot confirm a prompt or launch a HOME tile
                    self.result["unlockDispatchMs"] = self.actions[-1]["ms"] - round(
                        (start - self.started) * 1000)
                    return
            self._pause(max(0, POLL_S - (time.monotonic() - tick)))

    def _restart_http(self) -> None:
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
        self.deadline = min(self.deadline, time.monotonic() + window)
        screen = self._observe("unlock", leaving="boot", attempts=12)
        if via_nxlink:
            self._limit(4)
            digest = self.client.hash_file(REBOOT_REMOTE).get("sha256", "").upper()
            self.result["onCardSha256"] = digest
            if digest != REBOOT_SHA256:
                raise hil.HilError("recovery NRO on-card identity mismatch")
        return screen

    def _unlock(self, screen: str) -> str:
        if screen == "start":
            self._tap("ZR")
            screen = self._observe("unlock", leaving="start", attempts=5)
        if screen == "guard":
            # This prompt specifically requires three identical taps. ZR has
            # no confirm action if the prompt disappears during the sequence.
            for i in range(3):
                if i:
                    self._pause(0.12)
                self._tap("ZR")
            screen = self._observe("unlock", leaving="guard", attempts=7)
        return screen

    def _close(self, screen: str) -> str:
        if screen == "active":
            self._tap("X")
            screen = self._observe("close-dialog", leaving="active", attempts=4)
        if screen in {"dialog", "crash"}:
            self._tap("A")
            screen = self._observe("close-after", leaving=screen, attempts=8)
        return screen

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

    def _navigate(self, screen: str, mode: str, allow_reboot: bool, window: int) -> None:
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
            # One foreground escape, only after two unreadable frames. No
            # blind X/A, no HOME retries and no reboot from an unknown dialog.
            self._tap("HOME")
            screen = self._observe("after-home", leaving=screen, attempts=5)
            if screen in NO_FRAME and mode == "ready" and allow_reboot:
                self._restart_after_stall()
                screen = self._boot(via_nxlink=False, window=window)
        screen = self._close(self._unlock(screen))
        if mode == "close":
            self.result.update(state="closed" if screen == "home" else screen, ok=screen == "home")
            return
        self._launch(screen)

    def _restart_after_stall(self) -> None:
        self._limit(3)
        self._status(self.client.verified_status())
        self.result["fallbackReason"] = "persistent black/unavailable foreground after HOME"

    def _start(self, mode: str, allow_reboot: bool, window: int, post_exit: bool) -> None:
        if mode == "nxlink-reboot":
            screen = self._boot(via_nxlink=True, window=window)
            return self._navigate(screen, "restart", False, window)
        self._limit(3)
        try:
            self._status(self.client.verified_status())
        except hil.TransportError:
            self._pause(POLL_S)
            self._limit(3)
            try:
                self._status(self.client.verified_status())
            except hil.TransportError:
                if mode not in {"ready", "restart"} or not allow_reboot:
                    raise
                screen = self._boot(via_nxlink=True, window=window)
                return self._navigate(screen, "restart", False, window)
        if mode == "restart":
            screen = self._boot(via_nxlink=False, window=window)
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
        self._navigate(screen, mode, allow_reboot, window)

    def run(self, mode: str = "ready", *, allow_reboot: bool = True,
            window: int = 30, post_exit: bool = False) -> dict:
        original_timeout = self.client.timeout
        self.result["method"] = mode
        try:
            self._start(mode, allow_reboot, window, post_exit)
        except (hil.HilError, OSError) as exc:
            self.result.update(ok=False, error=str(exc))
        finally:
            if self.dirty:
                self.client.timeout = 2
                cleared = nxr.cleanup_input(self.client)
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


def recover(client, host: str, allow_reboot: bool = True, *, timeout_s: int = 120,
            run_dir: Path | None = None, post_exit: bool = False) -> dict:
    flow = Recovery(client, timeout_s, run_dir=run_dir)
    if host != flow.host:
        raise hil.HilError("recovery must target the configured console")
    return flow.run(allow_reboot=allow_reboot, post_exit=post_exit)


def restart_http(client, timeout_s: int = 180) -> dict:
    return Recovery(client, timeout_s).run("restart")


def reboot_unlock(client, timeout_s: int = 120, capture_timeout_s: int = 20) -> dict:
    return Recovery(client, timeout_s).run("restart", window=capture_timeout_s)


def restart_via_nxlink(client, host: str, timeout_s: int = 180) -> dict:
    flow = Recovery(client, timeout_s)
    if host != flow.host:
        raise hil.HilError("recovery must target the configured console")
    return flow.run("nxlink-reboot")


def restart_and_launch_sphaira(client, host: str, boot_timeout_s: int = 150,
                               launch_window_s: int = 45) -> dict:
    flow = Recovery(client, boot_timeout_s)
    if host != flow.host:
        raise hil.HilError("recovery must target the configured console")
    return flow.run("restart", window=launch_window_s)


def unlock_console(client, capture_timeout_s: int = 20) -> dict:
    return Recovery(client, capture_timeout_s).run("unlock", allow_reboot=False)


def close_foreground_app(client) -> dict:
    return Recovery(client, 30).run("close", allow_reboot=False)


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
