"""Synthetic host proofs for overlay-2 data typing and staging guards.

These tests use raw 16-byte synthetic fixtures, never ROM-derived bytes or the
user's cartridge image. The pinned asm source is read only to verify the exact
label/offset/padding layout of the standalone 0x7C79C0-0x7C79D0 data interval.
"""

from __future__ import annotations

import importlib.util
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)


def load_tool(name: str, filename: str):
    spec = importlib.util.spec_from_file_location(name, TOOLS / filename)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def diagnostic_guard_map(text: str) -> list[bool]:
    stack: list[bool] = []
    result: list[bool] = []
    for raw in text.splitlines():
        stripped = raw.strip()
        if stripped.startswith("#if"):
            stack.append("SSSVNX_NATIVE_DIAGNOSTIC" in stripped)
        elif stripped.startswith("#else"):
            if stack:
                stack[-1] = "SSSVNX_NATIVE_DIAGNOSTIC" in stripped
        elif stripped.startswith("#elif"):
            if stack:
                stack[-1] = "SSSVNX_NATIVE_DIAGNOSTIC" in stripped
        elif stripped.startswith("#endif"):
            if stack:
                stack.pop()
        result.append(any(stack))
    return result


class TerminalDataEmitterTest(unittest.TestCase):
    def setUp(self):
        self.gen = load_tool("gen_standalone_data", "gen_standalone_data.py")
        self.schema = self.gen.SCHEMA_7C79C0

    def test_layout_spec_offsets_types_and_padding(self):
        fields = {f["name"]: f for f in self.schema["fields"]}
        self.assertEqual(self.schema["rom_start"], 0x7C79C0)
        self.assertEqual(self.schema["rom_end"], 0x7C79D0)
        self.assertEqual(fields["D_803B6310_7C79C0"]["kind"], "u16")
        self.assertEqual(fields["D_803B6310_7C79C0"]["offset"], 0)
        self.assertEqual(fields["D_803B6310_7C79C0"]["size"], 2)
        self.assertEqual(fields["gTerminalFadeStep"]["kind"], "s16")
        self.assertEqual(fields["gTerminalFadeStep"]["offset"], 4)
        self.assertEqual(fields["gTerminalFadeStep"]["size"], 2)
        self.assertEqual(fields["gTerminalPhase"]["kind"], "u8")
        self.assertEqual(fields["gTerminalPhase"]["offset"], 8)
        self.assertEqual(fields["gTerminalPhase"]["size"], 1)
        self.assertEqual(fields["gTerminalTransitionCounter"]["kind"], "u8")
        self.assertEqual(fields["gTerminalTransitionCounter"]["offset"], 12)
        self.assertEqual(fields["gTerminalTransitionCounter"]["size"], 1)
        self.assertEqual(self.schema.get("total_size"), 16)
        self.assertEqual(self.schema.get("padding_spans"),
                         [(2, 4), (6, 8), (9, 12), (13, 16)])

    def test_pinned_asm_layout_matches_schema(self):
        asm = PIN / "asm" / "data" / "7C79C0.data.s"
        if not asm.is_file():
            self.skipTest("pinned asm source not present")
        parsed = self.gen.parse_asm(asm.read_text(encoding="utf-8"),
                                    self.gen.SCHEMA_7C79C0)
        self.assertEqual(parsed["labels"],
                         [("D_803B6310_7C79C0", 0, 4),
                          ("gTerminalFadeStep", 4, 4),
                          ("gTerminalPhase", 8, 4),
                          ("gTerminalTransitionCounter", 12, 4)])
        self.assertEqual(parsed["raw"], bytes(16))
        decoded = self.gen.decode_region(parsed["raw"], self.schema)
        self.assertEqual([f["value"] for f in decoded["fields"]], [0, 0, 0, 0])
        self.assertEqual(decoded["padding_bytes"], [[0, 0], [0, 0],
                                                     [0, 0, 0], [0, 0, 0]])

    def test_nonzero_fixture_preserves_every_field_and_pad_byte(self):
        raw = bytes.fromhex("1234AABB1ABCCCDD8099887781665544")
        decoded = self.gen.decode_region(raw, self.schema)
        values = {f["name"]: f["value"] for f in decoded["fields"]}
        self.assertEqual(values["D_803B6310_7C79C0"], 0x1234)
        self.assertEqual(values["gTerminalFadeStep"], 0x1ABC)
        self.assertEqual(values["gTerminalPhase"], 0x80)
        self.assertEqual(values["gTerminalTransitionCounter"], 0x81)
        self.assertEqual(decoded["padding_bytes"],
                         [[0xAA, 0xBB], [0xCC, 0xDD],
                          [0x99, 0x88, 0x77], [0x66, 0x55, 0x44]])
        source = self.gen.emit_c(raw, self.schema, "synthetic")
        self.assertIn("uint16_t D_803B6310_7C79C0", source)
        self.assertIn("int16_t gTerminalFadeStep", source)
        self.assertIn("uint8_t gTerminalPhase", source)
        self.assertIn("uint8_t gTerminalTransitionCounter", source)
        self.assertIn("0x1234", source)
        self.assertIn("0xAABB", source)
        self.assertIn("0xCCDD", source)
        self.assertIn("0x998877", source)
        self.assertIn("0x665544", source)

    def test_signed_fixture_keeps_negative_s16_value(self):
        raw = bytearray(16)
        raw[4:6] = (0xFFFE).to_bytes(2, "big")  # -2
        decoded = self.gen.decode_region(bytes(raw), self.schema)
        values = {f["name"]: f["value"] for f in decoded["fields"]}
        self.assertEqual(values["gTerminalFadeStep"], -2)
        source = self.gen.emit_c(bytes(raw), self.schema, "signed")
        self.assertIn("int16_t gTerminalFadeStep = -2;", source)
        raw[4:6] = (0x8000).to_bytes(2, "big")  # -32768
        decoded = self.gen.decode_region(bytes(raw), self.schema)
        values = {f["name"]: f["value"] for f in decoded["fields"]}
        self.assertEqual(values["gTerminalFadeStep"], -32768)
        source = self.gen.emit_c(bytes(raw), self.schema, "signed-min")
        self.assertIn("int16_t gTerminalFadeStep = -32768;", source)

    def test_padded_fixture_preserves_gaps_and_rejects_malformed_sizes(self):
        raw = bytearray(16)
        raw[0:2] = (0x7FFF).to_bytes(2, "big")
        raw[4:6] = (0x8001).to_bytes(2, "big")
        raw[8] = 0x01
        raw[12] = 0xFE
        raw[2:4] = b"\x5A\xA5"
        raw[6:8] = b"\x11\x22"
        raw[9:12] = b"\x33\x44\x55"
        raw[13:16] = b"\x66\x77\x88"
        decoded = self.gen.decode_region(bytes(raw), self.schema)
        values = {f["name"]: f["value"] for f in decoded["fields"]}
        self.assertEqual(values["D_803B6310_7C79C0"], 0x7FFF)
        self.assertEqual(values["gTerminalFadeStep"], -32767)
        self.assertEqual(values["gTerminalPhase"], 1)
        self.assertEqual(values["gTerminalTransitionCounter"], 254)
        self.assertEqual(decoded["padding_bytes"],
                         [[0x5A, 0xA5], [0x11, 0x22],
                          [0x33, 0x44, 0x55], [0x66, 0x77, 0x88]])
        for bad in (b"", b"\x00" * 15, b"\x00" * 17):
            with self.assertRaises(ValueError):
                self.gen.decode_region(bad, self.schema)

    def test_asm_drift_and_overlap_fail_closed(self):
        good = (PIN / "asm" / "data" / "7C79C0.data.s")
        if not good.is_file():
            self.skipTest("pinned asm source not present")
        text = good.read_text(encoding="utf-8")
        with self.assertRaises(ValueError):
            self.gen.parse_asm(text.replace("dlabel gTerminalFadeStep",
                                            "dlabel gTerminalFadeStepX"),
                               self.schema)
        with self.assertRaises(ValueError):
            self.gen.parse_asm(text.replace("/* 7C79C4 803B6314 */",
                                            "/* 7C79C6 803B6316 */"),
                               self.schema)
        bad_schema = dict(self.schema)
        bad_schema["fields"] = [dict(f) for f in self.schema["fields"]]
        bad_schema["fields"][1]["offset"] = 2
        with self.assertRaises(ValueError):
            self.gen.decode_region(bytes(16), bad_schema)


class StagingGuardTest(unittest.TestCase):
    def setUp(self):
        self.stage = load_tool("stage_game_sources", "stage_game_sources.py")

    def test_overlay2_text_calls_capacities_by_destination(self):
        # Pure transform seams must exist and be drift-guarded.
        self.assertTrue(hasattr(self.stage, "transform_text_callers"))
        overlay2 = (PIN / "src.us" / "overlay2_7A0DA0.c").read_text(
            encoding="utf-8", errors="replace")
        ui = (PIN / "src.us" / "sssv" / "ui_main_menu.c").read_text(
            encoding="utf-8", errors="replace")
        out2 = self.stage.transform_text_callers("src.us/overlay2_7A0DA0.c", overlay2)
        out_ui = self.stage.transform_text_callers("src.us/sssv/ui_main_menu.c", ui)
        self.assertEqual(out2.count("D_803F3330, D_803F34C0, 200, 0x1780);"), 3)
        self.assertEqual(out2.count("(u16*)D_8022E3F0.messages, D_8022E3F0.data, 350, 7000);"), 2)
        self.assertEqual(out_ui.count("D_803F3330, D_803F34C0, 200, 0x1780);"), 1)

        ov1 = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8", errors="replace")
        ov1b = (PIN / "src.us" / "overlay1_63C660.c").read_text(
            encoding="utf-8", errors="replace")
        out1 = self.stage.transform_text_callers("src.us/overlay1_6384F0.c", ov1)
        out1b = self.stage.transform_text_callers("src.us/overlay1_63C660.c", ov1b)
        self.assertEqual(out1.count("D_8022E3F0.messages, D_8022E3F0.data, 350, 7000);"), 1)
        self.assertEqual(out1b.count("D_8022E3F0.messages, D_8022E3F0.data, 350, 7000);"), 1)

    def test_main_loader_signature_capacities_and_rnc_failure_loop(self):
        self.assertTrue(hasattr(self.stage, "transform_text_loader"))
        src = (PIN / "src.us" / "main_78F0.c").read_text(
            encoding="utf-8", errors="replace")
        out = self.stage.transform_text_loader(src)
        self.assertIn("s16 load_level_text_data(s16 language, s16 level, "
                      "u16 *msg_offsets, s16 *dst, s16 msg_offsets_count, "
                      "s16 data_capacity)", out)
        self.assertIn("text_i < msg_offsets_count", out)
        self.assertIn("msg_offsets, (size_t)msg_offsets_count, dst, (size_t)data_capacity", out)
        self.assertNotIn("text_i < 350", out)
        self.assertNotIn("msg_offsets, 350, dst, 7000", out)

    def test_water_texture_capacity_transform_and_guards(self):
        self.assertTrue(hasattr(self.stage, "transform_images_buffers"))
        self.assertTrue(hasattr(self.stage, "transform_variables_header"))
        images = (PIN / "src.us" / "buffers" / "images.c").read_text(
            encoding="utf-8", errors="replace")
        out = self.stage.transform_images_buffers(images)
        self.assertIn("u8 gWaterTextureBuffer[0x2200];", out)
        self.assertNotIn("gWaterTextureBuffer[2000]", out)
        with self.assertRaises(SystemExit):
            self.stage.transform_images_buffers(
                images.replace("gWaterTextureBuffer[2000]",
                               "gWaterTextureBuffer[4096]", 1))
        with self.assertRaises(SystemExit):
            self.stage.transform_images_buffers(
                images + "\nu8 gWaterTextureBuffer[2000]; // = 0x800DCC20; // water texture\n")

        header = (PIN / "include" / "variables.us.h").read_text(
            encoding="utf-8", errors="replace")
        out_header = self.stage.transform_variables_header(header)
        self.assertIn("extern u8   gWaterTextureBuffer[0x2200];", out_header)
        self.assertNotIn("gWaterTextureBuffer[2000]", out_header)
        with self.assertRaises(SystemExit):
            self.stage.transform_variables_header(
                header.replace("gWaterTextureBuffer[2000]",
                               "gWaterTextureBuffer[4096]", 1))

    def test_overlay2_diagnostic_transform_is_guarded_and_drift_checked(self):
        self.assertTrue(hasattr(self.stage, "transform_overlay2_frame_diag"))
        src = (PIN / "src.us" / "overlay2_6A6500.c").read_text(
            encoding="utf-8", errors="replace")
        out = self.stage.transform_overlay2_frame_diag(src)
        self.assertIn("#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC", out)
        self.assertIn('osSyncPrintf("SSSV_NATIVE_OVERLAY2 callee_enter\\n");', out)
        self.assertIn('osSyncPrintf("SSSV_NATIVE_OVERLAY2 init_return\\n");', out)
        self.assertIn("sssv_native_gfx_diag_overlay2_arm();", out)
        self.assertEqual(out.count("sssv_native_gfx_diag_overlay2_arm();"), 2)
        self.assertGreaterEqual(out.count("sssvDiagOverlay2"), 12)

        # The reload branch (overlay2_6A6500.c:295-304) must remain bracketed
        # around the exact original calls, in order, with a frame ordinal.
        ordered = [
            "SSSV_NATIVE_OVERLAY2 reload_begin frame=%u segment=%d texture_bank=%d\\n",
            "SSSV_NATIVE_OVERLAY2 reload_load_data_section_enter frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_load_data_section_return frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_load_level_texture_data_enter frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_load_level_texture_data_return frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_load_water_texture_enter frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_load_water_texture_return frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_state_clear frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_tv_widescreen_enter frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_tv_widescreen_return frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 reload_complete frame=%u\\n",
            "SSSV_NATIVE_OVERLAY2 frame_exit frame=%u reload=%d reason=end\\n",
        ]
        previous = -1
        for marker in ordered:
            needle = '"' + marker + '"'
            self.assertIn(needle, out)
            index = out.index(needle)
            self.assertGreater(index, previous, marker)
            previous = index
        terminal = '"SSSV_NATIVE_OVERLAY2 frame_exit frame=%u reload=%d reason=terminal\\n"'
        self.assertIn(terminal, out)
        self.assertLess(out.index(terminal), out.index(
            '"SSSV_NATIVE_OVERLAY2 reload_begin'), "terminal return precedes reload block")
        bounded = "if (sssvDiagOverlay2Reloaded != 0 || sssvDiagOverlay2Frame <= 4u) {"
        self.assertEqual(out.count(bounded), 2,
                         "terminal and normal frame_exit markers must share the bound")
        self.assertIn("sssvDiagOverlay2Reloaded = 1;", out)
        self.assertIn("static unsigned int sssvDiagOverlay2FrameCounter = 0;", out)
        self.assertIn("sssvDiagOverlay2Frame = ++sssvDiagOverlay2FrameCounter;", out)
        # Every injected overlay2 marker and arm call is inside a diagnostic guard.
        lines = out.splitlines()
        guards = diagnostic_guard_map(out)
        for index, line in enumerate(lines):
            if ("SSSV_NATIVE_OVERLAY2" in line or
                    "sssv_native_gfx_diag_overlay2_arm" in line or
                    "sssv_native_diag_guest_state(" in line):
                self.assertTrue(guards[index],
                                "unguarded diagnostic line %d: %s" % (index + 1, line))

        # Original call order and statements are preserved in the reload branch.
        call_order = [
            "load_data_section(D_803F2D50.segment);",
            "load_level_texture_data(D_803F2D50.segment, D_803F2D50.textureBank);",
            "load_water_texture();",
            "gOverlayMenuState.unk27 = 0;",
            "gOverlayMenuState.unk2D = 0;",
            "set_tv_mode_widescreen();",
        ]
        region = out[out.index('"SSSV_NATIVE_OVERLAY2 reload_begin'):
                     out.index('"SSSV_NATIVE_OVERLAY2 reload_complete')]
        positions = [region.index(token) for token in call_order]
        self.assertEqual(positions, sorted(positions))

        self.assertIn("sssv_native_diag_guest_state(1u, 0u", out)
        self.assertEqual(out.count("sssv_native_diag_guest_state(1u, 1u"), 3)
        self.assertEqual(out.count("sssv_native_diag_guest_state(1u, 2u"), 2)
        self.assertTrue(hasattr(self.stage, "transform_thread6_diag"))
        thread6 = (PIN / "src.us" / "core" / "thread6.c").read_text(
            encoding="utf-8", errors="replace")
        # Provide the production overlay-dispatch declaration, then apply the
        # diagnostic guest-state transform.
        staged_thread6 = thread6.replace(
            "#include <ultra64.h>\n",
            "#include <ultra64.h>\n\nextern void sssv_native_overlay_frame(s8 overlay_id);\n",
            1)
        t6 = self.stage.transform_thread6_diag(staged_thread6)
        self.assertIn("sssv_native_diag_guest_state(2u, 0u", t6)
        self.assertEqual(t6.count("sssv_native_diag_guest_state(2u, 3u"), 3)
        self.assertEqual(t6.count("load_overlay(D_80152E90);"), 1)
        self.assertIn("sssv_native_diag_guest_state(2u, 1u, sssvDiagThread6Loop", t6)
        self.assertIn("sssv_native_diag_guest_state(2u, 2u, sssvDiagThread6Loop", t6)
        self.assertIn("(int)gAttractModeState, 0);", t6)
        self.assertIn("(int)D_80152E9C, (int)D_80152EBC,\n", t6)
        self.assertNotIn("(int)D_80152E9C, (int)D_80152EBC, 0,", t6)
        self.assertNotIn("(int)D_80152E9C, (int)D_80152EBC);", t6)
        # Each generated guest_state call must carry exactly 13 arguments.
        import re
        for call in re.findall(
                r"sssv_native_diag_guest_state\(([^;]*?)\);", t6, flags=re.S):
            depth = 0
            args = 1
            for ch in call:
                if ch == '(':
                    depth += 1
                elif ch == ')':
                    depth -= 1
                elif ch == ',' and depth == 0:
                    args += 1
            self.assertEqual(args, 13, call[:80])
        self.assertLess(t6.index("sssv_native_diag_guest_state(2u, 0u"),
                        t6.index("sssv_native_diag_guest_state(2u, 1u"))
        self.assertLess(t6.index("sssv_native_diag_guest_state(2u, 1u"),
                        t6.index("load_overlay(D_80152E90);"))
        self.assertLess(t6.index("load_overlay(D_80152E90);"),
                        t6.index("sssv_native_diag_guest_state(2u, 2u"))
        t6_guards = diagnostic_guard_map(t6)
        for index, line in enumerate(t6.splitlines()):
            if "sssv_native_diag_guest_state(" in line:
                self.assertTrue(t6_guards[index],
                                "unguarded thread6 diagnostic line %d" % (index + 1))
        for old, new in (
            ("extern void sssv_native_overlay_frame(s8 overlay_id);\n", ""),
            ("    while (TRUE) {\n"
             "        if ((gOverlayState != 2) && (gOverlayState != 1) && "
             "(gOverlayState != 5) && (gOverlayState != 8)) {\n", ""),
            ("                gOverlayState = 5;\n", ""),
            ("                gOverlayState = 2;\n", ""),
            ("                gOverlayState = 8;\n", ""),
            ("            load_overlay(D_80152E90);\n", ""),
        ):
            with self.subTest(thread6_drift=old[:48]):
                self.assertIn(old, staged_thread6)
                with self.assertRaises((SystemExit, ValueError)):
                    self.stage.transform_thread6_diag(
                        staged_thread6.replace(old, new, 1))

        drifted = src.replace("void func_80294E50_6A6500(void) {", "", 1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stage.transform_overlay2_frame_diag(drifted)
        for old, new in (
            ("load_data_section(D_803F2D50.segment);",
             "load_data_section(D_803F2D50.textureBank);"),
            ("load_level_texture_data(D_803F2D50.segment, D_803F2D50.textureBank);",
             "load_level_texture_data(D_803F2D50.segment, 0);"),
            ("load_water_texture();\n            gOverlayMenuState.unk27 = 0;",
             "load_water_texture();\n            gOverlayMenuState.unk27 = 1;"),
            ("            if (D_803F6704 != 0) { // if widescreen?\n"
             "                set_tv_mode_widescreen();\n"
             "            }\n",
             "            if (D_803F6704 != 0) { // if widescreen?\n"
             "                set_tv_mode_normal();\n"
             "            }\n"),
            ("        render_terminal_background_frame();\n        return;\n",
             "        render_terminal_background_frame();\n"),
            ("    gMusicChannel1NoteOn = 0;\n}\n",
             "    gMusicChannel1NoteOn = 1;\n}\n"),
            ("gOverlayState = 3;", "gOverlayState = 5;"),
            ("gOverlayState = 3;", "gOverlayState = 2;"),
            ("gOverlayState = 3;", "gOverlayState = 8;"),
            ("gOverlayState = 3;", ""),
        ):
            with self.subTest(drift=old[:48]):
                self.assertIn(old, src)
                mutated = src.replace(old, new, 1)
                with self.assertRaises((SystemExit, ValueError)):
                    self.stage.transform_overlay2_frame_diag(mutated)

    def test_base_wrapper_transform_preserves_coordinate_units(self):
        self.assertTrue(hasattr(self.stage, "transform_overlay2_base"))
        overlay2 = (PIN / "src.us" / "overlay2_7A0DA0.c").read_text(
            encoding="utf-8", errors="replace")
        ui = (PIN / "src.us" / "sssv" / "ui_main_menu.c").read_text(
            encoding="utf-8", errors="replace")
        out2 = self.stage.transform_overlay2_base("overlay2_7A0DA0.c", overlay2)
        out_ui = self.stage.transform_overlay2_base("sssv/ui_main_menu.c", ui)
        self.assertNotIn("OS_K0_TO_PHYSICAL", out2)
        self.assertNotIn("OS_K0_TO_PHYSICAL", out_ui)
        self.assertEqual(out2.count("gSPSprite2DBase("), 1)
        self.assertEqual(out_ui.count("gSPSprite2DBase("), 1)
        self.assertIn("gSPSprite2DDraw((*dl)++, p_screen_x, p_screen_y);", out2)
        self.assertIn("gSPSprite2DDraw((*dl)++, p_screen_x * 4, p_screen_y * 4);", out_ui)
        self.assertIn("(f32)(((f32)width  / (((f32)arg3 - (f32)p_screen_x) * 0.25)) * 1024)", out2)
        self.assertIn("gSPSprite2DScaleFlip((*dl)++, 1024.0f / scale_x, 1024.0f / scale_y",
                      out_ui)


class Overlay2PoseParticleTransformTest(unittest.TestCase):
    def setUp(self):
        self.stage = load_tool("stage_game_sources_pose_particle",
                               "stage_game_sources.py")

    def test_gorilla_pose_declarations_and_cast_count(self):
        path = PIN / "src.us" / "overlay2_7312E0.c"
        if not path.is_file():
            self.skipTest("pinned overlay2_7312E0.c not present")
        text = path.read_text(encoding="utf-8", errors="replace")
        out = self.stage.transform_gorilla_pose_decls(text)
        self.assertNotIn("extern struct076 D_803B55", out)
        self.assertNotIn("(s16*)D_803B55", out)
        for name in ("D_803B555C_7C6C0C", "D_803B5574_7C6C24",
                     "D_803B558C_7C6C3C"):
            self.assertIn("extern s16 %s[];" % name, out)
            self.assertEqual(out.count(name), 3)
        drifted = text.replace("(s16*)D_803B5574_7C6C24",
                               "D_803B5574_7C6C24", 1)
        with self.assertRaises(ValueError):
            self.stage.transform_gorilla_pose_decls(drifted)
        with self.assertRaises(ValueError):
            self.stage.transform_gorilla_pose_decls(
                text.replace("extern struct076 D_803B558C_7C6C3C[];", "", 1))

    def test_rabbit_pose_declarations_and_ampersands(self):
        path = PIN / "src.us" / "sssv" / "animals" / "rabbit.c"
        if not path.is_file():
            self.skipTest("pinned rabbit.c not present")
        text = path.read_text(encoding="utf-8", errors="replace")
        out = self.stage.transform_rabbit_pose_decls(text)
        self.assertIn("extern s16 D_803A53E0_7B6A90[];", out)
        self.assertIn("extern s16 D_803A53FC_7B6AAC[];", out)
        self.assertIn("D_803A53D4_7B6A84, D_803A53E0_7B6A90);", out)
        self.assertIn("D_803A53D4_7B6A84, D_803A53FC_7B6AAC);", out)
        self.assertNotIn("&D_803A53E0_7B6A90", out)
        self.assertNotIn("&D_803A53FC_7B6AAC", out)
        self.assertNotIn("extern struct077 D_803A53", out)
        with self.assertRaises(ValueError):
            self.stage.transform_rabbit_pose_decls(
                text.replace("&D_803A53E0_7B6A90",
                             "D_803A53E0_7B6A90", 1))
        with self.assertRaises(ValueError):
            self.stage.transform_rabbit_pose_decls(
                text.replace("extern struct077 D_803A53FC_7B6AAC;", "", 1))

    def test_scorpion_pose_declaration_signed_type(self):
        path = PIN / "src.us" / "sssv" / "animals" / "scorpion.c"
        if not path.is_file():
            self.skipTest("pinned scorpion.c not present")
        text = path.read_text(encoding="utf-8", errors="replace")
        out = self.stage.transform_scorpion_pose_decls(text)
        self.assertIn("extern s16 D_803B5298_7C6948[];", out)
        self.assertNotIn("extern u8  D_803B5298_7C6948[];", out)
        with self.assertRaises(ValueError):
            self.stage.transform_scorpion_pose_decls(
                text.replace("extern u8  D_803B5298_7C6948[];", "", 1))

    def test_particle_interior_alias_replacement(self):
        path = PIN / "src.us" / "overlay2_6DCA10.c"
        if not path.is_file():
            self.skipTest("pinned overlay2_6DCA10.c not present")
        text = path.read_text(encoding="utf-8", errors="replace")
        out = self.stage.transform_6dca10_particle_alias(text)
        self.assertNotIn("D_803A231C_7B39CC", out)
        self.assertIn("particle->unk18 = "
                      "D_803A20C0_7B3770[25].unk4;", out)
        self.assertEqual(out.count("D_803A20C0_7B3770[25].unk4"), 1)
        with self.assertRaises(ValueError):
            self.stage.transform_6dca10_particle_alias(
                text.replace("particle->unk18 = D_803A231C_7B39CC;",
                             "particle->unk18 = 0;", 1))
        with self.assertRaises(ValueError):
            self.stage.transform_6dca10_particle_alias(
                text.replace("extern s16 D_803A231C_7B39CC;", "", 1))

    def test_707310_overread_helper_preserves_be_composition(self):
        path = PIN / "src.us" / "overlay2_707310.c"
        if not path.is_file():
            self.skipTest("pinned overlay2_707310.c not present")
        text = path.read_text(encoding="utf-8", errors="replace")
        out = self.stage.transform_707310_d52e8_tail(text)
        self.assertIn("static s32 sssvnx_d52e8_word(s16 i)", out)
        self.assertIn("(s32)((u32)(u16)D_803A5330_7B69E0 << 16)", out)
        self.assertIn("sssvnx_d52e8_word((s16)(i*2))", out)
        self.assertIn("sssvnx_d52e8_word((s16)(i*2+1))", out)
        self.assertNotIn("D_803A52E8_7B6998[i*2", out)
        with self.assertRaises(ValueError):
            self.stage.transform_707310_d52e8_tail(
                text.replace("extern s16  D_803A5330_7B69E0;", "", 1))
        with self.assertRaises(ValueError):
            self.stage.transform_707310_d52e8_tail(
                text.replace("D_803A52E8_7B6998[i*2]", "0", 1))

    def test_stage_cli_group_normalization_and_off_isolation(self):
        import shutil
        import subprocess
        import sys
        if not ((PIN / "sssv.us.yaml").is_file() and
                (PIN / ".git" / "HEAD").is_file()):
            self.skipTest("pinned sssv checkout not present")
        out_root = REPO / "out" / "native" / "tests"
        out_root.mkdir(parents=True, exist_ok=True)
        temp = Path(tempfile.mkdtemp(prefix="overlay2_stage_groups_",
                                     dir=out_root))
        try:
            def invoke(name, extra):
                stage = temp / name
                proc = subprocess.run(
                    [sys.executable,
                     str(TOOLS / "stage_game_sources.py"),
                     "--sssv", str(PIN), "--stage", str(stage),
                     "--pin", PIN_COMMIT,
                     "--repo", str(REPO), *extra],
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                    timeout=300)
                return proc, stage

            proc, stage = invoke("all", ["--overlay2-linked",
                                         "--overlay2-groups", ""])
            self.assertEqual(proc.returncode, 0, proc.stderr)
            import json
            manifest = json.loads(
                (stage / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["overlay2_groups"],
                             ["gorilla", "pose", "independent", "particles"])
            self.assertEqual(len(manifest["overlay2_code_files"]), 7)
            self.assertIn("src.us/overlay2_6A6500.c",
                          manifest["overlay2_code_files"])
            self.assertIn("src.us/sssv/starfield.c",
                          manifest["overlay2_code_files"])
            for rel in ("overlay2_7312E0.c", "overlay2_707310.c",
                        "overlay2_6DCA10.c", "overlay2_6A6500.c",
                        "sssv/starfield.c",
                        "sssv/animals/rabbit.c", "sssv/animals/scorpion.c"):
                self.assertTrue((stage / "src.us" / rel).is_file(), rel)
            for rel in ("sssv/hilites.c", "sssv/teleporters.c",
                        "sssv/animals/tortoise.c", "sssv/animals/tortoise.h"):
                self.assertTrue((stage / "src.us" / rel).is_file(), rel)
            # Production (non --diagnostic) staging must leave thread6 and the
            # overlay-2 frame source free of diagnostic hooks/markers.
            prod_t6 = (stage / "src.us" / "core" / "thread6.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertNotIn("sssv_native_diag_guest_state", prod_t6)
            prod_ov2_path = stage / "src.us" / "overlay2_6A6500.c"
            if prod_ov2_path.is_file():
                prod_ov2 = prod_ov2_path.read_text(
                    encoding="utf-8", errors="replace")
                self.assertNotIn("SSSV_NATIVE_OVERLAY2", prod_ov2)
                self.assertNotIn("sssvDiagOverlay2", prod_ov2)

            proc, stage = invoke("subset", ["--overlay2-linked",
                                            "--overlay2-groups",
                                            "gorilla,pose"])
            self.assertEqual(proc.returncode, 0, proc.stderr)
            manifest = json.loads(
                (stage / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["overlay2_groups"],
                             ["gorilla", "pose"])
            self.assertFalse(
                (stage / "src.us" / "overlay2_6DCA10.c").exists())
            self.assertFalse(
                (stage / "src.us" / "overlay2_707310.c").exists())

            proc, stage = invoke("off", [])
            self.assertEqual(proc.returncode, 0, proc.stderr)
            manifest = json.loads(
                (stage / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["overlay2_code_files"], [])
            for rel in ("overlay2_7312E0.c", "overlay2_707310.c",
                        "overlay2_6DCA10.c",
                        "sssv/animals/rabbit.c", "sssv/animals/scorpion.c"):
                self.assertFalse((stage / "src.us" / rel).exists(), rel)

            proc, _ = invoke("bad", ["--overlay2-linked",
                                     "--overlay2-groups", "bogus"])
            self.assertNotEqual(proc.returncode, 0)
            proc, _ = invoke("emptyentry", ["--overlay2-linked",
                                            "--overlay2-groups", "gorilla,"])
            self.assertNotEqual(proc.returncode, 0)
        finally:
            shutil.rmtree(temp, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
