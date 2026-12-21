"""Staging/contract tests for the optional-enhancements game hooks.

Pins the exact fail-closed overlay1 title/startup input-policy transform and
the visibility.c detail-threshold transform, verifies that the original safe
transition guards, EEPROM handling, visibility cutoffs and AVOID_UB/BUGFIX
policy stay intact, and checks fresh production staging output. No ROM data or
console is used.
"""
from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_mods_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class ModsStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")
        overlay = PIN / "src.us" / "overlay1_6384F0.c"
        vis = PIN / "src.us" / "sssv" / "visibility.c"
        cls.raw_overlay = (overlay.read_text(encoding="utf-8", errors="replace")
                           if overlay.is_file() else None)
        cls.raw_vis = (vis.read_text(encoding="utf-8", errors="replace")
                       if vis.is_file() else None)

    def test_overlay1_policy_transform_guards_and_fail_closed(self):
        self.assertTrue(hasattr(self.stager, "transform_mods_intro_input"))
        if self.raw_overlay is None:
            self.skipTest("pinned overlay1 not present")
        scene = self.stager.transform_scene_observe_overlay1(self.raw_overlay)
        staged = self.stager.transform_mods_intro_input(scene)
        self.assertIn('#include "sssvnx_mods.h"', staged)
        self.assertIn("sssv_native_mods_intro_input(", staged)
        self.assertEqual(staged.count("sssv_native_mods_intro_input("), 1)
        self.assertEqual(staged.count("gControllerInput->button &"), 0)
        self.assertEqual(staged.count("sssvIntroButtons"), 6)
        # Exact guard routing: title start, hold guard, startup start, and the
        # fresh-save branch bypass check.
        for snippet in (
            "    if ((sssvIntroButtons & START_BUTTON) &&\n",
            "        if (((sssvIntroButtons & START_BUTTON) == 0) &&\n"
            "            ((sssvIntroButtons & A_BUTTON) == 0)) {\n",
            "    if (sssvIntroButtons & START_BUTTON) {\n",
            "&& (sssvIntroSkipBypass == 0u)) {\n",
        ):
            self.assertIn(snippet, staged)
        # Original transitions, fades, audio shutdown, readiness, attract and
        # observer hooks are preserved verbatim.
        for kept in (
            "        play_sound_effect(0x8F, 0, 0x5000, 1.0f, 0);\n",
            "        start_sequence_volume_fade(0, 30.0f, 20.0f, 0);\n",
            "        func_8012A400();\n",
            "        gIntroSceneState = 10;\n",
            "        D_8029A00C_63D6AC = 32;\n",
            "        gAttractModeState = 0;\n",
            "        start_sfx_volume_fade(2.0f, 20.0f, 0);\n",
            "        start_sequence_volume_fade(0, 2.0f, 20.0f, 0);\n",
            "        D_8029A020_63D6C0 = 1;\n",
            "    sssv_native_scene_observe_overlay1(\n",
        ):
            self.assertIn(kept, staged)
        self.assertEqual(staged.count("gEepromGlobal.unk8 ="),
                         scene.count("gEepromGlobal.unk8 ="))
        self.assertEqual(staged.count("write_eeprom("),
                         scene.count("write_eeprom("))
        # Idempotent re-application fails closed.
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_mods_intro_input(staged)
        # Drift on each pinned anchor fails closed.
        drifts = (
            '    gControllerInput = &gControllerPads[D_801D9ED0];\n',
            "    if ((gControllerInput->button & START_BUTTON) &&\n"
            "        (gIntroSceneState == 3) &&\n",
            "        if (((gControllerInput->button & START_BUTTON) == 0) &&\n"
            "            ((gControllerInput->button & A_BUTTON) == 0)) {\n",
            "    if (gControllerInput->button & START_BUTTON) {\n",
            "                    if (((gIntroSceneState == 0) || (gIntroSceneState == 1) || (gIntroSceneState == 2) || (gIntroSceneState == 9)) && ((gEepromGlobal.unk8 & 1) == 1)) {\n",
        )
        for anchor in drifts:
            self.assertEqual(scene.count(anchor), 1, anchor)
            drifted = scene.replace(anchor, "DRIFTED_ANCHOR\n", 1)
            with self.assertRaises((SystemExit, ValueError), msg=anchor):
                self.stager.transform_mods_intro_input(drifted)

    def test_visibility_detail_transform_exact_and_fail_closed(self):
        self.assertTrue(hasattr(self.stager,
                                "transform_visibility_detail_distance"))
        if self.raw_vis is None:
            self.skipTest("pinned visibility.c not present")
        staged = self.stager.transform_visibility_detail_distance(self.raw_vis)
        self.assertIn('#include "sssvnx_mods.h"', staged)
        self.assertEqual(staged.count("sssv_native_mods_lod_threshold("), 2)
        self.assertIn(
            "if (fov < sssv_native_mods_lod_threshold(0x31000u, "
            "(uint32_t)gDisplayListContext->usedModelViewMtxs)) {", staged)
        self.assertIn(
            "if ((fov < sssv_native_mods_lod_threshold(49u * 4096u, "
            "(uint32_t)gDisplayListContext->usedModelViewMtxs))) {", staged)
        # Visibility cutoffs, matrix-free paths and collision/simulation keys
        # remain untouched.
        for kept in (
            "    if (fov > 1225 * 4096) {\n",
            "    if ((fov <= 4096) && (arg9 == 0)) {\n",
            "            if (fov < 0xE1000 && arg9 == 0) {\n",
            "    if ((fov > 1225 * 4096)) { // FTOFIX32(76.5625)\n",
            "            if (fov < 225 * 4096) {\n",
        ):
            self.assertIn(kept, staged)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_visibility_detail_distance(staged)
        for anchor in ("            if (fov < 0x31000) {\n",
                       "                if ((fov < 49 * 4096)) {\n",
                       '#include "common.h"\n'):
            self.assertEqual(self.raw_vis.count(anchor), 1, anchor)
            with self.assertRaises((SystemExit, ValueError), msg=anchor):
                self.stager.transform_visibility_detail_distance(
                    self.raw_vis.replace(anchor, "DRIFTED\n", 1))
        # Production memory-safety policy is unchanged and unconditional.
        defines = self.cmake[self.cmake.index("set(SSSVNX_GAME_DEFINES"):
                             self.cmake.index("set(SSSVNX_GAME_INCLUDES")]
        self.assertIn("AVOID_UB", defines)
        self.assertNotIn("BUGFIX", defines)

    def test_fresh_stage_output_contains_mods_hooks(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="mods_stage_",
                                         dir=tests_dir) as tmp:
            stage = Path(tmp) / "stage"
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "stage_game_sources.py"),
                 "--sssv", str(PIN), "--stage", str(stage),
                 "--pin", PIN_COMMIT, "--repo", str(REPO),
                 "--overlay2-linked", "--overlay2-groups", "particles"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                encoding="utf-8", errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stdout)
            self.assertTrue((stage / "include" / "sssvnx_mods.h").is_file())
            ov1 = (stage / "src.us" / "overlay1_6384F0.c").read_text(
                encoding="utf-8")
            vis = (stage / "src.us" / "sssv" / "visibility.c").read_text(
                encoding="utf-8")
            self.assertIn("sssv_native_mods_intro_input(", ov1)
            self.assertEqual(vis.count("sssv_native_mods_lod_threshold("), 2)
            manifest = json.loads(
                (stage / "manifest.json").read_text(encoding="utf-8"))
            self.assertIn("src.us/sssv/visibility.c", manifest["code_files"])
            self.assertIn("src.us/overlay1_6384F0.c", manifest["code_files"])


if __name__ == "__main__":
    unittest.main()
