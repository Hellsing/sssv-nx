"""Staging/contract regressions for the S47-V04 sheep wool morph.

Pinned src.us/sssv/animals/sheep.c func_803622DC_77398C reads and writes
coordinates from the big-endian gfxanim segment through host-native `short`
fields, then the production G_VTX translator byte-swaps the target again.
The staged copy must decode the template coordinates from big-endian bytes,
encode the target coordinates back to big-endian bytes, keep the original
tick guard, arithmetic and normal bytes, and leave sheep.h untouched next to
the staged source. These tests pin the exact fail-closed transform, stager
wiring, manifest/CMake source selection and the unchanged BE-pool contract.
No ROM data or console is used.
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
from unittest import mock

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PINS = REPO / "switch" / "native" / "pins.cmake"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
GAME_GLUE = REPO / "switch" / "native" / "src" / "game_glue.cpp"


def _pin_commit() -> str:
    match = re.search(r'set\(SSSVNX_SSSV_PIN "([0-9a-f]{40})"',
                      PINS.read_text(encoding="utf-8"))
    if match is None:
        raise RuntimeError("SSSVNX_SSSV_PIN missing from pins.cmake")
    return match.group(1)


PIN_COMMIT = _pin_commit()

OLD_MORPH = (
    "void func_803622DC_77398C(void) {\n"
    "    s16 temp_s0;\n"
    "    s16 temp_s1;\n"
    "    s16 temp_s2;\n"
    "    s16 temp_f6;\n"
    "\n"
    "    s16 i;\n"
    "\n"
    "    Vtx *vtx1;\n"
    "    Vtx *vtx2;\n"
    "\n"
    "    s16 new_var2;\n"
    "\n"
    "    static u16 D_803F2EF0;\n"
    "\n"
    "    if (D_803F2EF0 != gGameplayTick) {\n"
    "        D_803F2EF0 = gGameplayTick;\n"
    "\n"
    "        vtx1 = (Vtx*)(D_801D9EC4 + SEGMENT_OFFSET(D_04002F28_CA958));\n"
    "        vtx2 = (Vtx*)(D_801D9EC4 + SEGMENT_OFFSET(D_040029D0_CA400));\n"
    "\n"
    "        for (i = 0; i < 52; i++) {\n"
    "            u8 temp_a3 = (vtx1[i].n.ob[0] << 1) & 0xFF;\n"
    "\n"
    "            vtx2[i].n.ob[0] = vtx1[i].n.ob[0] + ((vtx1[i].n.ob[0] * (SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7)) >> 0xC);\n"
    "            vtx2[i].n.ob[1] = vtx1[i].n.ob[1] + ((vtx1[i].n.ob[1] * (SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7)) >> 0xC);\n"
    "            vtx2[i].n.ob[2] = vtx1[i].n.ob[2] + ((vtx1[i].n.ob[2] * (SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7)) >> 0xC);\n"
    "\n"
    "            temp_s0 = vtx1[i].n.n[0];\n"
    "            temp_s1 = vtx1[i].n.n[1];\n"
    "            temp_s2 = vtx1[i].n.n[2];\n"
    "\n"
    "            temp_s0 += ((SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7) >> 2);\n"
    "            temp_s1 += ((COS((temp_a3 << 3) + (D_803D5540 << 3)) >> 7) >> 2);\n"
    "            temp_s2 -= ((SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7) >> 2);\n"
    "\n"
    "            temp_f6 = sqrtf(SQ(temp_s0) + SQ(temp_s1) + SQ(temp_s2));\n"
    "\n"
    "            temp_s0 = (temp_s0 * 0x7F)  / temp_f6;\n"
    "            temp_s1 = (temp_s1 * 0x7F)  / temp_f6;\n"
    "            temp_s2 = (temp_s2 * 0x7F)  / temp_f6;\n"
    "\n"
    "            vtx2[i].n.n[0] = temp_s0;\n"
    "            vtx2[i].n.n[1] = temp_s1;\n"
    "            vtx2[i].n.n[2] = temp_s2;\n"
    "        }\n"
    "    }\n"
    "}\n"
)

HELPER_NAMES = (
    "sssvnx_sheep_be16_load",
    "sssvnx_sheep_be16_store",
    "sssvnx_sheep_phase",
)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_sheep_morph_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class SheepMorphStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        sheep = PIN / "src.us" / "sssv" / "animals" / "sheep.c"
        cls.pinned_text = (sheep.read_text(encoding="utf-8", errors="replace")
                           if sheep.is_file() else None)
        cls.sheep_h = PIN / "src.us" / "sssv" / "animals" / "sheep.h"
        cls.pinned_header = (cls.sheep_h.read_bytes()
                             if cls.sheep_h.is_file() else None)

    def test_transform_rewrites_only_the_morph_and_preserves_semantics(self):
        self.assertTrue(hasattr(self.stager, "transform_sheep_morph_big_endian"))
        blob = "/* header */\n\n" + OLD_MORPH + "\n/* tail */\n"
        staged = self.stager.transform_sheep_morph_big_endian(blob)
        self.assertEqual(
            staged,
            "/* header */\n\n" +
            self.stager.SHEEP_MORPH_TRANSFORMED + "\n/* tail */\n")
        self.assertEqual(
            staged.count("static s16 sssvnx_sheep_be16_load("), 1)
        self.assertEqual(
            staged.count("static void sssvnx_sheep_be16_store("), 1)
        self.assertEqual(
            staged.count("static s16 sssvnx_sheep_phase("), 1)
        for helper in HELPER_NAMES:
            self.assertIn(helper + "(", staged)
        self.assertIn(
            "const u16 raw = (u16)(((u16)p[0] << 8) | (u16)p[1]);",
            staged)
        self.assertIn("return (raw & 0x8000u) ? (s16)((s32)raw - 0x10000) : (s16)raw;", staged)
        self.assertIn("const u16 raw = (u16)((u32)value & 0xFFFFu);", staged)
        self.assertIn("p[0] = (u8)(raw >> 8);", staged)
        self.assertIn("p[1] = (u8)(raw & 0xFF);", staged)
        self.assertIn(
            "const u16 raw = (u16)(((u32)temp_a3 << 3) +", staged)
        self.assertIn("((u32)(u16)phase_timer << 3));", staged)
        self.assertNotIn("vtx1[i].n.ob[", staged)
        self.assertNotIn("vtx2[i].n.ob[", staged)
        self.assertIn("sssvnx_sheep_be16_load(src + 0)", staged)
        self.assertIn("sssvnx_sheep_be16_load(src + 2)", staged)
        self.assertIn("sssvnx_sheep_be16_load(src + 4)", staged)
        self.assertIn("sssvnx_sheep_be16_store(dst + 0,", staged)
        self.assertIn("sssvnx_sheep_be16_store(dst + 2,", staged)
        self.assertIn("sssvnx_sheep_be16_store(dst + 4,", staged)
        self.assertIn("SIN(phase)", staged)
        self.assertIn("COS(phase)", staged)
        self.assertIn("if (D_803F2EF0 != gGameplayTick)", staged)
        self.assertIn("D_803F2EF0 = gGameplayTick;", staged)
        self.assertIn("SEGMENT_OFFSET(D_04002F28_CA958)", staged)
        self.assertIn("SEGMENT_OFFSET(D_040029D0_CA400)", staged)
        self.assertIn("for (i = 0; i < 52; i++)", staged)
        self.assertIn("temp_s0 = vtx1[i].n.n[0];", staged)
        self.assertIn("temp_s1 = vtx1[i].n.n[1];", staged)
        self.assertIn("temp_s2 = vtx1[i].n.n[2];", staged)
        self.assertIn("temp_s0 += ((SIN(phase) >> 7) >> 2);", staged)
        self.assertIn("temp_s1 += ((COS(phase) >> 7) >> 2);", staged)
        self.assertIn("temp_s2 -= ((SIN(phase) >> 7) >> 2);", staged)
        self.assertIn(
            "temp_f6 = sqrtf(SQ(temp_s0) + SQ(temp_s1) + SQ(temp_s2));", staged)
        self.assertIn("temp_s0 = (temp_s0 * 0x7F)  / temp_f6;", staged)
        self.assertIn("vtx2[i].n.n[0] = temp_s0;", staged)
        self.assertIn("vtx2[i].n.n[1] = temp_s1;", staged)
        self.assertIn("vtx2[i].n.n[2] = temp_s2;", staged)
        # Re-applying to already transformed text fails closed.
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_sheep_morph_big_endian(staged)

    def test_transform_fails_closed_on_missing_duplicate_drift_and_partial(self):
        self.assertTrue(hasattr(self.stager, "transform_sheep_morph_big_endian"))
        transform = self.stager.transform_sheep_morph_big_endian
        good = "prefix\n" + OLD_MORPH + "suffix\n"
        drifted_cases = {
            "missing_function": "prefix\nsuffix\n",
            "duplicate_function": good + "\n" + OLD_MORPH,
            "already_transformed_no_old": transform(good),
            "drift_bound": good.replace("i < 52", "i < 53", 1),
            "drift_shift": good.replace(">> 0xC", ">> 0xD", 1),
            "drift_whitespace": good.replace(
                "    s16 new_var2;\n", "    s16 new_var2; \n", 1),
            "drift_comment": good.replace(
                "            u8 temp_a3", "            // drift\n            u8 temp_a3", 1),
            "extra_raw_write": good + "\nvoid extra(void) { vtx2[i].n.ob[0] = 0; }\n",
            "extra_template_read": good + "\nvoid extra(void) { return vtx1[i].n.ob[0]; }\n",
            "helper_without_old": (
                "static s16 sssvnx_sheep_be16_load(const u8 *p) { return 0; }\n"
            ),
        }
        for name, bad in drifted_cases.items():
            with self.subTest(case=name):
                with self.assertRaises((SystemExit, ValueError)):
                    transform(bad)
        # Exercise the post-replacement partial-transformation guard by
        # simulating a transformed body with one helper call missing.
        partial = self.stager.SHEEP_MORPH_TRANSFORMED.replace(
            "sssvnx_sheep_be16_store(dst + 0,",
            "sssvnx_sheep_be16_other(dst + 0,", 1)
        with mock.patch.object(self.stager, "SHEEP_MORPH_TRANSFORMED",
                               partial):
            with self.assertRaises((SystemExit, ValueError)):
                transform(good)

    def test_pinned_function_matches_anchor_once(self):
        if self.pinned_text is None:
            self.skipTest("pinned sssv checkout not present")
        self.assertEqual(self.pinned_text.count(OLD_MORPH), 1)
        self.assertEqual(
            self.pinned_text.count("void func_803622DC_77398C(void) {"), 1)
        self.assertEqual(self.pinned_text.count("vtx2[i].n.ob["), 3)
        self.assertEqual(self.pinned_text.count("vtx1[i].n.ob["), 7)
        self.assertNotIn("sssvnx_sheep_be16_load(", self.pinned_text)
        staged = self.stager.transform_sheep_morph_big_endian(self.pinned_text)
        self.assertNotIn("vtx2[i].n.ob[", staged)
        self.assertNotIn("vtx1[i].n.ob[", staged)
        self.assertEqual(staged.count("void func_803622DC_77398C(void) {"), 1)

    def test_stager_wiring_manifest_and_cmake_gate(self):
        self.assertIn("def transform_sheep_morph_big_endian(", self.stager_text)
        self.assertRegex(
            self.stager_text,
            r'stage_transformed\("sssv/animals/sheep\.c",\s*'
            r'transform_sheep_morph_big_endian\)')
        self.assertIn('"src.us/sssv/animals/sheep.c"', self.stager_text)
        self.assertIn(
            '"sheep_header": "src.us/sssv/animals/sheep.h",',
            self.stager_text)
        self.assertRegex(
            self.stager_text,
            r'sheep_header_src = os\.path\.join\(\s*args\.sssv, "src\.us", '
            r'"sssv", "animals", "sheep\.h"\)')
        self.assertRegex(
            self.stager_text,
            r'sheep_header_dst = os\.path\.join\(\s*code_dir, "sssv", '
            r'"animals", "sheep\.h"\)')

        cmake = CMAKE.read_text(encoding="utf-8", errors="replace")
        start = cmake.index(
            "if(SSSVNX_STAGE_GAME_SOURCES AND SSSVNX_NATIVE_LINK_GAME)")
        diag = cmake.index(
            "if(SSSVNX_NATIVE_DIAGNOSTIC AND SSSVNX_NATIVE_OVERLAY2_LINKED)",
            start)
        production_list = cmake[start:diag]
        self.assertIn("sssv/animals/sheep.c", production_list)
        self.assertIn("sssv/animals/sheep.h", production_list)
        self.assertIn("staged patched source missing", production_list)
        self.assertIn("staged sibling sheep.h missing", production_list)

        glue = GAME_GLUE.read_text(encoding="utf-8", errors="replace")
        calls = re.findall(
            r"^\s+sssvnx_gfx_register_be_range\(", glue, re.MULTILINE)
        self.assertEqual(len(calls), 3)
        for line in (
                "sssvnx_gfx_register_be_range(gfxdlist, sizeof(gfxdlist));",
                "sssvnx_gfx_register_be_range(gfxanim, sizeof(gfxanim));",
                "sssvnx_gfx_register_be_range(gfxspecific, sizeof(gfxspecific));"):
            self.assertIn(line, glue)

    def test_stage_cli_produces_sheep_and_sibling_header_in_all_profiles(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned sssv checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="sheep_morph_stage_", dir=tests_dir) as tmp:
            root = Path(tmp)
            profiles = (
                ([], "default"),
                (["--overlay2-linked"], "prod"),
                (["--overlay2-linked", "--diagnostic"], "diag"),
            )
            for extra, name in profiles:
                stage = root / name
                proc = subprocess.run(
                    [sys.executable, str(TOOLS / "stage_game_sources.py"),
                     "--sssv", str(PIN), "--stage", str(stage),
                     "--pin", PIN_COMMIT, "--repo", str(REPO)] + extra,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    text=True, encoding="utf-8", errors="replace", timeout=240)
                self.assertEqual(proc.returncode, 0, proc.stdout)
                staged_sheep = stage / "src.us" / "sssv" / "animals" / "sheep.c"
                staged_header = stage / "src.us" / "sssv" / "animals" / "sheep.h"
                self.assertTrue(staged_sheep.is_file(), name)
                self.assertTrue(staged_header.is_file(), name)
                text = staged_sheep.read_text(encoding="utf-8", errors="replace")
                self.assertIn("sssvnx_sheep_be16_load(", text)
                self.assertNotIn("vtx2[i].n.ob[", text)
                self.assertNotIn("vtx1[i].n.ob[", text)
                self.assertNotIn("sssv_native_diag", text)
                self.assertNotIn("SSSV_DIAG_STAGE_GUEST", text)
                self.assertIsNotNone(self.pinned_header, "pinned sheep.h missing")
                self.assertEqual(staged_header.read_bytes(),
                                 self.pinned_header, name)
                manifest = json.loads((stage / "manifest.json").read_text())
                self.assertEqual(
                    manifest["code_files"].count("src.us/sssv/animals/sheep.c"),
                    1, name)
                self.assertEqual(
                    manifest.get("sheep_header"),
                    "src.us/sssv/animals/sheep.h", name)


if __name__ == "__main__":
    unittest.main()
