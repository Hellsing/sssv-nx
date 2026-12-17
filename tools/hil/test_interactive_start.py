"""Console-free tests for the separately identified interactive START mode."""

from __future__ import annotations

import hashlib
import io
import json
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

import hil_switch as hil
import interactive_start as iv
import observe_production as op
import test_observe_production as top

RUN_ID = "nxlink-20261217-010000-interactive"
REPO = Path(__file__).resolve().parents[2]
JPEG = bytes.fromhex("ffd8ffc000110800f0014003012200021101031101ffd9")


def scene_line(frame: int, *, src: int = 1, state: int = 3,
               overlay_state: int = 1, ctrl: int = 1, tcnt: int = 0,
               pwin: int = 1, pdrawn: int = 1, spin: int = 0,
               nidx: int = 0, timer: int = 0, level: int = 0,
               overlay_id: int = 0, sprogress: int = 0, input_mode: int = 0,
               attract: int = 0, camui: int = 0, menu0: int = 0,
               init: int = 0, c0426: int = 0, ready: int = 1, pad: int = 0,
               g00c: int = 0, g020: int = 0, pending: int = 0) -> str:
    return top.scene(frame, src=src, state=state, overlay_state=overlay_state,
                     ctrl=ctrl, tcnt=tcnt, pwin=pwin, pdrawn=pdrawn, spin=spin,
                     nidx=nidx, timer=timer, level=level,
                     overlay_id=overlay_id, sprogress=sprogress,
                     input_mode=input_mode, attract=attract, camui=camui,
                     menu0=menu0, init=init, c0426=c0426, ready=ready, pad=pad,
                     g00c=g00c, g020=g020, pending=pending)


def live(*lines: str, run_id: str = RUN_ID) -> str:
    return "\n".join(("RUN_ID=" + run_id, *lines)) + "\n"


def completion_lines() -> list[str]:
    return [
        "SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=58231 fnv=1234ABCD",
        scene_line(1103, ready=1, pad=0x1000, tcnt=0),
        scene_line(1104, state=10, pwin=0, pdrawn=0, ready=0,
                   pad=0, g00c=31, pending=0),
        scene_line(1135, state=10, pwin=0, pdrawn=0, ready=0,
                   pad=0, g00c=0, pending=1),
        scene_line(1136, src=2, state=0, overlay_state=2, ctrl=0,
                   tcnt=0, pwin=0, pdrawn=0, ready=0, g00c=0,
                   g020=0, level=0, overlay_id=0, menu0=1, init=0),
    ]


class FakeClient:
    def __init__(self, tap_error=None, tap_response=None,
                 capture_error=None, capture_result=None, on_capture=None):
        self.timeout = 15.0
        self.taps = []
        self.captures = []
        self.tap_error = tap_error
        self.tap_response = tap_response
        self.capture_error = capture_error
        self.capture_result = capture_result
        self.on_capture = on_capture
        self.seen_timeouts = []

    def tap(self, buttons, duration_ms=100):
        self.seen_timeouts.append(self.timeout)
        self.taps.append({"buttons": list(buttons), "duration_ms": duration_ms})
        if self.tap_error is not None:
            raise self.tap_error
        if self.tap_response is not None:
            return self.tap_response
        return {"ok": True, "buttons": list(buttons), "durationMs": duration_ms}

    def save_screenshot(self, run_dir=None, label="screen", force=False):
        self.captures.append({"run_dir": str(run_dir), "label": label,
                              "force": force})
        if self.on_capture is not None:
            self.on_capture()
        if self.capture_error is not None:
            raise self.capture_error
        if self.capture_result is not None:
            return self.capture_result
        folder = Path(run_dir)
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / f"{label}-test.jpg"
        path.write_bytes(JPEG)
        return {"path": str(path), "bytes": len(JPEG),
                "sha256": hashlib.sha256(JPEG).hexdigest().upper(),
                "capturedUtc": "2026-12-17T01:00:00Z"}


class InteractiveObserverTest(unittest.TestCase):
    def make_observer(self, tmp: Path, timeout_s=150):
        stdout = tmp / "nxlink.stdout.log"
        stdout.write_text("", encoding="utf-8")
        return iv.InteractiveStartObserver(RUN_ID, stdout, tmp,
                                           timeout_s=timeout_s), stdout

    def run_full(self, client=None, timeout_s=150, elapsed_ms=36000.0):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        observer, stdout = self.make_observer(root, timeout_s=timeout_s)
        client = client or FakeClient()
        lines = [scene_line(1102, ready=1, pad=0)] + completion_lines()
        text = live(*lines)
        stdout.write_text(text, encoding="utf-8")
        observer.observe(client, text, elapsed_ms, True)
        return observer, client, root, stdout, text

    def test_ready_predicate_requires_all_start_guard_fields(self):
        base = {
            "src": 1, "state": 3, "overlay_state": 1, "ctrl": 1,
            "spin": 0, "start_ready": 1, "guard00c": 0, "guard020": 0,
            "pad": 0, "pwin": 1, "pdrawn": 1, "tcnt": 0,
            "transition_pending": 0}
        self.assertTrue(iv.is_start_ready_scene(base))
        for key, value in (("src", 2), ("state", 10), ("overlay_state", 2),
                           ("ctrl", 0), ("spin", 1), ("start_ready", 0),
                           ("guard00c", 1), ("guard020", 1),
                           ("pad", 0x1000), ("pwin", 0), ("pdrawn", 0),
                           ("tcnt", 1800), ("transition_pending", 1)):
            changed = dict(base)
            changed[key] = value
            self.assertFalse(iv.is_start_ready_scene(changed),
                             f"{key}={value} must not be start-ready")

    def test_visible_press_start_without_guard_evidence_never_taps(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            # Old-style PRESS START visibility: ready=0 and a nonzero guard.
            text = live(scene_line(1102, ready=0, g020=1),
                        top.scene(1103, src=1, state=3, overlay_state=1,
                                  ctrl=1, tcnt=1, pwin=1, pdrawn=1))
            stdout.write_text(text, encoding="utf-8")
            observer(client, text, 36000.0, True)
            check = observer.observe(client, text, 36000.0, True)
            self.assertFalse(check)
            self.assertEqual(client.taps, [])
            self.assertFalse(observer.record["inputTapped"])

    def test_single_tap_and_complete_causal_sequence(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            lines = [scene_line(1102, ready=1, pad=0)]
            text = live(*lines)
            stdout.write_text(text, encoding="utf-8")
            check = observer.observe(client, text, 35800.0, True)
            self.assertTrue(check)
            self.assertEqual(len(client.taps), 1)
            self.assertEqual(client.taps[0]["buttons"], ["PLUS"])
            self.assertLessEqual(client.taps[0]["duration_ms"], 2000)
            self.assertTrue(observer.record["inputTapped"])
            self.assertTrue(observer.record["inputSent"]["ok"])
            # Repeated callback polls must never send a second input.
            observer.observe(client, text, 35900.0, True)
            self.assertEqual(len(client.taps), 1)

            lines.extend(completion_lines())
            text = live(*lines)
            stdout.write_text(text, encoding="utf-8")
            observer.observe(client, text, 36200.0, True)
            self.assertTrue(observer.record["events"]["startBitSeen"])
            self.assertTrue(observer.record["events"]["transitionEntered"])
            self.assertTrue(observer.record["events"]["transitionPending"])
            self.assertTrue(observer.record["events"]["overlay2AfterTransition"])
            self.assertEqual(len(client.captures), 1)
            self.assertEqual(client.captures[0]["label"], "post_start")
            self.assertEqual(observer.record["postStartCapture"]["outcome"],
                             "captured")
            self.assertTrue(
                observer.record["postStartCapture"]["capture"]["localVerified"])
            self.assertTrue(
                observer.record["postStartCapture"]["sceneVerified"])
            self.assertTrue(observer.record["fbSyncOk"])
            self.assertEqual(observer.record["fbSyncOk"][0]["nonzero"], 58231)
            record = observer.finalize()
            self.assertTrue(record["finalLogIdentityValid"])
            self.assertTrue(record["observerComplete"])
            self.assertEqual(record["missingEvidence"], [])

    def test_zero_nonzero_readback_does_not_complete(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            lines = [
                scene_line(1102, ready=1, pad=0),
                "SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=0 fnv=00000000",
                scene_line(1103, ready=1, pad=0x1000),
                scene_line(1104, state=10, pwin=0, pdrawn=0, ready=0,
                           pad=0, g00c=31, pending=0),
                scene_line(1135, state=10, pwin=0, pdrawn=0, ready=0,
                           pad=0, g00c=0, pending=1),
                scene_line(1136, src=2, state=0, overlay_state=2, ctrl=0,
                           tcnt=0, pwin=0, pdrawn=0, ready=0, g00c=0,
                           g020=0),
            ]
            text = live(*lines)
            stdout.write_text(text, encoding="utf-8")
            observer.observe(client, text, 36000.0, True)
            record = observer.finalize()
            self.assertTrue(record["finalLogIdentityValid"])
            self.assertFalse(record["observerComplete"])
            self.assertIn("fb-sync", record["missingEvidence"])

    def test_conclusive_absence_before_start_suppresses_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            lines = [
                scene_line(2902, state=3, tcnt=1800, pwin=0, pdrawn=0,
                           ready=0, pad=0),
                "SSSV_NATIVE_RESULT FAIL",
                "RESULT: FAIL",
                "APP_EXIT=clean",
            ]
            text = live(*lines)
            stdout.write_text(text, encoding="utf-8")
            observer.observe(client, text, 70000.0, True)
            self.assertEqual(client.taps, [])
            self.assertEqual(observer.record["inputTapError"], None)
            record = observer.finalize()
            self.assertFalse(record["observerComplete"])

    def test_tap_error_is_recorded_and_never_retried(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient(tap_error=hil.HilError("input failed"))
            text = live(scene_line(1102, ready=1, pad=0))
            stdout.write_text(text, encoding="utf-8")
            check = observer.observe(client, text, 36000.0, True)
            self.assertTrue(check)
            self.assertTrue(observer.record["inputTapped"])
            self.assertIn("input failed", observer.record["inputTapError"])
            observer.observe(client, text, 36100.0, True)
            self.assertEqual(len(client.taps), 1)

    def test_tap_response_requires_explicit_ok_true(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient(tap_response={"result": "unexpected"})
            text = live(scene_line(1102, ready=1, pad=0))
            stdout.write_text(text, encoding="utf-8")
            observer.observe(client, text, 36000.0, True)
            self.assertFalse(observer.record["inputSent"]["ok"])
            self.assertEqual(observer.record["inputTapError"],
                             "tap response not ok")
            record = observer.finalize()
            self.assertIn("input-sent", record["missingEvidence"])
            self.assertIn("input-tap-error", record["missingEvidence"])

    def test_same_build_markers_without_ready_field_are_rejected(self):
        old_line = ("SSSV_NATIVE_SCENE_PRESENTED frame=1102 seq=1101 src=1 "
                    "state=3 overlay_state=1 ctrl=1 tcnt=0 pwin=1 pdrawn=1 "
                    "spin=0 nidx=0 timer=0 level=0 overlay_id=0 progress=0 "
                    "input_mode=0 attract=0 camui=0 menu0=0 init=0 c0426=0")
        text = live(old_line)
        self.assertFalse(op._parse_scene(old_line))
        self.assertNotIn("ready", text)

    def test_missing_or_failed_post_start_capture_blocks_completion(self):
        def during_capture_append(root, stdout):
            def hook():
                with stdout.open("a", encoding="utf-8") as handle:
                    handle.write(scene_line(1137, src=2, state=0,
                                            overlay_state=2, ctrl=0,
                                            tcnt=0, pwin=0, pdrawn=0,
                                            ready=0, g00c=0, g020=0,
                                            level=36, overlay_id=0) + "\n")
            return hook

        scenarios = [
            ("timed-out-before-request", 150, 160000.0, "timeout", None),
            ("guard-refused", 150, 36000.0, "client",
             hil.HilError("refusing screenshot while Sphaira's netloader is active")),
            ("capture-error", 150, 36000.0, "client",
             hil.HilError("camera failed")),
            ("capture-unverified", 150, 36000.0, "client", None),
            ("transitioned-during-capture", 150, 36000.0, "append", None),
        ]
        for expected, timeout_s, elapsed_ms, kind, error in scenarios:
            with self.subTest(outcome=expected):
                tmp = tempfile.TemporaryDirectory()
                self.addCleanup(tmp.cleanup)
                root = Path(tmp.name)
                stdout_path = root / "nxlink.stdout.log"
                stdout_path.write_text("", encoding="utf-8")
                observer = iv.InteractiveStartObserver(
                    RUN_ID, stdout_path, root, timeout_s=timeout_s)
                lines = [scene_line(1102, ready=1, pad=0)] + completion_lines()
                text = live(*lines)
                stdout_path.write_text(text, encoding="utf-8")
                if kind == "timeout":
                    client = FakeClient()
                elif kind == "append":
                    client = FakeClient(
                        on_capture=during_capture_append(root, stdout_path))
                elif expected == "capture-unverified":
                    client = FakeClient(capture_result={
                        "path": str(root / "does-not-exist.jpg"),
                        "sha256": "0" * 64})
                else:
                    client = FakeClient(capture_error=error)
                observer.observe(client, text, elapsed_ms, True)
                stage = observer.record["postStartCapture"]
                self.assertEqual(stage["outcome"], expected)
                record = observer.finalize()
                self.assertFalse(record["observerComplete"])
                self.assertIn("post-start-capture", record["missingEvidence"])

    def test_pre_tap_fb_sync_does_not_satisfy_transition_evidence(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            lines = [
                "SSSV_NATIVE_FB_SYNC ok source=fb0 src=1280x720 nonzero=9 fnv=1",
                scene_line(1102, ready=1, pad=0),
            ] + [line for line in completion_lines()
                 if not line.startswith("SSSV_NATIVE_FB_SYNC")]
            text = live(*lines)
            stdout.write_text(text, encoding="utf-8")
            observer.observe(client, text, 36000.0, True)
            record = observer.finalize()
            self.assertFalse(record["observerComplete"])
            self.assertIn("fb-sync", record["missingEvidence"])

    def test_out_of_order_events_do_not_complete(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            lines = [
                scene_line(1102, ready=1, pad=0),
                scene_line(1103, state=10, pwin=0, pdrawn=0, ready=0,
                           pad=0, g00c=31, pending=0),
                scene_line(1135, src=2, state=0, overlay_state=2, ctrl=0,
                           tcnt=0, pwin=0, pdrawn=0, ready=0, g00c=0,
                           g020=0),
            ]
            text = live(*lines)
            stdout.write_text(text, encoding="utf-8")
            observer.observe(client, text, 36000.0, True)
            record = observer.finalize()
            self.assertFalse(record["observerComplete"])
            self.assertIn("startBitSeen", record["missingEvidence"])
            self.assertIn("transitionEntered", record["missingEvidence"])
            self.assertIn("post-start-capture", record["missingEvidence"])

    def test_finalize_reparses_fresh_log_events_and_fb_sync(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            observer, stdout = self.make_observer(root)
            client = FakeClient()
            ready_text = live(scene_line(1102, ready=1, pad=0))
            stdout.write_text(ready_text, encoding="utf-8")
            observer.observe(client, ready_text, 35800.0, True)
            self.assertTrue(observer.record["inputTapped"])
            # The transition lines only exist in the fresh log after the last
            # live callback (as when the process exits between polls).
            full_lines = [scene_line(1102, ready=1, pad=0)] + completion_lines()
            full_text = live(*full_lines)
            stdout.write_text(full_text, encoding="utf-8")
            fresh_lines = op._complete_lines(full_text)
            start = op._tail_after_run_id(fresh_lines, RUN_ID)
            records, _anomalies, malformed = op._scene_stream(
                fresh_lines, start)
            self.assertFalse(malformed)
            trigger = next(r for r in records if r["src"] == 2)
            observer._capture_post_start(client, 36000.0, trigger)
            record = observer.finalize()
            self.assertTrue(record["observerComplete"])
            self.assertEqual(record["missingEvidence"], [])
            self.assertTrue(record["events"]["overlay2AfterTransition"])
            self.assertTrue(record["fbSyncOk"])

    def test_launcher_wiring_preserves_passive_mode_and_single_tap(self):
        # The launcher must call run_nxlink with input_plan=None and the
        # interactive observer as conditional under the exclusive device lock.
        captured = {}

        def fake_run(client, **kwargs):
            captured["result_kwargs"] = kwargs
            observer = kwargs["conditional"]
            root = kwargs["run_dir"]
            root.mkdir(parents=True, exist_ok=True)
            text = live(scene_line(1102, ready=1, pad=0),
                        *completion_lines())
            (root / "nxlink.stdout.log").write_text(text, encoding="utf-8")
            observer(client, text, 36000.0, True)
            return {"verdict": "PASS", "inputCleared": True,
                    "inputsApplied": [], "inputPlan": [],
                    "runId": kwargs["run_id"]}

        class FakeContext:
            def __enter__(self):
                return self

            def __exit__(self, *exc):
                return False

        fake_client = FakeClient()
        args = ["--nro", "out/native/build-m04a-sdkfinal-s42/sssv-nx.nro",
                "--expected-sha256", "0F798824D2C53E32B6DD0684F9FB3763D479BE50318738F8689E64E9FFD34C0B"]
        with mock.patch.object(iv, "hil") as fake_hil, \
             mock.patch.object(iv.pr, "validate_inputs", return_value={
                 "local_nro": Path("dummy.nro"),
                 "expected": "0" * 64,
                 "remote": "/switch/sssv-game/sssv-nx.nro",
                 "log_path": "/switch/sssv-game/native-diag.log",
                 "run_id": RUN_ID,
                 "run_dir": Path(tempfile.mkdtemp()) / RUN_ID,
             }), \
             mock.patch.object(iv.nxr, "run_nxlink", side_effect=fake_run), \
             redirect_stdout(io.StringIO()):
            fake_hil.device_lock.return_value = FakeContext()
            fake_hil.new_run_id.return_value = RUN_ID
            fake_hil.SwitchClient.return_value = fake_client
            # We cannot validate the real NRO hash in a host-only unit test;
            # stub validate_inputs above and call main().
            rc = iv.main(args)
        self.assertEqual(rc, 0)
        self.assertIsNone(captured["result_kwargs"]["input_plan"])
        self.assertTrue(callable(captured["result_kwargs"]["conditional"]))
        self.assertFalse(captured["result_kwargs"]["post_capture"])
        self.assertFalse(captured["result_kwargs"]["restore"])
        self.assertFalse(captured["result_kwargs"]["require_capture"])
        self.assertEqual(captured["result_kwargs"]["remote_path"],
                         "/switch/sssv-game/sssv-nx.nro")


if __name__ == "__main__":
    unittest.main()
