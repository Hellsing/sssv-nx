"""Staging contracts for native 16:9 visibility and bounded original framing.

Exercises the pure source transforms against the pinned mkst/sssv checkout
(no ROM data) and fails closed on anchor drift or double application.
"""
from __future__ import annotations

import importlib.util
import re
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_widescreen_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class WidescreenStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.pin_commit = sssv_pin(REPO)
        cls.stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        cls.paths = {
            "visibility": PIN / "src.us" / "sssv" / "visibility.c",
            "billboards": PIN / "src.us" / "sssv" / "billboards.c",
            "starfield": PIN / "src.us" / "sssv" / "starfield.c",
            "overlay2": PIN / "src.us" / "overlay2_6A6500.c",
        }
        cls.raw = {}
        for key, path in cls.paths.items():
            if path.is_file():
                cls.raw[key] = path.read_text(encoding="utf-8",
                                              errors="replace")

    def require(self, key):
        if key not in self.raw:
            self.skipTest(f"pinned source {self.paths[key].name} not present")
        return self.raw[key]

    def test_visibility_transform_expands_only_horizontal_bounds(self):
        raw = self.require("visibility")
        base = self.stager.transform_visibility_detail_distance(raw)
        out = self.stager.transform_widescreen_visibility(base)
        self.assertIn('#include "sssvnx_widescreen.h"', out)
        self.assertEqual(out.count("sssv_native_widescreen_visible_x("), 3)
        vertical_guard = (
            "        if ((gScreenWidth * 4 < yl) && "
            "(gScreenWidth * 4 < temp_f162 - sp2C)) {\n")
        for needle in (
            "float sssvVisMinX;\n    float sssvVisMaxX;\n"
            "    sssv_native_widescreen_visible_x((int)gScreenWidth, "
            "&sssvVisMinX, &sssvVisMaxX);\n",
            # xl/yh are horizontal edges, xh is the vertical bottom edge.
            "if (xl < sssvVisMaxX && xh > 0.0f && yh > sssvVisMinX) {",
            "if ((sssvVisMaxX < xl) && (sssvVisMaxX < temp_f14 - sp2C)) {",
            "if (((sssvVisMaxX) > (width - temp_f0)) &&\n"
            "            ((height + temp_f0) > 0.0f) &&\n"
            "            ((width + temp_f0) > sssvVisMinX)) {",
            "if ((sp88 < sssvVisMinX) || (sssvVisMaxX < sp88)) {",
            vertical_guard,
        ):
            self.assertIn(needle, out)
        # Only horizontal acceptance changed; vertical/distance/LOD/return
        # policy and the detail-distance hook remain intact. The second
        # ground-projection guard remains the original vertical cutoff.
        for kept in (
            "&& xh > 0.0f && yh > sssvVisMinX) {",
            "if (fov < sssv_native_mods_lod_threshold(0x31000u, "
            "(uint32_t)gDisplayListContext->usedModelViewMtxs)) {",
            "((height + temp_f0) > 0.0f)",
            "return VISIBILITY_OUT_OF_BOUNDS_Y;",
            "return VISIBILITY_OUT_OF_BOUNDS_X;",
            "if (temp_f2_4 <= -3.0) {",
        ):
            self.assertIn(kept, out)
        self.assertEqual(out.count("gScreenWidth * 4"), 2)
        self.assertEqual(out.count(vertical_guard), 1)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_visibility(out)
        for anchor in (
            "        if (xl < gScreenWidth * 4 && xh > 0.0f && yh > 0.0f) {\n",
            "        if ((gScreenWidth * 4 < xl) && "
            "(gScreenWidth * 4 < temp_f14 - sp2C)) {\n",
            "        if ((sp88 < 0) || ((gScreenWidth * 4) < sp88)) {\n",
        ):
            self.assertEqual(base.count(anchor), 1, anchor)
            drifted = base.replace(anchor, "        if (DRIFTED) {\n", 1)
            with self.assertRaises((ValueError, SystemExit), msg=anchor):
                self.stager.transform_widescreen_visibility(drifted)
        drifted_vertical = base.replace(vertical_guard,
                                        "        if (DRIFTED) {\n", 1)
        self.assertNotEqual(drifted_vertical, base)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_visibility(drifted_vertical)

    def test_billboards_and_starfield_wide_rect_routes(self):
        raw_bill = self.require("billboards")
        bill = self.stager.transform_widescreen_billboards(raw_bill)
        self.assertIn('#include "sssvnx_widescreen.h"', bill)
        self.assertIn('#include "sssvnx_world_texrect.h"', bill)
        self.assertEqual(
            bill.count("sssv_native_widescreen_visible_2d_x((int)gScreenWidth, "
                       "&sssvWidescreenMinX, &sssvWidescreenMaxX);"), 4)
        self.assertEqual(
            bill.count("if ((xl < sssvWidescreenMaxX) && (yl < 960.0f) && "
                       "(xh > sssvWidescreenMinX) && (yh > 0.0f)) {"), 4)
        self.assertEqual(bill.count("sssvnx_world_texrect("), 4)
        self.assertEqual(bill.count("gSPScisTextureRectangle("), 0)
        self.assertIn("/* pkt  */ &(*dl),", bill)
        self.assertIn("/* tile */ G_TX_RENDERTILE,", bill)
        # Particle wrap width intentionally remains the original canvas width.
        self.assertIn("while ((gScreenWidth * 4) < sp78) {", bill)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_billboards(bill)
        old_bounds = ("if ((xl < (gScreenWidth * 4)) && (yl < 960.0f) && "
                      "(xh > 0.0f) && (yh > 0.0f)) {")
        drifted = raw_bill.replace(old_bounds, "if (DRIFTED) {", 1)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_billboards(drifted)

        raw_star = self.require("starfield")
        observed = self.stager.transform_starfield_observe(raw_star)
        star = self.stager.transform_widescreen_starfield(observed)
        self.assertIn('#include "sssvnx_widescreen.h"', star)
        self.assertIn('#include "sssvnx_world_texrect.h"', star)
        self.assertEqual(
            star.count("sssv_native_widescreen_visible_2d_x((int)gScreenWidth, "
                       "&sssvWidescreenMinX, &sssvWidescreenMaxX);"), 1)
        self.assertEqual(
            star.count("if ((xl < sssvWidescreenMaxX) && (yl < 960.0f) && "
                       "(xh > sssvWidescreenMinX) && (yh > 0.0f)) {"), 1)
        self.assertNotIn(
            "((xl < (gScreenWidth * 4)) && (yl < 960.0f) && "
            "(xh > 0.0f) && (yh > 0.0f))", star)
        self.assertEqual(star.count("sssvnx_world_texrect("), 1)
        self.assertEqual(star.count("gSPScisTextureRectangle("), 0)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_starfield(star)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_starfield(
                observed.replace(
                    "gSPScisTextureRectangle(\n",
                    "gSPTextureRectangle(\n", 1))

    def test_overlay2_bounded_framing_is_generic_not_scene_fill(self):
        raw = self.require("overlay2")
        out = self.stager.transform_widescreen_overlay2(raw)
        self.assertIn('#include "sssvnx_widescreen.h"', out)
        self.assertIn(
            "        gScreenWidth = sssv_widescreen_bounded_original_level("
            "(int)gGameState.level) ? 320 : D_803F2D50.screenWidth;\n", out)
        # No scene-specific fill, hard-coded level check, or color override is
        # introduced by the presentation transform.
        self.assertNotIn("level == 36", out)
        self.assertNotIn("gCameraVisibilityMask[0] == 0x80", out)
        self.assertEqual(out.count("sssv_widescreen_bounded_original_level("),
                         1)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_overlay2(out)
        drifted = raw.replace(
            "        gScreenWidth = D_803F2D50.screenWidth;\n",
            "        gScreenWidth = 320;\n", 1)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_widescreen_overlay2(drifted)

        # Composition with production scene observation keeps the observer
        # call and the original scene fields intact.
        observed = self.stager.transform_scene_observe_overlay2(raw)
        composed = self.stager.transform_widescreen_overlay2(observed)
        self.assertIn("sssv_native_scene_observe_overlay2(", composed)
        self.assertIn(
            "        gScreenWidth = sssv_widescreen_bounded_original_level("
            "(int)gGameState.level) ? 320 : D_803F2D50.screenWidth;\n",
            composed)

    def test_pin_and_widescreen_contract_constants(self):
        self.assertRegex(self.pin_commit, r"^[0-9a-f]{40}$")
        for needle in (
            "def transform_widescreen_visibility(text):",
            "def transform_widescreen_billboards(text):",
            "def transform_widescreen_starfield(text):",
            "def transform_widescreen_overlay2(text):",
            '"sssvnx_widescreen.h"',
            '"sssvnx_world_texrect.h"',
            'patch_staged_text("sssv/visibility.c", '
            "transform_widescreen_visibility)",
            'patch_staged_text("overlay2_6A6500.c", '
            "transform_widescreen_overlay2)",
        ):
            self.assertIn(needle, self.stager_text)
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")
        self.assertIn("overlay2_6AE5A0.c sssv/collision.c "
                      "sssv/animals/sheep.c\n            sssv/visibility.c)",
                      cmake)
        self.assertIn('"staged scene-observed overlay2_6A6500.c missing: "',
                      cmake)
        self.assertIn('"staged widescreen billboards.c missing: "', cmake)
        for forbidden in (
            "level == 36 &&",
            "gCameraVisibilityMask[0] == 0x80",
        ):
            self.assertNotIn(forbidden, self.stager_text)


if __name__ == "__main__":
    unittest.main()
