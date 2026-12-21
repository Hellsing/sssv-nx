"""Synthetic/drift tests for the little-endian Pos staging transform.

No ROM or console data is used. The full-pin stage test runs only when the
pinned mkst/sssv checkout is present.
"""

from __future__ import annotations

import importlib.util
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
ABI = REPO / "switch" / "native" / "src" / "abi_game_contract.c"
OLD_POS = (
    "typedef union {\n"
    "    s16 h;\n"
    "    s32 w;\n"
    "} Pos;"
)
NEW_POS = (
    "typedef union {\n"
    "    struct { u16 fraction; s16 h; };\n"
    "    s32 w;\n"
    "} Pos;"
)
FIXTURE_HEADER = (
    "typedef union {\n"
    "    s16 h;\n"
    "    s32 w;\n"
    "} Pos;\n\n"
    "typedef struct {\n"
    "    Pos xPos;\n"
    "    Pos zPos;\n"
    "    Pos yPos;\n"
    "} Position;\n"
)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_pos_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class PosStagingTransform(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        structs = PIN / "include" / "structs.h"
        cls.pinned_structs = (structs.read_text(encoding="utf-8")
                              if structs.is_file() else None)

    def test_transform_exact_layout_and_lvalues(self):
        text = FIXTURE_HEADER
        if self.pinned_structs is not None:
            self.assertEqual(self.pinned_structs.count(OLD_POS), 1)
        staged = self.stager.transform_pos_little_endian(text)
        self.assertIn(NEW_POS, staged)
        self.assertNotIn("    s16 h;\n    s32 w;\n} Pos;", staged)
        self.assertEqual(staged.count("} Pos;"), 1)
        self.assertLess(staged.index("u16 fraction;"),
                        staged.index("s16 h;"))
        # Both member lvalues remain accessible through the union.
        self.assertIn("    s32 w;\n} Pos;", staged)

    def test_already_transformed_or_missing_fails_closed(self):
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(
                FIXTURE_HEADER.replace(OLD_POS, "/* Pos removed */", 1))
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(NEW_POS + "\n")
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(FIXTURE_HEADER + "\n" + NEW_POS + "\n")

    def test_duplicate_definition_fails_closed(self):
        duplicated = FIXTURE_HEADER + "\n" + OLD_POS + "\n"
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(duplicated)
        variant = FIXTURE_HEADER.replace(OLD_POS, OLD_POS + "\n\n" + OLD_POS, 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(variant)

    def test_member_order_and_spacing_drift_fails_closed(self):
        swapped = FIXTURE_HEADER.replace(
            "    s16 h;\n    s32 w;\n} Pos;",
            "    s32 w;\n    s16 h;\n} Pos;", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(swapped)
        spaced = FIXTURE_HEADER.replace(
            "    s16 h;\n    s32 w;\n} Pos;",
            "    s16 h;\n\n    s32 w;\n} Pos;", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_pos_little_endian(spaced)

    def test_abi_contract_and_stager_wiring(self):
        abi = ABI.read_text(encoding="utf-8")
        for needle in (
                "sizeof(Pos) == 4",
                "_Alignof(Pos) == 4",
                "offsetof(Pos, w) == 0",
                "offsetof(Pos, h) == 2",
                "sizeof(Position) == 12",
                "__ORDER_LITTLE_ENDIAN__",
                "staged Pos layout requires a little-endian target"):
            self.assertIn(needle, abi)
        cmake = CMAKE.read_text(encoding="utf-8")
        game = cmake.index("add_library(sssvnx_game STATIC")
        game_end = cmake.index("\n)", game)
        self.assertIn("src/abi_game_contract.c", cmake[game:game_end])
        compat = cmake.index("add_library(sssvnx_libultra_compat STATIC")
        compat_end = cmake.index("\n)", compat)
        self.assertIn("src/abi_game_contract.c", cmake[compat:compat_end])
        self.assertIn("${SSSVNX_GAME_STAGE_DIR}/include", cmake)
        # Staged include precedes pinned include in the game target list.
        includes = cmake[cmake.index("set(SSSVNX_GAME_INCLUDES"):]
        includes = includes[:includes.index(")")]
        self.assertLess(
            includes.index('"${SSSVNX_GAME_STAGE_DIR}/include"'),
            includes.index('"${SSSVNX_SSSV_SRC}/include"'))
        # Compat target uses -idirafter with staged include before pin include.
        compat_opts = cmake[cmake.index(
            "target_compile_options(sssvnx_libultra_compat"):]
        self.assertLess(
            compat_opts.index("-idirafter ${SSSVNX_GAME_STAGE_DIR}/include"),
            compat_opts.index("-idirafter ${SSSVNX_SSSV_SRC}/include"))
        stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        self.assertIn("def transform_pos_little_endian(", stager_text)
        self.assertIn('transform_pos_little_endian(structs)', stager_text)

    def test_stage_on_pinned_tree_has_fixed_pos(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="pos_stage_", dir=tests_dir) as tmp:
            stage = Path(tmp) / "stage"
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "stage_game_sources.py"),
                 "--sssv", str(PIN), "--stage", str(stage),
                 "--pin", PIN_COMMIT, "--repo", str(REPO)],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, encoding="utf-8", errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stdout)
            staged = (stage / "include" / "structs.h").read_text(
                encoding="utf-8")
            self.assertEqual(staged.count(NEW_POS), 1)
            self.assertNotIn(OLD_POS, staged)
            self.assertEqual(staged.count("} Pos;"), 1)
            manifest = (stage / "manifest.json").read_text(encoding="utf-8")
            self.assertIn("include_files", manifest)
            self.assertTrue((stage / "src.us" / "sssv" / "objects.c").is_file())


if __name__ == "__main__":
    unittest.main()
