#!/usr/bin/env python3
"""Autonomous console recovery: wake, restart, and verify.

Owner authorization (2026-12-11): the agent may restart broken services and
reboot the console on its own. The capability stays narrow and auditable:

  * HTTP restart uses the existing authenticated sys-autopilot route
    `POST /power/restart` (present in 1.6.0 source, previously not exposed).
  * If HTTP is wedged but Sphaira's netloader is up, a tiny recovery NRO is
    uploaded over nxlink and calls `spsmShutdown(true)`.
  * If both paths are unavailable, the result is PHYSICAL_ACTION_REQUIRED with
    the exact reason. No blind retries, no boot-config changes.

The module never touches Atmosphere, boot files, clocks or sysmodule contents.
"""

from __future__ import annotations

import json
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402

REBOOT_NRO = hil.REPO_ROOT / "out" / "reboot" / "reboot.nro"
REBOOT_REMOTE = "/switch/sssvnx-hil/reboot.nro"
REBOOT_SHA256 = "F38B14D08056E1E4B64D7488147456BD3CC32256891E4E61EE13278979F0C49F"
WAKE_BUTTONS = ("B",)
LAST_WAKE_PATH = hil.OUT_ROOT / "state" / "last-wake.json"


def _record(result: dict) -> dict:
    LAST_WAKE_PATH.parent.mkdir(parents=True, exist_ok=True)
    result = {"at": hil.utc_now(), **result}
    LAST_WAKE_PATH.write_text(json.dumps(result, indent=2, sort_keys=True), encoding="utf-8")
    return result


def status_ok(client, timeout: float = 10.0) -> bool:
    try:
        client.timeout = timeout
        client.status()
        return True
    except hil.HilError:
        return False


def restart_http(client, timeout_s: int = 180) -> dict:
    """Ask sys-autopilot to reboot, then wait for the service to return."""
    before = None
    try:
        before = client.status().get("uptimeSeconds")
    except hil.HilError:
        pass
    try:
        ack = client.restart()
    except hil.HilError as exc:
        return _record({"ok": False, "method": "http-power-restart",
                        "error": str(exc), "physicalActionRequired": False})
    deadline = time.time() + timeout_s
    last = str(ack)
    saw_down = False
    while time.time() < deadline:
        time.sleep(3.0)
        try:
            st = client.status()
        except hil.HilError as exc:
            saw_down = True
            last = str(exc)
            continue
        uptime = st.get("uptimeSeconds")
        fresh = (uptime is not None and uptime < 120
                 and (before is None or uptime < before))
        if saw_down and fresh:
            return _record({"ok": True, "method": "http-power-restart",
                            "ack": ack, "uptimeSeconds": uptime,
                            "firmware": st.get("firmware"),
                            "atmosphere": st.get("atmosphere")})
        last = f"uptime={uptime} sawDown={saw_down}"
    return _record({"ok": False, "method": "http-power-restart",
                    "ack": ack, "error": f"service did not return in {timeout_s}s: {last}"})


def unlock_console(client, capture_timeout_s: int = 20) -> dict:
    """Press A on the pre-HOME screen, then poll for a capturable HOME frame.

    Up to three presses, each followed by ~3 s of capture polling, so a press
    that lands before the pre-HOME screen is ready does not get lost. A
    successful capture is the evidence that the console reached HOME.
    """
    deadline = time.time() + capture_timeout_s
    presses = 0
    last = ""
    while time.time() < deadline:
        try:
            st = client.status()
        except hil.HilError as exc:
            last = str(exc)
            time.sleep(0.25)
            continue
        if presses < 3:
            try:
                client.tap(["A"], 80)
                presses += 1
            except hil.HilError as exc:
                last = str(exc)
        for _ in range(8):
            try:
                shot = client.save_screenshot(label="unlock", force=True)
                return _record({"ok": True, "method": "unlock",
                                "uptimeSeconds": st.get("uptimeSeconds"),
                                "unlockPresses": presses, "screenshot": shot})
            except hil.HilError as exc:
                last = str(exc)
            time.sleep(0.4)
    return _record({"ok": False, "method": "unlock", "unlockPresses": presses,
                    "error": last, "physicalActionRequired": True})


def keep_alive(client, interval_s: int = 20, duration_s: int = 1800) -> dict:
    """Keep a HOME-idle console awake with capture-checked B taps.

    Only taps B when a capture succeeds (HOME is capturable). If the capture
    fails (foreground app or panel off), it stops instead of injecting into an
    app. Each iteration takes the device lock briefly so a concurrent run is
    not disturbed. This does not change any system sleep setting.
    """
    end = time.time() + duration_s
    taps = 0
    last = ""
    while time.time() < end:
        try:
            with hil.device_lock("keep-alive", wait_seconds=5):
                try:
                    client.screenshot_bytes()
                except hil.HilError as exc:
                    last = str(exc)
                    return _record({"ok": False, "state": "not-home",
                                    "taps": taps, "error": last})
                client.tap(["B"], 60)
                taps += 1
        except hil.HilError as exc:
            last = str(exc)
        time.sleep(max(5, interval_s))
    return _record({"ok": True, "state": "completed", "taps": taps})


def close_foreground_app(client) -> dict:
    """Close the foreground app via HOME -> X -> confirm, with evidence.

    Deliberately invoked (CLI `close-app`) for a hung/black foreground app.
    Captures before/after and refuses to confirm if the X action did not
    produce a non-black dialog frame. Never runs automatically on a generic
    failure: a blind X/A could close a legitimate app.
    """
    steps = []
    try:
        client.clear_input()
        client.tap(["HOME"], 80)
        time.sleep(1.2)
        steps.append("home")
        before = client.save_screenshot(label="close-before", force=True)
        steps.append("capture-before")
        client.tap(["X"], 80)
        time.sleep(1.2)
        dialog = client.save_screenshot(label="close-dialog", force=True)
        stats = hil.image_stats(Path(dialog["path"]))
        steps.append("x")
        if stats.get("distinctColors", 0) <= 1 or stats.get("darkFraction", 1.0) >= 0.995:
            return _record({"ok": False, "state": "no-close-dialog",
                            "steps": steps, "dialog": dialog, "stats": stats})
        client.tap(["A"], 80)
        time.sleep(1.8)
        after = client.save_screenshot(label="close-after", force=True)
        steps.append("confirm")
        return _record({"ok": True, "state": "closed", "steps": steps,
                        "before": before, "dialog": dialog, "after": after,
                        "stats": stats})
    except hil.HilError as exc:
        return _record({"ok": False, "state": "close-failed", "steps": steps,
                        "error": str(exc)})


def reboot_unlock(client, timeout_s: int = 120, capture_timeout_s: int = 20) -> dict:
    """Reboot, wait for a genuinely fresh service, then unlock with tight polls.

    `restart_http` polls every 3 s and can return after the panel has already
    dropped back to sleep. This path ignores the old service instance and only
    unlocks once the post-reboot uptime is lower than the pre-reboot uptime.
    """
    before = None
    try:
        before = client.status().get("uptimeSeconds")
    except hil.HilError:
        pass
    try:
        ack = client.restart()
    except hil.HilError as exc:
        return _record({"ok": False, "method": "reboot-unlock",
                        "error": str(exc), "physicalActionRequired": False})
    deadline = time.time() + timeout_s
    last = str(ack)
    while time.time() < deadline:
        try:
            st = client.status()
        except hil.HilError as exc:
            last = str(exc)
            time.sleep(0.25)
            continue
        uptime = st.get("uptimeSeconds")
        fresh = (uptime is not None and uptime < 120
                 and (before is None or uptime < before))
        if not fresh:
            last = f"stale service uptime={uptime} before={before}"
            time.sleep(0.25)
            continue
        unlocked = unlock_console(client, capture_timeout_s)
        unlocked.update({"method": "reboot-unlock", "ack": ack,
                         "uptimeSeconds": uptime})
        return _record(unlocked)
    return _record({"ok": False, "method": "reboot-unlock", "ack": ack,
                    "error": f"fresh service did not appear in {timeout_s}s: {last}"})


def restart_via_nxlink(client, host: str, timeout_s: int = 180) -> dict:
    """Launch the recovery NRO through Sphaira's netloader, then wait for boot.

    No pre-probe: the bounded nxlink transaction is the readiness test. A
    silent UDP discovery is not proof of absence (one-shot poll semantics).
    """
    if not REBOOT_NRO.is_file():
        return _record({"ok": False, "method": "nxlink-reboot-nro",
                        "error": f"recovery NRO missing: {REBOOT_NRO}"})
    digest = hil.sha256_file(REBOOT_NRO)
    if digest != REBOOT_SHA256:
        return _record({"ok": False, "method": "nxlink-reboot-nro",
                        "localSha256": digest,
                        "error": f"recovery NRO hash mismatch: {digest} != {REBOOT_SHA256}"})
    argv = [nxr.resolve_nxlink(), "-a", host, "-p", REBOOT_REMOTE,
            str(REBOOT_NRO), "--args", "--confirm-reboot=owner-authorized"]
    try:
        proc = subprocess.run(argv, capture_output=True, text=True, timeout=60)
    except subprocess.TimeoutExpired:
        return _record({"ok": False, "method": "nxlink-reboot-nro",
                        "localSha256": digest, "error": "nxlink timed out"})
    if proc.returncode != 0:
        return _record({"ok": False, "method": "nxlink-reboot-nro",
                        "localSha256": digest, "exit": proc.returncode,
                        "output": (proc.stdout + proc.stderr)[-2000:]})
    deadline = time.time() + timeout_s
    last = ""
    saw_down = False
    while time.time() < deadline:
        time.sleep(3.0)
        try:
            st = client.status()
        except hil.HilError as exc:
            saw_down = True
            last = str(exc)
            continue
        uptime = st.get("uptimeSeconds")
        if saw_down and uptime is not None and uptime < 120:
            return _record({"ok": True, "method": "nxlink-reboot-nro",
                            "localSha256": digest, "uptimeSeconds": uptime,
                            "firmware": st.get("firmware"),
                            "atmosphere": st.get("atmosphere")})
        last = f"uptime={uptime} sawDown={saw_down}"
    return _record({"ok": False, "method": "nxlink-reboot-nro",
                    "localSha256": digest,
                    "error": f"console did not return in {timeout_s}s: {last}"})


def restart_and_launch_sphaira(client, host: str, boot_timeout_s: int = 150,
                              launch_window_s: int = 45) -> dict:
    """Restart, then press A in the boot window to start Sphaira (hbmenu replacement).

    Input is injected without a screenshot on purpose: this is the documented
    recovery path for a sleeping/wedged console. Only A/HOME are used.
    """
    try:
        client.timeout = 3
        ack = client.restart()
    except hil.HilError as exc:
        return _record({"ok": False, "method": "restart+launch-sphaira",
                        "error": f"restart request failed: {exc}"})
    # The TCP listener appears before the OS is ready for input. Wait for a real
    # status response, then press A promptly so the app holds the console awake.
    deadline = time.time() + boot_timeout_s
    ready = False
    while time.time() < deadline:
        try:
            client.status()
            ready = True
            break
        except hil.HilError:
            time.sleep(1.0)
    if not ready:
        return _record({"ok": False, "method": "restart+launch-sphaira",
                        "ack": ack, "error": "HTTP status did not return"})
    deadline = time.time() + launch_window_s
    attempts = 0
    while time.time() < deadline:
        attempts += 1
        try:
            client.tap(["A"], 80)
            client.clear_input()
        except hil.HilError:
            pass
        time.sleep(0.6)
        if nxr.probe_netloader(host)["ready"]:
            return _record({"ok": True, "method": "restart+launch-sphaira",
                            "ack": ack, "attempts": attempts,
                            "netloader": True})
        time.sleep(0.6)
    return _record({"ok": False, "method": "restart+launch-sphaira",
                    "ack": ack, "attempts": attempts,
                    "error": "netloader did not appear after boot input window"})


def wake_display(client) -> dict:
    """Try to wake the panel with a benign button, then HOME. Never a run action."""
    attempts = []
    for button in WAKE_BUTTONS:
        try:
            client.tap([button], 100)
            client.clear_input()
            attempts.append({"button": button, "ok": True})
        except hil.HilError as exc:
            attempts.append({"button": button, "ok": False, "error": str(exc)})
        time.sleep(2.0)
        try:
            shot = client.save_screenshot(label="wake-check")
            stats = hil.image_stats(Path(shot["path"]))
            if stats.get("distinctColors", 0) > 1 and stats.get("darkFraction", 1.0) < 0.98:
                return _record({"ok": True, "method": "wake-buttons",
                                "attempts": attempts, "screenshot": shot,
                                "stats": stats})
            attempts.append({"button": button, "capture": "black frame",
                             "stats": stats})
        except hil.HilError as exc:
            attempts.append({"button": button, "captureError": str(exc)})
    return _record({"ok": False, "method": "wake-buttons", "attempts": attempts,
                    "error": "display did not produce a capture"})


def recover(client, host: str, allow_reboot: bool = True) -> dict:
    """Best-effort: healthy -> return; HTTP wedged -> nxlink reboot; else reboot."""
    try:
        client.timeout = 8
        st = client.status()
        try:
            shot = client.save_screenshot(label="recover-check")
            return _record({"ok": True, "state": "healthy", "screenshot": shot,
                            "uptimeSeconds": st.get("uptimeSeconds")})
        except hil.HilError as exc:
            if "refusing screenshot while" in str(exc):
                # The refusal is itself positive evidence: the discovery probe
                # answered, so Sphaira's receiver is armed. Never re-probe; the
                # second UDP probe is guaranteed silent.
                return _record({"ok": True, "state": "netloader-ready",
                                "detail": "screenshot refused because the netloader is active",
                                "uptimeSeconds": st.get("uptimeSeconds")})
            if "0xe0ce" in str(exc):
                woke = wake_display(client)
                if woke.get("ok"):
                    return _record({"ok": True, "state": "woke-display",
                                    "wake": woke})
                if not allow_reboot:
                    return _record({"ok": False, "state": "display-off",
                                    "wake": woke,
                                    "physicalActionRequired": True})
                reboot = restart_http(client)
                return _record({"ok": bool(reboot.get("ok")),
                                "state": "restarting-after-display-off",
                                "reboot": reboot})
            return _record({"ok": False, "state": "http-error", "error": str(exc)})
    except hil.HilError as http_exc:
        if nxr.probe_netloader(host)["ready"]:
            reboot = restart_via_nxlink(client, host)
            return _record({"ok": bool(reboot.get("ok")),
                            "state": "http-wedged-netloader-up",
                            "reboot": reboot})
        return _record({"ok": False, "state": "unreachable",
                        "error": str(http_exc),
                        "physicalActionRequired": True,
                        "action": "wake the console with a physical button; "
                                  "netloader and HTTP are both down"})
