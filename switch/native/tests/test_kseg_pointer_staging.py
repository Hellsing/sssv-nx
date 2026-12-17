"""Staged-source proofs for N64 KSEG physical-address masks on host pointers.

The pinned game code masks a few generated display-list operands with
``& 0x1FFFFFFF`` (KSEG0/KSEG1 to physical on N64). On the 64-bit native target
that strips the high host bits and turns the operand into an unmapped low
address; the runtime tokenizer then interns that wrong value. Session 29
hardware evidence localized the overlay-2 stall to ``gSPLookAtX`` from
``sssv/hilites.c`` with the masked LookAt pointer. These transforms fail closed
on source drift and require the full host pointer at all three known sites.
"""

from __future__ import annotations

import importlib.util
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"


def load_tool(name: str, filename: str):
    spec = importlib.util.spec_from_file_location(name, TOOLS / filename)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class KsegPointerStagingTest(unittest.TestCase):
    def setUp(self):
        self.stage = load_tool("stage_game_sources_kseg", "stage_game_sources.py")

    def _read(self, relative: str) -> str:
        path = PIN / "src.us" / relative
        if not path.is_file():
            self.skipTest("pinned source not present: " + relative)
        return path.read_text(encoding="utf-8", errors="replace")

    def test_hilites_lookat_pointers_are_live_host_pointers(self):
        self.assertTrue(hasattr(self.stage, "transform_hilites_kseg_pointers"))
        src = self._read("sssv/hilites.c")
        out = self.stage.transform_hilites_kseg_pointers(src)
        self.assertNotIn("0x1FFFFFFF", out)
        self.assertIn(
            "gSPLookAtX(gOpaqueDL++, "
            "&gDisplayListContext->lookAts[gDisplayListContext->usedHilites].l[0]);",
            out,
        )
        self.assertIn(
            "gSPLookAtY(gOpaqueDL++, "
            "&gDisplayListContext->lookAts[gDisplayListContext->usedHilites].l[1]);",
            out,
        )
        self.assertEqual(out.count("gSPLookAtX("), 1)
        self.assertEqual(out.count("gSPLookAtY("), 1)
        self.assertIn("guLookAtHilite(", out)
        for drifted in (
            src.replace(
                "gSPLookAtX(gOpaqueDL++, (s32)&gDisplayListContext->lookAts"
                "[gDisplayListContext->usedHilites] & 0x1FFFFFFF);",
                "gSPLookAtX(gOpaqueDL++, (s32)&gDisplayListContext->lookAts"
                "[gDisplayListContext->usedHilites] & 0x0FFFFFFF);",
                1,
            ),
            src + "\n"
            "void dup(void) { gSPLookAtX(gOpaqueDL++, "
            "(s32)&gDisplayListContext->lookAts[0] & 0x1FFFFFFF); }\n",
        ):
            with self.subTest(drift=drifted[-60:]):
                with self.assertRaises((SystemExit, ValueError)):
                    self.stage.transform_hilites_kseg_pointers(drifted)

    def test_teleporters_vertex_pointer_mask_is_removed(self):
        self.assertTrue(hasattr(self.stage, "transform_teleporters_kseg_pointers"))
        src = self._read("sssv/teleporters.c")
        out = self.stage.transform_teleporters_kseg_pointers(src)
        self.assertNotIn("0x1FFFFFFF", out)
        self.assertIn(
            "gSPVertex((*dl)++, "
            "&gDisplayListContext->unk303F0[(i * 30) - (i * 6)], 30, 0);",
            out,
        )
        self.assertEqual(out.count("gSPVertex((*dl)++,"), 1)
        drifted = src.replace(
            "(s32)&gDisplayListContext->unk303F0[(i * 30) - (i * 6)] & 0x1FFFFFFF",
            "(s32)&gDisplayListContext->unk303F0[(i * 30) - (i * 6)]",
            1,
        )
        with self.assertRaises((SystemExit, ValueError)):
            self.stage.transform_teleporters_kseg_pointers(drifted)

    def test_tortoise_texture_image_pointer_mask_is_removed(self):
        self.assertTrue(hasattr(self.stage, "transform_tortoise_kseg_pointers"))
        src = self._read("sssv/animals/tortoise.c")
        out = self.stage.transform_tortoise_kseg_pointers(src)
        self.assertNotIn("0x1FFFFFFF", out)
        self.assertIn(
            "gDPSetTextureImage(gAuxDL++, G_IM_FMT_CI, G_IM_SIZ_16b, 1, "
            "img_D_01036C90_70560_ci8__png);",
            out,
        )
        # The second site already routes through K0_TO_PHYS (staged R4300.h
        # interns the full host pointer as a token) and must stay unchanged.
        self.assertIn(
            "gDPSetTextureImage(gAuxDL++, G_IM_FMT_CI, G_IM_SIZ_16b, 1, "
            "K0_TO_PHYS((img_D_01036C90_70560_ci8__png + 0x100)));",
            out,
        )
        self.assertEqual(out.count("img_D_01036C90_70560_ci8__png"), 2)
        drifted = src.replace(
            "(u32)img_D_01036C90_70560_ci8__png & 0x1FFFFFFF",
            "(u32)img_D_01036C90_70560_ci8__png",
            1,
        )
        with self.assertRaises((SystemExit, ValueError)):
            self.stage.transform_tortoise_kseg_pointers(drifted)

    def test_overlay2_billboard_texture_pointer_kseg_bias_is_removed(self):
        self.assertTrue(
            hasattr(self.stage, "transform_overlay2_6ae5a0_kseg_pointers"))
        src = self._read("overlay2_6AE5A0.c")
        old = (
            "                    gDPSetTextureImage(gLayer0DL++, G_IM_FMT_I, "
            "G_IM_SIZ_8b, 32, (void *) ((img_D_0103ECB0_78580_i8__png + "
            "(((loaded_texture_2 + (D_803D2E00 >> 1)) << 0xA) - 0xC000)) + "
            "0x80000000));"
        )
        new = (
            "                    gDPSetTextureImage(gLayer0DL++, G_IM_FMT_I, "
            "G_IM_SIZ_8b, 32, OS_PHYSICAL_TO_K0("
            "img_D_0103ECB0_78580_i8__png + (((loaded_texture_2 + "
            "(D_803D2E00 >> 1)) << 0xA) - 0xC000)));"
        )
        self.assertEqual(src.count(old), 1)
        out = self.stage.transform_overlay2_6ae5a0_kseg_pointers(src)
        self.assertIn(new, out)
        self.assertNotIn("0x80000000", out)
        self.assertNotEqual(out, src)
        # The neighboring OS_PHYSICAL_TO_K0 statements stay untouched (the
        # staged os.h override already makes that macro a host-pointer identity).
        self.assertIn(
            "OS_PHYSICAL_TO_K0(img_D_01040CB0_7A580_rgba16__png", out)
        self.assertIn(
            "OS_PHYSICAL_TO_K0(img_D_01029E10_636E0_i8__png", out)
        self.assertEqual(out.count("OS_PHYSICAL_TO_K0("), 3)
        drift_cases = {
            "changed_bias": src.replace("+ 0x80000000", "+ 0x40000000", 1),
            "dedented_anchor": src.replace(old, old[4:], 1),
            "duplicate_anchor": src + "\n" + old + "\n",
            "missing_anchor": src.replace(old, "", 1),
            "surviving_bias_elsewhere": src + "\n/* 0x80000000 */\n",
            "neighbor_macro_removed": src.replace(
                "OS_PHYSICAL_TO_K0(img_D_01029E10", "img_D_01029E10", 1),
        }
        for name, drifted in drift_cases.items():
            with self.subTest(drift=name):
                with self.assertRaises((SystemExit, ValueError)):
                    self.stage.transform_overlay2_6ae5a0_kseg_pointers(drifted)

    def test_cmake_requires_the_staged_kseg_pointer_fixes(self):
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8", errors="replace")
        match = re.search(
            r"foreach\(_sssvnx_rel IN ITEMS(?P<items>.*?)\)", cmake, re.S)
        self.assertIsNotNone(match)
        items = match.group("items") if match else ""
        for relative in ("sssv/hilites.c", "sssv/teleporters.c",
                         "sssv/animals/tortoise.c", "overlay2_6AE5A0.c"):
            self.assertIn(relative, items, relative)


if __name__ == "__main__":
    unittest.main()
