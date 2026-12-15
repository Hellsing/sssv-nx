"""Console-free tests for the trademark-frame one-shot screenshot observer."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

import hil_switch as hil
import observe_trademark as obs

RUN_ID = "nxlink-20261215-113348-ci5k"
PRIOR_STDOUT = (Path(__file__).resolve().parents[2] / "out" / "hil" / "runs" /
                RUN_ID / "nxlink.stdout.log")


def presented(frame: int, seq: int | None = None, draws: int = 1,
              rects: int = 38) -> str:
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame={frame} seq={seq} "
            f"draws={draws} rects={rects} arena_peak=784")


def live_text(*lines: str) -> str:
    return "\n".join(("RUN_ID=" + RUN_ID, *lines)) + "\n"


class FakeClient:
    """Minimal SwitchClient surface used by the observer, no console access."""

    def __init__(self, outcome="ok", timeout=15.0):
        self.timeout = timeout
        self.outcome = outcome
        self.calls = []
        self.seen_timeouts = []

    def save_screenshot(self, run_dir=None, label="screen", force=False):
        self.calls.append({"run_dir": run_dir, "label": label, "force": force})
        self.seen_timeouts.append(self.timeout)
        if self.outcome == "guard":
            raise hil.HilError(
                "refusing screenshot while Sphaira's netloader is active "
                "(known capture hazard); use the discovery probe for state, "
                "or pass force")
        if self.outcome == "error":
            raise hil.HilError("HTTP 503 from /screenshot: service unavailable")
        if self.outcome == "oserror":
            raise OSError("disk full")
        if self.outcome == "write":
            folder = Path(run_dir)
            folder.mkdir(parents=True, exist_ok=True)
            path = folder / "trademark-test.jpg"
            # Minimal valid-dimension JPEG-like payload; dimensions parser
            # reads only the SOF0 segment.
            data = bytes.fromhex(
                "ffd8ffc000110800f0014003012200021101031101ffd9")
            path.write_bytes(data)
            return {"path": str(path), "bytes": len(data),
                    "sha256": __import__("hashlib").sha256(data).hexdigest().upper(),
                    "capturedUtc": "2026-12-15T12:00:00Z"}
        return {"path": str(Path(run_dir) / "unused.jpg"), "bytes": 0,
                "sha256": "", "capturedUtc": "2026-12-15T12:00:00Z"}


class EligibleReplayTest(unittest.TestCase):
    def test_predicate_matches_exact_spec_and_growing_prefixes(self):
        text = live_text(presented(10), presented(11), presented(12),
                         presented(48), presented(49))
        # Only complete lines count; frame 11 is the first eligible line.
        self.assertFalse(obs.eligible(text.split("frame=11")[0], RUN_ID))
        lines = text.splitlines(keepends=True)
        states = []
        for i in range(1, len(lines) + 1):
            states.append(obs.eligible("".join(lines[:i]), RUN_ID))
        self.assertEqual(states, [False, False, True, True, True, False])

    def test_actual_prior_stdout_replays_through_growing_prefixes(self):
        if not PRIOR_STDOUT.is_file():
            self.skipTest("session-20 prior stdout not present")
        full = PRIOR_STDOUT.read_text(encoding="utf-8", errors="replace")
        # Replaying every byte is slow; replay every line boundary and a
        # selection of partial lines inside the trigger window.
        lines = full.splitlines(keepends=True)
        seen = []
        for i in range(1, len(lines) + 1):
            prefix = "".join(lines[:i])
            seen.append(obs.eligible(prefix, RUN_ID))
        self.assertIn(True, seen)
        first_true = seen.index(True)
        self.assertTrue(seen[0] is False)
        # First eligible prefix ends on frame 11 seq 10; window closes after 48.
        self.assertTrue(lines[first_true].strip().startswith(
            "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=11 seq=10"))
        next_presented = next(line for line in lines[first_true + 1:]
                              if line.startswith("SSSV_NATIVE_GFX_SPRITE_PRESENTED "))
        self.assertTrue(next_presented.strip().startswith(
            "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=12 seq=11"))
        # After the final frame 248 line the predicate is false again.
        self.assertFalse(seen[-1])
        # Partial line at the start of frame 11 is not yet eligible.
        partial = "".join(lines[:first_true]) + lines[first_true][:20]
        self.assertFalse(obs.eligible(partial, RUN_ID))

    def test_partial_stale_late_duplicate_error_and_exit_cases(self):
        good = live_text(presented(11))
        self.assertTrue(obs.eligible(good, RUN_ID))
        # Partial lines / missing RUN_ID / duplicate RUN_ID.
        self.assertFalse(obs.eligible("RUN_ID=" + RUN_ID + "\n" +
                                      presented(11)[:30], RUN_ID))
        self.assertFalse(obs.eligible(presented(11) + "\n", RUN_ID))
        self.assertFalse(obs.eligible("RUN_ID=stale\n" + presented(11) + "\n",
                                      RUN_ID))
        self.assertFalse(obs.eligible(
            "RUN_ID=" + RUN_ID + "\nRUN_ID=" + RUN_ID + "\n" +
            presented(11) + "\n", RUN_ID))
        self.assertFalse(obs.eligible(good, "nxlink-other"))
        # Late / misnumbered / wrong shape frames.
        self.assertFalse(obs.eligible(live_text(presented(10)), RUN_ID))
        self.assertFalse(obs.eligible(live_text(presented(49)), RUN_ID))
        self.assertFalse(obs.eligible(live_text(presented(11, seq=11)), RUN_ID))
        self.assertFalse(obs.eligible(live_text(presented(11, draws=2)), RUN_ID))
        self.assertFalse(obs.eligible(live_text(presented(11, rects=37)), RUN_ID))
        # Older frame stays visible but a newer ineligible line overrides it.
        self.assertFalse(obs.eligible(
            live_text(presented(11), "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=60 seq=59 draws=1 rects=38 arena_peak=784"),
            RUN_ID))
        # Error and exit markers after RUN_ID close the window.
        for stop in ("SSSV_NATIVE_OVERLAY load=0",
                     "SSSV_NATIVE_GFX_REPORT accepted=1",
                     "SSSV_NATIVE_GFX_TRANSLATE_FAIL opcode=9",
                     "SSSV_NATIVE_GAME failure reason=overlay2-not-linked",
                     "SSSV_NATIVE_VERDICT FAIL reason=x",
                     "SSSV_NATIVE_RESULT FAIL",
                     "RESULT: FAIL",
                     "APP_EXIT=clean",
                     "SSSV_NATIVE_APP_EXIT status=clean"):
            self.assertFalse(obs.eligible(live_text(presented(11), stop), RUN_ID),
                             stop)
        # CRLF line endings are accepted on complete lines.
        self.assertTrue(obs.eligible(
            ("RUN_ID=" + RUN_ID + "\n" + presented(11) + "\r\n"), RUN_ID))


class ObserverTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()
        self.stdout = self.run_dir / "nxlink.stdout.log"
        self.text = live_text(presented(11))
        self.stdout.write_text(self.text, encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def make_observer(self, timeout_s=90):
        return obs.TrademarkObserver(
            RUN_ID, self.stdout, self.run_dir, timeout_s=timeout_s)

    def test_one_shot_guarded_capture_force_false_timeout_and_record(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, self.text, 1000.0, False)
        self.assertEqual(client.calls, [])
        observer(client, self.text, 1000.0, True)
        self.assertEqual(len(client.calls), 1)
        call = client.calls[0]
        self.assertFalse(call["force"])
        self.assertEqual(Path(call["run_dir"]).resolve(), self.run_dir.resolve())
        self.assertLessEqual(client.seen_timeouts[0], 5.0)
        self.assertEqual(client.timeout, 15.0)  # restored in finally
        # Second callback is a no-op: one-shot flag stays set.
        observer(client, self.text, 1100.0, True)
        self.assertEqual(len(client.calls), 1)
        record = json.loads((self.run_dir / "observer.json").read_text())
        self.assertEqual(record["triggerFrame"], 11)
        self.assertEqual(record["latestFrameBeforeRequest"]["frame"], 11)
        self.assertEqual(record["capture"]["width"], 320)
        self.assertEqual(record["capture"]["height"], 240)
        self.assertTrue(record["capture"]["sha256"])
        self.assertEqual(record["outcome"], "captured")
        self.assertIn("requestUtc", record)
        self.assertIn("returnUtc", record)
        self.assertIn("triggerUtc", record)

    def test_flag_set_before_io_and_failure_does_not_retry(self):
        client = FakeClient(outcome="error")
        observer = self.make_observer()
        observer(client, self.text, 1000.0, True)
        self.assertEqual(len(client.calls), 1)
        self.assertEqual(client.timeout, 15.0)
        observer(client, self.text, 1200.0, True)
        self.assertEqual(len(client.calls), 1)
        record = json.loads((self.run_dir / "observer.json").read_text())
        self.assertEqual(record["outcome"], "capture-error")
        self.assertIn("503", record["captureError"])

    def test_guard_refusal_is_respected_and_oserror_is_local(self):
        for outcome in ("guard", "oserror"):
            client = FakeClient(outcome=outcome)
            observer = self.make_observer()
            observer(client, self.text, 1000.0, True)
            self.assertEqual(len(client.calls), 1)
            self.assertFalse(client.calls[0]["force"])
            self.assertEqual(client.timeout, 15.0)
            record = json.loads((self.run_dir / "observer.json").read_text())
            if outcome == "guard":
                self.assertTrue(record["guardRefused"])
                self.assertEqual(record["outcome"], "guard-refused")
            else:
                self.assertEqual(record["outcome"], "capture-error")
                self.assertIn("disk full", record["captureError"])

    def test_fresh_log_termination_recheck_prevents_capture(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        # The callback text still looks eligible, but the freshest stdout log
        # already carries a terminal marker by the time the observer rechecks.
        self.stdout.write_text(
            live_text(presented(11), "SSSV_NATIVE_APP_EXIT status=clean"),
            encoding="utf-8")
        observer(client, self.text, 1000.0, True)
        self.assertEqual(client.calls, [])
        record = json.loads((self.run_dir / "observer.json").read_text())
        self.assertEqual(record["outcome"], "terminated-before-capture")
        self.assertTrue(record["terminatedBeforeCapture"])

    def test_small_timeout_fits_remaining_budget_and_is_restored(self):
        client = FakeClient(outcome="write", timeout=0.5)
        observer = self.make_observer(timeout_s=90)
        observer(client, self.text, 89500.0, True)
        self.assertLessEqual(client.seen_timeouts[0], 0.5)
        self.assertGreater(client.seen_timeouts[0], 0.0)
        self.assertEqual(client.timeout, 0.5)

    def test_finalize_records_subsequent_frames(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, self.text, 1000.0, True)
        self.stdout.write_text(
            self.text + presented(12) + "\n" + presented(13) + "\n" +
            "SSSV_NATIVE_APP_EXIT status=clean\n", encoding="utf-8")
        observer.finalize()
        record = json.loads((self.run_dir / "observer.json").read_text())
        frames = [f["frame"] for f in record["subsequentFrames"]]
        self.assertEqual(frames, [12, 13])
        self.assertTrue(record["finalTerminationLine"].startswith(
            "SSSV_NATIVE_APP_EXIT"))


if __name__ == "__main__":
    unittest.main()
