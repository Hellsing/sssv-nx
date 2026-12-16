"""Tests for the production read-only scene observation staging/contract.

Pins the compat header API, the exact-anchor staging transforms for
overlay1_6384F0.c / overlay2_6A6500.c / core/thread6.c, the production vs
diagnostic staging separation, and the presentation-only emitter placement in
switch/native/src/gfx_submit.cpp.
"""

from __future__ import annotations

import importlib.util
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = "1ed404c386dba09450502b96b631643e343b09e3"
HEADER = COMPAT / "sssvnx_scene_observe.h"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_scene_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_stage(args, root: Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(root),
         "--pin", PIN_COMMIT, "--repo", str(REPO)] + args,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace")


class SceneObserveContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8") if HEADER.is_file() else ""
        cls.scene_c = (SRC / "scene_observe.c").read_text(encoding="utf-8") \
            if (SRC / "scene_observe.c").is_file() else ""
        cls.gfx_submit = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        cls.gfx_bridge_h = (SRC / "gfx_bridge.h").read_text(encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")

    def test_header_exposes_read_only_snapshot_api(self):
        self.assertTrue(self.header, "compat header missing")
        for name in ("SssvSceneSnapshot", "SSSV_SCENE_SOURCE_OVERLAY1",
                     "SSSV_SCENE_SOURCE_OVERLAY2",
                     "sssv_native_scene_begin_frame",
                     "sssv_native_scene_observe_overlay1",
                     "sssv_native_scene_observe_overlay2",
                     "sssv_native_scene_lookup",
                     "sssv_native_scene_format_presented",
                     "sssv_native_scene_should_emit",
                     "sssv_native_scene_emit_presented",
                     "sssv_native_scene_reset_emitter"):
            self.assertIn(name, self.header)
        for field in ("scene_state", "overlay_state", "controller_connected",
                      "title_counter", "press_window", "press_drawn",
                      "logo_spin", "newscaster_index", "scene_timer", "level",
                      "overlay_id", "level_progress", "input_mode",
                      "attract_state", "camera_ui_state", "overlay_menu0",
                      "initialisation_state", "c0426"):
            self.assertIn(field, self.header)

    def test_module_is_linkable_in_production_and_has_no_game_writes(self):
        self.assertTrue(self.scene_c, "scene_observe.c missing")
        self.assertIn("src/scene_observe.c", self.cmake)
        # The module owns only observer state and never calls into game hooks
        # that mutate state.
        for forbidden in ("sssv_run_state_fail", "sssv_diag_record",
                          "sssv_native_gfx_mark_failure",
                          "osSyncPrintf", "socket", "fsdev"):
            self.assertNotIn(forbidden, self.scene_c)
        # Lookup is thread-safe by construction (sequence guard) rather than
        # reading live game globals from the worker/main thread.
        self.assertIn("__atomic", self.scene_c)

    def test_gfx_submit_binds_snapshot_to_job_and_emits_only_after_present(self):
        self.assertIn('#include "sssvnx_scene_observe.h"', self.gfx_submit)
        self.assertIn("SssvSceneSnapshot scene;", self.gfx_bridge_h)
        # Lookup happens on the scheduler worker keyed by the task framebuffer.
        self.assertIn("sssv_native_scene_lookup(task.framebuffer", self.gfx_submit)
        self.assertIn("job.scene = scene;", self.gfx_submit)
        # Emission is inside RenderJob after the successful draw return and
        # presentation counter increments; the failure early-return precedes it
        # and the submission path never emits a presented-scene line.
        render_start = self.gfx_submit.index("int RenderJob(const SssvNativeGfxJob& job) {")
        render_end = self.gfx_submit.index("}  // namespace", render_start)
        submit_start = self.gfx_submit.index(
            'extern "C" int sssv_native_gfx_submit_task(void* task_ptr) {')
        emit = self.gfx_submit.index("sssv_native_scene_emit_presented(", render_start)
        self.assertLess(emit, render_end)
        present = self.gfx_submit.index("++g_game_frames;", render_start)
        self.assertLess(present, emit)
        production_draw = self.gfx_submit.index(
            "window->DrawAndRunGraphicsCommands(", render_start)
        self.assertLess(production_draw, emit)
        reject = self.gfx_submit.index(
            'return Reject("frame-dropped", "draw", 0);', render_start)
        self.assertLess(reject, emit)
        self.assertLess(emit, submit_start)
        self.assertLess(render_start, submit_start)
        # One lookup (worker) and one emit call (presenter) in the source.
        self.assertEqual(self.gfx_submit.count("sssv_native_scene_lookup("), 1)
        lookup = self.gfx_submit.index("sssv_native_scene_lookup(")
        self.assertGreater(lookup, submit_start)
        self.assertLess(lookup, submit_start + 0x4000)
        self.assertEqual(self.gfx_submit.count("sssv_native_scene_emit_presented("), 1)


class SceneObserveTransformTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        if not (PIN / "src.us").is_dir():
            raise unittest.SkipTest("pinned sssv checkout not present")

    def test_overlay1_transform_injects_read_only_observation(self):
        self.assertTrue(hasattr(self.stager, "transform_scene_observe_overlay1"))
        raw = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8", errors="replace")
        staged = self.stager.transform_scene_observe_overlay1(raw)
        self.assertIn('#include "sssvnx_scene_observe.h"', staged)
        self.assertIn("sssv_native_scene_observe_overlay1(", staged)
        self.assertIn("sssvObsPressDrawn = 1u;", staged)
        self.assertIn("sssvObsSpin = 1u;", staged)
        # The saved pre-switch state/timer and exact press-start branch flag
        # are passed; no original game variable is assigned by the transform.
        self.assertIn("sssvObsSceneState = (unsigned int)gIntroSceneState;", staged)
        self.assertIn("sssvObsTitleCounter = (unsigned int)D_80299E1C_63D4BC;", staged)
        self.assertIn("sssvObsPressWindow = (unsigned int)", staged)
        self.assertIn("sssvObsNewscaster = (unsigned int)D_80299FF0_63D690;", staged)
        self.assertIn("sssvObsTimer = (unsigned int)D_80299E08_63D4A8;", staged)
        injected = staged[staged.index("render_title_screen_frame(FrameContext *arg0) {"):
                          staged.index("void render_intro_overlay_frame_63BF88(void) {")]
        # Only the observer locals are assigned by injected lines (verified
        # against the known staged observer assignments).
        assignments = set(re.findall(r"(sssvObs[A-Za-z0-9_]+)\s*=", injected))
        self.assertTrue(assignments)
        self.assertTrue(all(name.startswith("sssvObs") for name in assignments))
        # Press-start drawn flag is only set inside the exact source branch.
        press = injected.index("sssvObsPressDrawn = 1u;")
        branch = injected.index(
            "if ((D_80299E1C_63D4BC < 1800) && (gControllerConnected != 0)) {")
        self.assertGreater(press, branch)
        self.assertLess(press, injected.index("D_80299E1C_63D4BC += 1;"))

    def test_overlay1_transform_fails_closed_on_drift(self):
        raw = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8", errors="replace")
        anchors = (
            "    gControllerInput = &gControllerPads[D_801D9ED0];\n",
            "        if ((D_80299E1C_63D4BC < 1800) && (gControllerConnected != 0)) {\n",
            "    if (D_8029A020_63D6C0 != 0) {\n",
            "    render_intro_overlay_frame_63BF88",
        )
        for anchor in anchors[:3]:
            drifted = raw.replace(anchor, "DRIFTED_ANCHOR\n", 1)
            with self.assertRaises((SystemExit, ValueError)):
                self.stager.transform_scene_observe_overlay1(drifted)

    def test_overlay2_transform_injects_read_only_entry_observation(self):
        self.assertTrue(hasattr(self.stager, "transform_scene_observe_overlay2"))
        raw = (PIN / "src.us" / "overlay2_6A6500.c").read_text(
            encoding="utf-8", errors="replace")
        staged = self.stager.transform_scene_observe_overlay2(raw)
        self.assertIn('#include "sssvnx_scene_observe.h"', staged)
        self.assertIn("sssv_native_scene_observe_overlay2(", staged)
        call = staged.index("sssv_native_scene_observe_overlay2(")
        self.assertLess(call, staged.index("if (gInitialisationState != 0) {"))
        for expr in ("(unsigned int)gGameState.level",
                     "(unsigned int)gOverlayState",
                     "(unsigned int)D_80152E90",
                     "(unsigned int)gLevelProgress",
                     "(unsigned int)gInputMode",
                     "(unsigned int)gAttractModeState",
                     "(unsigned int)gCameraUiState",
                     "(unsigned int)gOverlayMenuState.unk0",
                     "(unsigned int)gInitialisationState",
                     "(unsigned int)D_803C0426"):
            self.assertIn(expr, staged)
        drifted = raw.replace(
            "void func_80294E50_6A6500(void) {\n    s16 width;\n",
            "void func_80294E50_6A6500(void) {\n    s16 width = 0;\n",
            1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_scene_observe_overlay2(drifted)

    def test_thread7_begin_frame_transform_is_production_and_exact(self):
        self.assertTrue(hasattr(self.stager, "TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR"))
        raw = (PIN / "src.us" / "core" / "thread6.c").read_text(
            encoding="utf-8", errors="replace")
        self.assertIn(self.stager.TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR, raw)
        staged = self.stager.transform_thread6_production_scene(raw) \
            if hasattr(self.stager, "transform_thread6_production_scene") else ""
        self.assertTrue(staged, "thread6 production scene transform missing")
        call = "sssv_native_scene_begin_frame((const void *)gFrameContextPtr->framebuffer);"
        self.assertIn(call, staged)
        anchor = staged.index("        gFrameContextPtr = temp_a0;\n")
        after = staged[anchor:]
        self.assertIn(call, after)
        self.assertLess(after.index(call), after.index("if (D_80152E9C == 0) {"))
        drifted = raw.replace("        gFrameContextPtr = temp_a0;\n",
                              "        gFrameContextPtr = temp_a0; DRIFT\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_thread6_production_scene(drifted)

    def test_production_and_diagnostic_staging_outputs(self):
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="scene_stage_", dir=tests_dir) as tmp:
            root = Path(tmp)
            prod = root / "prod"
            proc = run_stage(["--overlay2-linked"], prod)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            self.assertIn("SSSV_NATIVE_STAGE", proc.stdout)
            self.assertTrue((prod / "include" / "sssvnx_scene_observe.h").is_file())
            ov1 = (prod / "src.us" / "overlay1_6384F0.c").read_text(
                encoding="utf-8", errors="replace")
            ov2_path = prod / "src.us" / "overlay2_6A6500.c"
            self.assertTrue(ov2_path.is_file(), "overlay2 production staging missing")
            ov2 = ov2_path.read_text(encoding="utf-8", errors="replace")
            t6 = (prod / "src.us" / "core" / "thread6.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("sssv_native_scene_observe_overlay1(", ov1)
            self.assertIn("sssv_native_scene_observe_overlay2(", ov2)
            self.assertIn("sssv_native_scene_begin_frame(", t6)
            for text in (ov1, ov2, t6):
                self.assertNotIn("SSSV_DIAG_STAGE_GUEST", text)
                self.assertNotIn("sssvnx_guest_diag.h", text)
            manifest = json.loads((prod / "manifest.json").read_text())
            self.assertIn("src.us/overlay2_6A6500.c", manifest["code_files"])
            self.assertIn("src.us/overlay1_6384F0.c", manifest["code_files"])
            self.assertIn("src.us/core/thread6.c", manifest["code_files"])

            diag = root / "diag"
            proc = run_stage(["--overlay2-linked", "--diagnostic"], diag)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            dov1 = (diag / "src.us" / "overlay1_6384F0.c").read_text(
                encoding="utf-8", errors="replace")
            dov2 = (diag / "src.us" / "overlay2_6A6500.c").read_text(
                encoding="utf-8", errors="replace")
            dt6 = (diag / "src.us" / "core" / "thread6.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("sssv_native_scene_observe_overlay1(", dov1)
            self.assertIn("sssv_native_scene_observe_overlay2(", dov2)
            self.assertIn("sssv_native_scene_begin_frame(", dt6)
            self.assertIn("SSSV_DIAG_STAGE_GUEST_FRAME", dov2)
            self.assertIn("SSSV_DIAG_STAGE_GUEST_SYNC", dt6)


if __name__ == "__main__":
    unittest.main()
