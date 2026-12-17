"""Staging/contract regressions for the intro news-image cache invalidation.

The original overlay1 broadcast decompresses four different 320x240/320x256
images into the same mutable buffer D_80302E88 + 0x3A000 and draws them
through chunked TEXRECT tiles and Sprite2D subimages. The title logo later
overwrites 0x50000 inside that same range, so it shares the cache-coherence
contract. On the native route the Fast3D texture cache keys source memory by
address and metadata only, so the staged producer must emit a selective range
invalidation after each UnpackRNC() into that buffer. These tests pin the
fail-closed staging anchors
and the compat macro encoding; the SDK cache behavior is covered by the
libultraship-nx host regression.
"""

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

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
COMPAT = REPO / "switch" / "native" / "compat"
PIN = REPO.parent / "sssv-native" / "sssv"
PINS = REPO / "switch" / "native" / "pins.cmake"


def _pin_commit() -> str:
    match = re.search(r'set\(SSSVNX_SSSV_PIN "([0-9a-f]{40})"',
                      PINS.read_text(encoding="utf-8"))
    if match is None:
        raise RuntimeError("SSSVNX_SSSV_PIN missing from pins.cmake")
    return match.group(1)


PIN_COMMIT = _pin_commit()

ANCHORS = (
    "    UnpackRNC((RNC_fileptr)img_intro_newsflash_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x3A000);\n",
    "    UnpackRNC(&img_intro_heroes_for_hire_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x3A000); // heroes_for_hire image\n",
    "    UnpackRNC(&img_intro_space_station_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x3A000); // space_station img\n",
    "    UnpackRNC(&img_intro_professor_cheese_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x3A000); // professor_cheese\n",
    "    UnpackRNC(&img_intro_president_frank_bloke_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x3A000); // president_frank_bloke\n",
    # The title logo is unpacked later into 0x50000, inside the same mutable
    # range [0x3A000, 0x62000); earlier broadcast image keys at those offsets
    # must be evicted before the logo is drawn.
    "    UnpackRNC(&img_sssv_logo_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x50000); // sssv_logo\n",
)
INVALIDATE = (
    "    sssvnx_gfx_invalidate_tex_cache_range(gMainDL++, "
    "(const void *)(D_80302E88 + 0x3A000), 0x28000u);\n"
)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_news_cache_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class NewsCacheStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.raw = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8", errors="replace") if (PIN / "src.us").is_dir() else ""
        cls.compat = (COMPAT / "sssvnx_gbi_compat.h").read_text(encoding="utf-8")

    def test_compat_header_encodes_range_command_backward_compatibly(self):
        self.assertIn("sssvnx_gfx_invalidate_tex_cache_range", self.compat)
        self.assertIn("#define SSSVNX_GFX_INVALTEXCACHE_OPCODE 0x34u", self.compat)
        self.assertIn("& 0x00FFFFFFu", self.compat)
        self.assertIn("SSSVNX_GFX_ADDR(addr)", self.compat)
        # The pre-existing exact/clear encoding is G_INVALTEXCACHE (0x34)
        # with zero low bits; the range form carries length in bits 0..23.
        self.assertIn(
            "_SHIFTL(SSSVNX_GFX_INVALTEXCACHE_OPCODE, 24, 8)", self.compat)

    def test_transform_inserts_only_after_exact_unpack_anchors(self):
        if not self.raw:
            self.skipTest("pinned sssv checkout not present")
        self.assertTrue(
            hasattr(self.stager, "transform_intro_news_image_cache_invalidation"))
        staged = self.stager.transform_intro_news_image_cache_invalidation(self.raw)
        for anchor in ANCHORS:
            self.assertEqual(self.raw.count(anchor), 1, anchor)
            self.assertEqual(staged.count(anchor + INVALIDATE), 1, anchor)
        self.assertEqual(staged.count(INVALIDATE), len(ANCHORS))
        # Insertion-only: every original line remains verbatim and unchanged.
        raw_lines = self.raw.splitlines()
        staged_lines = staged.splitlines()
        matcher = difflib.SequenceMatcher(None, raw_lines, staged_lines, autojunk=False)
        inserted = []
        for tag, i1, i2, j1, j2 in matcher.get_opcodes():
            if tag == "equal":
                continue
            self.assertEqual(tag, "insert", (tag, i1, i2, j1, j2))
            inserted.extend(staged_lines[j1:j2])
        self.assertEqual(
            [line.strip() for line in inserted if line.strip()],
            ["sssvnx_gfx_invalidate_tex_cache_range(gMainDL++, "
             "(const void *)(D_80302E88 + 0x3A000), 0x28000u);"] * len(ANCHORS))
        # Re-applying to already transformed text fails closed.
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_intro_news_image_cache_invalidation(staged)

    def test_transform_fails_closed_on_drift(self):
        if not self.raw:
            self.skipTest("pinned sssv checkout not present")
        for anchor in ANCHORS:
            missing = self.raw.replace(anchor, "", 1)
            with self.assertRaises((SystemExit, ValueError), msg="missing " + anchor):
                self.stager.transform_intro_news_image_cache_invalidation(missing)
            duplicate = self.raw + anchor
            with self.assertRaises((SystemExit, ValueError), msg="duplicate " + anchor):
                self.stager.transform_intro_news_image_cache_invalidation(duplicate)
            if "0x3A000" in anchor:
                mutated = anchor.replace("0x3A000", "0x3A004")
            else:
                mutated = anchor.replace("0x50000", "0x50004")
            self.assertNotEqual(mutated, anchor)
            changed = self.raw.replace(anchor, mutated, 1)
            with self.assertRaises((SystemExit, ValueError), msg="changed " + anchor):
                self.stager.transform_intro_news_image_cache_invalidation(changed)

    def test_pipeline_wires_transform_and_stages_both_profiles(self):
        source = (TOOLS / "stage_game_sources.py").read_text(encoding="utf-8")
        self.assertIn("transform_intro_news_image_cache_invalidation", source)
        self.assertRegex(
            source,
            r'patch_staged_text\("overlay1_6384F0\.c",\s*'
            r'transform_intro_news_image_cache_invalidation\)')
        if not self.raw:
            self.skipTest("pinned sssv checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="news_cache_stage_", dir=tests_dir) as tmp:
            root = Path(tmp)
            for extra, name in ((["--overlay2-linked"], "prod"),
                                (["--overlay2-linked", "--diagnostic"], "diag")):
                stage = root / name
                proc = subprocess.run(
                    [sys.executable, str(TOOLS / "stage_game_sources.py"),
                     "--sssv", str(PIN), "--stage", str(stage),
                     "--pin", PIN_COMMIT, "--repo", str(REPO)] + extra,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    text=True, encoding="utf-8", errors="replace")
                self.assertEqual(proc.returncode, 0, proc.stdout)
                staged = (stage / "src.us" / "overlay1_6384F0.c").read_text(
                    encoding="utf-8", errors="replace")
                self.assertEqual(staged.count(INVALIDATE), len(ANCHORS), name)
                manifest = json.loads((stage / "manifest.json").read_text())
                self.assertIn("src.us/overlay1_6384F0.c", manifest["code_files"])


if __name__ == "__main__":
    unittest.main()
