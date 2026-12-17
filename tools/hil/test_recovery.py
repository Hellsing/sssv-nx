"""Console-free scenarios. A second A on the wrong screen can launch a real app."""

import inspect
import json
import tempfile
import unittest
import urllib.error
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from unittest.mock import Mock, patch

import hil_switch as hil
import mcp_switch_server as mcp
import nxlink_runner as nxr
import recovery as rec
import switch_hil as cli


class NativeDiagReadPolicyTest(unittest.TestCase):
    def test_native_diag_log_readable_and_rom_save_remain_denied(self):
        path = "/switch/sssv-game/native-diag.log"
        self.assertEqual(hil.check_remote_read(path), path)
        with self.assertRaises(hil.HilError):
            hil.check_remote_write(path)
        for denied in (
            "/switch/sssv-game/rom.z64",
            "/switch/sssv-game/ROM.Z64",
            "/switch/sssv-game/saves/sssv.n64.us.1.0.bin",
            "/switch/sssv-game/SAVES/SSSV.N64.US.1.0.BIN",
            "/switch/sssv-game",
        ):
            with self.assertRaises(hil.HilError):
                hil.check_remote_read(denied)
        for denied_dir in ("/switch/sssv-game", "/switch/sssv-game/"):
            with self.assertRaises(hil.HilError):
                hil.check_remote_dir(denied_dir)
        for variant in (
            "/switch/sssv-game/NATIVE-DIAG.LOG",
            "/switch/sssv-game/Native-Diag.log",
            "/switch/sssv-game/native-diag.log.",
            "/switch/sssv-game/native-diag.log ",
            "/switch/sssv-game/saves/SSSV.N64.US.1.0.BIN",
        ):
            with self.assertRaises(hil.HilError):
                hil.check_remote_write(variant)
        # The former game root is no longer allowed for reads or writes.
        for legacy in (
            "/switch/sssvnx-game/native-diag.log",
            "/switch/sssvnx-game/rom.z64",
            "/switch/sssvnx-game/saves/sssv.n64.us.1.0.bin",
        ):
            with self.assertRaises(hil.HilError):
                hil.check_remote_read(legacy)
            with self.assertRaises(hil.HilError):
                hil.check_remote_write(legacy)
        with self.assertRaises(hil.HilError):
            hil.check_remote_write("/switch/sssvnx-game/sssv-nx.nro")


class BootDiagReadPolicyTest(unittest.TestCase):
    def test_exact_boot_log_readable_and_neighbor_files_denied(self):
        approved = (
            "/switch/sssv-game/native-diag.log",
            "/switch/sssv-game/native-boot.log",
            "/switch/sssv-game/native-snapshot.log",
        )
        for path in approved:
            self.assertEqual(hil.check_remote_read(path), path)
        denied_reads = (
            "/switch/sssv-game/native-boot.log.bak",
            "/switch/sssv-game/native-boot.log.old",
            "/switch/sssv-game/native-diag.log.bak",
            "/switch/sssv-game/native-snapshot.log.bak",
            "/switch/sssv-game/native-boot",
            "/switch/sssv-game/rom.z64",
            "/switch/sssv-game/ROM.Z64",
            "/switch/sssv-game/saves/sssv.n64.us.1.0.bin",
            "/switch/sssv-game/SAVES/SSSV.N64.US.1.0.BIN",
        )
        for path in denied_reads:
            with self.assertRaises(hil.HilError):
                hil.check_remote_read(path)
        for directory in ("/switch/sssv-game/", "/switch/sssv-game"):
            with self.assertRaises(hil.HilError):
                hil.check_remote_dir(directory)
        for path in (
            "/switch/sssv-game/../sssv-game/native-boot.log",
            "/switch/sssv-game/native-boot.log/../native-diag.log",
            "/switch/sssv-game\\native-boot.log",
            "/switch/sssv-game/native-boot.log\x00.txt",
            "/switch/sssvnx-hil/rom.z64.",
            "/switch/sssvnx-hil/rom.z64 ",
            "/switch/sssvnx-perf/game.Z64 ",
            "/switch/sssv-game/saves./sssv.n64.us.1.0.bin",
            "/switch/sssv-game/default.sav",
            "/switch/sssv-game/DEFAULT.SAV",
        ):
            with self.assertRaises(hil.HilError):
                hil.check_remote_read(path)

    def test_both_diagnostic_logs_write_denied_including_fat_variants(self):
        variants = []
        for name in ("native-diag.log", "native-boot.log", "native-snapshot.log"):
            variants.extend((
                f"/switch/sssv-game/{name}",
                f"/switch/sssv-game/{name.upper()}",
                f"/switch/sssv-game/Native-{name.split('-', 1)[1]}",
                f"/switch/sssv-game/{name}.",
                f"/switch/sssv-game/{name} ",
                f"/switch/sssv-game/{name}.. ",
            ))
        for variant in variants:
            with self.assertRaises(hil.HilError):
                hil.check_remote_write(variant)
        for path in (
            "/switch/sssv-game/../sssv-game/native-boot.log",
            "/switch/sssv-game\\native-boot.log",
            "/switch/sssv-game/saves./sssv.n64.us.1.0.bin",
            "/switch/sssv-game/saves /sssv.n64.us.1.0.bin",
            "/switch/sssv-game/SAVES./SSSV.N64.US.1.0.BIN",
            "/switch/sssv-game/saves/unrelated/sssv.n64.us.1.0.bin",
            "/switch/sssv-game/default.sav",
            "/switch/sssv-game/DEFAULT.SAV.",
            "/switch/sssv-game/sssv-nx-other.nro",
            "/switch/sssv-game/sssvnx-native.nro",
            "/switch/sssv-game/README.TXT",
        ):
            with self.assertRaises(hil.HilError):
                hil.check_remote_write(path)
        self.assertEqual(
            hil.check_remote_write(
                "/switch/sssv-game/saves/m04-isolated/sssv.n64.us.1.0.bin"),
            "/switch/sssv-game/saves/m04-isolated/sssv.n64.us.1.0.bin")
        self.assertEqual(
            hil.check_remote_write("/switch/sssv-game/sssv-nx.nro"),
            "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(
            hil.check_remote_write("/switch/sssv-game/rom.z64"),
            "/switch/sssv-game/rom.z64")
        # The game NRO alias still names the same canonical file on FAT, while
        # any other game-folder NRO name is rejected above.
        self.assertEqual(
            hil.check_remote_write("/switch/sssv-game/SSSV-NX.NRO"),
            "/switch/sssv-game/SSSV-NX.NRO")


class NxlinkDurationPolicyTest(unittest.TestCase):
    def test_seconds_validation_rejects_bypass_forms_and_out_of_range(self):
        for good in ("--seconds=60 --stall-seconds=30",
                     "--seconds=240",
                     "--seconds=600 --run-id=r1"):
            self.assertEqual(nxr.validate_nxlink_args(good), good)
        for bad in (
            "--seconds=0", "--seconds=00", "--seconds=+0", "--seconds=-0",
            "--seconds=0abc", "--seconds=-1", "--seconds=59", "--seconds=601",
            "--seconds=+240", "--seconds=240x", "--seconds=0x10",
            "--seconds=", "--seconds", "--seconds=240 --seconds=00",
            " " * 256,
        ):
            with self.assertRaises(nxr.NxlinkError) as caught:
                nxr.validate_nxlink_args(bad)
            self.assertEqual(caught.exception.category, "invalid_args")

    def test_game_launch_grammar_is_shared_and_strict(self):
        run_id = "probe"
        self.assertEqual(
            nxr.validate_game_launch_args(
                "--seconds=120 --stall-seconds=30", run_id),
            "--seconds=120 --stall-seconds=30 --run-id=probe")
        self.assertEqual(
            nxr.validate_game_launch_args(
                "--seconds=120 --run-id=probe", run_id),
            "--seconds=120 --run-id=probe")
        self.assertEqual(
            nxr.validate_game_launch_args("", run_id, require_bounded=False),
            "--run-id=probe")
        self.assertEqual(
            nxr.validate_game_launch_args("--run-id=probe", run_id,
                                          require_bounded=False),
            "--run-id=probe")
        bad_bounded = [
            "", "--seconds=59", "--seconds=601", "--seconds=120 --seconds=120",
            "--seconds=120 --stall-seconds=1",
            "--seconds=120 --stall-seconds=3601",
            "--seconds=120 --stall-seconds=30 --stall-seconds=30",
            "--seconds=120 --unknown", "--seconds=120 --platform-checkpoint",
            "--seconds=120 --rom=sdmc:/switch/sssv-game/rom.z64",
            "--seconds=120 --assets=sdmc:/switch/sssv-game/data",
            "--seconds=120 --run-id=other",
            "--seconds=120 --run-id=probe --run-id=probe",
            "--seconds=120 --run-id=probe TOKEN",
        ]
        for bad in bad_bounded:
            with self.subTest(bad=bad[:64]):
                with self.assertRaises(nxr.NxlinkError):
                    nxr.validate_game_launch_args(bad, run_id)
        bad_normal = [
            "--seconds=120", "--stall-seconds=30", "--run-id=other",
            "--run-id=", "--rom=x", "--unknown", "--run-id=probe --run-id=probe",
        ]
        for bad in bad_normal:
            with self.subTest(normal_bad=bad):
                with self.assertRaises(nxr.NxlinkError):
                    nxr.validate_game_launch_args(bad, run_id,
                                                  require_bounded=False)
        suffix = len(" --run-id=probe")
        at_limit = "--seconds=120" + " " * (
            nxr.SSSV_MAX_SERIALIZED_ARGS - len("--seconds=120") - suffix)
        self.assertEqual(len(nxr.validate_game_launch_args(at_limit, run_id)),
                         nxr.SSSV_MAX_SERIALIZED_ARGS)
        with self.assertRaises(nxr.NxlinkError):
            nxr.validate_game_launch_args(at_limit + " ", run_id)
        normal_suffix = len(" --run-id=probe")
        normal_limit = " " * (
            nxr.SSSV_MAX_SERIALIZED_ARGS - normal_suffix)
        self.assertEqual(
            len(nxr.validate_game_launch_args(normal_limit, run_id,
                                              require_bounded=False)),
            nxr.SSSV_MAX_SERIALIZED_ARGS)
        with self.assertRaises(nxr.NxlinkError):
            nxr.validate_game_launch_args(normal_limit + " ", run_id,
                                          require_bounded=False)


class DiagnosticEvidenceCaptureTest(unittest.TestCase):
    def test_malformed_partial_evidence_is_preserved_byte_exact(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        run = root / "run-1"
        run.mkdir()
        payload = b"SSSV-BOOT-DIAG v1\nBUILD=b\nRUN=r\n#0 PARTIAL no newline"
        client = Mock()
        client.read_file.return_value = payload
        res = nxr.capture_diagnostic_file(
            client, run, "/switch/sssv-game/native-boot.log", max_bytes=65536)
        self.assertTrue(res["retrieved"])
        self.assertEqual(res["bytes"], len(payload))
        self.assertEqual(hil.sha256_file(run / "native-boot.log"),
                         res["sha256"])
        self.assertEqual((run / "native-boot.log").read_bytes(), payload)
        client.read_file.assert_called_once_with(
            "/switch/sssv-game/native-boot.log", max_bytes=65536)

    def test_missing_evidence_after_timeout_does_not_overwrite_previous_file(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        run = root / "run-1"
        run.mkdir()
        existing = run / "native-boot.log"
        existing.write_bytes(b"previous evidence")
        client = Mock()
        client.read_file.side_effect = hil.HilError(
            "HTTP 404 from /files: {\"error\":\"no such file or directory\"}")
        res = nxr.capture_diagnostic_file(
            client, run, "/switch/sssv-game/native-boot.log")
        self.assertFalse(res["retrieved"])
        self.assertIn("HTTP 404", res["error"])
        self.assertEqual(existing.read_bytes(), b"previous evidence")

    def test_capture_helper_rejects_unapproved_paths_before_reading(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        client = Mock()
        with self.assertRaises(nxr.NxlinkError):
            nxr.capture_diagnostic_file(
                client, root / "run", "/config/sys-autopilot/config.ini")
        with self.assertRaises(nxr.NxlinkError):
            nxr.capture_diagnostic_file(
                client, root / "run", "/switch/sssv-game/rom.z64")
        client.read_file.assert_not_called()

    def test_stale_run_identity_rejected_for_diagnostic_trace(self):
        text = ("SSSV-BOOT-DIAG v1\nBUILD=bootdiag-1\nRUN=run-new\n"
                "#0 APPINIT_ENTER value=0 extra=0 tick=1\n")
        self.assertTrue(nxr.trace_identity_matches(text, "bootdiag-1", "run-new"))
        snap = ("SSSV-SNAP v1\nBUILD=snapdiag-1\nRUN=run-new\n"
                "SNAP tick=1 gen=1 pres=0 sched_ok=0 sched_fail=0 hold_ms=0 stalled=0 stopped=0\n")
        self.assertTrue(nxr.trace_identity_matches(snap, "snapdiag-1", "run-new"))
        self.assertFalse(nxr.trace_identity_matches(snap, "snapdiag-1", "run-old"))
        self.assertFalse(nxr.trace_identity_matches(text, "bootdiag-2", "run-new"))
        self.assertFalse(nxr.trace_identity_matches(text, "bootdiag-1", "run-old"))
        self.assertFalse(nxr.trace_identity_matches(
            "RUN=run-new-extra\nBUILD=bootdiag-1\n", "bootdiag-1", "run-new"))
        self.assertFalse(nxr.trace_identity_matches("", "bootdiag-1", "run-new"))
        self.assertFalse(nxr.trace_identity_matches(text, "", ""))
        duplicate = ("SSSV-BOOT-DIAG v1\nBUILD=bootdiag-1\nRUN=run-old\n"
                     "BUILD=bootdiag-1\nRUN=run-new\n")
        self.assertFalse(nxr.trace_identity_matches(duplicate, "bootdiag-1", "run-new"))
        wrong_schema = "BUILD=bootdiag-1\nRUN=run-new\n"
        self.assertFalse(nxr.trace_identity_matches(wrong_schema, "bootdiag-1", "run-new"))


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
        self.tap_transport_failures = 0
        self.clear_transport_failures = 0
        self.tap_hdls_failures = 0
        self.clear_hdls_failures = 0
        self.controller_detach_calls = 0
        self.controller_detach_failures = 0
        self.sticks = []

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

    def stick(self, side, x, y, duration_ms):
        self.sticks.append((side, x, y, duration_ms, self.clock.now))
        return {"ok": True}

    def tap(self, buttons, duration_ms):
        if self.tap_hdls_failures:
            self.tap_hdls_failures -= 1
            raise hil.TransientError(
                'HTTP 500 from /input/tap: {"error":"input failed","rc":"0x1c24ca"}')
        self.keys.append((buttons[0], self.clock.now))
        if self.tap_transport_failures:
            self.tap_transport_failures -= 1
            raise hil.TransportError("console connection failed: RemoteDisconnected")
        return {"ok": True}

    def clear_input(self):
        self.cleared += 1
        if self.clear_hdls_failures:
            self.clear_hdls_failures -= 1
            raise hil.TransientError(
                'HTTP 500 from /input/clear: {"error":"input failed","rc":"0x1c24ca"}')
        if self.clear_transport_failures:
            self.clear_transport_failures -= 1
            raise hil.TransportError("console connection failed: RemoteDisconnected")
        return {"ok": True}

    def detach_controller(self):
        self.controller_detach_calls += 1
        if self.controller_detach_failures:
            self.controller_detach_failures -= 1
            raise hil.TransientError(
                'HTTP 500 from /controller/detach: {"error":"input failed","rc":"0x1c24ca"}')
        return {"ok": True}

    def save_screenshot(self, *args, **kwargs):
        self.captures += 1
        screen = self.screens.pop(0) if len(self.screens) > 1 else self.screens[0]
        if screen == "unavailable":
            raise hil.HilError("capture: 0xe0ce")
        if screen == "reset":
            raise hil.TransportError("console connection failed: RemoteDisconnected")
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
        result = rec.restart_http(self.client, 30, owner_authorized=True)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["ZR", "A"])  # unlock cannot confirm a dialog
        self.assertEqual([r[0] for r in self.client.reads], [500, 501, None, 6])
        self.assertLessEqual(max(r[2] for r in self.client.reads[1:]), 1.0)
        # First tap follows the bounded 1.0 s cold-attach neutral warm-up.
        self.assertLessEqual(self.client.keys[0][1] - self.client.reads[-1][1], 1.25)
        self.assertLessEqual(self.client.keys[0][1], 1.75)
        self.assertEqual(self.client.timeout, 15)
        self.assertEqual(self.client.restarts, 1)
        self.assertEqual(self.client.cleared, 1)
        self.assertNotIn("private", json.dumps(result))

    def test_lost_restart_ack_never_resends_and_does_not_miss_boot(self):
        self.probe.return_value = self.ready
        self.client.restart = Mock(side_effect=hil.TransportError("reset during POST"))
        result = rec.reboot_unlock(self.client, 30, owner_authorized=True)
        self.assertTrue(result["ok"])
        self.client.restart.assert_called_once()
        self.assertEqual(self.client.buttons, ["ZR", "A"])

    def test_stale_service_after_transient_disconnect_does_not_authorize_a(self):
        self.client.uptimes = [15, None, 16, 17, 18, 19, 20]
        result = rec.reboot_unlock(self.client, 2, owner_authorized=True)
        self.assertFalse(result["ok"])
        self.assertFalse(self.client.keys)
        self.assertLessEqual(self.clock.now, 2.01)
        self.assertEqual(self.client.restarts, 1)

    def test_reboot_handles_previous_young_service_and_real_boot_gap(self):
        self.probe.return_value = self.ready
        self.client.uptimes = [2] + [None] * 40 + [4]
        self.assertTrue(rec.restart_http(self.client, 30, owner_authorized=True)["ok"])
        self.assertEqual(self.client.buttons, ["ZR", "A"])

    def test_boot_transition_is_observed_before_sending_another_a(self):
        self.probe.return_value = self.ready
        self.client.screens = ["black", "unavailable", "guard", "home"]
        result = rec.reboot_unlock(self.client, 30, owner_authorized=True)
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

    def test_first_tap_pre_attaches_controller_with_neutral_stick_and_settles(self):
        # After cleanup detach, a cold HDLS attach can drop the first button
        # report (observed with the 80 ms HOME escape in session 29). Attach
        # with a neutral stick state and settle before the first tap.
        self.client.screens = ["active", "dialog", "home"]
        result = rec.close_foreground_app(self.client)
        self.assertTrue(result["ok"])
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["X", "A"])
        self.assertEqual(len(self.client.sticks), 1)
        side, x, y, duration, at = self.client.sticks[0]
        self.assertEqual((side, x, y, duration), ("left", 0.0, 0.0, 0))
        self.assertGreaterEqual(self.client.keys[0][1] - at, 1.0)

    def test_unknown_screen_is_not_home_or_consent_to_restart(self):
        self.client.screens = ["unknown"]
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.assertFalse(result["physicalActionRequired"])
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.restarts, 0)

    def _rendered_frames(self, *screens):
        # Mock only the local capture metadata. No screenshot is distributed.
        self.client.screens = list(screens)
        capture = self.client.save_screenshot

        def shot(*args, **kwargs):
            result = capture(*args, **kwargs)
            kind = result["path"]
            if kind not in {"sssv", "sssv-s34", "sssv-s43", "sssv-s45", "wrong-size",
                            "wrong-hash", "same-path"}:
                return result
            index = 1 if kind == "same-path" else self.client.captures
            if kind == "sssv-s34":
                size = 25812
                digest = "CA1AAA94B3ED3B714899659203E1D74776E8E2030F2910DCB8B9FEBA15130D41"
            elif kind == "sssv-s43":
                size = 27974
                digest = "2E988765589B24CE6264AFF730BDD7A24AF1BC1B07F4D782C8BF758BEF87CA01"
            elif kind == "sssv-s45":
                size = 28063
                digest = "1C07DF9D6D04CD935D73C7464E188BA1A91700DAB9DC9B925F3EA58A889A32CB"
            else:
                size = 28152 if kind == "wrong-size" else 28153
                digest = "0" * 64 if kind == "wrong-hash" else \
                    "A7AC8D8F5830B553CBAAF662D345B357A4733A410DBDDD6F3120D360897E7161"
            return {"path": f"capture-{index}.jpg", "bytes": size,
                    "sha256": digest}

        self.client.save_screenshot = shot
        rec.classify = lambda item: ("unknown" if item["path"].startswith("capture-")
                                     else item["path"])

    def test_sssv_close_cli_two_matches_then_verified_dialog(self):
        self._rendered_frames("sssv", "sssv", "active", "dialog", "home")
        with patch.object(hil, "SwitchClient", return_value=self.client), redirect_stdout(StringIO()) as out:
            self.assertEqual(cli.main(["close-app", "--sssv-frame"]), 0)
        result = json.loads(out.getvalue())
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["HOME", "X", "A"])
        self.assertEqual(self.client.captures, 5)
        self.assertEqual(self.client.checked, 1)
        self.assertTrue(result["inputCleared"])
        self.assertFalse(result["restartAuthorized"])
        self.assertEqual(self.client.restarts, 0)
        self.assertFalse(hil.LOCK_PATH.exists())
        self.probe.assert_called_once()

    def test_sssv_close_accepts_session34_rendered_frame(self):
        self._rendered_frames("sssv-s34", "sssv-s34", "home")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_accepts_session43_frozen_cutscene_frame(self):
        self._rendered_frames("sssv-s43", "sssv-s43", "home")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_accepts_session45_frozen_frame(self):
        self._rendered_frames("sssv-s45", "sssv-s45", "home")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_rejects_mixed_rendered_fingerprints(self):
        self._rendered_frames("sssv", "sssv-s34")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertFalse(result["ok"])
        self.assertEqual(result["state"], "screen-unverified")
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_is_opt_in(self):
        self._rendered_frames("sssv")
        self.assertFalse(rec.close_foreground_app(self.client)["ok"])
        self.assertFalse(rec.recover(self.client, self.host)["ok"])
        self.assertEqual(self.client.buttons, [])

    def test_sssv_close_refuses_missing_or_changed_evidence(self):
        self._rendered_frames("sssv")
        for frames in (["unknown"], ["wrong-size"], ["wrong-hash"], ["same-path"],
                       ["sssv", "wrong-size"], ["sssv", "wrong-hash"], ["sssv", "unknown"],
                       ["sssv", "dialog"], ["sssv", "unavailable"], ["sssv", "reset"],
                       ["sssv", "black"], ["black"], ["unavailable"], ["reset"]):
            with self.subTest(frames=frames):
                self.client.screens = list(frames)
                result = rec.close_foreground_app(self.client, sssv_frame=True)
                self.assertFalse(result["ok"])
                self.assertEqual(self.client.buttons, [])
                self.assertEqual(self.client.sticks, [])
                self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_does_not_repeat_home_after_lost_reply(self):
        self._rendered_frames("sssv")
        self.client.tap_transport_failures = 1
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertFalse(result["ok"])
        self.assertTrue(result["inputCleared"])
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_refuses_unknown_dialog(self):
        self._rendered_frames("sssv", "sssv", "active", "unknown")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.buttons, ["HOME", "X"])
        self.assertTrue(result["inputCleared"])

    def test_sssv_close_no_button_after_home_unreadable(self):
        self._rendered_frames("sssv", "sssv", "unavailable")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertTrue(result["inputCleared"])

    def test_sssv_close_no_second_confirmation(self):
        self._rendered_frames("sssv", "sssv", "active", "dialog")
        self.assertFalse(rec.close_foreground_app(self.client, sssv_frame=True)["ok"])
        self.assertEqual(self.client.buttons, ["HOME", "X", "A"])

    def test_sssv_close_receiver_and_home_need_no_input(self):
        self.assertTrue(rec.close_foreground_app(self.client, sssv_frame=True)["ok"])
        self.probe.return_value = self.ready
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertEqual(result["state"], "netloader-ready")
        self.assertFalse(result["canTransfer"])
        self.assertEqual(self.client.captures, 1)
        self.assertEqual(self.client.buttons, [])

    def test_sssv_close_never_claims_success_after_failed_cleanup(self):
        self._rendered_frames("sssv", "sssv", "active", "dialog", "home")
        self.client.clear_transport_failures = 5
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertFalse(result["ok"])
        self.assertFalse(result["inputCleared"])
        self.assertEqual(self.client.restarts, 0)

    def test_sssv_close_after_verified_unlock(self):
        self._rendered_frames("start")
        capture = self.client.save_screenshot

        def live_screen(*args, **kwargs):
            last = self.client.buttons[-1:] or [None]
            if self.client.buttons == ["A"]:
                self.client.screens = ["sssv"]
            elif self.client.buttons:
                self.client.screens = [{"HOME": "active", "X": "dialog", "A": "home"}[last[0]]]
            return capture(*args, **kwargs)

        self.client.save_screenshot = live_screen
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertEqual(self.client.buttons, ["A", "HOME", "X", "A"])
        self.assertEqual(self.client.restarts, 0)
        self.assertLess(self.clock.now, 30)

    def test_sssv_close_does_not_launch_from_a_verified_menu(self):
        self._rendered_frames("sssv", "sssv", "home")
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertTrue(result["inputCleared"])

    def test_sssv_close_confirm_capture_is_at_least_half_second_later(self):
        self._rendered_frames("sssv", "sssv", "home")
        capture = self.client.save_screenshot
        times = []

        def timed(*args, **kwargs):
            times.append(self.clock.now)
            return capture(*args, **kwargs)

        self.client.save_screenshot = timed
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertGreaterEqual(times[1] - times[0], 0.5)
        self.assertEqual(self.client.buttons, ["HOME"])

    def test_sssv_close_retains_verified_sphaira_home_transition(self):
        self.client.screens = ["sphaira", "home"]
        result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertTrue(result["ok"])
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["HOME"])
        self.assertTrue(result["inputCleared"])

    def test_sssv_close_flag_and_no_frame_defaults_unchanged(self):
        self.assertEqual(rec.NO_FRAME, {"black", "unavailable"})
        parser = cli.build_parser()
        self.assertFalse(parser.parse_args(["close-app"]).sssv_frame)
        self.assertTrue(parser.parse_args(["close-app", "--sssv-frame"]).sssv_frame)
        self.client.screens = ["unknown"]
        result = rec.close_foreground_app(self.client)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.buttons, [])

    def test_sssv_close_refuses_when_deadline_cannot_supply_confirmation_gap(self):
        self._rendered_frames("sssv", "sssv", "home")

        def late_first_classification(_shot):
            self.clock.now = 29.8
            return "unknown"

        with patch.object(rec, "classify", side_effect=late_first_classification):
            result = rec.close_foreground_app(self.client, sssv_frame=True)
        self.assertFalse(result["ok"])
        self.assertEqual(result["state"], "screen-unverified")
        self.assertEqual(self.client.captures, 1)
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.sticks, [])

    def test_sssv_close_failure_before_authentication_takes_no_action(self):
        self._rendered_frames("sssv")
        self.client.verified_status = Mock(side_effect=hil.HilError("bad authentication"))
        self.assertFalse(rec.close_foreground_app(self.client, sssv_frame=True)["ok"])
        self.assertEqual(self.client.captures, 0)
        self.assertEqual(self.client.buttons, [])
        self.assertEqual(self.client.restarts, 0)
        self.probe.assert_not_called()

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

    def test_black_foreground_after_entrance_unlock_gets_one_home_escape(self):
        self.client.screens = ["start"] + ["black"] * 28 + ["home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = rec.recover(self.client, self.host, allow_reboot=False)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.restarts, 0)
        self.assertEqual(self.client.buttons, ["A", "HOME", "A"])

    def test_black_after_unlock_fails_closed_after_one_escape(self):
        self.client.screens = ["start"] + ["black"] * 200
        result = rec.recover(self.client, self.host, allow_reboot=False)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.restarts, 0)
        self.assertEqual(self.client.buttons.count("HOME"), 1)
        self.assertEqual(self.client.buttons.count("A"), 1)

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
            self.assertFalse(rec.restart_via_nxlink(
                self.client, self.host, owner_authorized=True)["ok"])
            send.assert_not_called()
            self.probe.return_value = self.ready
            with patch.object(rec, "REBOOT_SHA256", hil.sha256_file(nro)), \
                    patch.object(rec, "SERVICE_WAIT_S", 0.0):
                self.assertTrue(rec.restart_http(
                    self.client, 30, owner_authorized=True)["ready"])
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

    def test_transient_release_failure_is_retried(self):
        self.client.controller_detach_failures = 1
        self.assertTrue(nxr.cleanup_input(self.client, timeout_s=2.0))
        self.assertEqual(self.client.controller_detach_calls, 2)
        self.assertEqual(self.client.cleared, 2)

    def test_release_failure_cannot_report_cleanup_success(self):
        self.client.controller_detach_failures = 10
        self.assertFalse(nxr.cleanup_input(self.client, timeout_s=2.0))
        self.assertEqual(self.client.controller_detach_calls, 3)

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

    def run_probe(self, log, *, hang=False,
                  remote_path="/switch/sssvnx-hil/probe.nro", **kwargs):
        nro = self.root / "probe.nro"
        nro.write_bytes(b"synthetic")
        self.client.hash_file = Mock(return_value={"sha256": hil.sha256_file(nro)})
        captured = {}

        def launch(argv, stdout, **options):
            captured["argv"] = list(argv)
            stdout.write(log.encode())
            stdout.flush()
            proc = Mock(pid=42, returncode=0, poll=Mock(return_value=None if hang else 0))
            proc.terminate.side_effect = lambda: setattr(proc.poll, "return_value", 1)
            return proc

        with patch.object(nxr.subprocess, "Popen", launch):
            result = nxr.run_nxlink(
                self.client, local_nro=nro, run_id="probe", nxlink_exe="nxlink",
                remote_path=remote_path, timeout_s=10, **kwargs,
            )
        if isinstance(result, dict):
            result["_argv"] = captured.get("argv", [])
        return result

    def test_generic_game_launch_requires_bounded_or_explicit_normal(self):
        self.client.uptimes = [500]
        log = "Sending probe, 9 bytes\nRUN_ID=probe\nRESULT: PASS\nAPP_EXIT=clean\n"
        with self.assertRaises(nxr.NxlinkError) as caught:
            self.run_probe(log, remote_path=hil.GAME_NRO_PATH)
        self.assertEqual(caught.exception.category, "invalid_args")
        with self.assertRaises(nxr.NxlinkError):
            self.run_probe(log, remote_path=hil.GAME_NRO_PATH,
                           args="--seconds=60 --platform-checkpoint")
        with self.assertRaises(nxr.NxlinkError):
            self.run_probe(log, remote_path=hil.GAME_NRO_PATH,
                           args=" " * 230)
        bounded = self.run_probe(
            log, remote_path=hil.GAME_NRO_PATH, args="--seconds=60")
        self.assertEqual(bounded["verdict"], "PASS")
        argv = bounded["_argv"]
        idx = argv.index("--args")
        self.assertEqual(argv[idx + 1], "--seconds=60 --run-id=probe")
        normal = self.run_probe(
            log, remote_path=hil.GAME_NRO_PATH, normal_mode=True)
        self.assertEqual(normal["verdict"], "PASS")
        self.assertEqual(normal["_argv"][normal["_argv"].index("--args") + 1],
                         "--run-id=probe")
        with self.assertRaises(nxr.NxlinkError):
            self.run_probe(log, remote_path=hil.GAME_NRO_PATH,
                           args="--seconds=60", normal_mode=True)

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

    def test_verified_entrance_screen_is_unlocked_with_a_not_zr(self):
        self.probe.return_value = self.ready
        self.client.screens = ["start", "home"]
        result = rec.restart_http(self.client, 30, owner_authorized=True)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["ZR", "A", "A"])
        self.assertEqual(self.client.cleared, 1)

    def test_boot_waits_for_capture_through_transport_and_capture_errors(self):
        self.probe.return_value = self.ready
        self.client.screens = ["reset", "unavailable", "start", "home"]
        result = rec.restart_http(self.client, 30, owner_authorized=True)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["ZR", "A", "A"])
        self.assertEqual(self.client.captures, 4)

    def test_lost_boot_nudge_reply_is_not_replayed_and_recovery_still_unlocks(self):
        self.probe.return_value = self.ready
        self.client.screens = ["start", "home"]
        self.client.tap_transport_failures = 1
        result = rec.restart_http(self.client, 30, owner_authorized=True)
        self.assertTrue(result["ready"])
        self.assertFalse(result["unlockTapAccepted"])
        self.assertEqual(self.client.buttons, ["ZR", "A", "A"])

    def test_service_wait_catches_console_whose_network_comes_up_late(self):
        self.client.uptimes = [None, None, None, 4]
        self.probe.return_value = self.ready
        with patch.object(rec.subprocess, "run") as send:
            result = rec.recover(self.client, self.host)
        self.assertTrue(result["ready"])
        send.assert_not_called()
        self.assertEqual(self.client.restarts, 0)
        self.assertGreater(self.clock.now, 1.0)

    def test_service_wait_reserves_budget_for_nxlink_fallback_and_boot(self):
        class OfflineUntilFallback(Console):
            def __init__(self, clock):
                super().__init__(clock)
                self.sent_at = None

            def status(self):
                self.reads.append((None, self.clock.now, self.timeout))
                if self.sent_at is None:
                    raise hil.TransportError("disconnected")
                return {"uptimeSeconds": 4, "version": "1.6.0"}

        client = OfflineUntilFallback(self.clock)
        nro = self.root / "reboot.nro"
        nro.write_bytes(b"fixture")
        digest = hil.sha256_file(nro)
        client.hash_file = Mock(return_value={"sha256": digest})
        self.probe.return_value = self.ready

        def send(argv, **options):
            client.sent_at = self.clock.now
            return Mock(returncode=0, stdout="", stderr="")

        with patch.object(rec, "REBOOT_NRO", nro), \
                patch.object(rec, "REBOOT_SHA256", digest), \
                patch.object(nxr, "resolve_nxlink", return_value="nxlink"), \
                patch.object(rec.subprocess, "run", side_effect=send) as run:
            result = rec.Recovery(client, 180).run(
                "restart", allow_reboot=True, owner_authorized=True)
        self.assertTrue(result["ready"])
        run.assert_called_once()
        self.assertGreaterEqual(client.sent_at, 75.0)
        self.assertLessEqual(client.sent_at, 85.0)
        self.assertLess(result["elapsedMs"], 180_000)

    def test_young_boot_waits_for_entrance_ui_instead_of_home_or_restart(self):
        self.client.uptimes = [10]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        self.client.screens = ["unavailable", "unavailable", "start", "home"]
        result = rec.recover(self.client, self.host)
        self.assertTrue(result["ready"])
        self.assertEqual(self.client.buttons, ["A", "A"])
        self.assertEqual(self.client.restarts, 0)
        self.assertEqual(self.client.captures, 4)

    def test_nxlink_reboot_verifies_hash_before_spending_ui_window(self):
        nro = self.root / "reboot.nro"
        nro.write_bytes(b"fixture")
        digest = hil.sha256_file(nro)
        self.client.hash_file = Mock(return_value={"sha256": digest})
        self.client.screens = ["unavailable"]
        with patch.object(rec, "REBOOT_NRO", nro), \
                patch.object(rec, "REBOOT_SHA256", digest), \
                patch.object(rec, "SERVICE_WAIT_S", 0.0), \
                patch.object(nxr, "resolve_nxlink", return_value="nxlink"), \
                patch.object(rec.subprocess, "run", return_value=Mock(
                    returncode=0, stdout="", stderr="")):
            result = rec.restart_via_nxlink(
                self.client, self.host, timeout_s=40, owner_authorized=True)
        self.assertFalse(result["ok"])
        self.client.hash_file.assert_called_once()
        self.assertEqual(result["onCardSha256"], digest)

    def test_cli_and_mcp_reboot_timeouts_are_bounded_before_restart(self):
        with patch.object(mcp, "_client", return_value=self.client):
            res = mcp.tool_reboot({"confirm": True, "owner_authorized": True,
                                   "timeout_s": 10})
            self.assertTrue(res["isError"])
        with patch.object(hil, "SwitchClient", return_value=self.client), \
                redirect_stdout(StringIO()):
            code = cli.main(["reboot", "--confirm", "--owner-authorized",
                             "--timeout", "5"])
        self.assertEqual(code, 1)
        self.assertEqual(self.client.restarts, 0)

    def test_recovery_helper_timeout_defaults_match_one_call_flow(self):
        self.assertEqual(inspect.signature(rec.recover).parameters["timeout_s"].default, 180)
        self.assertEqual(
            inspect.signature(nxr.ensure_netloader).parameters["timeout_s"].default, 180)
        self.assertEqual(
            inspect.signature(nxr.restore_netloader).parameters["timeout_s"].default, 180)

    def test_cleanup_timeout_is_bounded_and_restored(self):
        class Fake:
            timeout = 15.0

            def __init__(self):
                self.seen = []

            def clear_input(self):
                self.seen.append(self.timeout)
                return {"ok": True}

        client = Fake()
        self.assertTrue(nxr.cleanup_input(client, timeout_s=2.0))
        self.assertEqual(client.seen, [2.0])
        self.assertEqual(client.timeout, 15.0)

        class Rejected:
            timeout = 15.0

            def __init__(self):
                self.calls = 0

            def clear_input(self):
                self.calls += 1
                raise hil.HilError("HTTP 401 from /input/clear")

        rejected = Rejected()
        self.assertFalse(nxr.cleanup_input(rejected, timeout_s=2.0))
        self.assertEqual(rejected.calls, 1)
        self.assertEqual(rejected.timeout, 15.0)

    def test_transient_clear_failure_is_retried_before_reporting_cleanup_error(self):
        self.probe.side_effect = [self.probe.return_value, self.ready]
        self.client.clear_transport_failures = 1
        result = rec.recover(self.client, self.host)
        self.assertTrue(result["ok"])
        self.assertTrue(result["inputCleared"])
        self.assertEqual(self.client.cleared, 2)

    def test_hdls_invalid_tap_resets_virtual_controller_and_retries_once(self):
        self.client.screens = ["black", "black", "home"]
        self.client.tap_hdls_failures = 1
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = rec.recover(self.client, self.host)
        self.assertTrue(result["ok"])
        self.assertTrue(result["ready"])
        # One detach for the stale-handle reset; one release after cleanup.
        self.assertEqual(self.client.controller_detach_calls, 2)
        self.assertEqual(self.client.buttons, ["HOME", "A"])
        self.assertTrue(any(s.get("inputReset") == "detached" for s in result["steps"]))

    def test_hdls_invalid_tap_with_failed_reset_fails_closed(self):
        self.client.screens = ["black"]
        self.client.tap_hdls_failures = 1
        self.client.controller_detach_failures = 1
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.controller_detach_calls, 2)
        self.assertEqual(self.client.buttons, [])

    def test_hdls_invalid_cleanup_resets_then_clears(self):
        self.client.clear_hdls_failures = 1
        self.assertTrue(nxr.cleanup_input(self.client, timeout_s=2.0))
        self.assertEqual(self.client.controller_detach_calls, 1)
        self.assertEqual(self.client.cleared, 1)

    def test_healthy_cleanup_releases_virtual_controller(self):
        self.assertTrue(nxr.cleanup_input(self.client, timeout_s=2.0))
        self.assertEqual(self.client.cleared, 1)
        self.assertEqual(self.client.controller_detach_calls, 1)

    def test_generic_transport_tap_failure_is_not_replayed_after_reset(self):
        self.client.screens = ["black", "black", "home"]
        self.client.tap_transport_failures = 1
        result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        # Only the final cleanup release calls detach; the failed tap is not replayed.
        self.assertEqual(self.client.controller_detach_calls, 1)
        self.assertFalse(any(s.get("inputReset") for s in result["steps"]))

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

    def test_timeout_captures_approved_diagnostic_logs_before_recovery(self):
        boot = (b"SSSV-BOOT-DIAG v1\nBUILD=b\nRUN=probe\n"
                b"#0 APPINIT_ENTER value=0 extra=0 tick=1\n")
        diag = b"SSSV-DIAG v1\nBUILD=b\nRUN=probe\n#0 PREMAIN\n"
        snap = b"SSSV-SNAP v1\nBUILD=b\nRUN=probe\nSNAP tick=1 gen=0\n"
        self.client.read_file = Mock(side_effect=[boot, diag, snap])
        self.client.screens = ["unavailable", "active", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = self.run_probe("Sending probe, 9 bytes\nstarting server\nserver active ...\n",
                                hang=True)
        self.assertEqual(result["failureCategory"], "timeout")
        caps = result["diagnosticCapture"]
        self.assertEqual(len(caps), 3)
        self.assertTrue(all(c["retrieved"] for c in caps))
        self.assertEqual([c["path"] for c in caps], list(nxr.DIAGNOSTIC_EVIDENCE_PATHS))
        run_dir = hil.RUNS_DIR / "probe"
        self.assertEqual((run_dir / "native-boot.log").read_bytes(), boot)
        self.assertEqual((run_dir / "native-diag.log").read_bytes(), diag)
        self.assertEqual((run_dir / "native-snapshot.log").read_bytes(), snap)

    def test_snapshot_capture_preserves_header_beyond_64k(self):
        header = b"SSSV-SNAP v1\nBUILD=b\nRUN=probe\n"
        body = b"SNAP tick=1 old\n" * 5000
        snap = header + body
        self.assertGreater(len(snap), 65536)

        def fake_read(path, offset=None, max_bytes=65536):
            # Mirror the real HIL client's tail truncation behavior.
            return snap[-max_bytes:]

        self.client.read_file = Mock(side_effect=fake_read)
        self.client.screens = ["unavailable", "active", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = self.run_probe("Sending probe, 9 bytes\nstarting server\nserver active ...\n",
                                hang=True)
        caps = result["diagnosticCapture"]
        snap_cap = next(c for c in caps if c["path"].endswith("native-snapshot.log"))
        self.assertTrue(snap_cap["retrieved"], snap_cap)
        self.assertEqual(snap_cap["bytes"], len(snap))
        captured = (hil.RUNS_DIR / "probe" / "native-snapshot.log").read_bytes()
        self.assertEqual(captured, snap)
        self.assertTrue(captured.startswith(header))
        self.assertTrue(nxr.trace_identity_matches(
            captured.decode("utf-8", errors="replace"), "b", "probe"))
        self.assertGreaterEqual(
            nxr.DIAGNOSTIC_CAPTURE_MAX_BYTES["/switch/sssv-game/native-snapshot.log"],
            3145728 + 4096)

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

    # ------------------------------------------------------------------ D-79
    # Automatic recovery/readiness/restoration must never restart the switch.

    def _patch_no_service_wait(self):
        self.enterContext(patch.object(rec, "SERVICE_WAIT_S", 0.0))

    def test_default_automatic_recovery_offline_never_calls_power_restart(self):
        self._patch_no_service_wait()
        self.client.uptimes = [None]
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            result = rec.recover(self.client, self.host)
        self.assertFalse(result["ok"])
        self.assertFalse(result["canTransfer"])
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()
        self.assertEqual(self.client.buttons, [])

    def test_default_ensure_and_restore_never_restart(self):
        self._patch_no_service_wait()
        self.client.uptimes = [None]
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            ensure = nxr.ensure_netloader(self.client, self.host)
            restore = nxr.restore_netloader(self.client, self.host)
        self.assertFalse(ensure["canTransfer"])
        self.assertFalse(restore["ok"])
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()

    def test_unreadable_and_unknown_screens_never_authorize_restart(self):
        self._patch_no_service_wait()
        self.client.uptimes = [500]
        self.probe.return_value = {"ready": False, "status": "silent"}
        for screens in (["unknown"], ["black"], ["unavailable"], ["reset"]):
            with self.subTest(screens=screens):
                self.client.screens = list(screens)
                before = self.client.restarts
                with patch.object(rec.subprocess, "run") as reboot_nro:
                    result = rec.recover(self.client, self.host)
                self.assertFalse(result["ok"])
                self.assertEqual(self.client.restarts, before)
                reboot_nro.assert_not_called()
                self.assertNotIn("A", self.client.buttons)

    def test_ready_service_timeout_does_not_fall_back_to_nxlink_restart(self):
        self._patch_no_service_wait()
        self.client.uptimes = [None]
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            result = rec.Recovery(self.client, 20).run("ready", allow_reboot=True)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()

    def test_timeout_default_restore_is_non_restarting_and_bounded(self):
        self._patch_no_service_wait()
        self.client.screens = ["black"] * 20
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            result = self.run_probe(
                "Sending probe, 9 bytes\nstarting server\nserver active ...\n",
                hang=True)
        self.assertEqual(result["failureCategory"], "timeout")
        self.assertEqual(result["verdict"], "FAIL")
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()
        self.assertIn("netloaderRestored", result)
        self.assertFalse(result["netloaderRestored"].get("ok", False))

    def test_default_restore_never_restarts_after_clean_exit(self):
        self._patch_no_service_wait()
        self.client.screens = ["black"] * 20
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            result = self.run_probe(
                "Sending probe, 9 bytes\nRUN_ID=probe\nRESULT: PASS\nAPP_EXIT=clean\n")
        self.assertEqual(result["restarts"] if "restarts" in result else self.client.restarts, 0)
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()
        self.assertTrue(result.get("netloaderRestored") is not None)

    def test_readiness_failure_does_not_bypass_policy_across_cli_mcp(self):
        self._patch_no_service_wait()
        self.client.uptimes = [None]
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            with redirect_stdout(StringIO()):
                with patch.object(hil, "SwitchClient", return_value=self.client):
                    code = cli.main(["ready"])
            with patch.object(mcp, "_client", return_value=self.client):
                reply = mcp.HANDLERS["switch_ready"]({})
        self.assertNotEqual(code, 0)
        self.assertTrue(reply["isError"])
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()

    def test_nxlink_run_ensure_fails_closed_without_restart(self):
        self._patch_no_service_wait()
        self.client.uptimes = [None]
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            result = self.run_probe("", ensure=True)
        self.assertEqual(result["failureCategory"], "no_netloader")
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()

    def test_manual_restart_helpers_require_explicit_owner_authorization(self):
        for helper, args in (
            (rec.restart_http, (self.client, 30)),
            (rec.reboot_unlock, (self.client, 30)),
            (rec.restart_via_nxlink, (self.client, self.host, 30)),
            (rec.restart_and_launch_sphaira, (self.client, self.host, 30, 10)),
        ):
            with self.subTest(helper=helper.__name__):
                with self.assertRaises(hil.HilError):
                    helper(*args)
                self.assertEqual(self.client.restarts, 0)

    def test_cli_manual_restart_requires_confirm_and_owner_authorization(self):
        with patch.object(cli.rec, "restart_http", return_value={"ok": True}) as restart, \
                patch.object(hil, "SwitchClient", return_value=self.client):
            with redirect_stdout(StringIO()):
                missing_confirm = cli.main(["reboot", "--owner-authorized"])
                missing_owner = cli.main(["reboot", "--confirm"])
                missing_unlock = cli.main(["reboot-unlock", "--confirm"])
                missing_sphaira = cli.main(["relaunch-sphaira", "--confirm"])
                allowed = cli.main(["reboot", "--confirm", "--owner-authorized",
                                    "--timeout", "30"])
        self.assertNotEqual(missing_confirm, 0)
        self.assertNotEqual(missing_owner, 0)
        self.assertNotEqual(missing_unlock, 0)
        self.assertNotEqual(missing_sphaira, 0)
        self.assertEqual(allowed, 0)
        restart.assert_called_once()
        self.assertTrue(restart.call_args.kwargs.get("owner_authorized"))
        with patch.object(cli.rec, "restart_http", return_value={"ok": True}) as restart, \
                patch.object(hil, "SwitchClient", return_value=self.client), \
                redirect_stdout(StringIO()):
            invalid_unlock = cli.main(["reboot-unlock", "--confirm",
                                       "--owner-authorized", "--timeout", "5"])
        self.assertEqual(invalid_unlock, 1)
        restart.assert_not_called()

    def test_mcp_manual_restart_requires_confirm_and_owner_authorization(self):
        with patch.object(mcp, "_client", return_value=self.client):
            missing_confirm = mcp.tool_reboot({"owner_authorized": True})
            missing_owner = mcp.tool_reboot({"confirm": True})
        self.assertTrue(missing_confirm["isError"])
        self.assertTrue(missing_owner["isError"])
        self.assertEqual(self.client.restarts, 0)
        self.probe.return_value = self.ready
        with patch.object(mcp, "_client", return_value=self.client):
            allowed = mcp.tool_reboot({"confirm": True, "owner_authorized": True,
                                       "timeout_s": 30})
        self.assertEqual(self.client.restarts, 1)
        self.assertFalse(allowed["isError"])

    def test_restore_allow_reboot_true_is_still_fail_closed(self):
        self._patch_no_service_wait()
        self.client.uptimes = [None]
        self.probe.return_value = {"ready": False, "status": "silent"}
        with patch.object(rec.subprocess, "run") as reboot_nro:
            result = nxr.restore_netloader(self.client, self.host, allow_reboot=True)
        self.assertFalse(result["ok"])
        self.assertEqual(self.client.restarts, 0)
        reboot_nro.assert_not_called()

    def test_generic_nxlink_runner_rejects_reboot_args_and_reboot_nro(self):
        nro = self.root / "probe.nro"
        nro.write_bytes(b"synthetic")
        self.client.hash_file = Mock(return_value={"sha256": hil.sha256_file(nro)})
        with self.assertRaises(nxr.NxlinkError):
            nxr.validate_nxlink_args("--confirm-reboot=owner-authorized")
        with patch.object(nxr, "REBOOT_NRO_SHA256", hil.sha256_file(nro)):
            with self.assertRaises(nxr.NxlinkError):
                nxr.run_nxlink(
                    self.client, local_nro=nro, run_id="probe", nxlink_exe="nxlink",
                    remote_path="/switch/sssvnx-hil/probe.nro", timeout_s=10)
        self.assertEqual(self.client.restarts, 0)

    def test_deploy_and_run_test_reject_reboot_nro_and_extras(self):
        with patch.object(mcp, "_client", return_value=self.client):
            for alias in ("switch_ready", "switch_recover", "switch_netloader_restore"):
                reply = mcp.HANDLERS[alias]({"allow_reboot": True})
                self.assertTrue(reply["isError"], alias)
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            reboot = root / "out" / "reboot" / "reboot.nro"
            reboot.parent.mkdir(parents=True)
            reboot.write_bytes(b"reboot-fixture")
            digest = hil.sha256_file(reboot)
            with patch.object(hil, "REPO_ROOT", root), \
                    patch.object(nxr, "REBOOT_NRO_PATH", reboot.resolve()), \
                    patch.object(nxr, "REBOOT_NRO_SHA256", digest), \
                    patch.object(mcp, "_client", return_value=self.client):
                self.assertTrue(mcp.tool_deploy({
                    "local_path": "out/reboot/reboot.nro",
                    "remote_path": "/switch/sssvnx-hil/x.nro",
                })["isError"])
                out_root = root / "out"
                (out_root / "tests").mkdir()
                (out_root / "tests" / "evil.json").write_text(json.dumps({
                    "id": "evil",
                    "artifact": {"path": "out/reboot/reboot.nro", "sha256": digest,
                                 "remote": "/switch/sssvnx-hil/reboot.nro"},
                }), encoding="utf-8")
                with patch.object(hil, "OUT_ROOT", out_root), \
                        patch.object(hil, "RUNS_DIR", root / "runs"), \
                        patch.object(hil, "LOCK_PATH", root / "device.lock"):
                    reply = mcp.tool_run_test({"test_id": "evil", "timeout_s": 10})
                self.assertIn("manual restart gate", reply["content"][0]["text"])
        self.assertEqual(self.client.restarts, 0)

    def test_non_restarting_recovery_still_closes_and_restores_verified_screens(self):
        self.client.screens = ["active", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result = rec.close_foreground_app(self.client)
        self.assertTrue(result["ok"])
        self.assertEqual(result["state"], "closed")
        self.assertEqual(self.client.buttons, ["X", "A"])
        self.assertEqual(self.client.restarts, 0)
        self.client.screens = ["active", "dialog", "home"]
        self.probe.side_effect = [self.probe.return_value, self.ready]
        result2 = rec.recover(self.client, self.host, allow_reboot=False)
        self.assertTrue(result2["ok"])
        self.assertEqual(self.client.restarts, 0)
        self.assertIn("A", self.client.buttons)


class ClientErrorScenarios(unittest.TestCase):
    def _client(self):
        cfg = hil.HilConfig(host="127.0.0.1", token="offline")
        return hil.SwitchClient(cfg)

    def test_http_5xx_is_retryable_transport_error_but_4xx_is_not(self):
        client = self._client()
        err503 = urllib.error.HTTPError(
            "http://127.0.0.1:4150/status", 503, "busy", {}, None)
        err403 = urllib.error.HTTPError(
            "http://127.0.0.1:4150/status", 403, "forbidden", {}, None)
        try:
            with patch.object(client._opener, "open", side_effect=err503):
                with self.assertRaises(hil.TransportError):
                    client.status()
            with patch.object(client._opener, "open", side_effect=err403):
                with self.assertRaises(hil.HilError) as caught:
                    client.status()
            self.assertNotIsInstance(caught.exception, hil.TransportError)
        finally:
            err503.close()
            err403.close()

    def test_detach_controller_posts_controller_detach(self):
        client = self._client()
        with patch.object(client, "_request", return_value={"ok": True}) as request:
            self.assertEqual(client.detach_controller(), {"ok": True})
        request.assert_called_once_with("POST", "/controller/detach", b"{}")
        self.assertTrue(hil.is_hdls_invalid_error(
            hil.TransientError("HTTP 500 from /input/clear: rc 0x1C24CA")))
        self.assertFalse(hil.is_hdls_invalid_error(hil.TransportError("RemoteDisconnected")))

    def test_malformed_status_json_is_retryable_transport_error(self):
        class Response:
            status = 200
            headers = {}

            def read(self, _n):
                return b"not-json"

            def __enter__(self):
                return self

            def __exit__(self, *_args):
                return False

        client = self._client()
        with patch.object(client._opener, "open", return_value=Response()):
            with self.assertRaises(hil.TransportError):
                client.status()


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
