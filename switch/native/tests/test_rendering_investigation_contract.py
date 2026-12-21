"""Source contracts for the Session 64 rendering investigation.

These tests do not claim a hardware rendering fix for the blue-ground symptom.
They pin the proven asset-bank layout fix, the LookAt/light coefficient
recalculation boundary in the pinned SDK, and the ground-shadow path that was
inspected while preserving legitimate water/fog/shadow rendering.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
PIN = REPO.parent / "sssv-native" / "sssv"
SDK = REPO.parent / "sssv-native" / "libultraship-nx-fork"
STAGED = REPO / "out" / "native" / "staged" / "s63-pin"
GENERATOR = REPO / "switch" / "native" / "tools" / "gen_runtime_assets.py"


def function_body(text: str, signature: str) -> str:
    """Return the first real definition body after `signature`.

    `signature` ends with the opening parenthesis; earlier declarations with
    the same prefix are skipped by requiring `{` directly after the matching
    closing parenthesis.
    """
    start = 0
    while True:
        idx = text.find(signature, start)
        if idx < 0:
            raise AssertionError(f"function not found: {signature}")
        p = idx + len(signature) - 1  # at '('
        depth = 0
        end_params = -1
        for i in range(p, len(text)):
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
                if depth == 0:
                    end_params = i
                    break
        if end_params >= 0:
            j = end_params + 1
            while j < len(text) and text[j] in " \t\r\n":
                j += 1
            if j < len(text) and text[j] == "{":
                brace = j
                depth = 0
                for i in range(brace, len(text)):
                    if text[i] == "{":
                        depth += 1
                    elif text[i] == "}":
                        depth -= 1
                        if depth == 0:
                            return text[brace:i + 1]
                raise AssertionError(f"unterminated function: {signature}")
        start = idx + 1


class RenderingInvestigationContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.generator = GENERATOR.read_text(encoding="utf-8")
        cls.overlay2 = ((STAGED / "src.us" / "overlay2_6AE5A0.c").read_text(
            encoding="utf-8") if (STAGED / "src.us" / "overlay2_6AE5A0.c").is_file()
            else None)

    def test_asset_bank_layout_fix_is_contiguous_and_generic(self):
        self.assertIn("def plan_image_banks", self.generator)
        self.assertIn("def validate_image_banks", self.generator)
        self.assertIn('".globl {sym}\\\\n"', self.generator)
        self.assertIn('".set {sym}, {bank_name} + 0x{member["offset"]:X}\\\\n"',
                      self.generator)
        self.assertIn('"image_banks"', self.generator)
        assets = STAGED / "assets" / "sssvnx_game_assets.c"
        if not assets.is_file():
            self.skipTest("staged generated assets not present")
        text = assets.read_text(encoding="utf-8")
        bank = text[text.index("unsigned char sssvnx_image_bank_0018"):
                    text.index("unsigned char sssvnx_image_bank_0019")]
        expected = {
            "img_D_0102C810_660E0_i8__png": 0x2A40,
            "img_D_0102F010_688E0_rgba16__png": 0x5240,
            "img_gold_rgba16__png": 0x5A40,
            "img_bronze_rgba16__png": 0x6240,
            "img_silver_rgba16__png": 0x6A40,
            "img_D_01031010_6A8E0_rgba16__png": 0x7240,
        }
        for symbol, offset in expected.items():
            self.assertIn(f".set {symbol}, sssvnx_image_bank_0018 + 0x{offset:X}",
                          bank)
        self.assertIn("unsigned char sssvnx_image_bank_0018[0x9240];", text)

    def test_lookat_light_recalculation_needs_matrix_or_lightcount(self):
        if not (SDK / "src" / "fast" / "interpreter.cpp").is_file():
            self.skipTest("pinned SDK checkout not present")
        source = (SDK / "src" / "fast" / "interpreter.cpp").read_text(
            encoding="utf-8")
        movemem = function_body(source, "void Interpreter::GfxSpMovememF3d(")
        lookatx = movemem[movemem.index("case F3DEX_G_MV_LOOKATX"):
                          movemem.index("case F3DEX_G_MV_L0")]
        lights = movemem[movemem.index("case F3DEX_G_MV_L0"):
                         movemem.rindex("}")]
        self.assertIn("memcpy(mRsp->lookat + 0", lookatx)
        self.assertIn("memcpy(mRsp->lookat + 1", lookatx)
        self.assertNotIn("lights_changed", lookatx)
        self.assertIn("memcpy(mRsp->current_lights", lights)
        self.assertNotIn("lights_changed", lights)
        matrix = function_body(source, "void Interpreter::GfxSpMatrix(")
        modelview = matrix[matrix.index("} else { // G_MTX_MODELVIEW"):
                           matrix.index("MatrixMul(mRsp->MP_matrix")]
        self.assertIn("mRsp->lights_changed = 1;", modelview)
        moveword = function_body(source, "void Interpreter::GfxSpMovewordF3d(")
        numlight = moveword[moveword.index("case G_MW_NUMLIGHT"):
                            moveword.index("case G_MW_FOG")]
        self.assertIn("mRsp->lights_changed = true;", numlight)
        vertex = function_body(source, "void Interpreter::GfxSpVertex(")
        recalc = vertex[vertex.index("if (mRsp->lights_changed)"):
                        vertex.index("mRsp->lights_changed = false;")]
        self.assertIn("CalculateNormalDir(&mRsp->current_lights", recalc)
        self.assertIn("CalculateNormalDir(&mRsp->lookat[0]", recalc)
        self.assertIn("CalculateNormalDir(&mRsp->lookat[1]", recalc)

    def test_observed_queues_emit_matrix_after_lookat(self):
        if self.overlay2 is None:
            self.skipTest("staged overlay2 not present")
        if not (PIN / "src.us" / "sssv" / "dan.c").is_file():
            self.skipTest("pinned mkst/sssv checkout not present")
        lookat_queue = function_body(
            self.overlay2, "void render_lookat_textured_display_list_queue(")
        pat = (r"gSPLookAtX\([^;]+;\s*gSPLookAtY\([^;]+;\s*"
               r"gSPMatrix\([^;]+;")
        self.assertRegex(lookat_queue, pat)
        # The ship / wreck textured queue uses matrix + display-list right after
        # LookAt, and the rig case calls render_rig_instance_xlu (which emits a
        # modelview matrix before its display list).
        self.assertIn("gSPLookAtX(gXluDL++, &D_803D3434->unk38A50", self.overlay2)
        self.assertRegex(self.overlay2,
                         r"gSPLookAtY\(gXluDL\+\+,[^;]+;\s*gSPMatrix\(gXluDL\+\+,")
        self.assertIn("render_rig_instance_xlu(", self.overlay2)
        dan_c = (PIN / "src.us" / "sssv" / "dan.c").read_text(encoding="utf-8")
        rig = function_body(dan_c, "void render_rig_instance_xlu(")
        self.assertRegex(rig, r"gSPMatrix\(gXluDL\+\+[^;]+;\s*"
                              r"append_rig_modelview_transform_xlu")
        # Evo emits LookAt then sets up the lit suit display lists; its limb
        # helper emits gSPMatrix before each model display list.
        evo = (PIN / "src.us" / "sssv" / "animals" / "evo.c").read_text(
            encoding="utf-8")
        self.assertRegex(evo,
                         r"gSPLookAtX\(gOpaqueDL\+\+,[^;]+;\s*"
                         r"gSPLookAtY\(gOpaqueDL\+\+,[^;]+;")
        self.assertIn("func_802C78B0_6D8F60(", evo)
        overlay2_6d = (PIN / "src.us" / "overlay2_6D6120.c").read_text(
            encoding="utf-8")
        limb = function_body(overlay2_6d, "void func_802C78B0_6D8F60(")
        self.assertRegex(limb, r"gSPMatrix\(gOpaqueDL\+\+[^;]+;\s*"
                               r"gSPDisplayList\(gOpaqueDL\+\+")
        # The title ship DL only sets texture state; the surrounding caller
        # emits its modelview matrices immediately before this display list.
        ship = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8")
        ship_fn = function_body(ship, "void draw_intro_logo_model(")
        self.assertIn("gSPMatrix(gMainDL++", ship_fn)
        self.assertIn("gSPDisplayList(gMainDL++, D_801542D0)", ship_fn)

    def test_ground_shadow_path_is_intensity_alpha_not_blue_source(self):
        required = (
            PIN / "src.us" / "data" / "D_01003B70_3D440.c",
            PIN / "src.us" / "overlay2_75D3D0.c",
            PIN / "src.us" / "overlay2_6AE5A0.c",
            PIN / "src.us" / "sssv" / "init.c",
        )
        if not all(p.is_file() for p in required):
            self.skipTest("pinned mkst/sssv checkout not present")
        sdk_source = (SDK / "src" / "fast" / "interpreter.cpp")
        if sdk_source.is_file():
            source = sdk_source.read_text(encoding="utf-8")
            i4 = function_body(source, "void Interpreter::ImportTextureI4(")
            for channel in ("mTexUploadBuffer[4 * i + 0]",
                            "mTexUploadBuffer[4 * i + 1]",
                            "mTexUploadBuffer[4 * i + 2]",
                            "mTexUploadBuffer[4 * i + 3]"):
                self.assertIn(channel + " = SCALE_4_8(", i4)
            self.assertEqual(i4.count("SCALE_4_8("), 4)
        shadow_dl = (PIN / "src.us" / "data" / "D_01003B70_3D440.c").read_text(
            encoding="utf-8")
        self.assertIn("gsDPSetRenderMode(G_RM_ZB_CLD_SURF, G_RM_ZB_CLD_SURF2)",
                      shadow_dl)
        self.assertIn("gsSPClearGeometryMode(-1)", shadow_dl)
        self.assertIn("gsSPSetGeometryMode(G_ZBUFFER | G_SHADE)", shadow_dl)
        self.assertNotIn("G_FOG", shadow_dl)
        self.assertNotIn("G_LIGHTING", shadow_dl)
        self.assertIn(
            "gsDPSetCombineLERP(0, 0, 0, SHADE, TEXEL0, 0, SHADE, 0, "
            "0, 0, 0, SHADE, TEXEL0, 0, SHADE, 0)", shadow_dl)
        overlay_shadow = (PIN / "src.us" / "overlay2_75D3D0.c").read_text(
            encoding="utf-8")
        self.assertIn(
            "gDPSetCombineLERP(gLayer0DL++, 0, 0, 0, SHADE, TEXEL0, 0, SHADE, 0, "
            "0, 0, 0, SHADE, TEXEL0, 0, SHADE, 0);", overlay_shadow)
        self.assertIn("gDPSetDepthSource(gLayer0DL++, G_ZS_PIXEL);", overlay_shadow)
        # Callers pass black RGB + 0x9B vertex alpha; cn[3] carries alpha.
        overlay_queue = (PIN / "src.us" / "overlay2_6AE5A0.c").read_text(
            encoding="utf-8")
        self.assertRegex(overlay_queue, r"0x9B,\s*0,\s*0,\s*0,")
        self.assertRegex(overlay_shadow,
                         r"(?s)\.v\.cn\[0\] = red;.*\.v\.cn\[1\] = green;.*"
                         r"\.v\.cn\[2\] = blue;.*\.v\.cn\[3\] = alpha;")
        init = (PIN / "src.us" / "sssv" / "init.c").read_text(encoding="utf-8")
        self.assertIn("img_D_01034190_6DA60_i4__png", init)
        self.assertIn("img_D_01033190_6CA60_i4__png", init)


if __name__ == "__main__":
    unittest.main()
