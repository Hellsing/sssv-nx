"""Console-free regression tests for the autonomous gameplay HIL observer.

FakeClient/Fake stdout logs exercise the complete state machine without any
console access. Every input is required to follow a fresh guarded screenshot
whose captured file and log state are locally verified; negative controls
never permit input on failed preconditions.
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import interactive_gameplay as ig  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import production_run as pr  # noqa: E402
import test_observe_gameplay as tg  # noqa: E402
import test_observe_production as top  # noqa: E402

RUN_ID = "nxlink-20261217-s43-gameplay"
SAVE_ID = "m04-s43-gameplay"
SAVE_PATH = f"/switch/sssv-game/saves/{SAVE_ID}/default.sav"
MINI_JPEG = bytes.fromhex("ffd8ffc000110800f0014003012200021101031101ffd9")


def mode_line():
    return f"SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 run_id={RUN_ID}"


def save_line():
    return f"SSSV_NATIVE_SAVE mode=isolated id={SAVE_ID} path={SAVE_PATH} ok=1"


def report_line(reads=5, read_fail=2, writes=5, write_fail=0, io_failed=0):
    return (f"SSSV_NATIVE_SAVE_REPORT mode=isolated id={SAVE_ID} "
            f"reads={reads} read_fail={read_fail} writes={writes} "
            f"write_fail={write_fail} io_failed={io_failed} path={SAVE_PATH}")


def heartbeat_line(elapsed_s, frames, game_frames):
    return (f"SSSV_NATIVE_PROGRESS elapsed={int(elapsed_s)} "
            f"frames={int(frames)} game_frames={int(game_frames)}")


def terminal_lines(exit_reason="user-exit"):
    return [
        f"SSSV_NATIVE_EXIT_REQUEST reason={exit_reason}",
        report_line(),
        "SSSV_NATIVE_GFX_REPORT accepted=5000 translated=5000 executed=5000 "
        "presented=5000 dropped=0 rejected=0 frames=5000 fb_cpu=untested "
        "failed=0",
        "SSSV_NATIVE_GAME_REPORT failures=0 first=ok dma=0 rom=0",
        "SSSV_NATIVE_PRECHECK PASS reason=user-exit frames_run=6000 "
        "game_frames=5000 dma=0 rom=0",
        "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=6000 "
        "game_frames=5000 dma=0 rom=0",
        "SSSV_NATIVE_RESULT PASS",
        "RESULT: PASS",
        "APP_EXIT=clean",
        "SSSV_NATIVE_APP_EXIT status=clean",
    ]


def ready_scene(frame=1086):
    return top.scene(frame, src=1, state=3, overlay_state=1, ctrl=1, tcnt=0,
                     pwin=1, pdrawn=1, ready=1, pad=0)


def gameplay_boot_lines():
    return [
        "RUN_ID=" + RUN_ID,
        mode_line(),
        save_line(),
        "SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=512",
        "reset all data - 3",
        "reset all data - 2",
        "reset all data - 1",
        "reset all data - 0",
        ready_scene(),
    ]


class FakeClient:
    def __init__(self, fail_capture_label=None, bad_sha_label=None,
                 on_capture=None, tap_error=None):
        self.timeout = 15.0
        self.screenshots = []
        self.taps = []
        self.sticks = []
        self.fail_capture_label = fail_capture_label
        self.bad_sha_label = bad_sha_label
        self.on_capture = on_capture
        self.tap_error = tap_error

    def save_screenshot(self, run_dir=None, label="screen", force=False):
        self.screenshots.append({"label": label, "force": force,
                                 "run_dir": str(run_dir)})
        if self.fail_capture_label == label:
            raise hil.HilError("HTTP 503 from /screenshot: unavailable")
        folder = Path(run_dir)
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / f"{label}.jpg"
        path.write_bytes(MINI_JPEG)
        if self.on_capture is not None:
            self.on_capture(label, path)
        return {
            "path": str(path),
            "bytes": len(MINI_JPEG),
            "sha256": ("00" * 32 if self.bad_sha_label == label
                       else hashlib.sha256(MINI_JPEG).hexdigest().upper()),
        }

    def tap(self, buttons, duration_ms=100):
        self.taps.append({"buttons": list(buttons), "duration_ms": duration_ms})
        if self.tap_error is not None:
            raise self.tap_error
        return {"ok": True, "buttons": list(buttons), "durationMs": duration_ms}

    def stick(self, side, x, y, duration_ms=250):
        self.sticks.append({"side": side, "x": x, "y": y,
                            "duration_ms": duration_ms})
        return {"ok": True, "side": side, "x": x, "y": y,
                "durationMs": duration_ms}


class Harness:
    def __init__(self, root: Path, observer_kwargs=None, client_kwargs=None):
        self.root = root
        self.run_dir = root / "run"
        self.run_dir.mkdir(parents=True, exist_ok=True)
        self.stdout = self.run_dir / "nxlink.stdout.log"
        self.stdout.write_text("", encoding="utf-8")
        self.client = FakeClient(**(client_kwargs or {}))
        kwargs = {
            "timeout_s": 600,
            "min_gameplay_s": 1.0,
            "baseline_s": 1.0,
            "soak_interval_s": 40.0,
            "action_timeout_s": 15.0,
        }
        kwargs.update(observer_kwargs or {})
        self.observer = ig.GameplayObserver(
            RUN_ID, SAVE_ID, self.stdout, self.run_dir, **kwargs)

    def append(self, *lines):
        with self.stdout.open("a", encoding="utf-8") as fh:
            for line in lines:
                fh.write(line + "\n")

    def replace(self, text):
        self.stdout.write_text(text, encoding="utf-8")

    def call(self, elapsed_ms):
        text = self.stdout.read_text(encoding="utf-8")
        return self.observer(self.client, text, elapsed_ms, True)

    def boot(self):
        self.append(*gameplay_boot_lines())

    def to_bank_select(self):
        self.boot()
        self.call(35000.0)
        self.append(
            top.scene(1104, src=1, state=3, overlay_state=1, ctrl=1, tcnt=18,
                      pwin=1, pdrawn=1, ready=1, pad=4096),
            top.scene(1105, src=1, state=10, overlay_state=1, ctrl=1, tcnt=19,
                      g00c=31, pad=4096),
            top.scene(1136, src=1, state=10, overlay_state=1, ctrl=1, tcnt=19,
                      pending=1, pad=0),
            tg.bank_select_detail(1137, level=36))
        self.call(36000.0)

    def to_gameplay_fresh(self, start_ms=40000.0):
        self.to_bank_select()
        self.append(tg.bank_menu_detail(1140))
        self.call(36200.0)
        self.append(
            tg.gameplay_ready_detail(1150),
            tg.progress_line(1150))
        self.call(start_ms)
        return start_ms

    def probe_and_confirm(self, start_ms):
        self.append(tg.progress_line(1210, gtick=560))
        self.call(start_ms + 1000.0)
        self.append(tg.progress_line(1270, px=140, pz=-50, phead=70,
                                     gtick=620, sx=60, sy=60))
        self.call(start_ms + 1500.0)
        self.append(
            tg.progress_line(1330, px=145, pz=-50, phead=70, gtick=680,
                             pad=0x8000, ga=0),
            tg.progress_line(1331, px=147, pz=-50, phead=70, gtick=681,
                             pad=0x8000, ga=1))
        self.call(start_ms + 1800.0)


class GameplayObserverTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        guard = mock.patch.object(ig.hil, "require_recent_capture")
        self.require_recent = guard.start()
        self.addCleanup(guard.stop)

    def make(self, observer_kwargs=None, client_kwargs=None):
        return Harness(Path(self.tmp.name), observer_kwargs, client_kwargs)

    def finish_exit(self, h, elapsed_ms):
        h.append(*terminal_lines())
        h.call(elapsed_ms)

    def test_full_fresh_save_gameplay_path_passes_with_evidence(self):
        h = self.make()
        h.boot()
        h.call(35000.0)
        self.assertEqual([t["buttons"] for t in h.client.taps], [["PLUS"]])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_start")
        h.append(
            top.scene(1104, src=1, state=3, overlay_state=1, ctrl=1, tcnt=18,
                      pwin=1, pdrawn=1, ready=1, pad=4096),
            top.scene(1105, src=1, state=10, overlay_state=1, ctrl=1, tcnt=19,
                      g00c=31, pad=4096),
            top.scene(1136, src=1, state=10, overlay_state=1, ctrl=1, tcnt=19,
                      pending=1, pad=0),
            tg.bank_select_detail(1137, level=36))
        h.call(36000.0)
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["PLUS"], ["A"]])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_bank_menu")
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["PLUS"], ["A"], ["A"]])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_bank_confirm")
        h.append(tg.gameplay_ready_detail(1150), tg.progress_line(1150))
        h.call(40000.0)
        self.assertEqual(h.client.screenshots[-1]["label"], "first_gameplay")
        self.assertEqual(len(h.client.sticks), 0)
        h.append(tg.progress_line(1210, gtick=560))
        h.call(41000.0)
        self.assertEqual(len(h.client.sticks), 1)
        self.assertEqual(h.client.sticks[0]["side"], "left")
        self.assertEqual(h.client.sticks[0]["duration_ms"], 1200)
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_stick")
        h.append(tg.progress_line(1270, px=140, pz=-50, phead=70, gtick=620,
                                  sx=60, sy=60))
        h.call(41500.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_action_a")
        h.append(
            tg.progress_line(1330, px=145, pz=-50, phead=70, gtick=680,
                             pad=0x8000, ga=0),
            tg.progress_line(1331, px=147, pz=-50, phead=70, gtick=681,
                             pad=0x8000, ga=1))
        h.call(41800.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["MINUS", "ZR"])
        self.assertEqual(h.client.taps[-1]["duration_ms"], 1800)
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_exit")
        self.finish_exit(h, 41900.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertEqual(record["missingEvidence"], [])
        self.assertTrue(record["gameplay"]["baseline"]["inputFree"])
        self.assertGreaterEqual(record["gameplay"]["durationMs"], 1000.0)
        for label in ("pre_start", "pre_bank_menu", "pre_bank_confirm",
                      "first_gameplay", "pre_stick", "pre_action_a",
                      "pre_exit"):
            capture = next(c for c in record["captures"]
                           if c["label"] == label)
            self.assertTrue(capture["localVerified"], label)
            self.assertTrue(capture["stateVerified"], label)
            self.assertTrue(capture["sha256"], label)

    def test_zone_select_and_mission_brief_path_covered(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(tg.detail(1145, menu0=1, mscreen=4, level=1, loaded=1,
                           lready=1, bank=0, curlev=0, pok=0))
        h.call(36500.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_zone_select")
        h.append(tg.detail(1150, menu0=1, mscreen=10, level=1, loaded=1,
                           lready=1, bank=0, curlev=0, pok=0))
        h.call(36800.0)
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_mission_brief")
        h.append(tg.gameplay_ready_detail(1160), tg.progress_line(1160))
        h.call(40000.0)
        self.assertEqual(h.client.screenshots[-1]["label"], "first_gameplay")
        h.append(tg.progress_line(1210, gtick=560))
        h.call(41000.0)
        h.append(tg.progress_line(1270, px=140, pz=-50, phead=70, gtick=620,
                                  sx=60, sy=60))
        h.call(41500.0)
        h.append(
            tg.progress_line(1330, px=145, pz=-50, phead=70, gtick=680,
                             pad=0x8000, ga=0),
            tg.progress_line(1331, px=147, pz=-50, phead=70, gtick=681,
                             pad=0x8000, ga=1))
        h.call(41800.0)
        self.finish_exit(h, 41900.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        names = [a["name"] for a in record["actions"]]
        for required in ("start", "bank_menu", "bank_confirm", "zone_select",
                         "mission_brief", "stick_probe", "action_a", "exit"):
            self.assertIn(required, names)
        self.assertEqual(len([t for t in h.client.taps
                              if t["buttons"] == ["A"]]), 5)

    def test_inlevel_mission_brief_is_dismissed_and_retains_gameplay(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(tg.gameplay_ready_detail(1150), tg.progress_line(1150))
        h.call(40000.0)
        self.assertEqual(h.client.screenshots[-1]["label"], "first_gameplay")
        h.append(tg.progress_line(1210, gtick=560))
        h.call(41000.0)
        self.assertEqual(len(h.client.sticks), 1)
        # Stick response and the legitimate in-level mission brief
        # (LEVEL_PROGRESS_FLAG_64 / mscreen=40) appear together. The observer
        # must dismiss it with A instead of flagging an unexpected menu.
        h.append(
            tg.progress_line(1270, px=140, pz=-50, phead=70, gtick=620,
                             sx=60, sy=60),
            tg.detail(1275, menu0=1, mflow=0, mscreen=40, manim=0, msub=1,
                      mchoice=0, bank=0, curlev=0, level=1, loaded=1,
                      lready=1, animals=7, pok=1, pid=31, pstate=4,
                      pmove=1, pcan=1, input_mode=0, init=0, progress=0))
        h.call(41500.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        self.assertEqual(h.client.screenshots[-1]["label"],
                         "pre_inlevel_brief")
        self.assertIsNone(h.observer.record["events"].get("unexpectedMenu"))
        self.assertIsNotNone(
            h.observer.record["events"].get("inlevelMissionBrief"))
        actions = {a["name"]: a for a in h.observer.record["actions"]}
        self.assertEqual(actions["stick_probe"]["status"], "confirmed")
        self.assertEqual(actions["inlevel_brief"]["status"], "sent")
        self.assertIsNone(actions.get("action_a"))
        # A closes the brief; mscreen=40 remains with menu0=0 and gameplay
        # ready. Confirmation resumes the normal action_a probe.
        h.append(
            tg.gameplay_ready_detail(1280, mscreen=40, pstate=4, pmove=1,
                                     pcan=1),
            tg.progress_line(1280, gtick=630))
        h.call(41800.0)
        actions = {a["name"]: a for a in h.observer.record["actions"]}
        self.assertEqual(actions["inlevel_brief"]["status"], "confirmed")
        self.assertEqual(actions["action_a"]["status"], "sent")
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_action_a")
        h.append(
            tg.progress_line(1330, px=145, pz=-50, phead=70, gtick=680,
                             pad=0x8000, ga=0),
            tg.progress_line(1331, px=147, pz=-50, phead=70, gtick=681,
                             pad=0x8000, ga=1))
        h.call(42000.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["MINUS", "ZR"])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_exit")
        self.finish_exit(h, 42100.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertEqual(record["missingEvidence"], [])
        self.assertIsNone(record["events"].get("unexpectedMenu"))
        self.assertIsNotNone(record["events"].get("inlevelMissionBrief"))
        actions = {a["name"]: a for a in record["actions"]}
        self.assertEqual(actions["inlevel_brief"]["status"], "confirmed")
        self.assertEqual(actions["inlevel_brief"]["postcondition"]["frame"],
                         1280)
        pre_brief = next(c for c in record["captures"]
                         if c["label"] == "pre_inlevel_brief")
        self.assertTrue(pre_brief["localVerified"])
        self.assertTrue(pre_brief["stateVerified"])

    def test_inlevel_mission_brief_dismissed_during_capture_is_benign(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(tg.gameplay_ready_detail(1150), tg.progress_line(1150))
        h.call(40000.0)
        h.append(tg.progress_line(1210, gtick=560))
        h.call(41000.0)
        self.assertEqual(len(h.client.sticks), 1)
        h.append(
            tg.progress_line(1270, px=140, pz=-50, phead=70, gtick=620,
                             sx=60, sy=60),
            tg.detail(1275, menu0=1, mflow=0, mscreen=40, manim=0, msub=1,
                      mchoice=0, bank=0, curlev=0, level=1, loaded=1,
                      lready=1, animals=7, pok=1, pid=31, pstate=4,
                      pmove=1, pcan=1, input_mode=0, init=0, progress=0))

        def dismiss_during_capture(label, path):
            if label == "pre_inlevel_brief":
                h.append(
                    tg.gameplay_ready_detail(1280, mscreen=40, pstate=4,
                                             pmove=1, pcan=1),
                    tg.progress_line(1280, gtick=630))

        h.client.on_capture = dismiss_during_capture
        taps_before = len(h.client.taps)
        h.call(41500.0)
        actions = {a["name"]: a for a in h.observer.record["actions"]}
        self.assertEqual(actions["inlevel_brief"]["status"],
                         "already-dismissed")
        self.assertEqual(len(h.client.taps), taps_before)
        self.assertIsNone(h.observer.record["inputFailure"])
        self.assertIsNone(h.observer.record["events"].get("unexpectedMenu"))
        h.call(41600.0)
        actions = {a["name"]: a for a in h.observer.record["actions"]}
        self.assertEqual(actions["action_a"]["status"], "sent")
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_action_a")
        h.append(
            tg.progress_line(1330, px=145, pz=-50, phead=70, gtick=680,
                             pad=0x8000, ga=0),
            tg.progress_line(1331, px=147, pz=-50, phead=70, gtick=681,
                             pad=0x8000, ga=1))
        h.call(41800.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["MINUS", "ZR"])
        self.finish_exit(h, 41900.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertEqual(record["missingEvidence"], [])
        self.assertIsNotNone(record["events"].get("inlevelMissionBrief"))
        actions = {a["name"]: a for a in record["actions"]}
        self.assertEqual(actions["inlevel_brief"]["status"],
                         "already-dismissed")
        pre_brief = next(c for c in record["captures"]
                         if c["label"] == "pre_inlevel_brief")
        self.assertEqual(pre_brief["outcome"], "state-changed-during-capture")
        self.assertTrue(pre_brief["localVerified"])

    def test_cutscene_pcan_zero_waits_before_stick_probe(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        self.assertEqual(h.client.screenshots[-1]["label"],
                         "first_gameplay")
        h.append(tg.progress_line(1210, pcan=0, gtick=560))
        h.call(41000.0)
        h.call(42000.0)
        self.assertEqual(h.client.sticks, [])
        self.assertNotIn("pre_stick",
                         [s["label"] for s in h.client.screenshots])
        h.append(tg.progress_line(1270, pcan=1, gtick=620))
        h.call(42050.0)
        self.assertEqual(len(h.client.sticks), 1)
        self.assertIn("pre_stick",
                      [s["label"] for s in h.client.screenshots])
        record = h.observer.finalize()
        self.assertFalse(any(item == "unexpected-input-in-baseline"
                             for item in record["missingEvidence"]))

    def test_control_release_timeout_default_is_source_bounded(self):
        self.assertGreaterEqual(ig.DEFAULT_CONTROL_RELEASE_TIMEOUT_S, 180.0)
        self.assertGreaterEqual(ig.DEFAULT_CONTROL_RELEASE_TIMEOUT_S,
                                114.7 * 1.5)
        self.assertGreater(ig.DEFAULT_GAMEPLAY_STALL_TIMEOUT_S, 0.0)
        self.assertLess(ig.DEFAULT_GAMEPLAY_STALL_TIMEOUT_S, 30.0)

    def test_control_release_and_stall_timeouts_must_be_finite_positive(self):
        for kwargs in (
            {"control_release_timeout_s": float("nan")},
            {"control_release_timeout_s": float("inf")},
            {"control_release_timeout_s": 0.0},
            {"control_release_timeout_s": -5.0},
            {"stall_timeout_s": float("nan")},
            {"stall_timeout_s": float("inf")},
            {"stall_timeout_s": float("-inf")},
            {"stall_timeout_s": 0.0},
            {"stall_timeout_s": -1.0},
        ):
            with self.subTest(kwargs=kwargs):
                with self.assertRaises(ValueError):
                    self.make(observer_kwargs=kwargs)

    def test_long_source_bounded_intro_then_control_release_passes(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        self.assertEqual(h.client.screenshots[-1]["label"], "first_gameplay")
        frame = 1150
        tick = 500
        # Source scripted intro minimum is 3441 ticks = 114.7 s at 30 Hz
        # (3016 ticks / 100.5 s scripted delays to first unlock + 425 ticks
        # / 14.2 s serial NPC slot7 sync; script stop 3046 ticks / 101.5 s),
        # realistic 125-140 s with movement/camera waits. Advance normally
        # through 145 s of dialogue/cutscene without pcan, then let the
        # script release control.
        for step in range(1, 30):
            frame += 150
            tick += 150
            pcan = 1 if step == 29 else 0
            h.append(tg.progress_line(frame, pcan=pcan, gtick=tick))
            if step % 2 == 0:
                h.append(heartbeat_line(40 + step * 5, frame + 100, frame))
            h.call(40000.0 + step * 5000.0)
            if step < 29:
                self.assertIsNone(h.observer.record["inputFailure"], step)
                self.assertFalse(h.observer.record["liveStallDetected"], step)
                self.assertEqual(h.client.sticks, [])
                self.assertNotIn(
                    ["MINUS", "ZR"],
                    [t["buttons"] for t in h.client.taps])
            else:
                self.assertEqual(h.observer.record["inputFailure"], None)
                self.assertEqual(len(h.client.sticks), 1)
                self.assertEqual(h.client.screenshots[-1]["label"],
                                 "pre_stick")
        # Confirm stick probe response, then A action response, then exit.
        h.append(tg.progress_line(frame + 60, px=140, pz=-50, phead=70,
                                  gtick=tick + 60, pcan=1, sx=60, sy=60))
        h.call(40000.0 + 145500.0)
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_action_a")
        h.append(
            tg.progress_line(frame + 120, px=145, pz=-50, phead=70,
                             gtick=tick + 120, pcan=1, pad=0x8000, ga=0,
                             sx=60, sy=60),
            tg.progress_line(frame + 121, px=147, pz=-50, phead=70,
                             gtick=tick + 121, pcan=1, pad=0x8000, ga=1,
                             sx=60, sy=60))
        h.call(40000.0 + 145900.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["MINUS", "ZR"])
        self.finish_exit(h, 40000.0 + 146000.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertEqual(record["missingEvidence"], [])
        self.assertIsNone(record["inputFailure"])
        self.assertFalse(record["liveStallDetected"])

    def test_pcan_zero_failure_retries_guarded_exit_after_grace(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        h.append(tg.progress_line(1210, pcan=0, gtick=560))
        h.call(100100.0)  # >60 s in gameplay, still below source bound
        self.assertIsNone(h.observer.record["inputFailure"])
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])
        h.append(tg.progress_line(1390, pcan=0, gtick=700))
        h.call(220100.0)  # 180.1 s gameplay: source-bounded timeout fires
        self.assertEqual(h.observer.record["inputFailure"],
                         "player-not-controllable")
        self.assertEqual(h.observer.record["failureClassification"],
                         "control-release-timeout")
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])
        h.append(tg.progress_line(1450, pcan=0, gtick=760))
        h.call(226000.0)  # >=5 s after the recorded failure
        self.assertEqual(
            sum(1 for t in h.client.taps if t["buttons"] == ["MINUS", "ZR"]),
            1)
        h.append(tg.progress_line(1510, pcan=0, gtick=820))
        h.call(227000.0)
        self.assertEqual(
            sum(1 for t in h.client.taps if t["buttons"] == ["MINUS", "ZR"]),
            1)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("input-response", record["missingEvidence"])

    def test_never_pcan_times_out_at_source_bound_not_60s(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        frame = 1150
        tick = 500
        for step in range(1, 36):  # 5 s .. 175 s: still inside source bound
            frame += 150
            tick += 150
            h.append(tg.progress_line(frame, pcan=0, gtick=tick))
            if step % 2 == 0:
                h.append(heartbeat_line(40 + step * 5, frame + 100, frame))
            h.call(40000.0 + step * 5000.0)
            self.assertIsNone(h.observer.record["inputFailure"], step)
            self.assertFalse(h.observer.record["liveStallDetected"], step)
        frame += 15
        tick += 15
        h.append(tg.progress_line(frame, pcan=0, gtick=tick))
        h.call(40000.0 + 180100.0)
        record = h.observer.record
        self.assertEqual(record["inputFailure"], "player-not-controllable")
        self.assertEqual(record["failureClassification"],
                         "control-release-timeout")
        self.assertFalse(record["liveStallDetected"])
        evidence = record["controlRelease"]
        self.assertEqual(evidence["classification"], "player-not-controllable")
        self.assertEqual(evidence["sourceMinTicks"], 3441)
        self.assertAlmostEqual(evidence["sourceMinSeconds"], 114.7)
        self.assertGreaterEqual(evidence["timeoutSeconds"], 180.0)
        self.assertGreaterEqual(evidence["gameplayElapsedMs"], 180000.0)
        self.assertEqual(evidence["lastFrame"], frame)
        self.assertEqual(evidence["lastTick"], tick)
        self.assertTrue(evidence["progressAdvancing"])
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])
        h.append(tg.progress_line(frame + 150, pcan=0, gtick=tick + 150))
        h.call(40000.0 + 185500.0)  # >=5 s grace -> one guarded exit
        self.assertEqual(
            sum(1 for t in h.client.taps if t["buttons"] == ["MINUS", "ZR"]),
            1)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("input-response", record["missingEvidence"])
        self.assertIn("control-release-timeout", record["missingEvidence"])
        record["controlRelease"]["lastFrame"] = -999
        record2 = h.observer.finalize()
        self.assertIn("control-release-evidence-mismatch",
                      record2["missingEvidence"])

    def test_stalled_frame_output_after_progress_is_classified_stall(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        frame = 1150
        tick = 500
        for step in range(1, 5):  # 5..20 s normal advancing intro
            frame += 150
            tick += 150
            h.append(tg.progress_line(frame, pcan=0, gtick=tick))
            if step == 4:
                h.append(heartbeat_line(60, frame + 500, frame))
            h.call(40000.0 + step * 5000.0)
            self.assertIsNone(h.observer.record["inputFailure"], step)
        # Frozen output/log: no new progress for 12.5 s (well below 180 s).
        h.call(40000.0 + 25000.0)
        self.assertFalse(h.observer.record["liveStallDetected"])
        h.call(40000.0 + 32500.0)
        record = h.observer.record
        self.assertTrue(record["liveStallDetected"])
        self.assertEqual(record["inputFailure"], "gameplay-stalled")
        self.assertEqual(record["failureClassification"], "main-thread-stall")
        stall = record["stall"]
        self.assertEqual(stall["classification"], "main-thread-stall")
        self.assertEqual(stall["lastProgressFrame"], frame)
        self.assertEqual(stall["lastProgressTick"], tick)
        self.assertGreaterEqual(stall["noProgressMs"], 12000.0)
        self.assertEqual(stall["stallWindowMs"], 12000.0)
        self.assertGreaterEqual(stall["logSilentMs"], 12000.0)
        self.assertEqual(stall["lastHeartbeat"]["gameFrames"], frame)
        self.assertEqual(stall["lastHeartbeat"]["elapsed"], 60)
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])
        self.assertEqual(h.client.sticks, [])
        # Guarded failure exit is attempted once after the 5 s grace.
        h.call(40000.0 + 37500.0)
        self.assertEqual(
            sum(1 for t in h.client.taps if t["buttons"] == ["MINUS", "ZR"]),
            1)
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_exit")
        h.call(40000.0 + 40000.0)
        self.assertEqual(
            sum(1 for t in h.client.taps if t["buttons"] == ["MINUS", "ZR"]),
            1)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("input-response", record["missingEvidence"])
        self.assertIn("gameplay-stall", record["missingEvidence"])
        self.assertIn("main-thread-stall", record["missingEvidence"])
        record["stall"]["lastHeartbeat"]["elapsed"] = -999
        record2 = h.observer.finalize()
        self.assertIn("stall-evidence-mismatch", record2["missingEvidence"])

    def test_stale_progress_cannot_refresh_liveness(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        # Duplicate/stale marker is an anomaly and must not reset liveness.
        h.append(tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0 + 10000.0)
        self.assertFalse(h.observer.record["liveStallDetected"])
        self.assertTrue(h.observer.record["sceneAnomalies"])
        h.call(40000.0 + 12500.0)
        self.assertTrue(h.observer.record["liveStallDetected"])
        self.assertEqual(h.observer.record["failureClassification"],
                         "main-thread-stall")
        self.assertEqual(h.client.sticks, [])

    def test_malformed_progress_during_intro_fails_closed(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        bad = tg.progress_line(1210, pcan=0, gtick=560).replace(
            "gtick=560", "gtick=bad")
        h.append(bad)
        h.call(40000.0 + 5000.0)
        self.assertTrue(h.observer.record["sceneMalformed"])
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["PLUS"], ["A"], ["A"]])
        self.assertEqual(h.client.sticks, [])
        self.assertNotIn("pre_stick",
                         [s["label"] for s in h.client.screenshots])
        # A malformed marker must not count as advancing progress evidence;
        # 12.5 s after the last valid progress the log stream is still
        # classified as stalled, while the malformed line blocks every input.
        h.call(40000.0 + 12500.0)
        self.assertTrue(h.observer.record["liveStallDetected"])
        self.assertEqual(h.observer.record["failureClassification"],
                         "main-thread-stall")
        self.assertEqual(h.client.sticks, [])
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["PLUS"], ["A"], ["A"]])
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(record["finalSceneMalformed"])
        self.assertIn("scene-malformed", record["missingEvidence"])
        self.assertIn("main-thread-stall", record["missingEvidence"])
        self.assertIn("exit-request", record["missingEvidence"])
        self.assertIn("terminal-verdict-pass-user-exit",
                      record["missingEvidence"])
        self.assertIn("gameplay-frame-advance", record["missingEvidence"])

    def test_pcan_zero_cutscene_still_waits_if_not_ready(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150, pcan=0),
            tg.progress_line(1150, pcan=0, gtick=500))
        h.call(40000.0)
        h.append(tg.progress_line(1210, pcan=0, gtick=560))
        h.call(100100.0)
        h.append(tg.progress_line(1270, pcan=0, gtick=620, loaded=0))
        h.call(106000.0)
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])

    def test_residual_menu_input_before_clean_baseline_is_allowed(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.gameplay_ready_detail(1150),
            tg.progress_line(1150, pad=0x8000, ga=0, gtick=500))
        h.call(40000.0)
        self.assertEqual(h.client.screenshots[-1]["label"],
                         "first_gameplay")
        self.assertEqual(h.client.sticks, [])
        h.append(tg.progress_line(1151, gtick=501))
        h.call(40200.0)
        self.assertEqual(h.client.sticks, [])
        h.append(tg.progress_line(1152, gtick=502))
        h.call(41000.0)
        self.assertEqual(h.client.sticks, [])
        h.call(41250.0)
        self.assertEqual(len(h.client.sticks), 1)
        baseline = h.observer.record["baseline"]
        self.assertTrue(baseline["inputFree"])
        self.assertGreaterEqual(baseline["lastInputLineIndex"], 0)
        self.assertEqual(baseline["sampleCount"], 2)

    def test_title_menu_transition_screen2_not_unexpected(self):
        h = self.make()
        h.boot()
        h.call(35000.0)
        h.append(
            top.scene(1104, src=1, state=3, overlay_state=1, ctrl=1, tcnt=18,
                      pwin=1, pdrawn=1, ready=1, pad=4096),
            top.scene(1105, src=1, state=10, overlay_state=1, ctrl=1, tcnt=19,
                      g00c=31, pad=4096),
            top.scene(1136, src=1, state=10, overlay_state=1, ctrl=1, tcnt=19,
                      pending=1, pad=0),
            tg.detail(4295, menu0=1, mscreen=2, manim=1, level=36, loaded=36,
                      lready=1),
            tg.bank_select_detail(4302, level=36))
        h.call(36000.0)
        h.append(tg.bank_menu_detail(4416))
        h.call(36200.0)
        h.append(tg.gameplay_ready_detail(4543), tg.progress_line(4543))
        h.call(40000.0)
        h.append(tg.progress_line(4603, gtick=560))
        h.call(41000.0)
        h.append(tg.progress_line(4663, px=140, pz=-50, phead=70, gtick=620,
                                  sx=60, sy=60))
        h.call(41500.0)
        h.append(
            tg.progress_line(4723, px=145, pz=-50, phead=70, gtick=680,
                             pad=0x8000, ga=0),
            tg.progress_line(4724, px=147, pz=-50, phead=70, gtick=681,
                             pad=0x8000, ga=1))
        h.call(41800.0)
        self.finish_exit(h, 41900.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertNotIn("unexpected-menu", record["missingEvidence"])

    def test_soak_actions_run_and_confirm(self):
        h = self.make(observer_kwargs={"min_gameplay_s": 3.0,
                                       "soak_interval_s": 0.5})
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        # action_a was sent at start+1500ms and confirmed at start+1800ms; at
        # +2100ms the 500ms soak interval has elapsed -> soak move 1.
        h.call(start + 2100.0)
        self.assertEqual(len(h.client.sticks), 2)
        h.append(tg.progress_line(1390, px=130, pz=-60, phead=75, gtick=740,
                                  sx=-60, sy=60))
        h.call(start + 2300.0)
        h.call(start + 2700.0)  # second soak action due
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        h.append(
            tg.progress_line(1450, px=130, pz=-60, phead=75, gtick=800,
                             pad=0x8000, ga=0),
            tg.progress_line(1451, px=131, pz=-60, phead=75, gtick=801,
                             pad=0x8000, ga=1))
        h.call(start + 2800.0)
        h.call(start + 3100.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["MINUS", "ZR"])
        self.finish_exit(h, start + 3200.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        soak = [a for a in record["actions"] if a["name"].startswith("soak_")]
        self.assertGreaterEqual(len(soak), 2)
        self.assertTrue(all(a["status"] == "confirmed" for a in soak))

    def test_no_input_when_save_isolation_policy_missing_or_default(self):
        for bad_lines in (
            ["SSSV_NATIVE_SAVE mode=default id=unset path=./default.sav ok=1"],
            [f"SSSV_NATIVE_SAVE mode=isolated id={SAVE_ID} "
             f"path=/switch/sssv-game/default.sav ok=1"],
            [save_line().replace("ok=1", "ok=0")],
            ["SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=0 reason=open"],
        ):
            with self.subTest(bad=bad_lines[0]):
                h = self.make()
                h.append("RUN_ID=" + RUN_ID, mode_line(), *bad_lines,
                         ready_scene())
                h.call(35000.0)
                h.call(36000.0)
                self.assertEqual(h.client.taps, [])
                self.assertEqual(h.client.screenshots, [])
                record = h.observer.finalize()
                self.assertFalse(record["observerComplete"])
                self.assertTrue(record["missingEvidence"])

    def test_pre_input_capture_failure_or_bad_sha_blocks_input_once(self):
        for kwargs in ({"fail_capture_label": "pre_bank_menu"},
                       {"bad_sha_label": "pre_bank_menu"}):
            with self.subTest(kwargs=kwargs):
                h = self.make(client_kwargs=kwargs)
                h.to_bank_select()
                self.assertEqual([t["buttons"] for t in h.client.taps],
                                 [["PLUS"]])
                shots_after_failure = len(h.client.screenshots)
                h.call(36500.0)
                h.call(37000.0)
                self.assertEqual([t["buttons"] for t in h.client.taps],
                                 [["PLUS"]])
                self.assertEqual(len(h.client.screenshots),
                                 shots_after_failure)
                record = h.observer.finalize()
                self.assertFalse(record["observerComplete"])
                self.assertTrue(record["missingEvidence"])

    def test_capture_overlap_transition_prevents_input(self):
        h = self.make()

        def on_capture(label, _path):
            if label == "pre_start":
                h.append("SSSV_NATIVE_FATAL test_overlap")

        h.client.on_capture = on_capture
        h.boot()
        h.call(35000.0)
        self.assertEqual(h.client.taps, [])
        self.assertFalse(h.observer.record["actions"][0]["preCapture"]
                         ["stateVerified"])

    def test_stale_capture_guard_blocks_input_without_retry(self):
        h = self.make()
        calls = []

        def stale_guard():
            calls.append(1)
            raise hil.HilError(
                "last screenshot is 999s old; capture the screen again "
                "before injecting input")

        with mock.patch.object(ig.hil, "require_recent_capture",
                               stale_guard):
            h.boot()
            h.call(35000.0)
            h.call(36000.0)
        self.assertEqual(calls, [1])
        self.assertEqual(h.client.taps, [])
        self.assertEqual(len(h.client.screenshots), 1)
        action = h.observer.record["actions"][0]
        self.assertEqual(action["status"], "guard-refused")
        self.assertEqual(action["preCapture"]["outcome"], "guard-refused")
        self.assertFalse(action["preCapture"]["stateVerified"])
        self.assertEqual(h.client.sticks, [])

    def test_stale_duplicate_malformed_and_identity_fail_closed(self):
        h = self.make()
        h.boot()
        h.append(tg.bank_select_detail(1137, level=36),
                 tg.bank_select_detail(1137, level=36))
        h.call(35000.0)
        h.call(36000.0)
        self.assertEqual(h.client.taps, [])
        self.assertEqual(h.client.screenshots, [])
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(any("anomal" in item or "detail" in item
                            for item in record["missingEvidence"]))
        # Duplicate RUN_ID identity: no input and finalize identity invalid.
        h2 = self.make()
        h2.append("RUN_ID=" + RUN_ID, "RUN_ID=" + RUN_ID, mode_line(),
                  save_line(), ready_scene())
        h2.call(35000.0)
        self.assertEqual(h2.client.taps, [])
        rec2 = h2.observer.finalize()
        self.assertFalse(rec2["finalLogIdentityValid"])
        self.assertFalse(rec2["observerComplete"])

    def test_live_progress_anomaly_blocks_next_input(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        # Baseline progress plus a duplicate/stale record before the probe
        # callback; the pre-stick capture must not permit stick input.
        h.append(tg.progress_line(1150),
                 tg.progress_line(1210, gtick=560))
        h.call(start + 1000.0)
        self.assertEqual(h.client.sticks, [])
        labels = [c["label"] for c in h.observer.record["captures"]]
        self.assertEqual(labels[-1], "first_gameplay")
        self.assertNotIn("pre_stick", labels)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(any("anomal" in item
                            for item in record["missingEvidence"]))

    def test_intro_level_36_never_satisfies_gameplay(self):
        h = self.make()
        h.to_bank_select()
        h.append(tg.bank_menu_detail(1140))
        h.call(36200.0)
        h.append(
            tg.detail(1150, menu0=0, mscreen=4, level=36, loaded=36,
                      lready=1, pok=1, pid=33, input_mode=0),
            tg.progress_line(1150, level=36, loaded=36))
        h.call(40000.0)
        self.assertEqual(len(h.client.sticks), 0)
        self.assertEqual(h.client.screenshots[-1]["label"], "pre_bank_confirm")
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(record["missingEvidence"])

    def test_missing_stick_and_a_responses_fail_closed(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.append(tg.progress_line(1210, gtick=560))
        h.call(start + 1000.0)
        self.assertEqual(len(h.client.sticks), 1)
        # No stick motion response; timeout the action.
        h.append(tg.progress_line(1270, gtick=620, sx=0, sy=0))
        h.call(start + 30000.0)
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["PLUS"], ["A"], ["A"]])
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        stick_action = next(a for a in record["actions"]
                            if a["name"] == "stick_probe")
        self.assertEqual(stick_action["status"], "response-timeout")

    def test_missing_processed_a_response_fails_closed(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.append(tg.progress_line(1210, gtick=560))
        h.call(start + 1000.0)
        h.append(tg.progress_line(1270, px=140, pz=-50, phead=70, gtick=620,
                                  sx=60, sy=60))
        h.call(start + 1500.0)
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        # Raw A pad appears but the game never processes curAButton.
        h.append(tg.progress_line(1330, px=145, pz=-50, phead=70, gtick=680,
                                  pad=0x8000, ga=0))
        h.call(start + 1900.0)
        h.call(start + 20000.0)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        action_a = next(a for a in record["actions"]
                        if a["name"] == "action_a")
        self.assertEqual(action_a["status"], "response-timeout")
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])

    def test_short_soak_blocks_exit_and_duplicate_terminal_fails(self):
        h = self.make(observer_kwargs={"min_gameplay_s": 300.0})
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        h.call(start + 5000.0)
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(any("duration" in item or "exit" in item
                            for item in record["missingEvidence"]))
        # Duplicate terminal evidence fails even when the run had exit sent.
        h2 = self.make()
        start2 = h2.to_gameplay_fresh(40000.0)
        h2.probe_and_confirm(start2)
        h2.append(*terminal_lines(), "RESULT: PASS", "APP_EXIT=clean")
        h2.call(start2 + 1900.0)
        rec2 = h2.observer.finalize()
        self.assertFalse(rec2["observerComplete"])
        self.assertTrue(any("terminal" in item or "result" in item or
                            "app-exit" in item or "verdict" in item
                            for item in rec2["missingEvidence"]))

    def test_missing_exit_and_save_report_failure_fail_closed(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        # Exit action sends chord; append terminal lines with a failed report
        # and no APP_EXIT clean marker.
        h.append("SSSV_NATIVE_EXIT_REQUEST reason=user-exit",
                 report_line(io_failed=1, write_fail=1),
                 "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=1 "
                 "game_frames=1 dma=0 rom=0",
                 "SSSV_NATIVE_RESULT PASS", "RESULT: PASS")
        h.call(start + 1950.0)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(any("save" in item for item in record["missingEvidence"]))
        self.assertTrue(any("app-exit" in item for item in record["missingEvidence"]))

    def test_terminal_evidence_unique_tokens_required(self):
        tokens = {
            "exit-request": "SSSV_NATIVE_EXIT_REQUEST reason=user-exit",
            "verdict": ("SSSV_NATIVE_VERDICT PASS reason=user-exit "
                        "frames_run=6000 game_frames=5000 dma=0 rom=0"),
            "native-result": "SSSV_NATIVE_RESULT PASS",
            "result": "RESULT: PASS",
            "app-exit": "APP_EXIT=clean",
        }
        for key, line in tokens.items():
            for mode in ("missing", "duplicate"):
                with self.subTest(key=key, mode=mode):
                    h = self.make()
                    start = h.to_gameplay_fresh(40000.0)
                    h.probe_and_confirm(start)
                    lines = list(terminal_lines())
                    if mode == "missing":
                        lines.remove(line)
                    else:
                        lines.append(line)
                    h.append(*lines)
                    h.call(start + 1950.0)
                    record = h.observer.finalize()
                    self.assertFalse(record["observerComplete"])
                    self.assertTrue(record["missingEvidence"])

    def test_unexpected_transition_after_gameplay_blocks_capture_and_exit(self):
        # 1.9 s is just after probe_and_confirm ends at 1.8 s and before the
        # configured in-level duration; exit would be due if the transition
        # guard were absent.
        h = self.make(observer_kwargs={"min_gameplay_s": 1.9})
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        self.assertEqual(h.client.taps[-1]["buttons"], ["A"])
        # Unexpected return to BANK SELECT before the pre-exit capture.
        h.append(tg.bank_select_detail(1400, level=1))
        h.call(start + 1900.0)
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])
        self.assertNotIn("pre_exit",
                         [s["label"] for s in h.client.screenshots])
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("unexpected-menu", record["missingEvidence"])

    def test_post_gameplay_menu_transition_fails_finalize(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        h.append(*terminal_lines())
        h.call(start + 1900.0)
        # Append a valid-order BANK SELECT detail after the gameplay window.
        h.append(tg.bank_select_detail(1500, level=1))
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("unexpected-menu", record["missingEvidence"])

    def test_finalize_derives_exit_without_final_observe(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        self.assertEqual(h.client.taps[-1]["buttons"], ["MINUS", "ZR"])
        exit_action = next(a for a in h.observer.record["actions"]
                           if a["name"] == "exit")
        self.assertEqual(exit_action["status"], "sent")
        # Append terminal lines but do NOT call observe() again (process exit
        # can end the runner loop right after the blocking exit tap).
        h.append(*terminal_lines())
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        self.assertEqual(exit_action["status"], "confirmed")
        self.assertEqual(record["gameplay"]["exitRequestElapsedSource"],
                         "action-send-plus-hold-fresh-exit-request")
        self.assertGreaterEqual(record["gameplay"]["durationMs"], 1000.0)

    def test_failed_exit_tap_is_not_retried(self):
        h = self.make()
        original_tap = h.client.tap

        def fail_exit(buttons, duration_ms=100):
            if list(buttons) == ["MINUS", "ZR"]:
                h.client.taps.append({"buttons": list(buttons),
                                      "duration_ms": duration_ms})
                return {"ok": False, "error": "injected"}
            return original_tap(buttons, duration_ms)

        h.client.tap = fail_exit
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        h.call(start + 7000.0)
        h.call(start + 12000.0)
        exit_actions = [a for a in h.observer.record["actions"]
                        if a["name"] == "exit"]
        self.assertEqual(len(exit_actions), 1)
        self.assertEqual(exit_actions[0]["status"], "input-failed")
        self.assertEqual(
            sum(1 for t in h.client.taps
                if t["buttons"] == ["MINUS", "ZR"]), 1)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertIn("exit-action", record["missingEvidence"])

    def test_pre_gameplay_failure_attempts_one_guarded_exit(self):
        h = self.make(client_kwargs={"fail_capture_label": "pre_start"})
        h.boot()
        h.call(35000.0)
        self.assertEqual(h.client.taps, [])
        h.call(40500.0)  # >= 5 s after the recorded input failure
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["MINUS", "ZR"]])
        self.assertEqual(
            sum(1 for a in h.observer.record["actions"]
                if a["name"] == "exit"), 1)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])

    def test_repeated_identical_observe_is_not_acted(self):
        h = self.make()
        h.boot()
        self.assertTrue(h.call(35000.0))
        h.call(35050.0)
        self.assertFalse(h.call(35100.0))

    def test_finalize_rederives_from_fresh_log(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        h.append(*terminal_lines())
        h.call(start + 1900.0)
        record = h.observer.finalize()
        self.assertTrue(record["observerComplete"], record["missingEvidence"])
        # Remove the causal chain from the fresh final log; live metadata must
        # not keep observerComplete true.
        text = h.stdout.read_text(encoding="utf-8")
        h.stdout.write_text(text.replace("state=10", "state=9"),
                            encoding="utf-8")
        record2 = h.observer.finalize()
        self.assertFalse(record2["observerComplete"])
        self.assertTrue(record2["missingEvidence"])

    def test_frozen_gameplay_frame_is_rejected_as_stale(self):
        h = self.make()
        start = h.to_gameplay_fresh(40000.0)
        h.probe_and_confirm(start)
        frozen = tg.progress_line(1331, px=900, gtick=999, sx=80, sy=80)
        h.append("SSSV_NATIVE_EXIT_REQUEST reason=user-exit", report_line(),
                 "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=1 "
                 "game_frames=1 dma=0 rom=0", "SSSV_NATIVE_RESULT PASS",
                 "RESULT: PASS", "APP_EXIT=clean", frozen)
        h.call(start + 1900.0)
        record = h.observer.finalize()
        self.assertFalse(record["observerComplete"])
        self.assertTrue(record["finalSceneAnomalies"])

    def test_default_save_id_is_valid_and_deterministic(self):
        sid = ig.default_save_id("nxlink-20261217-s43-gameplay")
        self.assertEqual(sid, "m04-nxlink-20261217-s43-gameplay")
        nxr.validate_save_id(sid)
        self.assertTrue(ig.default_save_id("weird id!!!").startswith("m04-"))
        nxr.validate_save_id(ig.default_save_id("weird id!!!"))

    def test_default_save_id_preserves_entropy_for_long_run_ids(self):
        a = "nxlink-gameplay-20261217-123456-aaaa"
        b = "nxlink-gameplay-20261217-123456-bbbb"
        sid_a = ig.default_save_id(a)
        sid_b = ig.default_save_id(b)
        self.assertNotEqual(sid_a, sid_b)
        for sid in (sid_a, sid_b):
            nxr.validate_save_id(sid)
            self.assertLessEqual(len(sid), 36)
            self.assertTrue(sid.startswith("m04-"))


class GameplayMainTest(unittest.TestCase):
    def setUp(self):
        guard = mock.patch.object(ig.hil, "require_recent_capture")
        guard.start()
        self.addCleanup(guard.stop)
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.repo = self.root / "repo"
        self.runs = self.root / "runs"
        self.repo.mkdir()
        self.runs.mkdir()
        self.nro = self.repo / "artifact.nro"
        self.nro.write_bytes(b"fake-nro-bytes")
        self.sha = hashlib.sha256(self.nro.read_bytes()).hexdigest().upper()

    def test_main_wires_normal_mode_save_id_lock_and_observer(self):
        captured = {}

        class FakeClient:
            timeout = 15.0

            def save_screenshot(self, run_dir=None, label="screen", force=False):
                return {"path": str(Path(run_dir) / (label + ".jpg")),
                        "sha256": "", "bytes": 0}

            def hash_file(self, path):
                captured.setdefault("hashes", []).append(path)
                return {"hash": "ab" * 32, "size": 512}

        @contextlib.contextmanager
        def fake_lock(name):
            captured["lock"] = name
            yield

        def fake_run(client, **kwargs):
            captured["kwargs"] = kwargs
            kwargs["run_dir"].mkdir(parents=True, exist_ok=True)
            return {"verdict": "PASS", "failureCategory": None,
                    "inputCleared": True, "inputPlan": [],
                    "elapsedMs": 1000.0}

        argv = ["--nro", "artifact.nro", "--expected-sha256", self.sha,
                "--save-id", SAVE_ID, "--run-id", RUN_ID,
                "--timeout", "600"]
        with mock.patch.object(ig.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(ig.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(ig.hil, "SwitchClient", FakeClient), \
                mock.patch.object(ig.hil, "device_lock", fake_lock), \
                mock.patch.object(ig.nxr, "run_nxlink", fake_run), \
                contextlib.redirect_stdout(io.StringIO()):
            ig.main(argv)
        kw = captured["kwargs"]
        self.assertEqual(captured["lock"], "nxlink-interactive-gameplay")
        self.assertTrue(kw["normal_mode"])
        self.assertEqual(kw["args"], f"--save-id={SAVE_ID}")
        self.assertIsNone(kw["input_plan"])
        self.assertFalse(kw["restore"])
        self.assertFalse(kw["post_capture"])
        self.assertEqual(kw["remote_path"], "/switch/sssv-game/sssv-nx.nro")
        self.assertIn("conditional", kw)
        self.assertIn(SAVE_PATH, captured["hashes"])

    def test_main_rejects_invalid_save_id_without_touching_console(self):
        called = []
        argv = ["--nro", "artifact.nro", "--expected-sha256", self.sha,
                "--save-id", "not-m04", "--run-id", RUN_ID]
        with mock.patch.object(ig.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(ig.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(ig.nxr, "run_nxlink",
                                  lambda *a, **k: called.append(1)), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = ig.main(argv)
        self.assertNotEqual(rc, 0)
        self.assertEqual(called, [])

    def _main_argv(self):
        return ["--nro", "artifact.nro", "--expected-sha256", self.sha,
                "--save-id", SAVE_ID, "--run-id", RUN_ID,
                "--timeout", "600"]

    def test_main_timeout_final_observe_preserves_stall_classification(self):
        class FakeClient:
            timeout = 15.0

            def save_screenshot(self, run_dir=None, label="screen", force=False):
                folder = Path(run_dir)
                folder.mkdir(parents=True, exist_ok=True)
                path = folder / f"{label}.jpg"
                path.write_bytes(MINI_JPEG)
                return {
                    "path": str(path),
                    "bytes": len(MINI_JPEG),
                    "sha256": hashlib.sha256(MINI_JPEG).hexdigest().upper(),
                }

            def tap(self, buttons, duration_ms=100):
                return {"ok": True, "buttons": list(buttons),
                        "durationMs": duration_ms}

            def stick(self, side, x, y, duration_ms=250):
                return {"ok": True, "side": side, "x": x, "y": y,
                        "durationMs": duration_ms}

            def hash_file(self, path):
                return {"hash": "ab" * 32, "size": 512}

        @contextlib.contextmanager
        def fake_lock(name):
            yield

        def fake_run(client, **kwargs):
            run_dir = Path(kwargs["run_dir"])
            run_dir.mkdir(parents=True, exist_ok=True)
            log = run_dir / "nxlink.stdout.log"
            log.write_text("", encoding="utf-8")
            callback = kwargs["conditional"]

            def append(*lines):
                with log.open("a", encoding="utf-8") as fh:
                    for line in lines:
                        fh.write(line + "\n")

            def call(elapsed_ms):
                callback(client, log.read_text(encoding="utf-8"),
                         elapsed_ms, True)

            append("RUN_ID=" + RUN_ID, mode_line(), save_line(),
                   "SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=512",
                   "reset all data - 3", "reset all data - 2",
                   "reset all data - 1", "reset all data - 0",
                   ready_scene())
            call(35000.0)
            append(
                top.scene(1104, src=1, state=3, overlay_state=1, ctrl=1,
                          tcnt=18, pwin=1, pdrawn=1, ready=1, pad=4096),
                top.scene(1105, src=1, state=10, overlay_state=1, ctrl=1,
                          tcnt=19, g00c=31, pad=4096),
                top.scene(1136, src=1, state=10, overlay_state=1, ctrl=1,
                          tcnt=19, pending=1, pad=0),
                tg.bank_select_detail(1137, level=36))
            call(36000.0)
            append(tg.bank_menu_detail(1140))
            call(36200.0)
            append(tg.gameplay_ready_detail(1150, pcan=0),
                   tg.progress_line(1150, pcan=0, gtick=500))
            call(40000.0)
            # Production shape: elapsedMs lives under result["nxlink"].
            return {"verdict": "FAIL", "failureCategory": "timeout",
                    "inputCleared": True, "inputPlan": [],
                    "nxlink": {"timedOut": True, "elapsedMs": 52500.0}}

        with mock.patch.object(ig.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(ig.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(ig.hil, "SwitchClient", FakeClient), \
                mock.patch.object(ig.hil, "device_lock", fake_lock), \
                mock.patch.object(ig.nxr, "run_nxlink", fake_run), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = ig.main(self._main_argv())
        self.assertEqual(rc, 1)
        summary_path = (self.runs / RUN_ID /
                        "interactive-gameplay-summary.json")
        summary = json.loads(summary_path.read_text(encoding="utf-8"))
        observer = summary["observer"]
        self.assertIsNone(observer.get("finalObserveError"))
        self.assertEqual(observer["failureClassification"],
                         "main-thread-stall")
        self.assertEqual(observer["inputFailure"], "gameplay-stalled")
        self.assertEqual(observer["stall"]["classification"],
                         "main-thread-stall")
        self.assertIn("main-thread-stall", observer["missingEvidence"])
        self.assertNotIn("timeout", observer["missingEvidence"])

    def test_main_timeout_without_gameplay_classifies_timeout(self):
        class FakeClient:
            timeout = 15.0

            def hash_file(self, path):
                return {"hash": "ab" * 32, "size": 512}

        @contextlib.contextmanager
        def fake_lock(name):
            yield

        def fake_run(client, **kwargs):
            run_dir = Path(kwargs["run_dir"])
            run_dir.mkdir(parents=True, exist_ok=True)
            (run_dir / "nxlink.stdout.log").write_text(
                "RUN_ID=" + RUN_ID + "\n", encoding="utf-8")
            return {"verdict": "FAIL", "failureCategory": "timeout",
                    "inputCleared": True, "inputPlan": [],
                    "nxlink": {"timedOut": True, "elapsedMs": 600000.0}}

        with mock.patch.object(ig.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(ig.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(ig.hil, "SwitchClient", FakeClient), \
                mock.patch.object(ig.hil, "device_lock", fake_lock), \
                mock.patch.object(ig.nxr, "run_nxlink", fake_run), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = ig.main(self._main_argv())
        self.assertEqual(rc, 1)
        summary_path = (self.runs / RUN_ID /
                        "interactive-gameplay-summary.json")
        summary = json.loads(summary_path.read_text(encoding="utf-8"))
        observer = summary["observer"]
        self.assertIsNone(observer.get("finalObserveError"))
        self.assertEqual(observer["failureClassification"], "timeout")
        self.assertIsNone(observer["inputFailure"])
        self.assertIsNone(observer["stall"])
        self.assertIn("timeout", observer["missingEvidence"])

    def test_main_final_observe_is_evidence_only_no_input_after_cleanup(self):
        captured = {}

        class FakeClient:
            timeout = 15.0

            def __init__(self):
                self.taps = []
                self.sticks = []
                self.screenshots = []

            def save_screenshot(self, run_dir=None, label="screen", force=False):
                self.screenshots.append(label)
                folder = Path(run_dir)
                folder.mkdir(parents=True, exist_ok=True)
                path = folder / f"{label}.jpg"
                path.write_bytes(MINI_JPEG)
                return {
                    "path": str(path),
                    "bytes": len(MINI_JPEG),
                    "sha256": hashlib.sha256(MINI_JPEG).hexdigest().upper(),
                }

            def tap(self, buttons, duration_ms=100):
                self.taps.append(list(buttons))
                return {"ok": True, "buttons": list(buttons),
                        "durationMs": duration_ms}

            def stick(self, side, x, y, duration_ms=250):
                self.sticks.append((side, x, y, duration_ms))
                return {"ok": True, "side": side, "x": x, "y": y,
                        "durationMs": duration_ms}

            def hash_file(self, path):
                return {"hash": "ab" * 32, "size": 512}

        @contextlib.contextmanager
        def fake_lock(name):
            yield

        def fake_run(client, **kwargs):
            run_dir = Path(kwargs["run_dir"])
            run_dir.mkdir(parents=True, exist_ok=True)
            log = run_dir / "nxlink.stdout.log"
            log.write_text("", encoding="utf-8")
            callback = kwargs["conditional"]

            def append(*lines):
                with log.open("a", encoding="utf-8") as fh:
                    for line in lines:
                        fh.write(line + "\n")

            def call(elapsed_ms):
                callback(client, log.read_text(encoding="utf-8"),
                         elapsed_ms, True)

            append("RUN_ID=" + RUN_ID, mode_line(), save_line(),
                   "SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=512",
                   "reset all data - 3", "reset all data - 2",
                   "reset all data - 1", "reset all data - 0",
                   ready_scene())
            call(35000.0)
            append(
                top.scene(1104, src=1, state=3, overlay_state=1, ctrl=1,
                          tcnt=18, pwin=1, pdrawn=1, ready=1, pad=4096),
                top.scene(1105, src=1, state=10, overlay_state=1, ctrl=1,
                          tcnt=19, g00c=31, pad=4096),
                top.scene(1136, src=1, state=10, overlay_state=1, ctrl=1,
                          tcnt=19, pending=1, pad=0),
                tg.bank_select_detail(1137, level=36))
            call(36000.0)
            append(tg.bank_menu_detail(1140))
            call(36200.0)
            append(tg.gameplay_ready_detail(1150, pcan=1),
                   tg.progress_line(1150, pcan=1, gtick=500))
            call(40000.0)
            # Progress arrives in the log without another live callback and
            # the final elapsed jump makes the 4 s input-free baseline due.
            append(tg.progress_line(1210, pcan=1, gtick=560))
            captured["client"] = client
            captured["counts"] = (len(client.taps), len(client.sticks),
                                  len(client.screenshots))
            return {"verdict": "FAIL", "failureCategory": "precheck_fail",
                    "inputCleared": True, "inputPlan": [],
                    "nxlink": {"timedOut": False, "elapsedMs": 46000.0}}

        with mock.patch.object(ig.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(ig.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(ig.hil, "SwitchClient", FakeClient), \
                mock.patch.object(ig.hil, "device_lock", fake_lock), \
                mock.patch.object(ig.nxr, "run_nxlink", fake_run), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = ig.main(self._main_argv())
        self.assertEqual(rc, 1)
        client = captured["client"]
        self.assertEqual(
            (len(client.taps), len(client.sticks), len(client.screenshots)),
            captured["counts"])
        self.assertEqual(len(client.taps), 3)
        self.assertEqual(client.sticks, [])
        self.assertNotIn("pre_stick", client.screenshots)
        summary_path = (self.runs / RUN_ID /
                        "interactive-gameplay-summary.json")
        summary = json.loads(summary_path.read_text(encoding="utf-8"))
        self.assertTrue(summary["inputCleared"])
        self.assertIsNone(summary["observer"].get("finalObserveError"))

    def test_main_non_timeout_has_no_timeout_classification(self):
        class FakeClient:
            timeout = 15.0

            def hash_file(self, path):
                return {"hash": "ab" * 32, "size": 512}

        @contextlib.contextmanager
        def fake_lock(name):
            yield

        def fake_run(client, **kwargs):
            run_dir = Path(kwargs["run_dir"])
            run_dir.mkdir(parents=True, exist_ok=True)
            (run_dir / "nxlink.stdout.log").write_text(
                "RUN_ID=" + RUN_ID + "\n", encoding="utf-8")
            return {"verdict": "FAIL", "failureCategory": "precheck_fail",
                    "inputCleared": True, "inputPlan": [],
                    "nxlink": {"timedOut": False, "elapsedMs": 1000.0}}

        with mock.patch.object(ig.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(ig.hil, "RUNS_DIR", self.runs), \
                mock.patch.object(ig.hil, "SwitchClient", FakeClient), \
                mock.patch.object(ig.hil, "device_lock", fake_lock), \
                mock.patch.object(ig.nxr, "run_nxlink", fake_run), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = ig.main(self._main_argv())
        self.assertEqual(rc, 1)
        summary_path = (self.runs / RUN_ID /
                        "interactive-gameplay-summary.json")
        summary = json.loads(summary_path.read_text(encoding="utf-8"))
        observer = summary["observer"]
        self.assertIsNone(observer.get("finalObserveError"))
        self.assertIsNone(observer["failureClassification"])
        self.assertNotIn("timeout", observer["missingEvidence"])


if __name__ == "__main__":
    unittest.main()
