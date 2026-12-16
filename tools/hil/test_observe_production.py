"""Console-free tests for the multi-stage production in-window observer."""

from __future__ import annotations

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import hil_switch as hil
import observe_production as op

RUN_ID = "nxlink-20261216-170000-test"
PRIOR_STDOUT = (Path(__file__).resolve().parents[2] / "out" / "hil" / "runs" /
                "nxlink-20261216-155557-ox92" / "nxlink.stdout.log")


def presented(frame: int, seq: int | None = None, draws: int = 1,
              rects: int = 38) -> str:
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame={frame} seq={seq} "
            f"draws={draws} rects={rects} arena_peak=784")


def progress(elapsed: int, frames: int, game_frames: int) -> str:
    return (f"SSSV_NATIVE_PROGRESS elapsed={elapsed} frames={frames} "
            f"game_frames={game_frames}")


OVERLAY0 = "SSSV_NATIVE_OVERLAY load=0 state=linked entry=2"
OVERLAY1 = "SSSV_NATIVE_OVERLAY load=1 state=linked entry=1"
LEVEL_ENTER = "SSSV_NATIVE_LEVEL enter level=36 bytes=4224"
LEVEL_RETURN = "SSSV_NATIVE_LEVEL return level=36"


def live_text(*lines: str, run_id: str = RUN_ID) -> str:
    return "\n".join(("RUN_ID=" + run_id, *lines)) + "\n"


def intro_prefix(*extra: str) -> list[str]:
    return [OVERLAY0, LEVEL_ENTER, LEVEL_RETURN, *extra]


TITLE_LINES = [presented(f) for f in range(11, 49)]  # frame 11..48 (38 rects)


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
            path = folder / f"{label}-test.jpg"
            data = bytes.fromhex(
                "ffd8ffc000110800f0014003012200021101031101ffd9")
            path.write_bytes(data)
            return {"path": str(path), "bytes": len(data),
                    "sha256": hashlib.sha256(data).hexdigest().upper(),
                    "capturedUtc": "2026-12-16T17:00:00Z"}
        return {"path": str(Path(run_dir) / "unused.jpg"), "bytes": 0,
                "sha256": "", "capturedUtc": "2026-12-16T17:00:00Z"}


class StagePredicateTest(unittest.TestCase):
    def test_trademark_uses_exact_existing_predicate(self):
        text = live_text(presented(11))
        stages = op.detect_stages(text, RUN_ID)
        self.assertIn("trademark", stages)
        self.assertEqual(stages["trademark"]["triggerLine"],
                         presented(11))
        self.assertEqual(stages["trademark"]["triggerLineIndex"], 1)
        # A live poll at frame 48 is still eligible and reports the latest
        # complete presented line.
        stages = op.detect_stages(live_text(*TITLE_LINES), RUN_ID)
        self.assertIn("trademark", stages)
        self.assertEqual(stages["trademark"]["triggerLine"], presented(48))
        self.assertEqual(stages["trademark"]["triggerLineIndex"],
                         len(TITLE_LINES))
        # The title window closes on frame 49 and on overlay load=0.
        self.assertNotIn("trademark", op.detect_stages(
            live_text(presented(10), presented(49)), RUN_ID))
        self.assertNotIn("trademark", op.detect_stages(
            live_text(presented(11), OVERLAY0), RUN_ID))
        self.assertNotIn("trademark", op.detect_stages(
            live_text(presented(11), run_id="other"), RUN_ID))

    def test_overlay2_intro_requires_boundary_and_progress(self):
        base = intro_prefix(progress(10, 643, 381))
        stages = op.detect_stages(live_text(*base), RUN_ID)
        self.assertIn("overlay2_intro", stages)
        self.assertEqual(stages["overlay2_intro"]["triggerLine"],
                         progress(10, 643, 381))
        self.assertEqual(stages["overlay2_intro"]["triggerLineIndex"],
                         1 + len(base) - 1)
        # Missing level return, missing progress, zero game_frames, or
        # already transitioned to overlay 1 must not trigger.
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(OVERLAY0, LEVEL_ENTER, progress(10, 643, 381)), RUN_ID))
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(*intro_prefix(progress(9, 643, 381))), RUN_ID))
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(*intro_prefix(progress(10, 643, 0))), RUN_ID))
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(*intro_prefix(progress(10, 643, 381), OVERLAY1)), RUN_ID))
        # Terminal markers close the stage.
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(*intro_prefix(progress(10, 643, 381)),
                      "SSSV_NATIVE_APP_EXIT status=clean"), RUN_ID))

    def test_post_562_requires_progress_30_after_intro_state(self):
        base = intro_prefix(progress(10, 643, 381), progress(20, 1634, 681),
                            progress(30, 2631, 981))
        stages = op.detect_stages(live_text(*base), RUN_ID)
        self.assertIn("post_562", stages)
        self.assertEqual(stages["post_562"]["triggerLine"],
                         progress(30, 2631, 981))
        self.assertNotIn("post_562", op.detect_stages(
            live_text(*intro_prefix(progress(10, 643, 381),
                                    progress(20, 1634, 681))), RUN_ID))
        self.assertNotIn("post_562", op.detect_stages(
            live_text(OVERLAY0, progress(10, 643, 381),
                      progress(20, 1634, 681), progress(30, 2631, 981)),
            RUN_ID))
        self.assertNotIn("post_562", op.detect_stages(
            live_text(*intro_prefix(progress(10, 643, 381),
                                    progress(20, 1634, 681),
                                    progress(30, 2631, 0))), RUN_ID))
        # Both progress 30 and the post-intro transition line are fine; the
        # trigger line remains the progress 30 marker.
        stages = op.detect_stages(live_text(
            *intro_prefix(progress(10, 643, 381), progress(20, 1634, 681),
                          progress(30, 2631, 981), OVERLAY1)), RUN_ID)
        self.assertIn("post_562", stages)
        self.assertEqual(stages["post_562"]["triggerLine"],
                         progress(30, 2631, 981))

    def test_title_screen_requires_load1_and_post_transition_sprites(self):
        base = intro_prefix(progress(10, 643, 381), progress(20, 1634, 681),
                            progress(30, 2631, 981), OVERLAY1)
        sprites = [presented(1524 + i, rects=56) for i in range(24)]
        self.assertNotIn("title_screen", op.detect_stages(
            live_text(*base, *sprites), RUN_ID))
        stages = op.detect_stages(
            live_text(*base, *sprites, presented(1548, rects=56)), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertEqual(stages["title_screen"]["triggerLine"],
                         presented(1548, rects=56))
        # Legal/trademark 38-rect sprites before load=1 do not count, nor do
        # malformed post-transition lines.
        self.assertNotIn("title_screen", op.detect_stages(
            live_text(*intro_prefix(), *[presented(f, rects=38)
                                         for f in range(11, 259)],
                      *[presented(1524 + i, rects=56) for i in range(6)]),
            RUN_ID))
        self.assertNotIn("title_screen", op.detect_stages(
            live_text(*base, *[presented(1524 + i, rects=38)
                               for i in range(30)]), RUN_ID))
        self.assertNotIn("title_screen", op.detect_stages(
            live_text(*base, *[presented(1524 + i, rects=56, draws=2)
                               for i in range(30)]), RUN_ID))


class EarlyOverlayOrderingTest(unittest.TestCase):
    def test_early_title_overlay_load1_does_not_hide_overlay2_intro(self):
        # Production startup logs overlay load=1 (overlay1/title) before the
        # level-36 overlay load=0. The later overlay0 intro must still trigger,
        # and title_screen must use the load=1 that occurs after overlay0.
        early1 = OVERLAY1
        base = [early1, *intro_prefix(progress(10, 784, 418))]
        stages = op.detect_stages(live_text(*base), RUN_ID)
        self.assertIn("overlay2_intro", stages)
        self.assertEqual(stages["overlay2_intro"]["triggerLine"],
                         progress(10, 784, 418))
        # The post-explanation load=1 is the one that starts the title/intro
        # overlay after the DMA intro.
        base2 = [early1, *intro_prefix(
            progress(10, 784, 418), progress(20, 1779, 718),
            progress(30, 2779, 1018), OVERLAY1,
            *[presented(1524 + i, rects=60) for i in range(25)])]
        stages = op.detect_stages(live_text(*base2), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertEqual(stages["title_screen"]["overlayLoadLineIndex"], 8)

    def test_actual_production_run_log_triggered_overlay2_intro(self):
        log = (Path(__file__).resolve().parents[2] / "out" / "hil" / "runs" /
               "nxlink-20261216-163433-puil" / "nxlink.stdout.log")
        if not log.is_file():
            self.skipTest("production baseline hardware log not present")
        lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
        run_id = "nxlink-20261216-163433-puil"
        idx = next(i for i, line in enumerate(lines)
                   if line.startswith("SSSV_NATIVE_PROGRESS elapsed=10 "))
        prefix = "\n".join(lines[:idx + 1]) + "\n"
        stages = op.detect_stages(prefix, run_id)
        self.assertIn("overlay2_intro", stages)
        self.assertEqual(stages["overlay2_intro"]["triggerLine"],
                         "SSSV_NATIVE_PROGRESS elapsed=10 frames=784 game_frames=418")
        self.assertTrue(any(line.startswith("SSSV_NATIVE_OVERLAY load=1 ")
                            for line in lines[:idx + 1]))


class ObserverTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()
        self.stdout = self.run_dir / "nxlink.stdout.log"
        self.set_text(live_text(presented(11)))

    def tearDown(self):
        self.tmp.cleanup()

    def set_text(self, text: str):
        self.text = text
        self.stdout.write_text(text, encoding="utf-8")

    def make_observer(self, timeout_s=90):
        return op.ProductionObserver(
            RUN_ID, self.stdout, self.run_dir, timeout_s=timeout_s)

    def read_record(self):
        return json.loads((self.run_dir / "observer.json").read_text())

    def test_title_capture_force_false_timeout_record_and_one_shot(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, self.text, 1000.0, False)
        self.assertEqual(client.calls, [])
        observer(client, self.text, 1000.0, True)
        self.assertEqual(len(client.calls), 1)
        self.assertEqual(client.calls[0]["label"], "trademark")
        self.assertFalse(client.calls[0]["force"])
        self.assertEqual(Path(client.calls[0]["run_dir"]).resolve(),
                         self.run_dir.resolve())
        self.assertLessEqual(client.seen_timeouts[0], 5.0)
        self.assertEqual(client.timeout, 15.0)
        observer(client, self.text, 1100.0, True)
        self.assertEqual(len(client.calls), 1)
        record = self.read_record()
        stage = record["stages"]["trademark"]
        self.assertTrue(stage["fired"])
        self.assertEqual(stage["triggerFrame"], 11)
        self.assertEqual(stage["triggerLineIndex"], 1)
        self.assertEqual(stage["capture"]["width"], 320)
        self.assertEqual(stage["capture"]["height"], 240)
        self.assertTrue(stage["capture"]["sha256"])
        self.assertEqual(stage["outcome"], "captured")

    def test_multi_stage_one_capture_per_callback_and_all_records(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        # 1. title stage
        observer(client, self.text, 1000.0, True)
        self.assertEqual([c["label"] for c in client.calls], ["trademark"])
        # 2. overlay2 intro stage
        self.set_text(live_text(*intro_prefix(progress(10, 643, 381))))
        observer(client, self.text, 10000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro"])
        # 3. post-562 stage
        self.set_text(live_text(*intro_prefix(
            progress(10, 643, 381), progress(20, 1634, 681),
            progress(30, 2631, 981))))
        observer(client, self.text, 30000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_562"])
        # 4. title screen stage after overlay load=1 and 25 sprite frames
        self.set_text(live_text(
            *intro_prefix(progress(10, 643, 381), progress(20, 1634, 681),
                          progress(30, 2631, 981), OVERLAY1,
                          *[presented(1524 + i, rects=56) for i in range(25)])))
        observer(client, self.text, 35000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_562",
                          "title_screen"])
        self.assertTrue(all(not c["force"] for c in client.calls))
        self.assertEqual(client.timeout, 15.0)
        record = self.read_record()
        for name in ("trademark", "overlay2_intro", "post_562",
                     "title_screen"):
            self.assertEqual(record["stages"][name]["outcome"], "captured")
            self.assertTrue(record["stages"][name]["capture"]["sha256"])
        self.assertEqual(record["stages"]["overlay2_intro"]["triggerLine"],
                         progress(10, 643, 381))
        self.assertEqual(record["stages"]["post_562"]["triggerLine"],
                         progress(30, 2631, 981))
        self.assertEqual(record["stages"]["title_screen"]["triggerFrame"], 1548)

    def test_fresh_log_termination_and_transition_prevent_capture(self):
        # Title stage: fresh log has terminal marker, callback text stale.
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        self.stdout.write_text(
            self.text + "SSSV_NATIVE_APP_EXIT status=clean\n", encoding="utf-8")
        observer(client, self.text, 5000.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "terminated-before-capture")
        self.assertTrue(stage["terminatedBeforeCapture"])

        # Overlay2 intro stage: fresh log already transitioned to overlay 1.
        self.set_text(live_text(
            *intro_prefix(progress(10, 643, 381), OVERLAY1)))
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        live = live_text(*intro_prefix(progress(10, 643, 381)))
        # stdout already contains OVERLAY1 from set_text above
        observer(client, live, 11000.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["overlay2_intro"]
        self.assertEqual(stage["outcome"], "transitioned-before-capture")
        self.assertTrue(stage["transitionedBeforeCapture"])
        self.assertFalse(stage["terminatedBeforeCapture"])

    def test_capture_errors_do_not_retry_and_timeout_is_restored(self):
        for outcome in ("error", "guard", "oserror"):
            with self.subTest(outcome=outcome):
                self.set_text(live_text(presented(11)))
                client = FakeClient(outcome=outcome)
                observer = self.make_observer()
                observer(client, self.text, 1000.0, True)
                self.assertEqual(len(client.calls), 1)
                self.assertFalse(client.calls[0]["force"])
                self.assertEqual(client.timeout, 15.0)
                observer(client, self.text, 1200.0, True)
                self.assertEqual(len(client.calls), 1)
                stage = self.read_record()["stages"]["trademark"]
                if outcome == "guard":
                    self.assertTrue(stage["guardRefused"])
                    self.assertEqual(stage["outcome"], "guard-refused")
                else:
                    self.assertEqual(stage["outcome"], "capture-error")

    def test_small_remaining_budget_clamps_and_restores_timeout(self):
        client = FakeClient(outcome="write", timeout=0.5)
        observer = self.make_observer(timeout_s=90)
        observer(client, self.text, 89500.0, True)
        self.assertLessEqual(client.seen_timeouts[0], 0.5)
        self.assertGreater(client.seen_timeouts[0], 0.0)
        self.assertEqual(client.timeout, 0.5)

    def test_finalize_records_final_termination(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, self.text, 1000.0, True)
        self.stdout.write_text(
            self.text + "SSSV_NATIVE_APP_EXIT status=clean\n", encoding="utf-8")
        observer.finalize()
        record = self.read_record()
        self.assertTrue(record["finalTerminationLine"].startswith(
            "SSSV_NATIVE_APP_EXIT"))

    def test_prior_session35_production_markers_drive_all_four_stages(self):
        if not PRIOR_STDOUT.is_file():
            self.skipTest("session-35 prior stdout not present")
        lines = PRIOR_STDOUT.read_text(encoding="utf-8",
                                       errors="replace").splitlines()
        run_id = "nxlink-20261216-155557-ox92"
        # Keep the production-visible portion before the terminal tail.
        cut = len(lines)
        for i, line in enumerate(lines):
            if line.startswith(("SSSV_NATIVE_GFX_REPORT", "SSSV_NATIVE_PRECHECK",
                                "SSSV_NATIVE_VERDICT", "SSSV_NATIVE_RESULT",
                                "RESULT:", "APP_EXIT=",
                                "SSSV_NATIVE_APP_EXIT")):
                cut = i
                break
        visible = lines[:cut]
        client = FakeClient(outcome="write")
        observer = op.ProductionObserver(
            run_id, self.stdout, self.run_dir, timeout_s=90)
        # Feed a live prefix ending at each stage's exact trigger line; the
        # fresh log matches that prefix so no later stop/terminal line exists.
        markers = [
            ("trademark", next(i for i, l in enumerate(visible)
                               if l.startswith(
                                   "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=11 "))),
            ("overlay2_intro", next(i for i, l in enumerate(visible)
                                    if l.startswith(
                                        "SSSV_NATIVE_PROGRESS elapsed=10 "))),
            ("post_562", next(i for i, l in enumerate(visible)
                              if l.startswith(
                                  "SSSV_NATIVE_PROGRESS elapsed=30 "))),
            ("title_screen", next(i for i, l in enumerate(visible)
                                  if l.startswith(
                                      "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=1549 "))),
        ]
        offset = 0
        for name, idx in markers:
            prefix = "\n".join(visible[:idx + 1]) + "\n"
            self.text = prefix
            self.stdout.write_text(prefix, encoding="utf-8")
            observer(client, prefix, 1000.0 + idx * 10.0, True)
            stage = observer.record["stages"][name]
            self.assertTrue(stage["fired"], name)
            self.assertEqual(stage["outcome"], "captured", name)
            offset += 1
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_562",
                          "title_screen"])


if __name__ == "__main__":
    unittest.main()
