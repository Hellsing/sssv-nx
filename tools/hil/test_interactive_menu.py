"""Console-free regression tests for the interactive menu-only HIL observer."""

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
import interactive_menu as im  # noqa: E402
import nxlink_runner as nxr  # noqa: E402
import test_interactive_gameplay as tg  # noqa: E402
import test_observe_production as top  # noqa: E402

RUN_ID = "nxlink-20261220-s58-menu"
SAVE_ID = "m04-s58-menu"
SAVE_PATH = f"/switch/sssv-game/saves/{SAVE_ID}/default.sav"
MINI_JPEG = tg.MINI_JPEG
CATS = ["AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE", "GAMEDATA",
        "ABOUT", "SETTINGS"]
CONTENT_COUNTS = {"AUDIO": 5, "GRAPHICS": 5, "CONTROLS": 2,
                  "INTERFACE": 3, "GAMEDATA": 1, "ABOUT": 1, "SETTINGS": 1}
SCROLL_STEP = 40


def boot_lines(settings):
    lines = [
        "RUN_ID=" + RUN_ID,
        f"SSSV_NATIVE_MODE mode=normal seconds=0 stall_seconds=0 run_id={RUN_ID}",
        f"SSSV_NATIVE_SAVE mode=isolated id={SAVE_ID} path={SAVE_PATH} ok=1",
        "SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=1 bytes=512",
        "SSSV_NATIVE_ASSETS_READY source=archive recovered_backup=0 "
        "migrated_legacy=0 entries=3479 version=2 bytes=1748139 sha256=" + "A" * 64,
        "SSSV_NATIVE_ASSETS_MOUNTED path=/switch/sssv-game/cache/sssv-assets.o2r "
        "name=SSSV-NX Runtime Assets version=1.0 entries=3481",
    ]
    lines.append(settings_line(settings))
    lines.append(state_line(dict(visible=0, screen="hidden")))
    # Real normal boot: DMA intro overlay-2 scenes (level 0/36, overlay 0)
    # and their detail markers precede the newscaster and title screens.
    lines.append(top.scene(246, src=2, state=0, overlay_state=2, ctrl=0,
                           level=0, overlay_id=0, attract=10))
    lines.append("SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame=246 seq=245 "
                 "src=2 state=0 overlay_state=2 level=0 loaded=199 lready=0 "
                 "c0426=0 overlay_id=0 menu0=0 mflow=0 mscreen=0")
    lines.append(top.scene(247, src=2, state=0, overlay_state=2, ctrl=0,
                           level=36, overlay_id=0, attract=10))
    lines.append("SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame=247 seq=246 "
                 "src=2 state=0 overlay_state=2 level=36 loaded=36 lready=1 "
                 "c0426=0 overlay_id=0 menu0=0 mflow=0 mscreen=2")
    lines.append(top.scene(300, src=1, state=2, overlay_state=1, ctrl=1))
    lines.append(top.scene(1086, src=1, state=3, overlay_state=1, ctrl=1,
                           tcnt=0, pwin=1, pdrawn=1, ready=1, pad=0))
    return lines


def state_line(st):
    return ("SSSV_NATIVE_GUI_STATE "
            f"visible={st.get('visible', 0)} "
            f"screen={st.get('screen', 'hidden')} "
            f"cat={st.get('cat', 'AUDIO')} "
            f"region={st.get('region', 'sidebar')} "
            f"item={st.get('item', 0)} "
            f"modal={st.get('modal', 'none')} "
            f"modal_focus={st.get('modal_focus', 'cancel')} "
            f"scale={st.get('scale', 100)} "
            f"diag={st.get('diag', 0)} action={st.get('action', 0)} "
            f"scroll={st.get('scroll', 0)}")


def settings_line(settings):
    return ("SSSV_NATIVE_GUI_SETTINGS version=2 "
            f"master={settings['master']} music={settings['music']} "
            f"sfx={settings['sfx']} muted={settings['muted']} "
            f"fps={settings['fps']} mode={settings['mode']} "
            f"deadzone={settings['deadzone']} scale={settings['scale']} "
            f"opacity={settings['opacity']} diag={settings['diag']} "
            f"rebuild={settings['rebuild']}")


def default_settings():
    return {"version": 2, "master": 100, "music": 100, "sfx": 100, "muted": 0,
            "fps": 0, "mode": 0, "deadzone": 20, "scale": 100,
            "opacity": 92, "diag": 0, "rebuild": 0}


class SimApp:
    def __init__(self, path: Path, settings=None, source="archive"):
        self.path = path
        self.settings = dict(settings or default_settings())
        self.state = dict(visible=0, screen="hidden", cat="AUDIO",
                          region="sidebar", item=0, modal="none",
                          modal_focus="cancel", scale=100, diag=0,
                          action=0, scroll=0)
        self.path.write_text("", encoding="utf-8")
        lines = boot_lines(self.settings)
        if source != "archive":
            lines[4] = lines[4].replace("source=archive", f"source={source}")
        self.append(*lines)

    def append(self, *lines):
        with self.path.open("a", encoding="utf-8") as fh:
            for line in lines:
                fh.write(line + "\n")

    def emit_state(self):
        self.append(state_line(self.state))

    def emit_settings(self):
        self.append(settings_line(self.settings))

    def tap(self, buttons, duration_ms=150):
        if buttons == ["RSTICK"]:
            if self.state["visible"]:
                if self.state["modal"] != "none":
                    name = self.state["modal"]
                    self.append(f"SSSV_NATIVE_GUI_CONFIRM name={name} "
                                "result=cancelled focus="
                                f"{self.state['modal_focus']}")
                self.state.update(visible=0, screen="hidden", modal="none",
                                  modal_focus="cancel", region="sidebar")
            else:
                self.state.update(visible=1, screen="menu", region="sidebar",
                                  cat=self.state.get("cat", "AUDIO"), item=0,
                                  modal="none", modal_focus="cancel")
            self.emit_state()
            return
        if buttons == ["MINUS", "ZR"]:
            self.append("SSSV_NATIVE_EXIT_REQUEST reason=user-exit",
                        f"SSSV_NATIVE_SAVE_REPORT mode=isolated id={SAVE_ID} "
                        f"reads=4 read_fail=0 writes=6 write_fail=0 io_failed=0 "
                        f"path={SAVE_PATH}",
                        "SSSV_NATIVE_VERDICT PASS reason=user-exit frames_run=6000 "
                        "game_frames=5500 dma=0 rom=0",
                        "SSSV_NATIVE_RESULT PASS", "RESULT: PASS",
                        "APP_EXIT=clean", "SSSV_NATIVE_APP_EXIT status=clean")
            return
        b = buttons[0]
        if self.state["modal"] != "none":
            if b == "DRIGHT":
                self.state["modal_focus"] = "confirm"
            elif b == "DLEFT":
                self.state["modal_focus"] = "cancel"
            elif b == "B":
                self.append(f"SSSV_NATIVE_GUI_CONFIRM name={self.state['modal']} "
                            "result=cancelled focus="
                            f"{self.state['modal_focus']}")
                self.state.update(modal="none", modal_focus="cancel")
            elif b == "A":
                name = self.state["modal"]
                if self.state["modal_focus"] == "confirm":
                    if name == "rebuild":
                        self.settings["rebuild"] = 1
                    self.append(f"SSSV_NATIVE_GUI_CONFIRM name={name} "
                                f"result=accepted focus={self.state['modal_focus']}")
                    self.emit_settings()
                else:
                    self.append(f"SSSV_NATIVE_GUI_CONFIRM name={name} "
                                f"result=cancelled focus={self.state['modal_focus']}")
                self.state.update(modal="none", modal_focus="cancel")
            self.emit_state()
            return
        visible = self.state["visible"]
        region = self.state["region"]
        cat = self.state["cat"]
        item = self.state["item"]
        if b == "B":
            if region == "content":
                self.state.update(region="sidebar", item=0, scroll=0)
            elif visible:
                self.state.update(visible=0, screen="hidden", region="sidebar")
            self.emit_state()
            return
        if not visible:
            return
        if b == "DDOWN":
            if region == "sidebar":
                cat = CATS[(CATS.index(cat) + 1) % 7]
                self.state.update(cat=cat, item=0, scroll=0)
            else:
                if item + 1 < CONTENT_COUNTS[cat]:
                    self.state["item"] = item + 1
                else:
                    # Real default-scale menu wraps at the last item.
                    self.state.update(item=0, scroll=0)
        elif b == "DUP":
            if region == "sidebar":
                cat = CATS[(CATS.index(cat) - 1) % 7]
                self.state.update(cat=cat, item=0, scroll=0)
            else:
                if item > 0:
                    self.state["item"] = item - 1
                else:
                    self.state.update(
                        item=CONTENT_COUNTS[cat] - 1,
                        scroll=SCROLL_STEP)
        elif b == "DRIGHT":
            if region == "sidebar":
                self.state.update(region="content", item=0)
            else:
                self._adjust(cat, item, +1)
        elif b == "DLEFT":
            if region == "content":
                self._adjust(cat, item, -1)
        elif b == "A":
            if region == "content":
                if cat == "GRAPHICS" and item == 0:
                    self.settings["fps"] = 1 - self.settings["fps"]
                    self.emit_settings()
                elif cat == "AUDIO" and item == 3:
                    self.settings["muted"] = 1 - self.settings["muted"]
                    self.emit_settings()
                elif cat == "INTERFACE" and item == 2:
                    self.settings["diag"] = 1 - self.settings["diag"]
                    self.emit_settings()
                elif cat == "GAMEDATA" and item == 0:
                    self.state.update(modal="rebuild", modal_focus="cancel")
        self.emit_state()

    def _adjust(self, cat, item, delta):
        if cat == "AUDIO" and item in (0, 1, 2):
            key = ("master", "music", "sfx")[item]
            self.settings[key] = max(0, min(100, self.settings[key] + delta))
            self.emit_settings()
        elif cat == "CONTROLS" and item == 0:
            self.settings["deadzone"] = max(0, min(50, self.settings["deadzone"] + delta))
            self.emit_settings()
        elif cat == "INTERFACE" and item in (0, 1):
            key = ("scale", "opacity")[item]
            self.settings[key] += delta
            self.emit_settings()


class FakeClient:
    def __init__(self, app: SimApp, fail_capture=None, tap_error=None,
                 on_capture=None):
        self.timeout = 15.0
        self.app = app
        self.fail_capture = fail_capture
        self.tap_error = tap_error
        self.on_capture = on_capture
        self.taps = []
        self.screenshots = []

    def save_screenshot(self, run_dir=None, label="screen", force=False):
        self.screenshots.append({"label": label, "force": force})
        if self.fail_capture == label:
            raise hil.HilError("HTTP 503 from /screenshot: unavailable")
        folder = Path(run_dir)
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / f"{label}.jpg"
        path.write_bytes(MINI_JPEG)
        if self.on_capture is not None:
            self.on_capture(label, path)
        return {"path": str(path), "bytes": len(MINI_JPEG),
                "sha256": hashlib.sha256(MINI_JPEG).hexdigest().upper()}

    def tap(self, buttons, duration_ms=100):
        self.taps.append({"buttons": list(buttons), "duration_ms": duration_ms})
        if self.tap_error is not None:
            raise self.tap_error
        self.app.tap(list(buttons), duration_ms)
        return {"ok": True, "buttons": list(buttons), "durationMs": duration_ms}


class Harness:
    def __init__(self, root: Path, scenario="warm", settings=None,
                 expect_source="archive", state_file=None,
                 observer_kwargs=None, client_kwargs=None):
        self.run_dir = root / "run"
        self.run_dir.mkdir(parents=True, exist_ok=True)
        self.app = SimApp(self.run_dir / "nxlink.stdout.log",
                          settings=settings)
        self.client = FakeClient(self.app, **(client_kwargs or {}))
        self.observer = im.MenuObserver(
            RUN_ID, SAVE_ID, scenario,
            self.run_dir / "nxlink.stdout.log", self.run_dir,
            timeout_s=210, state_file=state_file,
            expect_source=expect_source,
            **(observer_kwargs or {}))
        self.elapsed = 100000.0

    def step(self, advance_ms=500.0):
        self.elapsed += advance_ms
        text = (self.run_dir / "nxlink.stdout.log").read_text(encoding="utf-8")
        return self.observer(self.client, text, self.elapsed, True)

    def drive(self, limit=200):
        for _ in range(limit):
            self.step()
            if self.observer.record["inputFailure"] is not None:
                break
            # Stop after exit chord was sent and terminal observed.
            if self.observer.record["exit"].get("appExitLine"):
                break
        return self.observer.finalize()


class ObserverTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.guard = mock.patch.object(im.hil, "require_recent_capture")
        self.guard.start()

    def tearDown(self):
        self.guard.stop()
        self._tmp.cleanup()

    def test_warm_startup_capture_and_exit(self):
        h = Harness(self.root, scenario="warm")
        rec = h.drive()
        self.assertTrue(rec["observerComplete"], rec["missingEvidence"])
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["MINUS", "ZR"]])
        self.assertIn("startup_title", rec["finalCaptureLabels"])
        self.assertEqual(rec["policy"]["violations"], [])
        # Recorded steps and the whole record must be JSON serializable.
        encoded = json.dumps(rec)
        decoded = json.loads(encoded)
        self.assertTrue(decoded["steps"])
        for step in decoded["steps"]:
            self.assertNotIn("wait", step)
            self.assertNotIn("expect", step)

    def test_intro_overlay2_allowed_but_gameplay_overlay2_rejected(self):
        h = Harness(self.root, scenario="warm")
        rec = h.drive()
        self.assertTrue(rec["observerComplete"], rec["missingEvidence"])
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["MINUS", "ZR"]])
        h2 = Harness(self.root / "g", scenario="warm")
        h2.app.append(top.scene(1200, src=2, state=1, overlay_state=2,
                                level=1, overlay_id=0))
        h2.elapsed += 500.0
        h2.observer(h2.client, h2.app.path.read_text(encoding="utf-8"),
                    h2.elapsed, True)
        self.assertEqual(h2.client.taps, [])
        self.assertIn("gameplay-transition",
                      h2.observer.record["policy"]["violations"])
        h3 = Harness(self.root / "d", scenario="warm")
        h3.app.append("SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame=400 seq=399 "
                      "src=2 state=1 overlay_state=2 level=1 loaded=1 "
                      "lready=1 c0426=0 overlay_id=0 menu0=0")
        h3.elapsed += 500.0
        h3.observer(h3.client, h3.app.path.read_text(encoding="utf-8"),
                    h3.elapsed, True)
        self.assertEqual(h3.client.taps, [])
        self.assertIn("gameplay-marker",
                      h3.observer.record["policy"]["violations"])

    def test_menu_tour_scroll_modal_cancel_r3_b_title_restore(self):
        h = Harness(self.root, scenario="menu")
        rec = h.drive()
        self.assertTrue(rec["observerComplete"], rec["missingEvidence"])
        buttons = [t["buttons"] for t in h.client.taps]
        self.assertNotIn(["PLUS"], buttons)
        self.assertNotIn(["START"], buttons)
        self.assertIn(["MINUS", "ZR"], buttons)
        for label in ("startup_title", "cat_audio", "cat_graphics",
                      "cat_controls", "cat_interface", "cat_gamedata",
                      "cat_about", "cat_settings",
                      "modal_rebuild_cancel_focus",
                      "modal_rebuild_confirm_focus", "title_after_menu"):
            self.assertIn(label, rec["finalCaptureLabels"], label)
        self.assertEqual(rec["finalFirstSettings"], rec["finalLastSettings"])
        self.assertTrue(rec["finalLogIdentityValid"])
        self.assertNotIn("SSSV_NATIVE_GAMEPLAY_PROGRESS",
                         h.app.path.read_text(encoding="utf-8"))

    def test_rebuild_cancel_then_confirm_and_clean_exit(self):
        h = Harness(self.root, scenario="rebuild-cancel-confirm")
        rec = h.drive()
        self.assertTrue(rec["observerComplete"], rec["missingEvidence"])
        app_text = h.app.path.read_text(encoding="utf-8")
        self.assertIn("SSSV_NATIVE_GUI_CONFIRM name=rebuild result=cancelled",
                      app_text)
        self.assertIn("SSSV_NATIVE_GUI_CONFIRM name=rebuild result=accepted",
                      app_text)
        self.assertEqual(h.app.settings["rebuild"], 1)
        # No input may occur before a captured screenshot.
        for step in rec["steps"]:
            if step["kind"] != "capture":
                self.assertEqual(step["preCapture"]["outcome"], "captured")
                self.assertTrue(step["preCapture"]["localVerified"])
                self.assertTrue(step["preCapture"]["stateVerified"])

    def test_settings_change_then_process_relaunch_verify_and_restore(self):
        state_file = self.root / "menu-state.json"
        h1 = Harness(self.root / "one", scenario="settings-change",
                     state_file=state_file)
        rec1 = h1.drive()
        self.assertTrue(rec1["observerComplete"], rec1["missingEvidence"])
        state = json.loads(state_file.read_text(encoding="utf-8"))
        orig = state["originalSettings"]
        changed = state["changedSettings"]
        self.assertNotEqual(orig["master"], changed["master"])
        self.assertNotEqual(orig["muted"], changed["muted"])
        self.assertNotEqual(orig["fps"], changed["fps"])
        self.assertNotEqual(orig["diag"], changed["diag"])
        # Relaunch with the changed settings in a new process simulation.
        h2 = Harness(self.root / "two", scenario="settings-verify",
                     settings=changed, state_file=state_file)
        rec2 = h2.drive()
        self.assertTrue(rec2["observerComplete"], rec2["missingEvidence"])
        self.assertEqual(rec2["restoredSettings"], orig)
        final_settings = h2.app.settings
        self.assertEqual(final_settings["master"], orig["master"])
        self.assertEqual(final_settings["muted"], orig["muted"])
        self.assertEqual(final_settings["fps"], orig["fps"])
        self.assertEqual(final_settings["diag"], orig["diag"])
        # Third real relaunch: restored originals are persisted at startup.
        h3 = Harness(self.root / "three", scenario="settings-final-verify",
                     settings=final_settings, state_file=state_file)
        rec3 = h3.drive()
        self.assertTrue(rec3["observerComplete"], rec3["missingEvidence"])
        self.assertEqual(rec3["finalLastSettings"], orig)

    def test_verify_rebuilt_and_warm_after_rebuild(self):
        h = Harness(self.root / "r", scenario="verify-rebuilt",
                    settings=default_settings(), expect_source="rebuilt")
        # Simulate the rebuilt startup log with a cleared rebuild marker.
        h.app.path.write_text("", encoding="utf-8")
        h.app.settings["rebuild"] = 0
        lines = boot_lines(h.app.settings)
        lines[4] = lines[4].replace("source=archive", "source=rebuilt")
        lines.append(settings_line(h.app.settings))
        h.app.append(*lines)
        rec = h.drive()
        self.assertTrue(rec["observerComplete"], rec["missingEvidence"])
        h2 = Harness(self.root / "w", scenario="warm-after-rebuild",
                     settings=default_settings())
        rec2 = h2.drive()
        self.assertTrue(rec2["observerComplete"], rec2["missingEvidence"])

    def test_capture_failure_blocks_input_and_never_retries(self):
        h = Harness(self.root, scenario="warm",
                    client_kwargs={"fail_capture": "startup_title"})
        rec = h.drive()
        self.assertFalse(rec["observerComplete"])
        self.assertEqual(h.client.taps, [])
        self.assertEqual(rec["inputFailure"], "startup_title")
        self.assertTrue(any(item.startswith("step-startup_title-")
                            for item in rec["missingEvidence"]))

    def test_gameplay_marker_blocks_all_inputs(self):
        h = Harness(self.root, scenario="warm")
        h.app.append("SSSV_NATIVE_GAMEPLAY_PROGRESS elapsed=1 frames=1 "
                     "game_frames=1 frame=1 seq=1 gtick=1 level=1")
        h.elapsed += 500.0
        h.observer(h.client,
                   h.app.path.read_text(encoding="utf-8"), h.elapsed, True)
        self.assertEqual(h.client.taps, [])
        self.assertIn("gameplay-marker",
                      h.observer.record["policy"]["violations"])

    def test_forbidden_button_is_rejected(self):
        h = Harness(self.root, scenario="warm")
        h.step()
        step = {
            "name": "bad", "kind": "tap", "captureLabel": "pre_bad",
            "wait": lambda ctx: (True, {"line": "x", "line_index": 0,
                                        "kind": "state"}),
            "buttons": ["PLUS"], "durationMs": 100,
            "expect": lambda ctx, sent: None,
            "status": "pending", "preCapture": None, "inputSent": None,
            "postcondition": None}
        ctx = h.observer._build_context(
            (h.run_dir / "nxlink.stdout.log").read_text(
                encoding="utf-8").splitlines(), 0)
        ok = h.observer._capture_and_send(h.client, step, ctx, h.elapsed)
        self.assertTrue(ok)
        self.assertEqual(step["status"], "forbidden-input")
        self.assertEqual(h.client.taps, [])

    def test_finalize_rederives_from_fresh_log(self):
        h = Harness(self.root, scenario="warm")
        rec = h.drive()
        self.assertTrue(rec["observerComplete"])
        # Remove the exit postcondition from the fresh log: must fail closed.
        text = h.app.path.read_text(encoding="utf-8")
        h.app.path.write_text(
            "\n".join(line for line in text.splitlines()
                      if not line.startswith("SSSV_NATIVE_EXIT_REQUEST")),
            encoding="utf-8")
        rec2 = h.observer.finalize()
        self.assertFalse(rec2["observerComplete"])
        self.assertIn("exit-request", rec2["missingEvidence"])

    def test_input_after_capture_brackets_state_change(self):
        def mutate(label, path):
            if label == "startup_title":
                h_holder[0].app.state["visible"] = 1
                h_holder[0].app.state["screen"] = "menu"
                h_holder[0].app.emit_state()
        h_holder = []
        h = Harness(self.root, scenario="warm",
                    client_kwargs={"on_capture": mutate})
        h_holder.append(h)
        rec = h.drive()
        self.assertFalse(rec["observerComplete"])
        self.assertIn("state-changed-during-capture",
                      [c["outcome"] for c in rec["captures"]])
        # State change during capture blocked the subsequent exit input.
        self.assertNotIn(["MINUS", "ZR"],
                         [t["buttons"] for t in h.client.taps])

    def test_menu_plan_names_unique(self):
        h = Harness(self.root, scenario="menu")
        h.drive(limit=1)
        names = [step["name"] for step in h.observer._plan]
        self.assertEqual(names.count("startup_title"), 1)
        self.assertEqual(len(names), len(set(names)))

    def test_finalize_rechecks_capture_files(self):
        h = Harness(self.root, scenario="warm")
        rec = h.drive()
        self.assertTrue(rec["observerComplete"])
        capture = next(c for c in rec["captures"]
                       if c.get("outcome") == "captured")
        Path(capture["path"]).unlink()
        rec2 = h.observer.finalize()
        self.assertFalse(rec2["observerComplete"])
        self.assertTrue(any(item.startswith("capture-file-")
                            for item in rec2["missingEvidence"]))

    def test_clean_failure_exit_sends_once_and_policy_violation_blocks_it(self):
        h = Harness(self.root, scenario="warm",
                    client_kwargs={"fail_capture": "startup_title"})
        h.drive()
        self.assertEqual(h.client.taps, [])
        h.elapsed += 6000.0
        h.step()
        self.assertEqual([t["buttons"] for t in h.client.taps],
                         [["MINUS", "ZR"]])
        # A policy violation recorded after input failure blocks the chord.
        h2 = Harness(self.root / "pol", scenario="warm",
                     client_kwargs={"fail_capture": "startup_title"})
        h2.drive()
        h2.app.append("SSSV_NATIVE_SAVE_IO mode=isolated op=write ok=0")
        h2.elapsed += 6000.0
        h2.step()
        self.assertEqual(h2.client.taps, [])
        # Gameplay markers recorded after input failure also block it.
        h3 = Harness(self.root / "game", scenario="warm",
                     client_kwargs={"fail_capture": "startup_title"})
        h3.drive()
        h3.app.append("SSSV_NATIVE_GAMEPLAY_PROGRESS elapsed=1 frames=1 "
                      "game_frames=1 frame=1 seq=1 gtick=1 level=1")
        h3.elapsed += 6000.0
        h3.step()
        self.assertEqual(h3.client.taps, [])

    def test_state_file_validation_and_no_overwrite(self):
        h = Harness(self.root, scenario="warm")
        h.drive()
        state_file = self.root / "menu-state.json"
        h1 = Harness(self.root / "c", scenario="settings-change",
                     state_file=state_file)
        rec1 = h1.drive()
        self.assertTrue(rec1["observerComplete"], rec1["missingEvidence"])
        valid = json.loads(state_file.read_text(encoding="utf-8"))
        self.assertEqual(valid["phase"], "completed")
        self.assertEqual(valid["saveId"], SAVE_ID)
        # Existing state file is refused before any input.
        with self.assertRaises(hil.HilError):
            im.MenuObserver(RUN_ID, SAVE_ID, "settings-change",
                            self.root / "x" / "nxlink.stdout.log",
                            self.root / "x", state_file=state_file)
        # Strict schema failures raise instead of failing open.
        bad_cases = {
            "missing": None,
            "malformed": "{not-json",
            "empty": "{}",
            "non-dict": "[1]",
            "bad-master": json.dumps({**valid, "changedSettings": {
                **valid["changedSettings"], "master":
                valid["originalSettings"]["master"]}}),
            "bad-save-id": json.dumps({**valid, "saveId": "owner-save"}),
            "bad-direction": json.dumps({**valid, "masterDirection": "up"}),
        }
        for name, content in bad_cases.items():
            path = self.root / f"{name}.json"
            if content is not None:
                path.write_text(content, encoding="utf-8")
            with self.subTest(name=name):
                with self.assertRaises(hil.HilError):
                    im.load_state_file(path, require_changed=True)
                with self.assertRaises(hil.HilError):
                    im.MenuObserver(RUN_ID, SAVE_ID, "settings-final-verify",
                                    self.root / name / "log",
                                    self.root / name, state_file=path)

    def test_failed_settings_change_keeps_planned_placeholder(self):
        state_file = self.root / "menu-state.json"
        h = Harness(self.root, scenario="settings-change",
                    state_file=state_file,
                    client_kwargs={"fail_capture": "startup_title"})
        rec = h.drive()
        self.assertFalse(rec["observerComplete"])
        state = json.loads(state_file.read_text(encoding="utf-8"))
        self.assertEqual(state["phase"], "planned")
        self.assertEqual(state["changedSettings"], {})
        with self.assertRaises(hil.HilError):
            im.load_state_file(state_file, require_changed=True)


class MainTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.guard = mock.patch.object(im.hil, "require_recent_capture")
        self.guard.start()

    def tearDown(self):
        self.guard.stop()
        self._tmp.cleanup()

    def _fake_run(self, captured):
        def fake_run(client, **kwargs):
            captured["kwargs"] = kwargs
            run_dir = Path(kwargs["run_dir"])
            run_dir.mkdir(parents=True, exist_ok=True)
            (run_dir / "nxlink.stdout.log").write_text("", encoding="utf-8")
            return {"verdict": "PASS", "inputCleared": True, "inputPlan": [],
                    "nxlink": {"timedOut": False}}
        return fake_run

    def test_main_uses_normal_mode_isolated_save_and_lock(self):
        nro = self.root / "fake.nro"
        nro.write_bytes(b"not-a-real-nro")
        expected = hil.sha256_file(nro)
        captured = {}
        lock = mock.MagicMock()
        lock.__enter__.return_value = None
        lock.__exit__.return_value = False
        runs = self.root / "runs"
        with mock.patch.object(im.hil, "device_lock", return_value=lock) as dl, \
                mock.patch.object(im.nxr, "run_nxlink",
                                  self._fake_run(captured)), \
                mock.patch.object(im.hil, "RUNS_DIR", runs), \
                mock.patch.object(im.hil, "REPO_ROOT", self.root), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = im.main(["--nro", str(nro), "--expected-sha256", expected,
                          "--scenario", "warm", "--run-id", RUN_ID,
                          "--save-id", SAVE_ID])
        # Finalize will fail because the fake run produced no log evidence,
        # but main wiring must still have been exercised safely.
        self.assertEqual(rc, 1)
        dl.assert_called_once_with("nxlink-interactive-menu")
        kw = captured["kwargs"]
        self.assertTrue(kw["normal_mode"])
        self.assertIsNone(kw["input_plan"])
        self.assertFalse(kw["restore"])
        self.assertFalse(kw["ensure"])
        self.assertIn(f"--save-id={SAVE_ID}", kw["args"])
        self.assertNotIn("PLUS", kw["args"])

    def test_main_rejects_missing_and_invalid_state_files_before_launch(self):
        nro = self.root / "fake.nro"
        nro.write_bytes(b"x")
        expected = hil.sha256_file(nro)
        runs = self.root / "runs"
        with mock.patch.object(im.hil, "REPO_ROOT", self.root), \
                mock.patch.object(im.hil, "RUNS_DIR", runs), \
                mock.patch.object(im.nxr, "run_nxlink") as run:
            with contextlib.redirect_stdout(io.StringIO()) as out:
                rc = im.main(["--nro", str(nro), "--expected-sha256", expected,
                              "--scenario", "settings-verify",
                              "--run-id", "nxlink-20261220-s58-val1",
                              "--save-id", "m04-s58-val1"])
            self.assertEqual(rc, 2)
            self.assertIn("state-file", out.getvalue())
            bad = self.root / "bad.json"
            bad.write_text("{}", encoding="utf-8")
            for scenario in ("settings-verify", "settings-final-verify"):
                with contextlib.redirect_stdout(io.StringIO()):
                    rc = im.main(["--nro", str(nro),
                                  "--expected-sha256", expected,
                                  "--scenario", scenario,
                                  "--state-file", str(bad),
                                  "--run-id", f"nxlink-20261220-s58-{scenario}",
                                  "--save-id", "m04-s58-val2"])
                self.assertEqual(rc, 2)
            # A state file outside the repository is rejected.
            outside = Path(tempfile.gettempdir()) / "sssv-outside-state.json"
            outside.write_text("{}", encoding="utf-8")
            try:
                with contextlib.redirect_stdout(io.StringIO()):
                    rc = im.main(["--nro", str(nro),
                                  "--expected-sha256", expected,
                                  "--scenario", "settings-verify",
                                  "--state-file", str(outside),
                                  "--run-id", "nxlink-20261220-s58-out",
                                  "--save-id", "m04-s58-out"])
                self.assertEqual(rc, 2)
            finally:
                outside.unlink(missing_ok=True)
            # Existing settings-change state file is never overwritten.
            state = self.root / "state.json"
            state.write_text("{}", encoding="utf-8")
            with contextlib.redirect_stdout(io.StringIO()):
                rc = im.main(["--nro", str(nro),
                              "--expected-sha256", expected,
                              "--scenario", "settings-change",
                              "--state-file", str(state),
                              "--run-id", "nxlink-20261220-s58-chg",
                              "--save-id", "m04-s58-chg"])
            self.assertEqual(rc, 2)
            run.assert_not_called()

    def test_main_rejects_reused_save_id_and_owner_save(self):
        nro = self.root / "fake.nro"
        nro.write_bytes(b"x")
        expected = hil.sha256_file(nro)
        runs = self.root / "runs"
        prior = runs / "nxlink-prior" / "interactive-menu-summary.json"
        prior.parent.mkdir(parents=True, exist_ok=True)
        prior.write_text(json.dumps({"saveId": "m04-s58-used"}),
                         encoding="utf-8")
        with mock.patch.object(im.hil, "REPO_ROOT", self.root), \
                mock.patch.object(im.hil, "RUNS_DIR", runs), \
                mock.patch.object(im.nxr, "run_nxlink") as run:
            for save_id in ("m04-s58-used", "owner-save"):
                with contextlib.redirect_stdout(io.StringIO()):
                    rc = im.main(["--nro", str(nro),
                                  "--expected-sha256", expected,
                                  "--scenario", "warm",
                                  "--save-id", save_id])
                self.assertEqual(rc, 2)
            run.assert_not_called()

    def test_parse_kv_list(self):
        self.assertEqual(im._parse_kv_list(["master=99,muted=1"]),
                         {"master": 99, "muted": 1})
        with self.assertRaises(im.hil.HilError):
            im._parse_kv_list(["unknown=1"])


if __name__ == "__main__":
    unittest.main()
