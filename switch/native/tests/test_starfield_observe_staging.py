"""Staging and API contract tests for Session 53 starfield observation."""

from __future__ import annotations

import difflib
import importlib.util
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
HEADER = COMPAT / "sssvnx_scene_observe.h"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_starfield_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def assert_insertions_only(testcase, raw: str, staged: str) -> list[str]:
    raw_lines = raw.splitlines()
    staged_lines = staged.splitlines()
    inserted: list[str] = []
    matcher = difflib.SequenceMatcher(None, raw_lines, staged_lines,
                                      autojunk=False)
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        if tag == "equal":
            continue
        testcase.assertEqual(tag, "insert", f"changed source lines {i1}:{i2}")
        inserted.extend(staged_lines[j1:j2])
    return inserted


class StarfieldObserveContractTest(unittest.TestCase):
    def setUp(self):
        self.header = HEADER.read_text(encoding="utf-8")
        self.scene = (SRC / "scene_observe.c").read_text(encoding="utf-8")

    def test_header_exposes_starfield_diagnostics(self):
        self.assertIn("void sssv_native_scene_starfield_frame_begin(void);",
                      self.header)
        self.assertNotIn("sssv_native_scene_starfield_frame_begin(unsigned int",
                         self.header)
        for name in (
                "cam_mask_full0", "cam_bg_mode", "cam_area_index",
                "cam_area_mode_id", "cam_mode_id", "cam_table_mask0",
                "star_init_calls", "star_bg_mode", "star_dispatch",
                "star_producer", "star_candidates", "star_pass_depth",
                "star_pass_ndc", "star_pass_phi", "star_pass_rect",
                "star_pass_bounds", "star_emitted", "star_reject_depth",
                "star_reject_ndc", "star_reject_phi", "star_reject_rect",
                "star_reject_bounds", "sssv_native_scene_starfield_init",
                "sssv_native_scene_starfield_frame_begin",
                "sssv_native_scene_starfield_dispatch",
                "sssv_native_scene_starfield_producer",
                "sssv_native_scene_starfield_candidate",
                "sssv_native_scene_starfield_gate",
                "sssv_native_scene_starfield_emit",
                "sssv_native_scene_observe_starfield",
                "sssv_native_scene_format_starfield_presented",
                "SSSV_STARFIELD_PRESENTED_MAX_LINES",
                "SSSV_NATIVE_STAR_GATE_DEPTH"):
            self.assertIn(name, self.header)
        self.assertIn("starfield", self.scene)
        self.assertNotIn("gCameraVisibilityMask", self.scene)

    def test_module_keeps_observer_read_only(self):
        for forbidden in ("gCameraVisibilityMask[0] =", "D_803F2C6D =",
                          "D_803F2C6C =", "D_803D5590", "osSyncPrintf"):
            self.assertNotIn(forbidden, self.scene)


class StarfieldStageTransformTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        if not (PIN / "src.us").is_dir() or not (PIN / ".git").exists():
            raise unittest.SkipTest("pinned sssv checkout not present")
        cls.raw = (PIN / "src.us" / "sssv" / "starfield.c").read_text(
            encoding="utf-8", errors="replace")
        cls.raw_ov2 = (PIN / "src.us" / "overlay2_6A6500.c").read_text(
            encoding="utf-8", errors="replace")

    def test_starfield_transform_is_insertion_only_and_read_only(self):
        self.assertTrue(hasattr(self.stager, "transform_starfield_observe"))
        staged = self.stager.transform_starfield_observe(self.raw)
        self.assertIn('#include "sssvnx_scene_observe.h"', staged)
        for needle in (
                "sssv_native_scene_starfield_init();",
                "sssv_native_scene_starfield_dispatch((int)arg1);",
                "sssv_native_scene_starfield_producer();",
                "sssv_native_scene_starfield_candidate();",
                "sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, (unsigned int)(temp_f0 <= -3.0));",
                "sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, (unsigned int)(xl > 0.0));",
                "sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, (unsigned int)(phi_f2 > 0.0f));",
                "sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_RECT, (unsigned int)((xl < xh) && (yl < yh)));",
                "sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_BOUNDS, (unsigned int)((xl < (gScreenWidth * 4)) && (yl < 960.0f) && (xh > 0.0f) && (yh > 0.0f)));",
                "sssv_native_scene_starfield_emit();"):
            self.assertIn(needle, staged)
        inserted = [line.strip() for line in
                    assert_insertions_only(self, self.raw, staged) if line.strip()]
        for line in inserted:
            self.assertFalse(" = " in line or line.endswith("="), line)
            self.assertTrue(line.startswith(("#include", "sssv_native_scene_starfield_")), line)
        # The pinned raw source has no observer calls (negative control).
        self.assertNotIn("sssv_native_scene_starfield_", self.raw)

    def test_starfield_transform_fails_closed_on_drift_duplicate_and_retransform(self):
        anchors = (
            '#include "common.h"\n',
            "    D_803A05C0_7B1C70 = 1 - D_803A05C0_7B1C70;\n",
            "void func_802B3FAC_6C565C(void) {\n    s16 i;\n",
            "    s16 temp_s6;\n\n    gDPSetPrimDepth((*dl)++, 0, 0);\n",
            "    temp_f12 = arg1 / 65536.0;\n",
            "    if (temp_f0 <= -3.0) {\n",
            "        if (xl > 0.0) {\n",
            "            if (phi_f2 > 0.0f) {\n",
            "                if ((xl < xh) && (yl < yh)) {\n",
            "                    if ((xl < (gScreenWidth * 4)) && (yl < 960.0f) && (xh > 0.0f) && (yh > 0.0f)) {\n",
            "                        gSPScisTextureRectangle(\n",
        )
        for anchor in anchors:
            self.assertEqual(self.raw.count(anchor), 1, anchor)
            drifted = self.raw.replace(anchor, "DRIFTED_ANCHOR\n", 1)
            with self.assertRaises((SystemExit, ValueError), msg=anchor):
                self.stager.transform_starfield_observe(drifted)
        duplicate_anchor = (
            "void func_802B3FAC_6C565C(void) {\n    s16 i;\n")
        self.assertEqual(self.raw.count(duplicate_anchor), 1)
        duplicated = self.raw.replace(duplicate_anchor,
                                      duplicate_anchor * 2, 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_starfield_observe(duplicated)
        staged = self.stager.transform_starfield_observe(self.raw)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_starfield_observe(staged)

    def test_overlay2_transform_brackets_dispatcher_read_only(self):
        staged = self.stager.transform_scene_observe_overlay2(self.raw_ov2)
        begin = "sssv_native_scene_starfield_frame_begin();"
        dispatch = "        func_802B3EC0_6C5570(&gMainDL, ((gCameraVisibilityMask[0] & 0xC0) >> 6), D_803F2C3C, D_803F2C40, gAnimalState.animals[gCurrentAnimalIndex].animal->position.xPos.h, gAnimalState.animals[gCurrentAnimalIndex].animal->position.zPos.h);\n"
        self.assertEqual(self.raw_ov2.count(dispatch), 1)
        self.assertIn(begin, staged)
        self.assertIn(dispatch, staged)
        self.assertIn("sssv_native_scene_observe_starfield(", staged)
        self.assertLess(staged.index(begin), staged.index(dispatch))
        self.assertGreater(staged.index("sssv_native_scene_observe_starfield("),
                           staged.index(dispatch))
        inserted = [line.strip() for line in
                    assert_insertions_only(self, self.raw_ov2, staged) if line.strip()]
        self.assertTrue(any(line.startswith("extern u8 D_803F2C6D;") for line in inserted))
        self.assertTrue(any(line.startswith("extern struct074 D_803A7114_7B87C4[128];")
                            for line in inserted))
        self.assertIn("(unsigned int)((D_803F2C6D < 128u) ? D_803A7114_7B87C4[D_803F2C6D].unk4 : 0u));",
                      staged)
        # Only observer locals are assigned by inserted lines.
        for line in inserted:
            match = re.match(r"([A-Za-z_][A-Za-z0-9_]*)\s*=", line)
            if match:
                self.assertTrue(match.group(1).startswith("sssvObs"), line)
        drifted = self.raw_ov2.replace(dispatch, "DRIFTED_DISPATCH\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_scene_observe_overlay2(drifted)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_scene_observe_overlay2(staged)

    def test_stage_includes_starfield_observer_in_prod_and_diag(self):
        stage_parent = REPO / "out" / "native" / "tests"
        stage_parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="starfield_stage_",
                                         dir=stage_parent) as tmp:
            for diag in (False, True):
                root = Path(tmp) / ("diag" if diag else "prod")
                args = [sys.executable, str(TOOLS / "stage_game_sources.py"),
                        "--sssv", str(PIN), "--stage", str(root),
                        "--pin", PIN_COMMIT, "--repo", str(REPO),
                        "--overlay2-linked"]
                if diag:
                    args.append("--diagnostic")
                proc = subprocess.run(args, stdout=subprocess.PIPE,
                                      stderr=subprocess.STDOUT, text=True,
                                      timeout=300)
                self.assertEqual(proc.returncode, 0, proc.stdout)
                staged = (root / "src.us" / "sssv" / "starfield.c").read_text(
                    encoding="utf-8")
                self.assertIn("sssv_native_scene_starfield_candidate();", staged)
                self.assertNotIn("SSSV_DIAG_STAGE_GUEST", staged)
                self.assertNotIn("sssvnx_guest_diag.h", staged)
                manifest = json.loads((root / "manifest.json").read_text(
                    encoding="utf-8"))
                self.assertIn("src.us/sssv/starfield.c", manifest["code_files"])


if __name__ == "__main__":
    unittest.main()
