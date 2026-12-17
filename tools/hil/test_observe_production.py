"""Console-free tests for the multi-stage production in-window observer.

The stages are driven by the production read-only scene marker
``SSSV_NATIVE_SCENE_PRESENTED`` emitted only after the renderer returned from
the presentation path. Sprite counts, overlay load lines, and progress lines
are never accepted as scene identity.
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import re
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path
from unittest import mock

import hil_switch as hil
import observe_production as op
import production_run as pr

RUN_ID = "nxlink-20261216-170000-test"
REPO = Path(__file__).resolve().parents[2]
SESSION35_STDOUT = REPO / "out" / "hil" / "runs" / \
    "nxlink-20261216-155557-ox92" / "nxlink.stdout.log"
SESSION36_STDOUT = REPO / "out" / "hil" / "runs" / \
    "nxlink-20261216-163433-puil" / "nxlink.stdout.log"
SESSION36_OBSERVER = REPO / "out" / "hil" / "runs" / \
    "nxlink-20261216-163433-puil" / "observer.json"


def presented(frame: int, seq: int | None = None, draws: int = 1,
              rects: int = 38) -> str:
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame={frame} seq={seq} "
            f"draws={draws} rects={rects} arena_peak=784")


def sprite_list(frame: int, seq: int | None = None, draws: int = 1,
                rects: int = 38) -> str:
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_GFX_SPRITE_LIST seq={seq} draws={draws} "
            f"rects={rects} arena_peak=784")


def progress(elapsed: int, frames: int, game_frames: int) -> str:
    return (f"SSSV_NATIVE_PROGRESS elapsed={elapsed} frames={frames} "
            f"game_frames={game_frames}")


def scene(frame: int, seq: int | None = None, src: int = 1, state: int = 0,
          overlay_state: int = 1, ctrl: int = 1, tcnt: int = 0,
          pwin: int = 0, pdrawn: int = 0, spin: int = 0, nidx: int = 0,
          timer: int = 0, level: int = 0, overlay_id: int = 0,
          sprogress: int = 0, input_mode: int = 0, attract: int = 0,
          camui: int = 0, menu0: int = 0, init: int = 0, c0426: int = 0,
          ready: int = 0, pad: int = 0, g00c: int = 0, g020: int = 0,
          pending: int = 0) -> str:
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_SCENE_PRESENTED frame={frame} seq={seq} src={src} "
            f"state={state} overlay_state={overlay_state} ctrl={ctrl} "
            f"tcnt={tcnt} pwin={pwin} pdrawn={pdrawn} spin={spin} "
            f"nidx={nidx} timer={timer} level={level} overlay_id={overlay_id} "
            f"progress={sprogress} input_mode={input_mode} attract={attract} "
            f"camui={camui} menu0={menu0} init={init} c0426={c0426} "
            f"ready={ready} pad={pad} g00c={g00c} g020={g020} pending={pending}")


def overlay2_scene(frame: int, level: int = 36, overlay_state: int = 2,
                   overlay_id: int = 0) -> str:
    return scene(frame, src=2, state=0, overlay_state=overlay_state,
                 ctrl=0, level=level, overlay_id=overlay_id, attract=10)


def title_scene(frame: int, tcnt: int = 0, ctrl: int = 1, pwin: int | None = None,
                pdrawn: int | None = None) -> str:
    if pwin is None:
        pwin = 1 if tcnt < 1800 else 0
    if pdrawn is None:
        pdrawn = 1 if (pwin and ctrl) else 0
    return scene(frame, src=1, state=3, overlay_state=1, ctrl=ctrl,
                 tcnt=tcnt, pwin=pwin, pdrawn=pdrawn, attract=0)


OVERLAY0 = "SSSV_NATIVE_OVERLAY load=0 state=linked entry=2"
OVERLAY1 = "SSSV_NATIVE_OVERLAY load=1 state=linked entry=1"
LEVEL_ENTER = "SSSV_NATIVE_LEVEL enter level=36 bytes=4224"
LEVEL_RETURN = "SSSV_NATIVE_LEVEL return level=36"


def live_text(*lines: str, run_id: str = RUN_ID) -> str:
    return "\n".join(("RUN_ID=" + run_id, *lines)) + "\n"


TITLE_LINES = [presented(f) for f in range(11, 49)]  # frame 11..48 (38 rects)


class FakeClient:
    """Minimal SwitchClient surface used by the observer, no console access."""

    def __init__(self, outcome="ok", timeout=15.0, on_capture=None):
        self.timeout = timeout
        self.outcome = outcome
        self.on_capture = on_capture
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
            if self.on_capture is not None:
                self.on_capture(label)
            return {"path": str(path), "bytes": len(data),
                    "sha256": hashlib.sha256(data).hexdigest().upper(),
                    "capturedUtc": "2026-12-16T17:00:00Z"}
        return {"path": str(Path(run_dir) / "unused.jpg"), "bytes": 0,
                "sha256": "", "capturedUtc": "2026-12-16T17:00:00Z"}


class StagePredicateTest(unittest.TestCase):
    def test_trademark_uses_exact_existing_predicate(self):
        # The exact frame 11..48 draw predicate is never sufficient by itself:
        # an authoritative presented scene marker (overlay-1 state 0,
        # overlay_state 1, no spin) is required.
        self.assertNotIn("trademark", op.detect_stages(
            live_text(presented(11)), RUN_ID))
        base_scene = scene(1, src=1, state=0)
        text = live_text(base_scene, presented(11))
        stages = op.detect_stages(text, RUN_ID)
        self.assertIn("trademark", stages)
        self.assertEqual(stages["trademark"]["triggerLine"],
                         presented(11))
        self.assertEqual(stages["trademark"]["triggerLineIndex"], 2)
        self.assertEqual(stages["trademark"]["sceneEvidence"],
                         "scene-marker+exact-trademark-window")
        # A conflicting, spinning, or overlay-transition scene invalidates
        # the trademark predicate.
        for bad_scene in (
                scene(1, src=1, state=2),
                scene(1, src=1, state=0, spin=1),
                scene(1, src=1, state=0, overlay_state=4)):
            self.assertNotIn("trademark", op.detect_stages(
                live_text(bad_scene, presented(11)), RUN_ID), bad_scene)
        # A live poll at frame 48 is still eligible and reports the latest
        # complete presented line.
        stages = op.detect_stages(
            live_text(base_scene, *TITLE_LINES), RUN_ID)
        self.assertIn("trademark", stages)
        self.assertEqual(stages["trademark"]["triggerLine"], presented(48))
        self.assertEqual(stages["trademark"]["triggerLineIndex"],
                         1 + len(TITLE_LINES))
        # The title window closes on frame 49 and on overlay load=0.
        self.assertNotIn("trademark", op.detect_stages(
            live_text(base_scene, presented(10), presented(49)), RUN_ID))
        self.assertNotIn("trademark", op.detect_stages(
            live_text(base_scene, presented(11), OVERLAY0), RUN_ID))
        self.assertNotIn("trademark", op.detect_stages(
            live_text(base_scene, presented(11), run_id="other"), RUN_ID))

    def test_overlay2_intro_requires_presented_scene_marker(self):
        # Legacy boundary/progress markers alone cannot establish scene state.
        legacy = live_text(OVERLAY0, LEVEL_ENTER, LEVEL_RETURN,
                           progress(10, 643, 381))
        self.assertNotIn("overlay2_intro", op.detect_stages(legacy, RUN_ID))
        # Initial overlay-1 load/scene before overlay-2 must not invalidate it.
        base = [OVERLAY1, scene(1, src=1, state=0), OVERLAY0, LEVEL_ENTER,
                LEVEL_RETURN, progress(10, 643, 381),
                overlay2_scene(262)]
        stages = op.detect_stages(live_text(*base), RUN_ID)
        self.assertIn("overlay2_intro", stages)
        stage = stages["overlay2_intro"]
        self.assertEqual(stage["triggerLine"], overlay2_scene(262))
        self.assertEqual(stage["triggerLineIndex"], 1 + len(base) - 1)
        self.assertEqual(stage["triggerFrame"], 262)
        self.assertEqual(stage["triggerSeq"], 261)
        self.assertEqual(stage["scene"]["src"], 2)
        self.assertEqual(stage["scene"]["level"], 36)
        self.assertEqual(stage["scene"]["overlay_id"], 0)
        # Wrong level, overlay id, or overlay-1 source is not the intro scene.
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(overlay2_scene(262, level=1)), RUN_ID))
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(overlay2_scene(262, overlay_id=1)), RUN_ID))
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(scene(262, src=1, state=0, level=36, overlay_id=0,
                            attract=10)), RUN_ID))
        # Terminal marker closes the stage.
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(overlay2_scene(262), "SSSV_NATIVE_APP_EXIT status=clean"),
            RUN_ID))
        # Partial scene line does not trigger.
        self.assertNotIn("overlay2_intro", op.detect_stages(
            live_text(overlay2_scene(262)[:40]), RUN_ID))

    def test_post_intro_requires_overlay2_then_presented_overlay1_scene(self):
        ev = [scene(1, src=1, state=0), OVERLAY0, LEVEL_RETURN,
              overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        stages = op.detect_stages(live_text(*ev), RUN_ID)
        self.assertIn("post_intro", stages)
        stage = stages["post_intro"]
        self.assertEqual(stage["triggerLine"], scene(1020, src=1, state=1,
                                                     attract=10))
        self.assertEqual(stage["triggerLineIndex"], 1 + len(ev) - 1)
        self.assertEqual(stage["overlay2ProofFrame"], 262)
        self.assertEqual(stage["scene"]["state"], 1)
        # Historical elapsed>=30 progress alone is not scene evidence, even
        # with overlay/level/progress markers and newscaster sprite frames.
        legacy = [OVERLAY0, LEVEL_RETURN, progress(10, 784, 418),
                  progress(20, 1779, 718), progress(30, 2779, 1018),
                  OVERLAY1, *[presented(1525 + i, rects=60) for i in range(40)]]
        stages = op.detect_stages(live_text(*legacy), RUN_ID)
        for name in ("post_intro", "title_screen", "press_start",
                     "newscaster", "overlay2_intro"):
            self.assertNotIn(name, stages)
        # Broadcast states 1, 2 and 9 all establish post_intro after level 36.
        for state in (1, 2, 9):
            stages = op.detect_stages(live_text(
                overlay2_scene(262),
                scene(1020, src=1, state=state, attract=10)), RUN_ID)
            self.assertIn("post_intro", stages, state)
            self.assertEqual(stages["post_intro"]["scene"]["state"], state)
        # Spin frames and loading state 6 are not post-intro content scenes.
        self.assertNotIn("post_intro", op.detect_stages(
            live_text(overlay2_scene(262),
                      scene(1020, src=1, state=2, spin=1, attract=0)), RUN_ID))
        self.assertNotIn("post_intro", op.detect_stages(
            live_text(overlay2_scene(262),
                      scene(1020, src=1, state=6, attract=10)), RUN_ID))
        # Overlay-1 scene before any overlay-2 intro is not post_intro.
        self.assertNotIn("post_intro", op.detect_stages(
            live_text(scene(1, src=1, state=0),
                      scene(500, src=1, state=1)), RUN_ID))

    def test_title_predicate_is_authoritative_scene_not_sprite_heuristic(self):
        base = [OVERLAY1, scene(1, src=1, state=0), OVERLAY0, LEVEL_RETURN,
                overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        # Newscaster with many large sprite draws must never satisfy title.
        newscaster = [scene(1525, src=1, state=2, attract=0, nidx=1,
                            timer=100)]
        many = [presented(1525 + i, rects=60) for i in range(40)]
        stages = op.detect_stages(live_text(*base, *newscaster, *many), RUN_ID)
        self.assertNotIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        # Old-style post-load1 sprite burst with no scene marker fails closed.
        no_scene = [OVERLAY0, LEVEL_RETURN, OVERLAY1,
                    *[presented(1525 + i, rects=60) for i in range(40)]]
        stages = op.detect_stages(live_text(*no_scene), RUN_ID)
        self.assertNotIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        # Logo pop-in / pre-logo / spin states are not title.
        for logo in (
                scene(1500, src=1, state=5, attract=0),
                scene(1500, src=1, state=6, attract=0),
                scene(1500, src=1, state=2, spin=1, attract=0),
                scene(1500, src=1, state=8, attract=0)):
            stages = op.detect_stages(
                live_text(*base, logo, *[presented(1500 + i, rects=60)
                                         for i in range(30)]), RUN_ID)
            self.assertNotIn("title_screen", stages, logo)
            self.assertNotIn("press_start", stages, logo)
        # Actual title screen (scene 3, no logo spin) is authoritative.
        title = title_scene(4700, tcnt=0, ctrl=1, pwin=1, pdrawn=1)
        stages = op.detect_stages(live_text(*base, title), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertIn("press_start", stages)
        self.assertEqual(stages["title_screen"]["triggerLine"], title)
        self.assertEqual(stages["title_screen"]["triggerFrame"], 4700)
        self.assertEqual(stages["title_screen"]["triggerSeq"], 4699)
        self.assertEqual(stages["title_screen"]["scene"]["state"], 3)
        # Spin during scene 3 still invalidates the title predicate.
        self.assertNotIn("title_screen", op.detect_stages(
            live_text(*base, scene(4700, src=1, state=3, spin=1,
                                   tcnt=0, pwin=1, pdrawn=1)), RUN_ID))
        # Overlay-2 source can never satisfy the overlay-1 title predicate.
        stages = op.detect_stages(live_text(
            *base, scene(4700, src=2, state=3, spin=0, tcnt=0, pwin=1,
                         pdrawn=1)), RUN_ID)
        self.assertNotIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        # A spinning newscaster frame is neither newscaster nor a title scene.
        spin = scene(1500, src=1, state=2, spin=1, attract=0)
        stages = op.detect_stages(live_text(*base, spin), RUN_ID)
        self.assertNotIn("newscaster", stages)
        self.assertNotIn("post_intro", stages)
        self.assertNotIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        # A spinning trademark scene record cannot satisfy trademark.
        self.assertNotIn("trademark", op.detect_stages(
            live_text(scene(1, src=1, state=0, spin=1), presented(11)),
            RUN_ID))

    def test_title_and_press_start_are_distinct_and_controller_gated(self):
        base = [overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        # Title with PRESS START drawn.
        drawn = title_scene(4700, tcnt=0, ctrl=1, pwin=1, pdrawn=1)
        stages = op.detect_stages(live_text(*base, drawn), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertIn("press_start", stages)
        self.assertEqual(stages["press_start"]["triggerLine"], drawn)
        self.assertEqual(stages["press_start"]["scene"]["pwin"], 1)
        self.assertEqual(stages["press_start"]["scene"]["pdrawn"], 1)
        self.assertEqual(stages["press_start"]["scene"]["ctrl"], 1)
        # Actual title state with timer >=1800: title remains, PRESS START is
        # neither eligible nor drawn.
        late = title_scene(6500, tcnt=1800, ctrl=1, pwin=0, pdrawn=0)
        stages = op.detect_stages(live_text(*base, late), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        self.assertEqual(stages["title_screen"]["scene"]["tcnt"], 1800)
        self.assertEqual(stages["title_screen"]["scene"]["pwin"], 0)
        # Disconnected controller: title is real, but PRESS START is not
        # eligible/drawn and must never be reported as a verified frame.
        disconnected = title_scene(4700, tcnt=0, ctrl=0, pwin=1, pdrawn=0)
        stages = op.detect_stages(live_text(*base, disconnected), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        self.assertEqual(stages["title_screen"]["scene"]["ctrl"], 0)
        self.assertEqual(stages["title_screen"]["scene"]["pdrawn"], 0)
        # Inconsistent marker claiming press drawn without controller is not
        # accepted as verified.
        fake = title_scene(4700, tcnt=0, ctrl=0, pwin=1, pdrawn=1)
        stages = op.detect_stages(live_text(*base, fake), RUN_ID)
        self.assertNotIn("press_start", stages)
        # Each PRESS START conjunct is independently necessary: eligibility
        # window, exact draw branch, timer <1800, and title source/state.
        for label, marker in (
                ("pwin0-drawn1", title_scene(4700, tcnt=0, ctrl=1,
                                             pwin=0, pdrawn=1)),
                ("pwin1-drawn0", title_scene(4700, tcnt=0, ctrl=1,
                                             pwin=1, pdrawn=0)),
                ("tcnt1800", title_scene(6500, tcnt=1800, ctrl=1,
                                         pwin=1, pdrawn=1)),
                ("state2", scene(4700, src=1, state=2, ctrl=1, tcnt=0,
                                 pwin=1, pdrawn=1)),
                ("src2", scene(4700, src=2, state=3, ctrl=1, tcnt=0,
                               pwin=1, pdrawn=1))):
            stages = op.detect_stages(live_text(*base, marker), RUN_ID)
            self.assertNotIn("press_start", stages, label)
            if label in ("pwin1-drawn0", "pwin0-drawn1"):
                # The title remains valid even when PRESS START is not drawn.
                self.assertIn("title_screen", stages, label)

    def test_duplicate_stale_malformed_and_unpresented_records(self):
        base = [overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        title = title_scene(4700, tcnt=0, ctrl=1, pwin=1, pdrawn=1)
        # Duplicate identical scene records are one piece of evidence, not two.
        stages = op.detect_stages(live_text(*base, title, title, title), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertEqual(stages["title_screen"]["triggerLineIndex"],
                         1 + len(base))
        # Stale (lower seq/frame) newscaster record after title cannot regress
        # the latest scene or create a new transition.
        stale = scene(100, src=1, state=2, attract=0)
        stages = op.detect_stages(live_text(*base, title, stale), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertIn("press_start", stages)
        self.assertNotIn("newscaster", stages)
        # Duplicate/stale sprite frames cannot stand in for title evidence.
        dup = [OVERLAY0, LEVEL_RETURN, OVERLAY1] + \
            [presented(1550, rects=60)] * 40
        self.assertNotIn("title_screen", op.detect_stages(live_text(*dup),
                                                          RUN_ID))
        # SPRITE_LIST is pre-presentation and never satisfies any stage.
        lists = [OVERLAY0, LEVEL_RETURN, OVERLAY1] + \
            [sprite_list(1550 + i, rects=60) for i in range(40)]
        stages = op.detect_stages(live_text(*lists), RUN_ID)
        for name in ("trademark", "overlay2_intro", "post_intro", "title_screen",
                     "press_start", "newscaster"):
            self.assertNotIn(name, stages)
        # A submitted-but-unpresented scene line is not a presented marker.
        submit_line = "SSSV_NATIVE_SCENE_SUBMIT " + title.split(" ", 1)[1]
        stages = op.detect_stages(live_text(*base, submit_line), RUN_ID)
        self.assertNotIn("title_screen", stages)
        # A malformed complete scene marker fails scene stages closed,
        # including zero frame and out-of-range source fields.
        for bad in (title.replace("state=3", "state=x"),
                    title.replace("frame=4700", "frame=0"),
                    title.replace("src=1", "src=3")):
            stages = op.detect_stages(live_text(*base, bad), RUN_ID)
            self.assertNotIn("title_screen", stages)
            self.assertNotIn("press_start", stages)

    def test_run_identity_required_in_callback_text(self):
        body = (scene(1, src=1, state=0), presented(11), overlay2_scene(262))
        for text, run in (
                ("\n".join(body) + "\n", RUN_ID),  # missing RUN_ID
                (live_text(*body, run_id="wrong"), RUN_ID),
                ("RUN_ID=" + RUN_ID + "\nRUN_ID=" + RUN_ID + "\n" +
                 "\n".join(body) + "\n", RUN_ID),
                (live_text(*body), "other-run"),
                (live_text(*body)[:-1], RUN_ID)):  # partial last line? ok
            stages = op.detect_stages(text, run)
            self.assertNotIn("overlay2_intro", stages)
            self.assertNotIn("title_screen", stages)


class ObserverTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()
        self.stdout = self.run_dir / "nxlink.stdout.log"
        self.set_text(live_text(scene(1, src=1, state=0), presented(11)))

    def tearDown(self):
        self.tmp.cleanup()

    def set_text(self, text: str):
        self.text = text
        self.stdout.write_text(text, encoding="utf-8")

    def append_fresh(self, line: str):
        with self.stdout.open("a", encoding="utf-8") as handle:
            handle.write(line + "\n")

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
        self.assertEqual(stage["triggerLineIndex"], 2)
        self.assertEqual(stage["capture"]["width"], 320)
        self.assertEqual(stage["capture"]["height"], 240)
        self.assertTrue(stage["capture"]["sha256"])
        self.assertTrue(stage["capture"]["localVerified"])
        self.assertTrue(stage["capture"]["sceneVerified"])
        self.assertEqual(stage["outcome"], "captured")

    def test_multi_stage_one_capture_per_callback_and_all_records(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        # 1. trademark stage (exact draw predicate + authoritative marker)
        observer(client, self.text, 1000.0, True)
        self.assertEqual([c["label"] for c in client.calls], ["trademark"])
        # 2. overlay2 intro stage
        self.set_text(live_text(
            scene(1, src=1, state=0), OVERLAY0, LEVEL_RETURN,
            overlay2_scene(262)))
        observer(client, self.text, 10000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro"])
        # 3. post-intro stage after overlay2 completion
        self.set_text(live_text(
            scene(1, src=1, state=0), OVERLAY0, LEVEL_RETURN,
            overlay2_scene(262), scene(1020, src=1, state=1, attract=10)))
        observer(client, self.text, 30000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_intro"])
        # 4. newscaster broadcast
        self.set_text(live_text(
            scene(1, src=1, state=0), OVERLAY0, LEVEL_RETURN,
            overlay2_scene(262), scene(1020, src=1, state=1, attract=10),
            scene(1525, src=1, state=2, attract=0, nidx=1, timer=100)))
        observer(client, self.text, 38000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_intro",
                          "newscaster"])
        # 5/6. actual title and PRESS START (two separate one-shot captures)
        self.set_text(live_text(
            scene(1, src=1, state=0), OVERLAY0, LEVEL_RETURN,
            overlay2_scene(262), scene(1020, src=1, state=1, attract=10),
            scene(1525, src=1, state=2, attract=0),
            title_scene(4700, tcnt=0, ctrl=1, pwin=1, pdrawn=1)))
        observer(client, self.text, 84000.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_intro",
                          "newscaster", "title_screen"])
        observer(client, self.text, 84500.0, True)
        self.assertEqual([c["label"] for c in client.calls],
                         ["trademark", "overlay2_intro", "post_intro",
                          "newscaster", "title_screen", "press_start"])
        self.assertTrue(all(not c["force"] for c in client.calls))
        self.assertEqual(client.timeout, 15.0)
        record = self.read_record()
        for name in op.STAGES:
            stage = record["stages"][name]
            self.assertEqual(stage["outcome"], "captured", name)
            self.assertTrue(stage["sceneVerified"], name)
            self.assertTrue(stage["capture"]["sha256"], name)
            self.assertTrue(stage["capture"]["localVerified"], name)
            self.assertTrue(stage["capture"]["sceneVerified"], name)
        self.assertEqual(record["stages"]["overlay2_intro"]["triggerFrame"], 262)
        self.assertEqual(record["stages"]["post_intro"]["triggerFrame"], 1020)
        self.assertEqual(record["stages"]["newscaster"]["triggerFrame"], 1525)
        self.assertEqual(record["stages"]["title_screen"]["triggerFrame"], 4700)
        self.assertEqual(record["stages"]["press_start"]["triggerFrame"], 4700)
        self.assertEqual(record["stages"]["press_start"]["scene"]["pdrawn"], 1)

    def test_disconnected_controller_never_yields_verified_press_start(self):
        disconnected = title_scene(4700, tcnt=0, ctrl=0, pwin=1, pdrawn=0)
        text = live_text(overlay2_scene(262),
                         scene(1020, src=1, state=1, attract=10),
                         disconnected)
        self.set_text(text)
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, text, 84000.0, True)
        # title_screen matches and may capture; press_start must not fire.
        labels = [c["label"] for c in client.calls]
        self.assertIn("title_screen", labels)
        self.assertNotIn("press_start", labels)
        observer(client, text, 84500.0, True)
        self.assertEqual([c["label"] for c in client.calls], labels)
        record = self.read_record()
        self.assertFalse(record["stages"]["press_start"]["fired"])
        self.assertEqual(record["stages"]["press_start"]["outcome"],
                         "not-triggered")
        # A synthetic callback text with only disconnected title cannot start
        # press_start either.
        self.assertNotIn("press_start", op.detect_stages(text, RUN_ID))

    def test_press_start_requires_connected_controller_marker(self):
        title = title_scene(4700, tcnt=0, ctrl=0, pwin=1, pdrawn=0)
        stages = op.detect_stages(
            live_text(overlay2_scene(262),
                      scene(1020, src=1, state=1, attract=10), title), RUN_ID)
        self.assertIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        record_title = stages["title_screen"]
        self.assertTrue(record_title["pressStartEligible"])
        self.assertFalse(record_title["controllerConnected"])
        self.assertFalse(record_title["pressStartDrawn"])
        drawn = title_scene(4700, tcnt=0, ctrl=1, pwin=1, pdrawn=1)
        stages = op.detect_stages(
            live_text(overlay2_scene(262),
                      scene(1020, src=1, state=1, attract=10), drawn), RUN_ID)
        self.assertIn("press_start", stages)
        self.assertTrue(stages["press_start"]["pressStartDrawn"])

    def test_fresh_log_termination_and_transition_prevent_capture(self):
        # Title/trademark stage: fresh log has terminal marker, callback text
        # stale.
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        self.stdout.write_text(
            self.text + "SSSV_NATIVE_APP_EXIT status=clean\n", encoding="utf-8")
        observer(client, self.text, 5000.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "terminated-before-capture")
        self.assertTrue(stage["terminatedBeforeCapture"])

        # Title scene: fresh log already transitioned to another scene.
        base = [overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        title_text = live_text(*base, title_scene(4700))
        self.set_text(title_text)
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        self.stdout.write_text(
            live_text(*base, title_scene(4700),
                      scene(4701, src=1, state=2, attract=0)) + "",
            encoding="utf-8")
        # Callback text is the earlier prefix; fresh log has a later scene.
        observer(client, title_text, 84000.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["title_screen"]
        self.assertEqual(stage["outcome"], "transitioned-before-capture")
        self.assertTrue(stage["transitionedBeforeCapture"])
        self.assertFalse(stage["sceneVerified"])

    def test_fresh_log_identity_invalid_fails_closed(self):
        title_text = live_text(overlay2_scene(262),
                               scene(1020, src=1, state=1, attract=10),
                               title_scene(4700))
        bad_fresh = (
            "\n".join(title_text.splitlines()) + "\n",  # placeholder replaced
        )
        bad_texts = [
            "\n".join(title_text.splitlines()[1:]) + "\n",  # missing RUN_ID
            title_text.replace("RUN_ID=" + RUN_ID, "RUN_ID=wrong", 1),
            title_text.replace("RUN_ID=" + RUN_ID,
                               "RUN_ID=" + RUN_ID + "\nRUN_ID=" + RUN_ID, 1),
            title_text + "RUN_ID=" + RUN_ID + "\n",  # duplicate after content
            "",
            "RUN_ID=" + RUN_ID,  # partial/no newline -> no stage
        ]
        del bad_fresh
        for bad in bad_texts:
            with self.subTest(bad=bad[:40]):
                self.set_text(title_text)
                # callback text triggers title; fresh log is broken
                self.stdout.write_text(bad, encoding="utf-8")
                client = FakeClient(outcome="write")
                observer = self.make_observer()
                observer(client, title_text, 84000.0, True)
                self.assertEqual(client.calls, [])
                stage = self.read_record()["stages"]["title_screen"]
                self.assertTrue(stage["fired"])
                self.assertIn(stage["outcome"],
                              ("fresh-log-identity-invalid",
                               "fresh-log-mismatch",
                               "scene-invalid-before-capture"))
                self.assertFalse(stage["sceneVerified"])

    def test_capture_overlapping_transition_or_termination_not_verified(self):
        base = [overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        text = live_text(*base, title_scene(4700))
        for label, addition, expected in (
                ("transition",
                 scene(4701, src=1, state=2, attract=0),
                 "transitioned-during-capture"),
                ("termination", "SSSV_NATIVE_APP_EXIT status=clean",
                 "terminated-during-capture")):
            with self.subTest(label=label):
                self.set_text(text)
                def on_capture(_label, addition=addition):
                    self.append_fresh(addition)
                client = FakeClient(outcome="write", on_capture=on_capture)
                observer = self.make_observer()
                observer(client, text, 84000.0, True)
                self.assertEqual(len(client.calls), 1)
                stage = self.read_record()["stages"]["title_screen"]
                self.assertEqual(stage["outcome"], expected)
                self.assertFalse(stage["sceneVerified"])
                self.assertTrue(stage["capture"]["localVerified"])
                self.assertFalse(stage["capture"]["sceneVerified"])
                if label == "transition":
                    self.assertTrue(stage["transitionedDuringCapture"])
                else:
                    self.assertTrue(stage["terminatedDuringCapture"])

    def test_valid_jpeg_is_not_a_verified_scene_without_scene_evidence(self):
        # A valid JPEG returned for an unverified scene must not become
        # outcome "captured".
        base = [overlay2_scene(262), scene(1020, src=1, state=1, attract=10)]
        text = live_text(*base, title_scene(4700))
        self.set_text(text)
        # Fresh log has a malformed scene line after the trigger; scene
        # validation must fail closed before any screenshot is requested.
        self.append_fresh("SSSV_NATIVE_SCENE_PRESENTED frame=9999 seq=9998 broken")
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, text, 84000.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["title_screen"]
        self.assertNotEqual(stage["outcome"], "captured")
        self.assertFalse(stage["sceneVerified"])

    def test_trademark_capture_survives_frame_window_advance_within_scene(self):
        base = live_text(scene(1, src=1, state=0), presented(13))
        self.set_text(base)
        def advance(_label):
            for frame in range(14, 100):
                self.append_fresh(presented(frame))
        client = FakeClient(outcome="write", on_capture=advance)
        observer = self.make_observer()
        observer(client, base, 4600.0, True)
        self.assertEqual(len(client.calls), 1)
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "captured")
        self.assertTrue(stage["sceneVerified"])
        self.assertTrue(stage["capture"]["sceneVerified"])

    def test_trademark_scene_transition_during_capture_invalidates(self):
        base = live_text(scene(1, src=1, state=0), presented(13))
        self.set_text(base)
        def transition(_label):
            self.append_fresh(scene(261, src=1, state=0, overlay_state=4,
                                    timer=260))
        client = FakeClient(outcome="write", on_capture=transition)
        observer = self.make_observer()
        observer(client, base, 4600.0, True)
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "transitioned-during-capture")
        self.assertTrue(stage["transitionedDuringCapture"])
        self.assertFalse(stage["sceneVerified"])

    def test_trademark_blank_gap_advance_invalidates_capture(self):
        # Source state 0 draws only while timer 11..248; frame 248 is the
        # conservative upper bound because timer 249..260 is a blank gap with
        # no new scene marker.
        base = live_text(scene(1, src=1, state=0), presented(13))
        self.set_text(base)
        def advance_to_gap(_label):
            for frame in range(14, 249):
                self.append_fresh(presented(frame))
        client = FakeClient(outcome="write", on_capture=advance_to_gap)
        observer = self.make_observer()
        observer(client, base, 4600.0, True)
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "scene-invalid-during-capture")
        self.assertFalse(stage["sceneVerified"])
        self.assertTrue(stage["capture"]["localVerified"])
        self.assertFalse(stage["capture"]["sceneVerified"])

    def test_scene_anomalies_are_persisted_not_evidence(self):
        base = live_text(scene(1, src=1, state=0), presented(13))
        self.set_text(base)
        def duplicate(_label):
            # Duplicate scene record after the trigger is ignored as evidence
            # but recorded as an anomaly in the observer artifact.
            self.append_fresh(scene(1, src=1, state=0))
        client = FakeClient(outcome="write", on_capture=duplicate)
        observer = self.make_observer()
        observer(client, base, 4600.0, True)
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "captured")
        self.assertTrue(stage["sceneVerified"])
        self.assertIn(
            {"lineIndex": 3, "kind": "stale-or-duplicate"},
            stage["freshLogAnomaliesAfterCapture"])

    def test_capture_errors_do_not_retry_and_timeout_is_restored(self):
        for outcome in ("error", "guard", "oserror"):
            with self.subTest(outcome=outcome):
                self.set_text(live_text(
                    scene(1, src=1, state=0), presented(11)))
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

    def test_small_client_timeout_clamps_capture_and_restores(self):
        client = FakeClient(outcome="write", timeout=0.5)
        observer = self.make_observer(timeout_s=90)
        observer(client, self.text, 80000.0, True)
        self.assertLessEqual(client.seen_timeouts[0], 0.5)
        self.assertGreater(client.seen_timeouts[0], 0.0)
        self.assertEqual(client.timeout, 0.5)

    def test_insufficient_remaining_budget_skips_capture(self):
        client = FakeClient(outcome="write", timeout=0.5)
        observer = self.make_observer(timeout_s=90)
        observer(client, self.text, 89500.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "timed-out-before-request")
        self.assertEqual(client.timeout, 0.5)

    def test_fresh_log_read_failure_fails_closed(self):
        self.stdout.unlink()
        self.stdout.mkdir()
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, self.text, 10000.0, True)
        self.assertEqual(client.calls, [])
        stage = self.read_record()["stages"]["trademark"]
        self.assertEqual(stage["outcome"], "fresh-log-unavailable")
        self.assertTrue(stage["freshLogUnavailable"])


class ObserverFinalizeAndReplayTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()
        self.stdout = self.run_dir / "nxlink.stdout.log"
        self.set_text(live_text(scene(1, src=1, state=0), presented(11)))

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

    def test_finalize_records_final_termination(self):
        client = FakeClient(outcome="write")
        observer = self.make_observer()
        observer(client, self.text, 1000.0, True)
        self.stdout.write_text(
            self.text + "SSSV_NATIVE_APP_EXIT status=clean\n", encoding="utf-8")
        observer.finalize()
        record = self.read_record()
        self.assertTrue(record["finalLogIdentityValid"])
        self.assertTrue(record["finalTerminationLine"].startswith(
            "SSSV_NATIVE_APP_EXIT"))

    @staticmethod
    def _sprite_presented_count_since_overlay1(lines: list[str]) -> int:
        load1 = next((i for i, line in enumerate(lines)
                      if line.startswith("SSSV_NATIVE_OVERLAY load=1 ")
                      and i > 0 and any(
                          x.startswith("SSSV_NATIVE_OVERLAY load=0 ")
                          for x in lines[:i])), None)
        if load1 is None:
            return 0
        count = 0
        for line in lines[load1 + 1:]:
            m = re.match(
                r"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=(\d+) seq=(\d+) "
                r"draws=(\d+) rects=(\d+) arena_peak=(\d+)", line.strip())
            if m and int(m.group(3)) == 1 and int(m.group(4)) >= 50:
                count += 1
        return count

    def test_session36_newscaster_false_positive_is_negative_control(self):
        if not SESSION36_STDOUT.is_file():
            self.skipTest("Session 36 production stdout fixture not present")
        log = SESSION36_STDOUT.read_text(encoding="utf-8", errors="replace")
        run_id = "nxlink-20261216-163433-puil"
        lines = log.splitlines()
        self.assertNotIn("SSSV_NATIVE_SCENE_PRESENTED", log)
        # The old heuristic fixture genuinely has >25 post-load1 sprite
        # frames, so the old predicate would have (and did) fire.
        self.assertGreaterEqual(
            self._sprite_presented_count_since_overlay1(lines), 25)
        # Replay the exact prefix ending at the old false-positive trigger
        # line frame=1550 seq=1549.
        idx = next(i for i, line in enumerate(lines)
                   if line.startswith(
                       "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=1550 "))
        prefix = "\n".join(lines[:idx + 1]) + "\n"
        stages = op.detect_stages(prefix, run_id)
        for name in ("title_screen", "press_start", "newscaster",
                     "post_intro", "overlay2_intro"):
            self.assertNotIn(name, stages)
        full_stages = op.detect_stages(log, run_id)
        for name in op.SCENE_STAGES:
            self.assertNotIn(name, full_stages)
        # The historical observer artifact is the recorded false positive.
        if SESSION36_OBSERVER.is_file():
            rec = json.loads(SESSION36_OBSERVER.read_text(encoding="utf-8"))
            self.assertEqual(rec["stages"]["title_screen"]["outcome"],
                             "captured")
            self.assertEqual(rec["stages"]["title_screen"]["triggerFrame"],
                             1550)
        # Feeding the old fixture to the hardened observer must not capture
        # a title/press_start stage.
        self.stdout.write_text(prefix, encoding="utf-8")
        client = FakeClient(outcome="write")
        observer = op.ProductionObserver(run_id, self.stdout, self.run_dir,
                                         timeout_s=150)
        observer(client, prefix, 44474.0, True)
        labels = [c["label"] for c in client.calls]
        self.assertNotIn("title_screen", labels)
        self.assertNotIn("press_start", labels)

    def test_session35_log_has_no_authoritative_scene_evidence(self):
        if not SESSION35_STDOUT.is_file():
            self.skipTest("Session 35 stdout fixture not present")
        log = SESSION35_STDOUT.read_text(encoding="utf-8", errors="replace")
        run_id = "nxlink-20261216-155557-ox92"
        lines = log.splitlines()
        self.assertNotIn("SSSV_NATIVE_SCENE_PRESENTED", log)
        # Prepending a fresh authoritative newscaster scene marker must still
        # not satisfy title; the historical log had >25 rects>=50 frames.
        self.assertGreaterEqual(
            self._sprite_presented_count_since_overlay1(lines), 25)
        full_stages = op.detect_stages(log, run_id)
        for name in op.SCENE_STAGES:
            self.assertNotIn(name, full_stages)
        # Construct a newscaster scene marker placed at the historical
        # newscaster frame line; title must not trigger.
        idx = next((i for i, line in enumerate(lines)
                    if line.startswith(
                        "SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=1549 ")), None)
        if idx is not None:
            forged = "\n".join(
                lines[:idx] + [scene(1549, src=1, state=2, attract=0)] +
                lines[idx:]) + "\n"
            stages = op.detect_stages(forged, run_id)
            for name in ("title_screen", "press_start", "post_intro",
                         "overlay2_intro"):
                self.assertNotIn(name, stages)


class ProductionRunValidationTest(unittest.TestCase):
    def setUp(self):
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

    def args(self, **overrides):
        base = dict(
            nro="artifact.nro", expected_sha256=self.sha,
            remote="/switch/sssv-game/sssv-nx.nro",
            args="--seconds=120 --stall-seconds=30",
            log_path="/switch/sssv-game/native-diag.log",
            timeout=150, run_id="nxlink-test-run")
        base.update(overrides)
        return Namespace(**base)

    def validate(self, require_bounded=True, **overrides):
        with mock.patch.object(pr.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(pr.hil, "RUNS_DIR", self.runs):
            return pr.validate_inputs(self.args(**overrides),
                                      require_bounded=require_bounded)

    def test_default_window_covers_source_backed_boot_to_title(self):
        self.assertIn("--seconds=120", pr.DEFAULT_ARGS)
        self.assertGreaterEqual(pr.DEFAULT_TIMEOUT, 150)

    def test_validate_inputs_accepts_valid_and_rejects_unsafe_inputs(self):
        with mock.patch.object(pr.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(pr.hil, "RUNS_DIR", self.runs):
            valid = pr.validate_inputs(self.args())
            self.assertEqual(valid["run_id"], "nxlink-test-run")
            self.assertEqual(valid["run_dir"], (self.runs / "nxlink-test-run").resolve())
            self.assertEqual(valid["remote"],
                             "/switch/sssv-game/sssv-nx.nro")
        bad_cases = [
            dict(nro="../escape.nro"),
            dict(nro="artifact.bin"),
            dict(expected_sha256="0" * 64),
            dict(expected_sha256="not-hex"),
            dict(remote="/switch/other/prod.nro"),
            dict(remote="/switch/sssv-game/sssv-nx-alt.nro"),
            dict(remote="/switch/sssvnx-game/sssv-nx.nro"),
            dict(remote="/switch/sssvnx-hil/sssvnx-native-test.nro"),
            dict(log_path="/switch/sssv-game/not-a-log.txt"),
            dict(run_id="../escape"),
            dict(run_id="bad id"),
            dict(timeout=5),
            dict(timeout=901),
        ]
        for bad in bad_cases:
            with self.subTest(bad=bad):
                with self.assertRaises(hil.HilError):
                    self.validate(**bad)
        # Existing run directory is refused so evidence cannot be overwritten.
        (self.runs / "nxlink-test-run").mkdir()
        with self.assertRaises(hil.HilError):
            self.validate()

    def test_validate_inputs_rejects_malformed_or_overlong_bounded_args(self):
        bad_args = [
            "",
            "--stall-seconds=30",
            "--seconds=0",
            "--seconds=59",
            "--seconds=601",
            "--seconds=abc",
            "--seconds=120 --seconds=120",
            "--seconds",
            "--seconds=120 --stall-seconds=abc",
            "--seconds=120 --stall-seconds=0",
            "--seconds=120 --stall-seconds=30 --stall-seconds=30",
            "--seconds=120 --unknown=1",
            "--seconds=120 --platform-checkpoint",
            "--seconds=120 --rom=sdmc:/switch/sssv-game/rom.z64",
            "--seconds=120 --assets=sdmc:/switch/sssv-game/data",
            "--seconds=120 --run-id=other",
            "--seconds=120 --run-id=nxlink-test-run --run-id=nxlink-test-run",
            "--seconds=120 --run-id=bad id",
            "--seconds=120 " + (" " * 250),
        ]
        for bad in bad_args:
            with self.subTest(args=bad[:80]):
                with self.assertRaises(hil.HilError):
                    self.validate(args=bad)
        ok = self.validate(args="--seconds=120 --run-id=nxlink-test-run")
        self.assertEqual(ok["run_id"], "nxlink-test-run")

    def test_validate_inputs_boundaries_and_normal_mode(self):
        for good in (
                "--seconds=60",
                "--seconds=600",
                "--seconds=60 --stall-seconds=2",
                "--seconds=600 --stall-seconds=3600",
                "--stall-seconds=30 --seconds=120"):
            with self.subTest(good=good):
                out = self.validate(args=good)
                self.assertEqual(out["run_id"], "nxlink-test-run")
        for bad in ("--seconds=59", "--seconds=601",
                    "--seconds=120 --stall-seconds=1",
                    "--seconds=120 --stall-seconds=3601"):
            with self.subTest(bad=bad):
                with self.assertRaises(hil.HilError):
                    self.validate(args=bad)

        # Exact 255/256 boundary counts the appended run-id argument.
        prefix = "--seconds=120"
        suffix_len = len(" --run-id=nxlink-test-run")
        at_limit = prefix + " " * (
            pr.SSSV_MAX_SERIALIZED_ARGS - len(prefix) - suffix_len)
        self.assertEqual(len(at_limit) + suffix_len,
                         pr.SSSV_MAX_SERIALIZED_ARGS)
        self.validate(args=at_limit)
        with self.assertRaises(hil.HilError):
            self.validate(args=at_limit + " ")
        explicit = "--seconds=120 --run-id=nxlink-test-run"
        self.validate(args=explicit + " " * (
            pr.SSSV_MAX_SERIALIZED_ARGS - len(explicit)))
        with self.assertRaises(hil.HilError):
            self.validate(args=explicit + " " * (
                pr.SSSV_MAX_SERIALIZED_ARGS - len(explicit) + 1))

        # Normal mode accepts no test controls; the same length accounting
        # applies to the single appended --run-id.
        self.validate(require_bounded=False, args="")
        self.validate(require_bounded=False,
                      args="--run-id=nxlink-test-run")
        for bad in ("--seconds=120", "--stall-seconds=30",
                    "--run-id=other", "--run-id=",
                    "--run-id=nxlink-test-run --run-id=nxlink-test-run",
                    " " * 231):
            with self.subTest(normal_bad=bad[:40]):
                with self.assertRaises(hil.HilError):
                    self.validate(require_bounded=False, args=bad)
        self.validate(require_bounded=False, args=" " * 230)

    def test_main_wires_observer_lock_and_safety_flags(self):
        captured = {}

        class FakeClient:
            timeout = 15.0

            def save_screenshot(self, run_dir=None, label="screen", force=False):
                return {"path": str(Path(run_dir) / (label + ".jpg"))}

        @contextlib.contextmanager
        def fake_lock(name):
            captured["lock"] = name
            yield

        def fake_run(client, **kwargs):
            captured["kwargs"] = kwargs
            captured["client"] = client
            observer = kwargs["conditional"]
            observer(client, live_text(presented(11)), 1000.0, True)
            return {"verdict": "FAIL", "failureCategory": "test"}

        stdout_paths = []

        orig_observer = pr.obs.ProductionObserver

        def observer_factory(run_id, stdout_path, run_dir, timeout_s=90):
            stdout_paths.append(stdout_path)
            return orig_observer(run_id, stdout_path, run_dir,
                                 timeout_s=timeout_s)

        with mock.patch.object(pr.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(pr.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(pr.hil, "SwitchClient", FakeClient), \
                mock.patch.object(pr.hil, "device_lock", fake_lock), \
                mock.patch.object(pr.nxr, "run_nxlink", fake_run), \
                mock.patch.object(pr.obs, "ProductionObserver",
                                  observer_factory):
            with contextlib.redirect_stdout(io.StringIO()):
                rc = pr.main(["--nro", "artifact.nro",
                              "--expected-sha256", self.sha,
                              "--remote",
                              "/switch/sssv-game/sssv-nx.nro",
                              "--log-path",
                              "/switch/sssv-game/native-diag.log",
                              "--run-id", "nxlink-test-run"])
        self.assertEqual(rc, 1)
        self.assertEqual(captured["lock"], "nxlink-run")
        kwargs = captured["kwargs"]
        self.assertFalse(kwargs["post_capture"])
        self.assertFalse(kwargs["restore"])
        self.assertFalse(kwargs["require_capture"])
        self.assertEqual(kwargs["run_dir"], self.runs / "nxlink-test-run")
        self.assertEqual(kwargs["expected_sha256"], self.sha)
        self.assertEqual(kwargs["run_id"], "nxlink-test-run")
        summary = json.loads(
            (self.runs / "nxlink-test-run" / "production-summary.json").read_text())
        self.assertEqual(summary["stagesCaptured"], [])
        self.assertEqual(summary["missingStages"], list(op.STAGES))
        self.assertFalse(summary["observerComplete"])
        # The observer was constructed with the run-scoped stdout log path.
        self.assertEqual(len(stdout_paths), 1)

    def test_main_requires_final_log_identity_for_observer_complete(self):
        class FakeClient:
            timeout = 15.0

            def save_screenshot(self, run_dir=None, label="screen", force=False):
                return {"path": str(Path(run_dir) / (label + ".jpg"))}

        @contextlib.contextmanager
        def fake_lock(name):
            yield

        def fake_run(client, **kwargs):
            return {"verdict": "PASS", "failureCategory": None}

        for final_valid, expected_rc in ((True, 0), (False, 1)):
            run_id = f"nxlink-test-final-{int(final_valid)}"
            made = []

            class FakeObserver:
                def __init__(self, *args, **kwargs):
                    self.record = {
                        "stages": {
                            name: {"outcome": "captured",
                                   "sceneVerified": True}
                            for name in op.STAGES
                        },
                        "finalLogIdentityValid": False,
                    }
                    made.append(self)

                def __call__(self, client, text, elapsed_ms, marker_seen):
                    return False

                def finalize(self):
                    self.record["finalLogIdentityValid"] = final_valid
                    return self.record

            with self.subTest(final_valid=final_valid), \
                    mock.patch.object(pr.hil, "REPO_ROOT", self.repo), \
                    mock.patch.object(pr.hil, "RUNS_DIR", self.runs), \
                    mock.patch.object(pr.hil, "SwitchClient", FakeClient), \
                    mock.patch.object(pr.hil, "device_lock", fake_lock), \
                    mock.patch.object(pr.nxr, "run_nxlink", fake_run), \
                    mock.patch.object(pr.obs, "ProductionObserver",
                                      FakeObserver), \
                    contextlib.redirect_stdout(io.StringIO()):
                rc = pr.main(["--nro", "artifact.nro",
                              "--expected-sha256", self.sha,
                              "--remote",
                              "/switch/sssv-game/sssv-nx.nro",
                              "--log-path",
                              "/switch/sssv-game/native-diag.log",
                              "--run-id", run_id])
            self.assertEqual(rc, expected_rc)
            summary = json.loads(
                (self.runs / run_id / "production-summary.json").read_text())
            self.assertEqual(summary["stagesCaptured"], list(op.STAGES))
            self.assertEqual(summary["missingStages"], [])
            self.assertEqual(summary["finalLogIdentityValid"], final_valid)
            self.assertEqual(summary["observerComplete"], final_valid)
            self.assertEqual(len(made), 1)


if __name__ == "__main__":
    unittest.main()
