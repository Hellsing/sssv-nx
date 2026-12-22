"""Static contracts for the optional HD texture route.

The portable core/decoder behavior is covered by the C++ host regressions and
the converter tests. These checks pin the production wiring, install location,
resource-path identity and enhanced-default/stock-fallback boundaries.
"""
from __future__ import annotations

import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
TOOLS = REPO / "switch" / "native" / "tools"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"


class HdTextureContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.core_h = (SRC / "hd_texture_core.h").read_text(encoding="utf-8")
        cls.core_cpp = (SRC / "hd_texture_core.cpp").read_text(encoding="utf-8")
        cls.adapter = (SRC / "hd_textures.cpp").read_text(encoding="utf-8")
        cls.adapter_h = (SRC / "hd_textures.h").read_text(encoding="utf-8")
        cls.gui = (SRC / "sssv_gui.cpp").read_text(encoding="utf-8")
        cls.mods = (SRC / "mods.c").read_text(encoding="utf-8")
        cls.mods_h = (REPO / "switch" / "native" / "compat" /
                      "sssvnx_mods.h").read_text(encoding="utf-8")
        cls.paths = (SRC / "sssvnx_paths.h").read_text(encoding="utf-8")
        cls.gfx_submit = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        cls.translate = (SRC / "gfx_translate.cpp").read_text(encoding="utf-8")
        cls.translate_h = (SRC / "gfx_translate.h").read_text(encoding="utf-8")
        cls.platform = (SRC / "lus_platform.cpp").read_text(encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")
        cls.converter = (TOOLS / "convert_hd_pack.py").read_text(encoding="utf-8")

    def test_core_bounds_and_draw_time_lookup_are_in_memory(self):
        for needle in (
            "kMaxManifestBytes = 1u * 1024u * 1024u",
            "kMaxFileBytes = 8u * 1024u * 1024u",
            "kMaxEntries = 256u",
            "kMaxDimension = 2048u",
            "kMaxScale = 64u",
            "kMaxDecodedBytes = 64ull * 1024ull * 1024ull",
        ):
            self.assertIn(needle, self.core_h)
        resolve = self.core_cpp[self.core_cpp.index("const char* Manager::resolve"):
                                self.core_cpp.index("void Manager::shutdown")]
        for io in ("fopen", "ifstream", "read_file_bounded", "fread", "scanf"):
            self.assertNotIn(io, resolve)
        self.assertIn("std::lower_bound", resolve)
        self.assertIn("it->gbi_fmt != gbi_fmt", resolve)
        self.assertIn("it->source_probe_len != 0", resolve)
        self.assertIn("std::memcmp(addr, it->source_probe.data()", resolve)
        self.assertIn("std::lock_guard<std::mutex>", resolve)
        self.assertIn("__OTR__\" + resource_path", self.core_cpp)
        self.assertIn("Unregister old resources", self.core_cpp)
        self.assertIn("manifest-duplicate-resource", self.core_cpp)
        self.assertIn("entry-probe-required", self.core_cpp)
        self.assertIn("previous_path_pool_ = std::move(path_pool_)", self.core_cpp)

    def test_failures_unregister_and_clear_categories(self):
        # Early manifest failures must also release previously registered
        # resources instead of leaving stale entries in the SDK cache.
        fail_all = self.core_cpp[self.core_cpp.index("auto fail_all"):
                                 self.core_cpp.index("if (categories == 0u)")]
        self.assertIn("registered_paths_", fail_all)
        self.assertIn("unregister_texture", fail_all)
        self.assertIn("entries_.clear()", fail_all)
        self.assertIn("return fail_all(reason, 1u)", self.core_cpp)
        self.assertIn("return fail_all(\"manifest-json\", 1u)", self.core_cpp)
        self.assertIn("return fail_all(\"invalid-category-mask\", 1u)", self.core_cpp)
        self.assertIn("return fail_all(\"missing-callback\", 1u)", self.core_cpp)
        self.assertIn("last_result_.ok", self.core_cpp)
        self.assertIn("kManifestAbsentReason", self.core_cpp)
        self.assertIn("manifest-absent", self.core_cpp)
        self.assertIn("std::strcmp(last_reason_, kManifestAbsentReason) == 0",
                      self.core_cpp)
        self.assertIn("if (cat_entries.empty()) {", self.core_cpp)
        self.assertIn('"no-entries"', self.core_cpp)
        # Category isolation: per-category registered paths are released when
        # any entry in that category fails.
        self.assertIn("for (const std::string& reg : cat_registered)", self.core_cpp)
        self.assertIn("++revision_", self.core_cpp)
        self.assertIn("loaded_categories |= cat", self.core_cpp)

    def test_sdk_adapter_uses_existing_import_cache_paths(self):
        for needle in (
            "#include <stb_image.h>",
            "stbi_info_from_memory",
            "stbi_load_from_memory",
            "std::make_shared<Fast::Texture>",
            "texture->Type = Fast::TextureType::RGBA32bpp;",
            "texture->Flags = TEX_FLAG_LOAD_AS_IMG;",
            "texture->HByteScale = info.h_byte_scale;",
            "texture->VPixelScale = info.v_pixel_scale;",
            "rm->CacheExternalResource(info.resource_path, texture);",
            "rm->UnloadResource(resource_path);",
            "interpreter->TextureCacheClear();",
            "fontbuffer[57008]",
            "D_80302E88[0xad578]",
            "gfxspecific[SSSVNX_LEVEL_OBJECTS_CAPACITY]",
            "__attribute__((weak))",
            "std::strcmp(name, \"gfxspecific\") == 0",
        ):
            self.assertIn(needle, self.adapter)
        self.assertIn("sssv_native_hd_shutdown", self.adapter)
        self.assertIn("sssv_native_hd_sync_renderer", self.adapter)
        self.assertIn("g_cleared_revision", self.adapter)
        self.assertIn("sssv_native_hd_request", self.adapter)
        self.assertIn("sssv_native_hd_process_pending", self.adapter)
        self.assertIn("g_last_applied_mask", self.adapter)
        self.assertIn("g_have_last_applied_mask", self.adapter)
        request = self.adapter[self.adapter.index("sssv_native_hd_request(uint32_t"):
                               self.adapter.index("sssv_native_hd_process_pending(void)")]
        for io in ("fopen", "read_file_bounded", "configure("):
            self.assertNotIn(io, request)
        sync = self.adapter[self.adapter.index("void sssv_native_hd_sync_renderer"):
                            self.adapter.index("interpreter->TextureCacheClear();")]
        self.assertIn("sssv_native_hd_process_pending();", sync)
        self.assertIn("sssv_native_hd_process_pending();", self.gui)

    def test_translator_and_renderer_wiring(self):
        self.assertIn("const char* (*texture_replacement)", self.translate_h)
        self.assertIn("uint32_t w0) = nullptr;", self.translate_h)
        self.assertIn("ctx.resolver.texture_replacement(", self.translate)
        self.assertIn("reinterpret_cast<uintptr_t>(replacement)", self.translate)
        sprite_emit = self.translate[self.translate.index("bool EmitTextureImage("):
                                     self.translate.index("bool EmitSetTile(")]
        self.assertIn("ctx.resolver.texture_replacement(", sprite_emit)
        self.assertIn("static_cast<const void*>(replacement)", sprite_emit)
        # Full-image HD Sprite2D replacements must expand to one rectangle:
        # the SDK uploads the full HD image, not per-band TMEM subregions.
        self.assertIn("single_rect_replacement", self.translate)
        self.assertIn("const bool full_image =\n        image_x == 0 && image_y == 0 && width == stride && !flip_x && !flip_y;",
                      self.translate)
        self.assertIn("source_offset, true, replacement))", self.translate)
        self.assertIn("tile_height = single_rect_replacement ? height : max_load_rows - guard_budget;",
                      self.translate)
        self.assertIn("resolver.texture_replacement = &ResolveTextureReplacement;",
                      self.gfx_submit)
        self.assertIn("return sssv_native_hd_resolve_texture(image, w0);",
                      self.gfx_submit)
        sync = self.gfx_submit.index("sssv_native_hd_sync_renderer(interpreter.get());")
        draw = self.gfx_submit.index("window->DrawAndRunGraphicsCommands(", sync)
        self.assertLess(sync, draw)
        tick = self.gui[self.gui.index("extern \"C\" int sssv_gui_tick"):
                        self.gui.index("extern \"C\" void sssv_gui_show_progress")]
        self.assertIn("window->RunGuiOnly();", tick)
        self.assertIn("gui->EndDraw();", tick)
        process = tick.index("sssv_native_hd_process_pending();")
        self.assertLess(tick.index("gui->EndDraw();"), process)
        self.assertIn("sssv_native_hd_shutdown();", self.platform)

    def test_install_layout_and_categories(self):
        self.assertIn('#define SSSVNX_GAME_TEXTURES_DIR "sdmc:/switch/sssv-game/Textures"',
                      self.paths)
        for needle in (
            "hd-world", "hd-hud", "hd-menu", "hd-title", "hd-font",
            "sssvnx-hd-textures",
            "manifest.json",
        ):
            self.assertIn(needle, self.core_cpp + self.converter)
        self.assertIn("SSSVNX_GAME_TEXTURES_DIR", self.adapter)
        for needle in (
            "ASSET_SYMBOL_RE",
            "MAX_INPUT_PIXELS",
            "png_dimensions(",
            "clean_output_categories(",
            "is_relative_to(",
            "expected_sssv_pin(",
            "load_rncu(args.sssv, expected_sssv_pin(repo_root))",
            "head.stdout.strip() != expected_pin",
            "source_probe=probe",
            "runtime_asset_mapping",
            "gfxspecific",
            "GFXSPECIFIC_CAPACITY",
        ):
            self.assertIn(needle, self.converter)
        self.assertEqual(self.converter.count("def load_rncu("), 1,
                         "converter has one clean-pin RNC loader")
        self.assertIn('(tools / "rncu.py").is_symlink()', self.converter)

    def test_mods_rows_are_appended_and_default_enabled(self):
        self.assertIn("{ 5, 5, 2, 3, 1, 1, 1, 9 }", self.gui)
        self.assertIn('"sssv.mods.hdWorld"', self.gui)
        self.assertIn('"sssv.mods.hdInterface"', self.gui)
        self.assertIn('"sssv.mods.hdText"', self.gui)
        for spec in ("{kCvarModHdWorld, SSSV_MODS_DEFAULT_HD, 0, 1}",
                     "{kCvarModHdInterface, SSSV_MODS_DEFAULT_HD, 0, 1}",
                     "{kCvarModHdText, SSSV_MODS_DEFAULT_HD, 0, 1}"):
            self.assertIn(spec, self.gui)
        self.assertIn("draw_choice(6, \"HD world textures\"", self.gui)
        self.assertIn("draw_choice(7, \"HD HUD, menu & title\"", self.gui)
        self.assertIn("draw_choice(8, \"HD text\"", self.gui)
        self.assertIn("sssv_native_hd_request(hd_mask);", self.gui)
        self.assertNotIn("sssv_native_hd_apply(hd_mask);", self.gui)
        mapping = self.gui[self.gui.index("uint32_t hd_mask = 0u;"):
                           self.gui.index("sssv_native_hd_request(hd_mask);")]
        self.assertIn("if (snapshot.hd_world != 0u) hd_mask |= SSSV_HD_CAT_WORLD;",
                      mapping)
        self.assertIn("hd_mask |= SSSV_HD_CAT_HUD | SSSV_HD_CAT_MENU | SSSV_HD_CAT_TITLE;",
                      mapping)
        self.assertIn("if (snapshot.hd_text != 0u) hd_mask |= SSSV_HD_CAT_FONT;",
                      mapping)
        self.assertIn("#if defined(SSSVNX_WITH_LIBULTRASHIP) && SSSVNX_WITH_LIBULTRASHIP",
                      self.gui)
        for bit in ("SSSV_HD_CAT_WORLD", "SSSV_HD_CAT_HUD", "SSSV_HD_CAT_MENU",
                    "SSSV_HD_CAT_TITLE", "SSSV_HD_CAT_FONT"):
            self.assertIn(bit, self.gui)
        self.assertIn("static uint64_t g_snapshot_packed", self.mods)
        self.assertIn("mods_atomic_exchange64(&g_snapshot_packed", self.mods)
        self.assertNotIn("g_hd_packed", self.mods)
        self.assertIn("pack_hd", self.mods)
        self.assertIn("uint8_t hd_world;", self.mods_h)
        self.assertIn("uint8_t hd_interface;", self.mods_h)
        self.assertIn("uint8_t hd_text;", self.mods_h)
        # HD bits live in the upper half of the single 64-bit atomic snapshot;
        # the legacy 32-bit pack function is unchanged.
        pack_snapshot = self.mods[self.mods.index("static uint32_t pack_snapshot"):
                                  self.mods.index("static uint32_t pack_hd")]
        self.assertNotIn("hd_world", pack_snapshot)
        self.assertIn("pack_hd(&local)", self.mods)
        self.assertIn("((uint64_t)hd_packed << 32) | (uint64_t)packed", self.mods)
        self.assertIn("mods_atomic_load64(&g_snapshot_packed)", self.mods)

    def test_r3_and_log_expose_per_group_status_and_draw_hits(self):
        self.assertIn("StatusSnapshot Manager::status() const", self.core_cpp)
        self.assertIn("status()", self.core_h)
        self.assertIn("manifest_entries", self.core_h)
        self.assertIn("loaded_entries", self.core_h)
        self.assertIn("category_hits_[slot]", self.core_cpp)
        self.assertIn("category_bit = cat", self.core_cpp)
        status = self.core_cpp[self.core_cpp.index("StatusSnapshot Manager::status"):
                               self.core_cpp.index("const char* Manager::resolve")]
        for io in ("fopen", "ifstream", "read_file_bounded", "fread"):
            self.assertNotIn(io, status)
        self.assertIn("void sssv_native_hd_status(SssvHdStatus* out)", self.adapter)
        self.assertIn("sssv_native_hd_status", self.adapter_h)
        self.assertIn("SSSV_NATIVE_HD group=", self.adapter)
        self.assertIn("SSSV_NATIVE_HD summary", self.adapter)
        self.assertIn("hits_world", self.adapter)
        self.assertIn("sssv_native_hd_status(&hd_status)", self.gui)
        for needle in ("OK %u/%u loaded", "Off (0 draw hits)",
                       "PARTIAL %u/%u loaded", "FAIL %s", "draw hits"):
            self.assertIn(needle, self.gui)
        # Status lookup must stay in memory and outside draw callbacks.
        status_fn = self.adapter[self.adapter.index(
            'extern "C" void sssv_native_hd_status'):]
        status_fn = status_fn[:status_fn.index("extern \"C\" void sssv_native_hd_request")]
        for io in ("fopen", "read_file_bounded", "configure(", "decode_png"):
            self.assertNotIn(io, status_fn)
        self.assertNotIn("sssv_native_hd_status", self.translate)
        self.assertNotIn("SSSV_NATIVE_HD", self.translate)

    def test_build_includes_hd_sources(self):
        self.assertIn("src/hd_texture_core.cpp src/hd_textures.cpp", self.cmake)
        for path in (SRC / "hd_texture_core.cpp", SRC / "hd_texture_core.h",
                     SRC / "hd_textures.cpp", SRC / "hd_textures.h",
                     TESTS / "hd_texture_host_test.cpp",
                     TESTS / "build_hd_texture_host_test.py",
                     TESTS / "hd_texture_pack_host_test.cpp",
                     TESTS / "build_hd_texture_pack_host_test.py",
                     TESTS / "test_hd_pack_tool.py"):
            self.assertTrue(path.is_file(), path)


if __name__ == "__main__":
    unittest.main()
