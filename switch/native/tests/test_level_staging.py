"""Synthetic/drift tests for the bounded level-loader staging transforms.

These tests do not embed ROM bytes. Pinned source files are read only to verify
the exact-match transforms fail closed if the pinned text drifts.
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


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_level_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class LevelStagingTransforms(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.loader_src = PIN / "src.us" / "overlay2_72C680.c"
        cls.rnc_src = PIN / "src.us" / "core" / "rnc.c"
        cls.gfx_src = PIN / "src.us" / "buffers" / "gfxspecific.c"
        if not cls.loader_src.is_file() or not cls.rnc_src.is_file():
            raise unittest.SkipTest("pinned checkout not present")

    def test_loader_transform_bounded_markers_and_drift(self):
        text = self.loader_src.read_text(encoding="utf-8")
        staged = self.stager.transform_level_loader(text)
        self.assertIn("int load_level_texture_data(s16 bank, s16 level)", staged)
        self.assertIn("void load_level_data(s16 level)", staged)
        self.assertIn("int load_level_data_sections(void)", staged)
        self.assertIn("sssv_native_decode_level_dat", staged)
        self.assertIn("sssv_native_unpack_rnc_bounded", staged)
        self.assertIn("SSSV_LEVEL_EXTRACT_OR_FAIL", staged)
        for token in ("SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_BYTES",
                      "SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_BYTES",
                      "SSSVNX_LEVEL_TEXTURE_BIOME_IA16_BYTES",
                      "SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_BYTES",
                      "SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_BYTES",
                      "SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_OFFSET",
                      "SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_OFFSET",
                      "SSSVNX_LEVEL_TEXTURE_BIOME_IA16_OFFSET",
                      "SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_OFFSET",
                      "SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_OFFSET"):
            self.assertIn(token, staged)
        self.assertIn("cob-command-ref", staged)
        self.assertIn("cmd-index", staged)
        self.assertIn("joi-ref", staged)
        self.assertIn("cha-ref", staged)
        self.assertNotIn("120000u", staged)
        self.assertNotIn("20u * 0xAB8u", staged)
        self.assertNotIn("copy_or_extract(", staged)
        self.assertNotIn("get_uncompressed_size(", staged)
        self.assertNotIn("get_compressed_size(", staged)
        self.assertNotIn("UnpackRNC(", staged)
        with self.assertRaises(SystemExit):
            self.stager.transform_level_loader(
                text.replace("case 12: /* .dat: first 0xA0 bytes of LevelConfig */",
                             "case 12: /* drifted */", 1))

    def test_rnc_transform_bounds_and_legacy_preserved(self):
        text = self.rnc_src.read_text(encoding="utf-8")
        staged = self.stager.transform_rnc_bounded(text)
        self.assertIn('#include "sssvnx_level.h"', staged)
        self.assertIn("int sssv_native_unpack_rnc_bounded(", staged)
        self.assertIn("WORD UnpackRNC(RNC_fileptr FilePtr, BYTE *OutputBuffer)", staged)
        self.assertIn("SssvRncDecodeMethod1", staged)
        self.assertEqual(
            staged.count("WORD UnpackRNC(RNC_fileptr FilePtr, BYTE *OutputBuffer)"), 1)
        self.assertEqual(staged.count("int sssv_native_unpack_rnc_bounded("), 1)
        with self.assertRaises((ValueError, SystemExit)):
            self.stager.transform_rnc_bounded("#include <stdio.h>\n")

    def test_gfxspecific_transform_and_drift(self):
        text = self.gfx_src.read_text(encoding="utf-8")
        staged = self.stager.transform_gfxspecific_buffer(text)
        self.assertIn("u8 gfxspecific[0x9C40];", staged)
        self.assertNotIn("u8 gfxspecific[16000];", staged)
        self.assertIn("u8 D_800B49A0[8000];", staged)
        self.assertIn("u8 D_800B68E0[16000];", staged)
        with self.assertRaises(SystemExit):
            self.stager.transform_gfxspecific_buffer("u8 gfxspecific[1234];\n")

    def test_cmake_and_stager_wiring(self):
        cmake = CMAKE.read_text(encoding="utf-8")
        for needle in ("buffers/gfxspecific.c", "core/rnc.c", "overlay2_72C680.c",
                       "src/level_compat.c", "src/text_compat.c"):
            self.assertIn(needle, cmake)
        stager_text = (TOOLS / "stage_game_sources.py").read_text(encoding="utf-8")
        self.assertIn('"sssvnx_level.h"', stager_text)
        self.assertIn('stage_transformed("buffers/gfxspecific.c", transform_gfxspecific_buffer)', stager_text)
        self.assertIn('stage_transformed("core/rnc.c", transform_rnc_bounded)', stager_text)
        self.assertIn('stage_transformed("overlay2_72C680.c", transform_level_loader)', stager_text)
        self.assertIn('int load_level_texture_data(s16 bank, s16 level);', stager_text)
        self.assertIn('void load_level_data(s16 level);', stager_text)
        self.assertIn('"src.us/buffers/gfxspecific.c"', stager_text)
        self.assertIn('"src.us/core/rnc.c"', stager_text)
        self.assertIn('"src.us/overlay2_72C680.c"', stager_text)
        abi = (REPO / "switch" / "native" / "src" / "abi_game_contract.c").read_text()
        self.assertIn("sizeof(LevelConfig) == 0x148", abi)
        self.assertIn("offsetof(LevelConfig, sourceFovY) == 0x40", abi)
        self.assertIn("offsetof(LevelConfig, textureBank) == 0x52", abi)
        self.assertIn("sizeof(CmdWrapper) == 0xA", abi)

    def test_stage_on_pinned_tree_contains_bounded_boundary(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="level_stage_", dir=tests_dir) as tmp:
            stage = Path(tmp) / "stage"
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "stage_game_sources.py"),
                 "--sssv", str(PIN), "--stage", str(stage),
                 "--pin", PIN_COMMIT, "--repo", str(REPO)],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, encoding="utf-8", errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stdout)
            loader = (stage / "src.us" / "overlay2_72C680.c").read_text()
            rnc = (stage / "src.us" / "core" / "rnc.c").read_text()
            gfx = (stage / "src.us" / "buffers" / "gfxspecific.c").read_text()
            funcs_h = (stage / "include" / "functions.h").read_text()
            funcs_us = (stage / "include" / "functions.us.h").read_text()
            manifest = (stage / "manifest.json").read_text()
            self.assertIn("sssv_native_decode_level_commands", loader)
            self.assertNotIn("UnpackRNC(", loader)
            self.assertIn("sssv_native_unpack_rnc_bounded", rnc)
            self.assertIn("u8 gfxspecific[0x9C40];", gfx)
            self.assertIn("void load_level_data(s16 level);", funcs_h)
            self.assertIn("int  load_level_data_sections(void);", funcs_h)
            self.assertIn("int load_level_texture_data(s16 bank, s16 level);", funcs_us)
            self.assertNotIn("get_uncompressed_size", funcs_h)
            self.assertNotIn("copy_or_extract", funcs_h)
            self.assertTrue((stage / "include" / "sssvnx_level.h").is_file())
            self.assertIn("src.us/buffers/gfxspecific.c", manifest)
            self.assertIn("src.us/core/rnc.c", manifest)
            self.assertIn("src.us/overlay2_72C680.c", manifest)


if __name__ == "__main__":
    unittest.main()
