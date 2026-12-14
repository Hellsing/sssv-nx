"""Console-free scenarios. A second A on the wrong screen can launch a real app."""

import json
import tempfile
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from unittest.mock import Mock, patch

import hil_switch as hil
import mcp_switch_server as mcp
import nxlink_runner as nxr
import recovery as rec
import switch_hil as cli


class Clock:
    now = 0.0

    def monotonic(self):
        return self.now

    time = monotonic

    def sleep(self, seconds):
        self.now += seconds


class Console:
    """Finite observations, with the last state repeated until the deadline."""

    def __init__(self, clock):
        self.clock = clock
        self.config = hil.HilConfig(host="127.0.0.1")
        self.timeout = 15
        self.uptimes = [500, 501, None, 6]
        self.screens = ["home"]
        self.keys = []
        self.reads = []
        self.restarts = 0
        self.cleared = 0
        self.captures = 0
        self.checked = 0

    def status(self):
        value = self.uptimes.pop(0) if len(self.uptimes) > 1 else self.uptimes[0]
        self.reads.append((value, self.clock.now, self.timeout))
        if value is None:
            raise hil.TransportError("disconnected")
        return {"uptimeSeconds": value, "version": "1.6.0", "ssid": "private"}

    def verified_status(self):
        self.checked += 1
        return self.status()

    def restart(self):
        self.restarts += 1
        return {"ok": True}

    def tap(self, buttons, duration_ms):
        self.keys.append((buttons[0], self.clock.now))
        return {"ok": True}

    def clear_input(self):
        self.cleared += 1
        return {"ok": True}

    def save_screenshot(self, *args, **kwargs):
        self.captures += 1
        screen = self.screens.pop(0) if len(self.screens) > 1 else self.screens[0]
        if screen == "unavailable":
            raise hil.HilError("capture: 0xe0ce")
        return {"path": screen}

    @property
    def buttons(self):
        return [key for key, _ in self.keys]


class RecoveryScenarios(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        self.client = Console(self.clock)
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        for module in (rec, nxr):
            self.enterContext(patch.object(module, "time", self.clock))
        self.enterContext(patch.multiple(hil, RUNS_DIR=self.root / "runs",
                                        LOCK_PATH=self.root / "device.lock",
                                        LAST_CAPTURE_PATH=self.root / "capture.json",
                                        load_config=lambda: self.client.config))
        self.enterContext(patch.object(rec, "LAST_WAKE_PATH", self.root / "wake.json"))
        self.enterContext(patch.object(rec, "classify", lambda shot: shot["path"], create=True))
        self.enterContext(patch.object(hil, "image_stats", return_value={"distinctColors": 42,
                                                                       "darkFraction": 0.1}))
        self.probe = self.enterContext(patch.object(nxr, "probe_netloader"))
        self.probe.return_value = {"ready": False, "status": "silent"}
        self.ready = {"ready": True, "status": "ready"}
        self.host = self.client.config.host

    def test_plain_restart_ignores_old_service_and_unlocks_on_first_new_response(self):
        self.probe.return_value = self.ready
        result = rec.restart_http(self.client, 30)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["ZR", "A"])  # unlock cannot confirm a dialog
        self.assertEqual([r[0] for r in self.client.reads], [500, 501, None, 6])
        self.assertLessEqual(max(r[2] for r in self.client.reads[1:]), 1.0)
        self.assertLessEqual(self.client.keys[0][1] - self.client.reads[-1][1], 0.25)
        self.assertLessEqual(self.client.keys[0][1], 0.75)
        self.assertEqual(self.client.timeout, 15)
        self.assertEqual(self.client.restarts, 1)
        self.assertEqual(self.client.cleared, 1)
        self.assertNotIn("private", json.dumps(result))

    def test_lost_restart_ack_never_resends_and_does_not_miss_boot(self):
        self.probe.return_value = self.ready
        self.client.restart = Mock(side_effect=hil.TransportError("reset during POST"))
        result = rec.reboot_unlock(self.client, 30)
        self.assertTrue(result["ok"])
        self.client.restart.assert_called_once()
        self.assertEqual(self.client.buttons, ["ZR", "A"])

    def test_stale_service_after_transient_disconnect_does_not_authorize_a(self):
        self.client.uptimes = [15, None, 16, 17, 18, 19, 20]
        result = rec.reboot_unlock(self.client, 2)
        self.assertFalse(result["ok"])
        self.assertFalse(self.client.keys)
        self.assertLessEqual(self.clock.now, 2.01)
        self.assertEqual(self.client.restarts, 1)

    def test_reboot_handles_previous_young_service_and_real_boot_gap(self):
        self.probe.return_value = self.ready
        self.client.uptimes = [2] + [None] * 40 + [4]
        self.assertTrue(rec.restart_http(self.client, 30)["ok"])
        self.assertEqual(self.client.buttons, ["ZR", "A"])

    def test_boot_transition_is_observed_before_sending_another_a(self):
        self.probe.return_value = self.ready
        self.client.screens = ["black", "unavailable", "guard", "home"]
        result = rec.reboot_unlock(self.client, 30)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["ZR"] * 4 + ["A"])
        self.assertEqual(self.client.captures, 4)
        self.assertEqual(self.client.cleared, 1)

    def test_verified_receiver_is_terminal_without_capture_or_navigation(self):
        self.probe.return_value = self.ready
        result = rec.recover(self.client, self.host)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.captures, 0)
        self.assertEqual(self.client.buttons, [])
        self.probe.assert_called_once()

    def test_silent_one_shot_with_sphaira_foreground_permits_transaction_only(self):
        self.client.screens = ["sphaira"]
        result = nxr.ensure_netloader(self.client, self.host)
        self.assertFalse(result["ready"])
        self.assertTrue(result["canTransfer"])
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.restarts, 0)
        self.probe.assert_called_once()

    def test_idle_home_gets_only_one_launch_tap(self):
        self.probe.side_effect = [self.probe.return_value, self.ready]
        self.assertTrue(nxr.restore_netloader(self.client, self.host)["ready"])
        self.assertEqual(self.client.buttons, ["A"])
        self.assertEqual(self.client.cleared, 1)

    def test_only_a_verified_sphaira_close_dialog_can_be_confirmed(self):
        self.client.screens = ["active", "unknown"]
        result = nxr.ensure_netloader(self.client, self.host)
        self.assertFalse(result["ready"])
        self.assertEqual(self.client.buttons, ["X"])
        self.assertEqual(self.client.cleared, 1)

    def test_active_title_is_closed_verified_then_launched_once(self):
        self.client.screens = ["active", "dialog", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = nxr.ensure_netloader(self.client, self.host)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["X", "A", "A"])
        self.assertEqual(self.client.captures, 4)

    def test_unknown_screen_is_not_home_or_consent_to_restart(self):
        self.client.screens = ["unknown"]
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.assertFalse(result["physicalActionRequired"])
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.restarts, 0)

    def test_close_when_already_idle_is_a_no_op(self):
        self.assertTrue(rec.close_foreground_app(self.client)["ok"])
        self.assertEqual(self.client.buttons, [])

    def test_only_dismiss_identified_software_error_once(self):
        self.client.screens = ["crash", "crash", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        self.assertTrue(rec.recover(self.client, self.host)["ready"])
        self.assertEqual(self.client.buttons, ["A", "A"])

    def test_close_dialog_that_stays_on_screen_is_not_confirmed_twice(self):
        self.client.screens = ["active", "dialog"]
        self.assertFalse(rec.close_foreground_app(self.client)["ok"])
        self.assertEqual(self.client.buttons, ["X", "A"])

    def test_unlock_is_idempotent_and_does_not_launch_home_tile(self):
        self.assertTrue(rec.unlock_console(self.client)["ok"])
        self.assertEqual(self.client.buttons, [])

    def test_no_reboot_also_applies_to_a_black_display(self):
        self.client.screens = ["black"]
        result = rec.recover(self.client, self.host, allow_reboot=False)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.restarts, 0)
        self.assertNotIn("A", self.client.buttons)

    def test_keepalive_never_injects_into_an_unknown_app(self):
        self.client.screens = ["home", "unknown"]
        self.client.screenshot_bytes = Mock(return_value=b"capturable")
        result = rec.keep_alive(self.client, interval_s=5, duration_s=12)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.buttons, ["B"])
        self.assertEqual(self.client.cleared, 1)
        self.assertFalse(hil.LOCK_PATH.exists())

    def test_transient_capture_miss_is_not_proof_of_sleep(self):
        self.client.screens = ["unavailable", "sphaira"]
        result = rec.recover(self.client, self.host)
        self.assertTrue(result["canTransfer"])
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.restarts, 0)

    def test_no_reboot_includes_the_nxlink_fallback(self):
        self.client.uptimes = [None]
        self.probe.return_value = self.ready
        with patch.object(rec.subprocess, "run", return_value=Mock(
                returncode=1, stdout="", stderr="refused")) as send:
            result = rec.recover(self.client, self.host, allow_reboot=False)
        self.assertFalse(result["ok"])
        send.assert_not_called()
        self.assertFalse(result["physicalActionRequired"])

    def test_auth_failure_is_not_a_transport_failure(self):
        self.client.verified_status = Mock(side_effect=hil.HilError("authentication rejected"))
        self.probe.return_value = self.ready
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.probe.assert_not_called()
        self.assertFalse(self.client.keys)
        self.assertFalse(result["physicalActionRequired"])

    def test_reboot_nro_needs_a_matching_hash_and_a_provable_new_boot(self):
        nro = self.root / "reboot.nro"
        nro.write_bytes(b"fixture")
        self.client.uptimes = [None, None, 100, *([None] * 20), 3]
        self.client.hash_file = Mock(return_value={"sha256": hil.sha256_file(nro)})
        with patch.object(rec, "REBOOT_NRO", nro), patch.object(nxr, "resolve_nxlink",
                return_value="nxlink"), patch.object(rec.subprocess, "run",
                return_value=Mock(returncode=0, stdout="", stderr="")) as send:
            self.assertFalse(rec.restart_via_nxlink(self.client, self.host)["ok"])
            send.assert_not_called()
            self.probe.return_value = self.ready
            with patch.object(rec, "REBOOT_SHA256", hil.sha256_file(nro)):
                self.assertTrue(rec.recover(self.client, self.host)["ready"])
        send.assert_called_once()
        self.assertIn(rec.REBOOT_REMOTE, send.call_args.args[0])
        self.assertEqual(self.client.buttons, ["ZR", "A"])
        self.assertEqual(self.client.reads[-1][0], 3)
        self.client.hash_file.assert_called_once()

    def test_one_transient_http_error_is_not_a_reason_to_reboot(self):
        self.client.uptimes = [None, 65]
        self.probe.return_value = self.ready
        with patch.object(rec.subprocess, "run") as send:
            self.assertTrue(rec.recover(self.client, self.host)["ready"])
        send.assert_not_called()
        self.assertEqual(self.client.restarts, 0)

    def test_failing_tap_still_clears_and_restores_timeout(self):
        self.client.tap = Mock(side_effect=hil.HilError("tap failed"))
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.cleared, 1)
        self.assertEqual(self.client.timeout, 15)

    def test_failed_cleanup_cannot_report_success(self):
        self.client.clear_input = Mock(side_effect=hil.HilError("clear failed"))
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.assertFalse(result["inputCleared"])

    def test_mcp_and_cli_both_offer_the_same_one_call_ready_flow(self):
        self.probe.return_value = self.ready
        with patch.object(hil, "SwitchClient", return_value=self.client):
            reply = mcp.HANDLERS["switch_ready"]({})
            with redirect_stdout(StringIO()) as output:
                self.assertEqual(cli.main(["ready"]), 0)
        for result in (json.loads(reply["content"][0]["text"]), json.loads(output.getvalue())):
            self.assertTrue(result["authEnforced"])
            self.assertTrue(result["ready"])
            self.assertEqual(result["state"], "netloader-ready")
            self.assertTrue(Path(result["resultPath"]).is_file())
        self.assertFalse(hil.LOCK_PATH.exists())

    def test_invalid_confirmation_never_restarts(self):
        with patch.object(mcp, "_client", return_value=self.client):
            self.assertTrue(mcp.tool_reboot({"confirm": "false"})["isError"])
        self.assertEqual(self.client.restarts, 0)

    def run_probe(self, log, *, hang=False, **kwargs):
        nro = self.root / "probe.nro"
        nro.write_bytes(b"synthetic")
        self.client.hash_file = Mock(return_value={"sha256": hil.sha256_file(nro)})

        def launch(argv, stdout, **options):
            stdout.write(log.encode())
            stdout.flush()
            proc = Mock(pid=42, returncode=0, poll=Mock(return_value=None if hang else 0))
            proc.terminate.side_effect = lambda: setattr(proc.poll, "return_value", 1)
            return proc

        with patch.object(nxr.subprocess, "Popen", launch):
            return nxr.run_nxlink(
                self.client, local_nro=nro, run_id="probe", nxlink_exe="nxlink",
                remote_path="/switch/sssvnx-hil/probe.nro", timeout_s=10, **kwargs,
            )

    def test_run_reuses_post_exit_frame_and_persists_restore_in_same_result(self):
        self.client.screens = ["active", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = self.run_probe("Sending probe, 9 bytes\nRUN_ID=probe\nRESULT: PASS\nAPP_EXIT=clean\n")
        recorded = json.loads(Path(result["resultPath"]).read_text())
        self.assertEqual(result["verdict"], "PASS")
        self.assertTrue(recorded["netloaderRestored"]["ready"])
        self.assertEqual(self.client.buttons, ["X", "A", "A"])
        self.assertEqual(self.client.captures, 3)
        self.assertEqual(self.probe.call_count, 2)  # once after exit, once after launch

    def test_receiver_reply_after_exit_avoids_any_screen_processing(self):
        self.probe.return_value = self.ready
        result = self.run_probe("Sending probe, 9 bytes\nRUN_ID=probe\nRESULT: PASS\nAPP_EXIT=clean\n")
        self.assertTrue(result["netloaderRestored"]["ready"])
        self.assertEqual(self.client.captures, 0)
        self.assertFalse(self.client.keys)
        self.probe.assert_called_once()

    def test_longer_marker_does_not_enable_input_or_success(self):
        result = self.run_probe("Sending probe, 9 bytes\nRUN_ID=probe-2\nRESULT: PASS\nAPP_EXIT=clean\n",
                                hang=True, post_capture=False, input_plan=[{"tap": ["B"]}])
        self.assertFalse(self.client.keys)
        self.assertFalse(next(c["passed"] for c in result["checks"] if c["name"] == "run_marker_seen"))

    def test_incomplete_upload_is_not_foreground_evidence(self):
        result = self.run_probe("Sending probe, 9 bytes\n", hang=True)
        self.assertEqual(result["verdict"], "FAIL")
        self.assertFalse(self.client.captures)
        self.assertFalse(self.client.keys)
        self.client.hash_file.assert_not_called()

    def test_failed_connection_does_not_inject_or_try_to_close_a_title(self):
        self.client.screens = ["unavailable"]
        result = self.run_probe("Connection to 127.0.0.1 failed\n")
        self.assertEqual(result["failureCategory"], "connect_failed")
        self.assertFalse(self.client.keys)
        self.assertFalse(self.client.captures)
        self.client.hash_file.assert_not_called()

    def test_timeout_after_confirmed_upload_recovers_without_relaunching_probe(self):
        self.client.screens = ["unavailable", "unavailable", "active", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = self.run_probe("Sending probe, 9 bytes\nstarting server\nserver active ...\n",
                                hang=True)
        self.assertEqual(result["verdict"], "FAIL")
        self.assertEqual(result["failureCategory"], "timeout")
        self.assertTrue(result["netloaderRestored"]["ready"])
        self.assertEqual(self.client.buttons, ["HOME", "X", "A", "A"])
        self.assertFalse(result.get("postExitScreenshot"))

    def test_silent_after_ensure_is_not_a_second_preflight_gate(self):
        self.client.screens = ["sphaira"]
        result = self.run_probe("Sending probe, 9 bytes\nRUN_ID=probe\nRESULT: PASS\nAPP_EXIT=clean\n",
                                ensure=True, wait_ready_s=5, post_capture=False)
        self.assertEqual(result["verdict"], "PASS")
        self.assertEqual(self.client.buttons, [])
        self.assertFalse(result["ensureNetloader"]["ready"])
        self.assertTrue(result["ensureNetloader"]["canTransfer"])


class ScreenScenarios(unittest.TestCase):
    def test_black_frame_and_unrelated_bright_dialog_never_authorize_navigation(self):
        from PIL import Image, ImageDraw
        from hil_screen import classify

        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "screen.jpg"
            frame = Image.new("RGB", (1280, 720))
            frame.save(path)
            self.assertEqual(classify({"path": path}), "black")
            drawing = ImageDraw.Draw(frame)
            drawing.rectangle((255, 190, 1024, 530), fill="gray")
            drawing.rectangle((638, 456, 1028, 534), outline="cyan", width=5)
            frame.save(path)
            self.assertEqual(classify({"path": path}), "unknown")
