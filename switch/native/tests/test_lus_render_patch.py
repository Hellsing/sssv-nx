"""Contract tests for the checked-in LUS render-semantics patch.

lus-native-render-fix.patch is the production fix for two source-confirmed
Fast3D defects:
  * 15-bit N64 prim depth was divided by 32767, mapping the far value 0x7FFF
    to exactly 1.0 (equal to the depth clear) so opaque far backgrounds failed
    the strict-less depth test; state changes also failed to flush pending
    triangles before changing prim depth/blend alpha.
  * G_AC_THRESHOLD was coupled to alpha blending/alpha output, ignored the
    blend-color alpha register, and used a hardcoded 8/256 (or 0.19 texture
    edge) cutoff. The fix derives alpha computation separately from GPU blending,
    passes blend_color.a as a per-draw uniform, and evaluates alpha compare
    whenever G_AC_THRESHOLD is set.

The patch must stay LF-only and target only the expected files; shader template
behavior is exercised with real Prism processing in
build_lus_render_fix_host_test.py.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
PATCH_DIR = REPO / "switch" / "native" / "patches"
RENDER_PATCH = PATCH_DIR / "lus-native-render-fix.patch"

EXPECTED_RENDER_TARGETS = (
    "include/fast/backends/gfx_deko3d.h",
    "include/fast/backends/gfx_direct3d_common.h",
    "include/fast/backends/gfx_metal.h",
    "include/fast/backends/gfx_opengl.h",
    "include/fast/backends/gfx_rendering_api.h",
    "include/fast/interpreter.h",
    "include/fast/n64_rdp.h",
    "src/fast/backends/gfx_deko3d.cpp",
    "src/fast/backends/gfx_direct3d11.cpp",
    "src/fast/backends/gfx_metal.cpp",
    "src/fast/backends/gfx_opengl.cpp",
    "src/fast/interpreter.cpp",
    "src/fast/shaders/deko3d/default.shader.glsl",
    "src/fast/shaders/directx/default.shader.hlsl",
    "src/fast/shaders/metal/default.shader.metal",
    "src/fast/shaders/opengl/default.shader.glsl",
)

TEMPLATE_TARGETS = (
    "src/fast/shaders/deko3d/default.shader.glsl",
    "src/fast/shaders/directx/default.shader.hlsl",
    "src/fast/shaders/metal/default.shader.metal",
    "src/fast/shaders/opengl/default.shader.glsl",
)


def split_added_by_file(text: str) -> dict[str, str]:
    sections: dict[str, list[str]] = {}
    current = None
    for line in text.splitlines():
        if line.startswith("+++ b/"):
            current = line[6:]
            sections.setdefault(current, [])
        elif current is not None and line.startswith("+") and not line.startswith("+++"):
            sections[current].append(line[1:])
    return {name: "\n".join(lines) for name, lines in sections.items()}


class LusRenderPatchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exists = RENDER_PATCH.is_file()
        cls.text = (RENDER_PATCH.read_text(encoding="utf-8")
                    if cls.exists else "")
        cls.sections = split_added_by_file(cls.text) if cls.exists else {}

    def test_render_patch_exists_lf_only_and_targets_expected_files(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        data = RENDER_PATCH.read_bytes()
        self.assertNotIn(b"\r", data, "patch must stay LF-only")
        targets = tuple(line[6:] for line in self.text.splitlines()
                        if line.startswith("+++ b/"))
        self.assertEqual(targets, EXPECTED_RENDER_TARGETS)

    def test_n64_rdp_helper_has_prim_depth_alpha_threshold_and_derivation(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        helper = self.sections.get("include/fast/n64_rdp.h", "")
        self.assertIn("n64_prim_depth_to_clip", helper)
        self.assertIn("32768.0f", helper)
        self.assertNotIn("32767.0f", helper)
        self.assertIn("n64_alpha_threshold_from_blend_color", helper)
        self.assertIn("255.0f", helper)
        self.assertIn("n64_alpha_compare_passes", helper)
        self.assertIn("n64_derive_rdp_state", helper)
        self.assertIn("alpha_compute", helper)
        self.assertIn("blend_enable", helper)
        self.assertIn("alpha_threshold", helper)
        self.assertIn("texture_edge", helper)

    def test_interpreter_uses_derived_flags_dynamic_threshold_and_flushes(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        interp = self.sections.get("src/fast/interpreter.cpp", "")
        self.assertIn("n64_prim_depth_to_clip", interp)
        self.assertIn("n64_alpha_threshold_from_blend_color", interp)
        self.assertIn("n64_derive_rdp_state", interp)
        self.assertIn("SetUseAlpha(flags.blend_enable)", interp)
        self.assertIn("SHADER_OPT(BLEND_ENABLE)", interp)
        self.assertIn("flags.alpha_compute", interp)
        self.assertIn("key.shader_id = 0", interp)
        self.assertIn("SetAlphaThreshold", interp)
        # Prim-depth handler must flush pending geometry before changing state.
        # Check unified-patch order using both added and unchanged context lines.
        text = self.text
        handler_start = text.find("bool gfx_set_prim_depth_handler_rdp(F3DGfx** cmd)")
        self.assertNotEqual(handler_start, -1)
        handler = text[handler_start:text.find(
            "bool gfx_geometry_mode_handler_f3dex2", handler_start)]
        flush_at = handler.find("+        gfx->Flush();")
        depth_at = handler.find("+        gfx->mRdp->prim_depth = depth;")
        self.assertNotEqual(flush_at, -1, "prim-depth handler does not Flush")
        self.assertNotEqual(depth_at, -1)
        self.assertLess(flush_at, depth_at,
                        "prim-depth Flush must precede prim_depth write")
        self.assertIn("+    if (depth != gfx->mRdp->prim_depth) {", handler)
        # Blend color alpha feeds the per-draw threshold; changing it must flush
        # before installing the new register value.
        blend_start = text.find("void Interpreter::GfxDpSetBlendColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a)")
        self.assertNotEqual(blend_start, -1)
        blend_end = text.find("@@", blend_start + 10)
        self.assertNotEqual(blend_end, -1)
        blend = text[blend_start:blend_end]
        blend_flush = blend.find("+        Flush();")
        self.assertNotEqual(blend_flush, -1, "blend-alpha change does not Flush")
        self.assertIn("+    if (a != mRdp->blend_color.a) {", blend)
        self.assertNotIn("\n-", blend,
                         "blend-color state assignments must stay intact")
        self.assertLess(blend_flush, blend.find("     mRdp->blend_color.r = r;"),
                        "blend-alpha Flush must precede blend-color writes")

    def test_shader_key_layout_separates_blend_from_alpha(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        header = self.sections.get("include/fast/interpreter.h", "")
        self.assertIn("BLEND_ENABLE", header)
        self.assertNotIn("PRISM_SHADER", header)
        self.assertIn("SHADER_ID_SHIFT = 18", header)
        self.assertIn("opt_blend", header)
        api = self.sections.get("include/fast/backends/gfx_rendering_api.h", "")
        self.assertIn("SetAlphaThreshold", api)
        self.assertIn("mCurrentAlphaThreshold", api)
        self.assertIn("mAlphaThresholdDirty", api)

    def test_backends_plumb_alpha_threshold_and_separate_blend(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        deko = self.sections.get("src/fast/backends/gfx_deko3d.cpp", "")
        self.assertIn("SetAlphaThreshold", deko)
        self.assertIn("alphaThreshold", deko)
        self.assertIn("opt_blend", self.sections.get("src/fast/backends/gfx_direct3d11.cpp", ""))
        self.assertIn("opt_blend", self.sections.get("src/fast/backends/gfx_metal.cpp", ""))
        ogl = self.sections.get("src/fast/backends/gfx_opengl.cpp", "")
        self.assertIn("SetAlphaThreshold", ogl)
        self.assertIn("alpha_threshold_location", ogl)
        dx = self.sections.get("src/fast/backends/gfx_direct3d11.cpp", "")
        self.assertIn("SetAlphaThreshold", dx)
        self.assertIn("alpha_threshold", dx)
        metal = self.sections.get("src/fast/backends/gfx_metal.cpp", "")
        self.assertIn("SetAlphaThreshold", metal)
        self.assertIn("alpha_threshold", metal)

    def test_option_bit_and_cache_key_separate_blend_from_alpha_and_shift(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        text = self.text
        self.assertIn("-    PRISM_SHADER, // 16-bit width", text)
        self.assertIn(
            "+    BLEND_ENABLE, // GPU SrcAlpha/InvSrcAlpha blending, independent of alpha compute",
            text)
        self.assertIn("-constexpr size_t SHADER_ID_SHIFT = 17;", text)
        self.assertIn("+constexpr size_t SHADER_ID_SHIFT = 18;", text)
        self.assertIn("-constexpr int16_t ShaderIdUnmask(int id) {", text)
        self.assertIn("+constexpr int16_t ShaderIdUnmask(uint64_t id) {", text)
        self.assertIn(
            "+    return static_cast<int16_t>((id >> SHADER_ID_SHIFT) & 0xFFFFu);",
            text)
        self.assertIn(
            "+        cc_options |= (static_cast<uint64_t>(mShaderStack.top()) & 0xFFFFu) << SHADER_ID_SHIFT;",
            text)
        # Bit 17 is now BLEND_ENABLE and the 16-bit custom shader id starts at
        # bit 18, so neither option bit can collide with shader id bits.
        self.assertIn("+    key.shader_id = 0;", text)
        self.assertIn("+    if (flags.blend_enable) {\n+        cc_options |= SHADER_OPT(BLEND_ENABLE);\n+    }",
                      text)
        self.assertIn("-static constexpr float N64_PRIM_DEPTH_MAX = 32767.0f;", text)
        self.assertIn("+        mRapi->SetCurrentPrimDepth(n64_prim_depth_to_clip(mRdp->prim_depth));",
                      text)
        self.assertIn("+        mRapi->SetAlphaThreshold(n64_alpha_threshold_from_blend_color(mRdp->blend_color.a));",
                      text)

    def test_templates_use_dynamic_threshold_and_drop_hardcoded_cutoffs(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        expected_needles = {
            "src/fast/shaders/deko3d/default.shader.glsl": (
                "alpha_threshold", "if (texel.a < alpha_threshold) discard;"),
            "src/fast/shaders/opengl/default.shader.glsl": (
                "alpha_threshold", "if (texel.a < alpha_threshold) discard;"),
            "src/fast/shaders/directx/default.shader.hlsl": (
                "alpha_threshold", "if (texel.a < alpha_threshold) discard;"),
            "src/fast/shaders/metal/default.shader.metal": (
                "alpha_threshold", "if (texel.w < drawUniforms.alpha_threshold) discard_fragment();"),
        }
        for target in TEMPLATE_TARGETS:
            with self.subTest(target=target):
                added = self.sections.get(target, "")
                self.assertTrue(added, "template has no added lines")
                for needle in expected_needles[target]:
                    self.assertIn(needle, added)
                self.assertNotIn("8.0 / 256.0", added)
                self.assertNotIn("!o_alpha_threshold", added)

    def test_patch_does_not_edit_pinned_isolation_or_include_trace_only_code(self):
        self.assertTrue(self.exists, f"missing {RENDER_PATCH}")
        self.assertNotIn("cmake/dependencies/switch.cmake", self.sections)
        added = "\n".join(self.sections.values())
        self.assertNotIn("SSSV_NATIVE_SHADER_TRACE", added)
        self.assertNotIn("SSSV_NATIVE_INTERP_TRACE", added)
        self.assertNotIn("SSSV_NATIVE_SNAP_STAGE", added)


if __name__ == "__main__":
    unittest.main()
