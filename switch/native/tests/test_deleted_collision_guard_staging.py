"""Tests for the staged deleted-entity collision-grid guard.

The pinned US 1.0 ssv/collision.c only enables the 0x7FFF sentinel check
under #ifdef BUGFIX (the 1.1 EU fix). Native staging enables that guard
unconditionally so a deleted entity's collisionGridCells[0] cannot index
gCollisionGridHeads[32767]. These tests pin the exact transform, fail-closed
drift handling and staging wiring. No ROM or console data is used.
"""

from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"

OLD_GUARD = (
    "    tmp = arg0->collisionGridCells[0];\n"
    "\n"
    "#ifdef BUGFIX\n"
    "    // This check only present in 1.1 (EU) - prevents lockup during DMA intro.\n"
    "    if (arg0->collisionGridCells[0] == 0x7FFF) {\n"
    "        return 0;\n"
    "    }\n"
    "#endif\n"
)
NEW_GUARD = (
    "    tmp = arg0->collisionGridCells[0];\n"
    "\n"
    "    /* sssv-nx N08 deleted-entity collision-cell guard: the pinned US 1.0\n"
    "       source omits the 1.1 (EU) guard; remove_collision_list leaves\n"
    "       0x7FFF in cell 0, which must not index the 40-entry grid. */\n"
    "    if (arg0->collisionGridCells[0] == 0x7FFF) {\n"
    "        return 0;\n"
    "    }\n"
)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_collision_guard_test",
        TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class CollisionGuardStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        collision = PIN / "src.us" / "sssv" / "collision.c"
        cls.pinned_text = (collision.read_text(encoding="utf-8",
                                               errors="replace")
                           if collision.is_file() else None)

    def test_transform_exact_and_idempotence_rejected(self):
        blob = "header\n" + OLD_GUARD + "footer\n"
        staged = self.stager.transform_collision_deleted_entity_guard(blob)
        self.assertEqual(staged, "header\n" + NEW_GUARD + "footer\n")
        self.assertNotIn("#ifdef BUGFIX", staged)
        self.assertIn("collisionGridCells[0] == 0x7FFF", staged)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_collision_deleted_entity_guard(staged)
        if self.pinned_text is not None:
            self.assertEqual(self.pinned_text.count(OLD_GUARD), 1)
            self.assertEqual(self.pinned_text.count(NEW_GUARD), 0)

    def test_transform_fails_closed_on_anchor_drift(self):
        bad_inputs = [
            "no anchor here\n",
            OLD_GUARD + "\n" + OLD_GUARD,
            OLD_GUARD.replace("    if (arg0->collisionGridCells[0] == 0x7FFF) {\n",
                              "    if (arg0->collisionGridCells[0]==0x7FFF) {\n"),
            OLD_GUARD.replace("#ifdef BUGFIX\n", "#ifdef BUGFIX // drift\n"),
            NEW_GUARD + "\n" + OLD_GUARD,
        ]
        for bad in bad_inputs:
            with self.subTest(bad=bad[:80]):
                with self.assertRaises((SystemExit, ValueError)):
                    self.stager.transform_collision_deleted_entity_guard(bad)

    def test_stager_wiring(self):
        self.assertIn("def transform_collision_deleted_entity_guard(",
                      self.stager_text)
        self.assertIn(
            'stage_transformed("sssv/collision.c",\n'
            '                      transform_collision_deleted_entity_guard)',
            self.stager_text)
        self.assertIn(
            'patch_staged_text("sssv/collision.c", transform_collision_diag)',
            self.stager_text)
        self.assertIn('"src.us/sssv/collision.c"', self.stager_text)

    def test_cmake_requires_the_staged_guarded_collision_source(self):
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8", errors="replace")
        start = cmake.index(
            "if(SSSVNX_STAGE_GAME_SOURCES AND SSSVNX_NATIVE_LINK_GAME)")
        diag = cmake.index(
            "if(SSSVNX_NATIVE_DIAGNOSTIC AND SSSVNX_NATIVE_OVERLAY2_LINKED)",
            start)
        production_list = cmake[start:diag]
        self.assertIn("sssv/collision.c", production_list)
        self.assertIn("staged patched source missing", production_list)


if __name__ == "__main__":
    unittest.main()
