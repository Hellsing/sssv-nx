"""Console-free tests for the normal-mode NXLink launch observer."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import normal_launch as nl
import observe_production as op
import test_observe_production as top

RUN_ID = "nxlink-20261217-120000-normal"


class FakeClient:
    def __init__(self, response=None, error=None):
        self.taps = []
        self.response = response
        self.error = error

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
    def make(self, tmp: Path, timeout_s=120):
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
        self.assertEqual(client.taps[0]["duration_ms"], 1000)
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

    def test_normal_args_validation_rejects_test_controls(self):
        self.assertIsNone(op._first_terminal_line([]))
        for bad in ("--seconds=120", "--stall-seconds=30", "--run-id=other",
                    "--seconds=120 --run-id=" + RUN_ID):
            with self.subTest(bad=bad):
                with self.assertRaises(Exception):
                    nl.pr.validate_normal_args(bad, RUN_ID)
        nl.pr.validate_normal_args("", RUN_ID)
        nl.pr.validate_normal_args("--run-id=" + RUN_ID, RUN_ID)


if __name__ == "__main__":
    unittest.main()
