"""Console-free tests for the normal-mode NXLink launch observer."""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import normal_launch as nl
import observe_production as op
import test_observe_production as top

RUN_ID = "nxlink-20261217-120000-normal"


class FakeClient:
    def __init__(self, response=None, error=None, screenshot_error=None):
        self.taps = []
        self.screenshots = []
        self.response = response
        self.error = error
        self.screenshot_error = screenshot_error

    def save_screenshot(self, run_dir=None, label="screen", force=False):
        self.screenshots.append({"run_dir": str(run_dir), "label": label,
                                 "force": force})
        if self.screenshot_error is not None:
            raise self.screenshot_error
        return {"path": str(Path(run_dir or ".") / (label + ".jpg")),
                "ok": True}

    def tap(self, buttons, duration_ms=100):
        self.taps.append({"buttons": list(buttons), "duration_ms": duration_ms})
        if self.error is not None:
            raise self.error
        if self.response is not None:
            return self.response
        return {"ok": True, "buttons": list(buttons), "durationMs": duration_ms}


def scene(frame, *, src=1, state=0, overlay_state=1, ctrl=1, tcnt=0,
          pwin=0, pdrawn=0, spin=0, nidx=0, timer=0, level=0, overlay_id=0,
          sprogress=0, input_mode=0, attract=0, camui=0, menu0=0, init=0,
          c0426=0, ready=0, pad=0, g00c=0, g020=0, pending=0):
    return top.scene(frame, src=src, state=state, overlay_state=overlay_state,
                     ctrl=ctrl, tcnt=tcnt, pwin=pwin, pdrawn=pdrawn, spin=spin,
                     nidx=nidx, timer=timer, level=level,
                     overlay_id=overlay_id, sprogress=sprogress,
                     input_mode=input_mode, attract=attract, camui=camui,
                     menu0=menu0, init=init, c0426=c0426, ready=ready, pad=pad,
                     g00c=g00c, g020=g020, pending=pending)


def live_lines(*extra):
    return "\n".join((
        "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 run_id=" + RUN_ID,
        scene(1, state=0, overlay_state=1),
        scene(1102, state=3, overlay_state=1, ctrl=1, tcnt=0,
              pwin=1, pdrawn=1),
        *extra,
    )) + "\n"


def terminal_lines():
    return (
        "SSSV_NATIVE_EXIT_REQUEST reason=user-exit",
        "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=4000 "
        "game_frames=3000 dma=0 rom=0",
        "SSSV_NATIVE_RESULT PASS",
        "RESULT: PASS",
        "APP_EXIT=clean",
    )


class NormalLaunchObserverTest(unittest.TestCase):
    def setUp(self):
        guard = mock.patch.object(nl.hil, "require_recent_capture")
        self.capture_guard = guard.start()
        self.addCleanup(guard.stop)

    def make(self, tmp: Path, timeout_s=120):
        tmp.mkdir(parents=True, exist_ok=True)
        stdout = tmp / "nxlink.stdout.log"
        stdout.write_text("RUN_ID=" + RUN_ID + "\n", encoding="utf-8")
        return nl.NormalLaunchObserver(RUN_ID, stdout, tmp,
                                       timeout_s=timeout_s), stdout

    def test_normal_launch_observes_scenes_and_sends_combo_once(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        observer(client, text + "\n", 35100.0, True)
        self.assertEqual(len(client.taps), 1)
        self.assertEqual(client.taps[0]["buttons"], ["MINUS", "ZR"])
        self.assertEqual(client.taps[0]["duration_ms"], 1800)
        self.assertEqual(len(client.screenshots), 1)
        self.assertEqual(client.screenshots[0]["label"], "pre-exit-input")
        self.assertFalse(client.screenshots[0]["force"])
        self.assertIsNotNone(observer.record["preTapCapture"])
        self.capture_guard.assert_called_once_with()
        self.assertIsNotNone(observer.record["sceneEvents"]["trademark"])
        self.assertIsNotNone(observer.record["sceneEvents"]["titleScreen"])
        self.assertIsNotNone(observer.record["sceneEvents"]["pressStart"])
        final_text = text + "\n".join(terminal_lines()) + "\n"
        stdout.write_text(final_text, encoding="utf-8")
        record = observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertEqual(record["missingEvidence"], [])

    def test_bounded_mode_or_missing_exit_fails_closed(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        text = ("RUN_ID=" + RUN_ID + "\n" +
                "SSSV_NATIVE_MODE mode=bounded seconds=120 stall_seconds=30 "
                "run_id=" + RUN_ID + "\n" +
                scene(1102, state=3, overlay_state=1, ctrl=1, pwin=1,
                      pdrawn=1) + "\n")
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 1000.0, True)
        self.assertEqual(client.taps, [],
                         "bounded mode must never receive the exit chord")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        for missing in ("normal-mode-line", "trademark", "user-exit-line",
                        "verdict-pass-user-exit", "result-pass",
                        "app-exit-clean"):
            self.assertIn(missing, record["missingEvidence"])

    def test_failed_tap_is_recorded_and_not_retried(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient(response={"ok": False})
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        observer(client, text, 35100.0, True)
        self.assertEqual(len(client.taps), 1)
        self.assertEqual(observer.record["inputTapError"], "tap response not ok")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("exit-input-error", record["missingEvidence"])
        self.assertIn("exit-input-sent", record["missingEvidence"])

    def test_finalize_rederives_scenes_and_drops_stale_live_events(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        self.assertEqual(len(client.taps), 1)
        # The final fresh log has identity, normal mode and clean terminal
        # lines, but none of the scene markers observed live.
        fresh = ("RUN_ID=" + RUN_ID + "\n" +
                 "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 "
                 "run_id=" + RUN_ID + "\n" +
                 "\n".join(terminal_lines()) + "\n")
        stdout.write_text(fresh, encoding="utf-8")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        for missing in ("trademark", "titleScreen", "pressStart"):
            self.assertIsNone(record["sceneEvents"][missing])
            self.assertIn(missing, record["missingEvidence"])

    def test_staged_observe_taps_only_after_press_start(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        first = ("RUN_ID=" + RUN_ID + "\n" +
                 "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 "
                 "run_id=" + RUN_ID + "\n" +
                 scene(1, state=0, overlay_state=1) + "\n")
        stdout.write_text(first, encoding="utf-8")
        observer(client, first, 1000.0, True)
        title = first + scene(1000, state=3, overlay_state=1, ctrl=1,
                              tcnt=0, pwin=1, pdrawn=0) + "\n"
        stdout.write_text(title, encoding="utf-8")
        observer(client, title, 2000.0, True)
        self.assertEqual(client.taps, [])
        self.assertIsNotNone(observer.record["sceneEvents"]["trademark"])
        self.assertIsNotNone(observer.record["sceneEvents"]["titleScreen"])
        self.assertIsNone(observer.record["sceneEvents"]["pressStart"])
        press = title + scene(1102, state=3, overlay_state=1, ctrl=1,
                              tcnt=0, pwin=1, pdrawn=1) + "\n"
        stdout.write_text(press, encoding="utf-8")
        observer(client, press, 3000.0, True)
        self.assertEqual(len(client.taps), 1)
        self.assertEqual(client.taps[0]["buttons"], ["MINUS", "ZR"])
        self.assertEqual(client.taps[0]["duration_ms"], 1800)
        self.assertEqual(len(client.screenshots), 1)

    def test_finalize_requires_exact_normal_mode_and_exit_reason_tokens(self):
        bad_modes = [
            "",
            "SSSV_NATIVE_MODE mode=invalid seconds=0 stall_seconds=0 "
            "run_id=" + RUN_ID,
            "SSSV_NATIVE_MODE mode=normal seconds=120 stall_seconds=0 "
            "run_id=" + RUN_ID,
            "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=30 "
            "run_id=" + RUN_ID,
            "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 "
            "run_id=other",
            "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 "
            "run_id=" + RUN_ID + " extra=1",
        ]
        for mode_line in bad_modes:
            with self.subTest(mode_line=mode_line):
                tmp = tempfile.TemporaryDirectory()
                self.addCleanup(tmp.cleanup)
                root = Path(tmp.name)
                observer, stdout = self.make(root)
                client = FakeClient()
                pre = "RUN_ID=" + RUN_ID + "\n"
                if mode_line:
                    pre += mode_line + "\n"
                scenes = live_lines().split("\n", 1)[1]
                text = pre + scenes
                stdout.write_text(text, encoding="utf-8")
                observer(client, text, 35000.0, True)
                fresh = (pre + scenes + "\n".join(terminal_lines()) + "\n")
                stdout.write_text(fresh, encoding="utf-8")
                record = observer.finalize()
                self.assertIn("normal-mode-line", record["missingEvidence"])

        # Whitespace-suffix tokens must not satisfy the exact reason checks.
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        spoofed = (text +
                   "SSSV_NATIVE_EXIT_REQUEST reason=user-exit-extra\n" +
                   "SSSV_NATIVE_VERDICT PASS reason=user-exit-other "
                   "frames_run=4000 game_frames=3000 dma=0 rom=0\n" +
                   "SSSV_NATIVE_RESULT PASS\nRESULT: PASS\nAPP_EXIT=clean\n")
        stdout.write_text(spoofed, encoding="utf-8")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("user-exit-line", record["missingEvidence"])
        self.assertIn("verdict-pass-user-exit", record["missingEvidence"])

    def test_finalize_missing_fresh_log_and_wrong_identity_fail_closed(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        stdout.unlink()
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertEqual(record["missingEvidence"], ["fresh-log-unavailable"])
        for key in ("trademark", "titleScreen", "pressStart"):
            self.assertIsNone(record["sceneEvents"][key])

        observer2, stdout2 = self.make(root / "wrong")
        stdout2.write_text(
            "RUN_ID=wrong-run\n" + live_lines() + "\n" +
            "\n".join(terminal_lines()) + "\n", encoding="utf-8")
        record2 = observer2.finalize()
        self.assertFalse(record2["observerComplete"])
        self.assertIn("log-identity", record2["missingEvidence"])

    def test_malformed_scene_and_tap_exception_fail_closed(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient(error=RuntimeError("boom"))
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        observer(client, text + "\n", 35100.0, True)
        self.assertEqual(len(client.taps), 1)
        self.assertEqual(len(client.screenshots), 1)
        self.assertIn("RuntimeError: boom", observer.record["inputTapError"])
        self.assertFalse(observer.record["inputSent"]["ok"])
        malformed = (text + "SSSV_NATIVE_SCENE_PRESENTED frame=1 broken\n" +
                     "\n".join(terminal_lines()) + "\n")
        stdout.write_text(malformed, encoding="utf-8")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("scene-malformed", record["missingEvidence"])
        self.assertIn("exit-input-error", record["missingEvidence"])
        self.assertIn("exit-input-sent", record["missingEvidence"])

    def test_capture_failure_prevents_exit_tap(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient(screenshot_error=RuntimeError("capture refused"))
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        self.assertEqual(client.taps, [],
                         "no input may be sent without a fresh screenshot")
        self.assertFalse(observer.record["inputTapped"])
        self.assertIn("capture refused", observer.record["inputTapError"])
        fresh = text + "\n".join(terminal_lines()) + "\n"
        stdout.write_text(fresh, encoding="utf-8")
        record = observer.finalize()
        self.assertIn("exit-input-sent", record["missingEvidence"])
        self.assertIn("exit-input-error", record["missingEvidence"])

    def test_finalize_requires_single_verdict_and_native_result(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make(root)
        client = FakeClient()
        text = "RUN_ID=" + RUN_ID + "\n" + live_lines()
        stdout.write_text(text, encoding="utf-8")
        observer(client, text, 35000.0, True)
        duplicate = (text +
                     "SSSV_NATIVE_EXIT_REQUEST reason=user-exit\n" +
                     "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=4000 "
                     "game_frames=3000 dma=0 rom=0\n" +
                     "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=4000 "
                     "game_frames=3000 dma=0 rom=0\n" +
                     "SSSV_NATIVE_RESULT PASS\nRESULT: PASS\nAPP_EXIT=clean\n")
        stdout.write_text(duplicate, encoding="utf-8")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("verdict-pass-user-exit", record["missingEvidence"])

        missing_native = (text +
                          "SSSV_NATIVE_EXIT_REQUEST reason=user-exit\n" +
                          "SSSV_NATIVE_VERDICT PASS reason=user-exit "
                          "frames_run=4000 game_frames=3000 dma=0 rom=0\n" +
                          "RESULT: PASS\nAPP_EXIT=clean\n")
        stdout.write_text(missing_native, encoding="utf-8")
        record = observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("native-result-pass", record["missingEvidence"])

    def test_normal_args_validation_rejects_test_controls(self):
        for bad, token in (
                ("--seconds=120", "does not accept test arguments"),
                ("--stall-seconds=30", "does not accept test arguments"),
                ("--run-id=other", "does not match"),
                ("--run-id=" + RUN_ID + " --run-id=" + RUN_ID,
                 "duplicate --run-id"),
                ("--run-id=", "does not match"),
                ("--seconds=120 --run-id=" + RUN_ID,
                 "does not accept test arguments")):
            with self.subTest(bad=bad):
                with self.assertRaises(nl.hil.HilError) as caught:
                    nl.pr.validate_normal_args(bad, RUN_ID)
                self.assertIn(token, str(caught.exception))
        with self.assertRaises(nl.hil.HilError):
            nl.pr.validate_normal_args(123, RUN_ID)  # type: ignore[arg-type]
        nl.pr.validate_normal_args("", RUN_ID)
        nl.pr.validate_normal_args("--run-id=" + RUN_ID, RUN_ID)

    def test_normal_args_length_counts_appended_run_id(self):
        run_id = "nxlink-test-run"
        suffix = "--run-id=" + run_id
        self.assertEqual(len(suffix), 24)
        at_limit = " " * (nl.pr.SSSV_MAX_SERIALIZED_ARGS - len(suffix) - 1)
        nl.pr.validate_normal_args(at_limit, run_id)
        with self.assertRaises(nl.hil.HilError) as caught:
            nl.pr.validate_normal_args(at_limit + " ", run_id)
        self.assertIn("255", str(caught.exception))
        long_id = "r" * 64
        long_suffix = "--run-id=" + long_id
        long_at_limit = " " * (nl.pr.SSSV_MAX_SERIALIZED_ARGS -
                               len(long_suffix) - 1)
        nl.pr.validate_normal_args(long_at_limit, long_id)
        with self.assertRaises(nl.hil.HilError):
            nl.pr.validate_normal_args(long_at_limit + " ", long_id)


class NormalLaunchMainTest(unittest.TestCase):
    def setUp(self):
        guard = mock.patch.object(nl.hil, "require_recent_capture")
        self.capture_guard = guard.start()
        self.addCleanup(guard.stop)
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.repo = self.root / "repo"
        self.runs = self.root / "runs"
        self.repo.mkdir()
        self.runs.mkdir()
        self.nro = self.repo / "artifact.nro"
        self.nro.write_bytes(b"fake-nro-bytes")
        self.sha = hashlib.sha256(self.nro.read_bytes()).hexdigest().upper()

    def tearDown(self):
        self.tmp.cleanup()

    def test_main_wires_normal_launch_lock_safety_and_observer(self):
        captured = {}
        run_id = "nxlink-test-normal"

        class FakeClient:
            timeout = 15.0

            def __init__(self):
                self.taps = []
                self.screenshots = []

            def save_screenshot(self, run_dir=None, label="screen", force=False):
                self.screenshots.append({"run_dir": str(run_dir),
                                         "label": label, "force": force})
                return {"path": str(Path(run_dir) / (label + ".jpg")),
                        "ok": True}

            def tap(self, buttons, duration_ms=100):
                self.taps.append({"buttons": list(buttons),
                                  "duration_ms": duration_ms})
                return {"ok": True, "buttons": list(buttons)}

        @contextlib.contextmanager
        def fake_lock(name):
            captured["lock"] = name
            yield

        def fake_run(client, **kwargs):
            captured["kwargs"] = kwargs
            captured["client"] = client
            observer = kwargs["conditional"]
            kwargs["run_dir"].mkdir(parents=True, exist_ok=True)
            stdout = kwargs["run_dir"] / "nxlink.stdout.log"
            scenes = "\n".join((
                "RUN_ID=" + run_id,
                "SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 "
                "run_id=" + run_id,
                scene(1, state=0, overlay_state=1),
                scene(1000, state=3, overlay_state=1, ctrl=1, tcnt=0,
                      pwin=1, pdrawn=0),
                scene(1102, state=3, overlay_state=1, ctrl=1, tcnt=0,
                      pwin=1, pdrawn=1),
            )) + "\n"
            stdout.write_text(scenes, encoding="utf-8")
            observer(client, scenes, 35000.0, True)
            fresh = (scenes +
                     "SSSV_NATIVE_EXIT_REQUEST reason=user-exit\n" +
                     "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=4000 "
                     "game_frames=3000 dma=0 rom=0\n" +
                     "SSSV_NATIVE_RESULT PASS\nRESULT: PASS\nAPP_EXIT=clean\n")
            stdout.write_text(fresh, encoding="utf-8")
            return {"verdict": "PASS", "failureCategory": None}

        with mock.patch.object(nl.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(nl.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(nl.hil, "SwitchClient", FakeClient), \
                mock.patch.object(nl.hil, "device_lock", fake_lock), \
                mock.patch.object(nl.nxr, "run_nxlink", fake_run), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = nl.main(["--nro", "artifact.nro",
                          "--expected-sha256", self.sha,
                          "--remote", "/switch/sssv-game/sssv-nx.nro",
                          "--log-path", "/switch/sssv-game/native-diag.log",
                          "--timeout", "150", "--run-id", run_id])
        self.assertEqual(rc, 0)
        self.assertEqual(captured["lock"], "nxlink-normal-launch")
        kwargs = captured["kwargs"]
        self.assertEqual(kwargs["args"], "")
        self.assertEqual(kwargs["marker"], "")
        self.assertEqual(kwargs["remote_path"],
                         "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(kwargs["log_path"],
                         "/switch/sssv-game/native-diag.log")
        self.assertEqual(kwargs["timeout_s"], 150)
        self.assertEqual(kwargs["run_id"], run_id)
        self.assertEqual(kwargs["run_dir"], self.runs / run_id)
        self.assertEqual(kwargs["foreground"], "normal")
        self.assertFalse(kwargs["require_capture"])
        self.assertEqual(kwargs["wait_ready_s"], 0)
        self.assertFalse(kwargs["ensure"])
        self.assertIsNone(kwargs["input_plan"])
        self.assertFalse(kwargs["post_capture"])
        self.assertFalse(kwargs["restore"])
        self.assertTrue(kwargs["normal_mode"])
        self.assertEqual(len(captured["client"].screenshots), 1)
        self.assertEqual(captured["client"].taps,
                         [{"buttons": ["MINUS", "ZR"],
                           "duration_ms": 1800}])
        summary = json.loads(
            (self.runs / run_id / "normal-launch-summary.json").read_text())
        self.assertTrue(summary["observerComplete"])
        self.assertEqual(summary["observer"]["missingEvidence"], [])
        self.assertEqual(summary["result"]["verdict"], "PASS")
        self.assertFalse(summary["restorePerformed"])
        self.assertTrue(summary["restoreRequired"])
        self.assertFalse(summary["failureRecoveryRequired"])


if __name__ == "__main__":
    unittest.main()
