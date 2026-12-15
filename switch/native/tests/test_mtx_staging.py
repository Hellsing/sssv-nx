"""Synthetic/drift tests for the little-endian FracIntHelper staging transform.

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

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = "1ed404c386dba09450502b96b631643e343b09e3"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
ABI = REPO / "switch" / "native" / "src" / "abi_game_contract.c"
OLD_MTX = (
    "typedef struct {\n"
    "    union {\n"
    "        struct {\n"
    "            s32 unk0;\n"
    "            s32 unk4;\n"
    "        } w;\n"
    "        struct {\n"
    "            u16 unk0;\n"
    "            u16 unk2;\n"
    "            u16 unk4;\n"
    "            u16 unk6;\n"
    "        } h;\n"
    "    }; // unnamed\n"
    "} FracIntHelper;"
)
NEW_MTX = (
    "typedef struct {\n"
    "    union {\n"
    "        struct {\n"
    "            s32 unk0;\n"
    "            s32 unk4;\n"
    "        } w;\n"
    "        struct {\n"
    "            u16 unk2;\n"
    "            u16 unk0;\n"
    "            u16 unk6;\n"
    "            u16 unk4;\n"
    "        } h;\n"
    "    }; // unnamed\n"
    "} FracIntHelper;"
)
FIXTURE_HEADER = (
    OLD_MTX
    + "\n\ntypedef struct {\n    s16 h;\n    s32 w;\n} Pos;\n"
)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_mtx_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class MtxStagingTransform(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        structs = PIN / "include" / "structs.h"
        cls.pinned_structs = (structs.read_text(encoding="utf-8")
                              if structs.is_file() else None)

    def test_transform_exact_layout_and_word_offsets(self):
        text = FIXTURE_HEADER
        if self.pinned_structs is not None:
            self.assertEqual(self.pinned_structs.count(OLD_MTX), 1)
            self.assertEqual(self.pinned_structs.count(NEW_MTX), 0)
        staged = self.stager.transform_fracint_little_endian(text)
        self.assertIn(NEW_MTX, staged)
        self.assertNotIn(OLD_MTX, staged)
        self.assertEqual(staged.count("} FracIntHelper;"), 1)
        h_block = staged[staged.index("        struct {\n            u16 unk2;"):
                         staged.index("        } h;")]
        order = [name for name in ("unk0", "unk2", "unk4", "unk6")
                 if ("            u16 %s;\n" % name) in h_block]
        self.assertEqual(order, ["unk0", "unk2", "unk4", "unk6"])
        self.assertLess(h_block.index("            u16 unk2;"),
                        h_block.index("            u16 unk0;"))
        self.assertLess(h_block.index("            u16 unk6;"),
                        h_block.index("            u16 unk4;"))
        self.assertIn("            s32 unk0;\n            s32 unk4;", staged)
        # The Pos transform is independent and still available.
        self.assertIn("typedef union {\n    struct { u16 fraction; s16 h; };\n"
                      "    s32 w;\n} Pos;",
                      self.stager.transform_pos_little_endian(staged))

    def test_already_transformed_or_missing_fails_closed(self):
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(
                FIXTURE_HEADER.replace(OLD_MTX, "/* FracIntHelper removed */", 1))
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(NEW_MTX + "\n")

    def test_duplicate_definition_and_mixed_layout_fail_closed(self):
        duplicated = FIXTURE_HEADER + "\n" + OLD_MTX + "\n"
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(duplicated)
        variant = FIXTURE_HEADER.replace(OLD_MTX, OLD_MTX + "\n\n" + OLD_MTX, 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(variant)
        mixed = FIXTURE_HEADER.replace(OLD_MTX, OLD_MTX + "\n\n" + NEW_MTX, 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(mixed)

    def test_member_order_and_spacing_drift_fails_closed(self):
        swapped = FIXTURE_HEADER.replace(
            "            s32 unk0;\n            s32 unk4;\n",
            "            s32 unk4;\n            s32 unk0;\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(swapped)
        spaced = FIXTURE_HEADER.replace(
            "            u16 unk0;\n            u16 unk2;\n",
            "            u16 unk0;\n\n            u16 unk2;\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(spaced)
        reordered = FIXTURE_HEADER.replace(
            "            u16 unk0;\n            u16 unk2;\n"
            "            u16 unk4;\n            u16 unk6;\n",
            "            u16 unk0;\n            u16 unk4;\n"
            "            u16 unk2;\n            u16 unk6;\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_fracint_little_endian(reordered)

    def test_abi_contract_and_stager_wiring(self):
        abi = ABI.read_text(encoding="utf-8")
        for needle in (
                "sizeof(FracIntHelper) == 8",
                "_Alignof(FracIntHelper) == 4",
                "offsetof(FracIntHelper, w.unk0) == 0",
                "offsetof(FracIntHelper, w.unk4) == 4",
                "offsetof(FracIntHelper, h.unk0) == 2",
                "offsetof(FracIntHelper, h.unk2) == 0",
                "offsetof(FracIntHelper, h.unk4) == 6",
                "offsetof(FracIntHelper, h.unk6) == 4"):
            self.assertIn(needle, abi)
        cmake = CMAKE.read_text(encoding="utf-8")
        game = cmake.index("add_library(sssvnx_game STATIC")
        game_end = cmake.index("\n)", game)
        self.assertIn("src/abi_game_contract.c", cmake[game:game_end])
        compat = cmake.index("add_library(sssvnx_libultra_compat STATIC")
        compat_end = cmake.index("\n)", compat)
        self.assertIn("src/abi_game_contract.c", cmake[compat:compat_end])
        stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        self.assertIn("def transform_fracint_little_endian(", stager_text)
        self.assertIn("transform_fracint_little_endian(structs)", stager_text)

    def test_stage_on_pinned_tree_has_fixed_fracint_and_pos(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="mtx_stage_", dir=tests_dir) as tmp:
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
            self.assertEqual(staged.count(NEW_MTX), 1)
            self.assertNotIn(OLD_MTX, staged)
            self.assertEqual(staged.count("} FracIntHelper;"), 1)
            self.assertIn("typedef union {\n    struct { u16 fraction; s16 h; };\n"
                          "    s32 w;\n} Pos;", staged)
            self.assertTrue((stage / "include" / "2.0I" / "PR" / "gbi.h").is_file())


if __name__ == "__main__":
    unittest.main()
