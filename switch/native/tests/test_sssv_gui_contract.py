"""Source contracts for the Shipwright-style config menu and startup UI.

These are supplementary compile-time integration checks (behavioral coverage
of actual ImGui execution lives in build_gui_imguihost_test.py): hidden-by-
default menu, R3 edge toggle, explicit controller navigation, ownership latch,
deadzone via SDK ControllerStick, modal cancellation and persistence behavior,
and bounded-mode startup.
"""
from __future__ import annotations

import pathlib
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"


class GuiContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.gui = (SRC / "sssv_gui.cpp").read_text(encoding="utf-8")
        cls.gui_h = (SRC / "sssv_gui.h").read_text(encoding="utf-8")
        cls.ctrl = (SRC / "controller_bridge.cpp").read_text(encoding="utf-8")
        cls.startup = (SRC / "sssv_startup.cpp").read_text(encoding="utf-8")
        cls.main = (SRC / "native_main.cpp").read_text(encoding="utf-8")
        cls.glue = (SRC / "game_glue.cpp").read_text(encoding="utf-8")
        cls.lus = (SRC / "lus_platform.cpp").read_text(encoding="utf-8")
        cls.paths = (SRC / "sssvnx_paths.h").read_text(encoding="utf-8")

    def test_menu_hidden_on_start_and_only_r3_or_startup_controls_visibility(self):
        self.assertIn('Ship::GuiWindow("", false, "SSSV Menu"', self.gui)
        self.assertIn("void SetVisibility(bool visible) override { (void)visible; }",
                      self.gui)
        self.assertIn("void ForceVisible(bool visible)", self.gui)
        self.assertIn("GuiWindow::SetVisibility(visible);", self.gui)
        self.assertIn("g_ui.game_started = false;", self.gui)
        self.assertIn("if (g_menu) g_menu->ForceVisible(false);", self.gui)
        self.assertIn("gui->SetMenu(g_menu);", self.gui)
        self.assertIn("gui->AddGuiWindow(g_hud);", self.gui)
        self.assertIn("Show FPS counter", self.gui)
        # ImGui ini/log writes are verified at runtime by the actual-ImGui
        # harness (build_gui_imguihost_test.py seeds non-null sentinels before
        # init and re-init, then asserts production clears both pointers), so
        # no source-text duplicate is kept here.

    def test_r3_edge_toggle_and_safe_modal_dismissal(self):
        self.assertIn("bool g_prevR3[4];", self.ctrl)
        self.assertIn("if (raw[i].r3 && !g_prevR3[i])", self.ctrl)
        self.assertIn("sssv_gui_request_toggle();", self.ctrl)
        self.assertIn("SDL_CONTROLLER_BUTTON_RIGHTSTICK", self.ctrl)
        self.assertIn("SDL_CONTROLLER_BUTTON_LEFTSTICK", self.ctrl)
        self.assertIn("if (!g_initialized || !g_menu) return 0;", self.gui)
        self.assertIn("if (!g_ui.game_started || g_ui.mode != UI_HIDDEN) return 0;",
                      self.gui)
        # R3 on a visible menu always closes it and safely cancels any pending
        # confirmation rather than accepting it.
        toggle = self.gui[self.gui.index("extern \"C\" int sssv_gui_request_toggle"):]
        toggle = toggle[:toggle.index("extern \"C\" int sssv_gui_menu_visible")]
        self.assertIn("CloseMenuSafely();", toggle)
        self.assertIn("g_ui.confirm = CONFIRM_NONE;", toggle)
        self.assertIn("g_ui.open_confirm = false;", toggle)
        # External Gui toggle (Escape/GamepadBack) cannot bypass the no-op
        # SetVisibility override; R3 physical press is the only menu toggle.
        draw_menu = self.gui[self.gui.index("static void draw_menu()"):]
        self.assertNotIn("ToggleVisibility", draw_menu)

    def test_explicit_controller_navigation_and_input_ownership(self):
        for needle in (
            "static void handle_sidebar_navigation()",
            "static void handle_content_navigation()",
            "ImGuiWindowFlags_NoNav",
            "ImGuiKey_GamepadDpadUp",
            "ImGuiKey_GamepadLStickUp",
            "ImGuiKey_GamepadFaceDown",
            "ImGuiKey_GamepadFaceRight",
            "ImGuiKey_Escape",
            "void draw_focus_outline()",
            "ImGui::SetScrollHereY(0.0f)",
            "ImGui::SetScrollHereY(1.0f)",
            "ImGui::SetScrollY(",
            "g_ui.modal_focus_confirm = 0; /* safe default: Cancel */",
            "perform_confirm_action();",
        ):
            self.assertIn(needle, self.gui)
        # Sidebar/content navigation, B back/cancel and explicit focus state.
        self.assertIn("g_ui.focus_region = 1;", self.gui)
        self.assertIn("g_ui.focus_region = 0;", self.gui)
        self.assertIn("int focus_region = 0; /* 0 sidebar, 1 content */", self.gui)

        # Gameplay input is blocked through the SDK blocker plus ownership
        # latches; no secondary analog deadzone remains in the bridge.
        self.assertIn("const bool allowed = sssv_gui_game_input_allowed() != 0;",
                      self.ctrl)
        self.assertIn("deck->BlockGameInput(kGameInputBlockId);", self.ctrl)
        self.assertIn("deck->UnblockGameInput(kGameInputBlockId);", self.ctrl)
        self.assertIn("const bool transition = !g_wasInputAllowed;", self.ctrl)
        self.assertIn("g_latchedButtons[i] &= button;", self.ctrl)
        self.assertIn("g_latchedStickX[i]", self.ctrl)
        self.assertIn("g_latchedStickY[i]", self.ctrl)
        self.assertNotIn("ApplyStickDeadzone", self.ctrl)
        self.assertIn("constexpr uint16_t kN64CUp = 0x0008u;", self.ctrl)
        self.assertIn("if (raw[i].r3)", self.ctrl)
        self.assertIn("button = static_cast<uint16_t>(button & ~kN64CUp);", self.ctrl)
        self.assertIn("if (raw[i].l3)", self.ctrl)
        self.assertIn("button = static_cast<uint16_t>(button | kN64CUp);", self.ctrl)
        # Single authoritative SDL event pump: app pumps once, SDK internal
        # pump disabled in preinit.
        self.assertIn("deck->SetPumpEventsOnWrite(false);", self.ctrl)
        self.assertIn("SDL_PumpEvents();", self.ctrl)
        self.assertIn("suppress_r", self.ctrl)
        self.assertIn("kN64RButton", self.ctrl)
        self.assertIn(
            "int sssv_gui_game_input_allowed(void) {\n"
            "    if (!sssv_gui_gameplay_active()) return 0;\n"
            "    if (g_menu && g_menu->IsVisible()) return 0;\n"
            "    if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) return 0;\n"
            "    return 1;\n"
            "}",
            self.gui)
        self.assertNotIn("g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm", self.ctrl)
        self.assertIn('c->GetInteger("gControlNav", 1) != 1', self.gui)
        self.assertIn('c->SetInteger("gControlNav", 1);', self.gui)

    def test_deadzone_uses_sdk_controller_stick_and_stays_independent(self):
        self.assertIn("#include <ship/controller/controldevice/controller/ControllerStick.h>",
                      self.gui)
        self.assertIn("left->SetDeadzone((uint8_t)dz, false);", self.gui)
        self.assertIn("right->SetDeadzone((uint8_t)dz, false);", self.gui)
        self.assertIn("GetDeadzonePercentage()", self.gui)
        self.assertNotIn("SetStickAxisThresholdPercentage", self.gui)
        self.assertIn("{kCvarDeadzone, 20, 0, 50}", self.gui)
        self.assertIn("Restore the stick deadzone to 20%", self.gui)

    def test_categories_and_real_settings_cover_required_surface(self):
        for category in ("AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE",
                         "GAME DATA", "ABOUT", "SETTINGS", "MODS"):
            self.assertIn(f'"{category}"', self.gui)
        for label in ("Master volume", "Music volume", "Sound effects volume",
                      "Mute all audio", "Show FPS counter",
                      "Internal render resolution", "Stick deadzone",
                      "Menu scale", "Panel opacity", "Show diagnostics footer",
                      "Rebuild archive on next startup",
                      "Restore all settings to defaults",
                      "Restore control defaults", "Restore audio defaults", "R3 (right stick click)",
                      "Title screen buttons", "Skip startup sequences",
                      "Animal detail distance", "Fast forward",
                      "Fast forward activation", "Fast forward shortcut",
                      "HD world textures", "HD HUD, menu & title", "HD text"):
            self.assertIn(label, self.gui)
        self.assertIn("Sound effects volume also controls voices.", self.gui)
        self.assertIn("Audio playback is disabled in this build.", self.gui)
        for stale in ("Speech has no independent bus", "Audio backend:",
                      "SSSVNX_NATIVE_AUDIO=OFF", "32 kHz stereo S16"):
            self.assertNotIn(stale, self.gui)
        self.assertIn("Native / automatic is recommended", self.gui)
        for stale in ("renderer shaders", "Fast3D option", "Aspect policy"):
            self.assertNotIn(stale, self.gui)
        self.assertIn('kCvarLowResLegacy = "gLowResMode"', self.gui)
        self.assertIn("apply_graphics_now();", self.gui)
        self.assertIn("sssv_audio_set_output_gains(m,", self.gui)

    def test_settings_validation_versioning_and_single_write_persistence(self):
        for cvar in ("sssv.settings.version", "sssv.audio.master",
                     "sssv.audio.music", "sssv.audio.sfx", "sssv.audio.muted",
                     "sssv.graphics.showFps", "sssv.graphics.renderMode",
                     "sssv.controls.deadzone", "sssv.interface.menuScale",
                     "sssv.interface.menuOpacity",
                     "sssv.interface.showDiagnostics",
                     "sssv.gameData.rebuildNextStartup",
                     "sssv.mods.titleScreenButtons",
                     "sssv.mods.skipStartup",
                     "sssv.mods.animalDetail",
                     "sssv.mods.fastForward",
                     "sssv.mods.fastForwardMode",
                     "sssv.mods.fastForwardBinding",
                     "sssv.mods.hdWorld",
                     "sssv.mods.hdInterface",
                     "sssv.mods.hdText"):
            self.assertIn(f'"{cvar}"', self.gui)
        for spec in ("{kCvarAudioMaster, 100, 0, 100}",
                     "{kCvarAudioMusic, 100, 0, 100}",
                     "{kCvarAudioSfx, 100, 0, 100}",
                     "{kCvarDeadzone, 20, 0, 50}",
                     "{kCvarMenuScale, 100, 75, 150}",
                     "{kCvarMenuOpacity, 92, 50, 100}",
                     "{kCvarRenderMode, 0, 0, 3}",
                     "{kCvarModTitleButtons, SSSV_MODS_DEFAULT_TITLE_BUTTONS, 0, 1}",
                     "{kCvarModSkipStartup, SSSV_MODS_DEFAULT_SKIP_STARTUP, 0, 2}",
                     "{kCvarModAnimalDetail, SSSV_MODS_DEFAULT_ANIMAL_DETAIL, 0, 1}",
                     "{kCvarModFastForward, SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE, 0, 2}",
                     "{kCvarModFastForwardMode, SSSV_MODS_DEFAULT_FAST_FORWARD_MODE, 0, 1}",
                     "{kCvarModFastForwardBinding, SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING, 0, 1}",
                     "{kCvarModHdWorld, SSSV_MODS_DEFAULT_HD, 0, 1}",
                     "{kCvarModHdInterface, SSSV_MODS_DEFAULT_HD, 0, 1}",
                     "{kCvarModHdText, SSSV_MODS_DEFAULT_HD, 0, 1}"):
            self.assertIn(spec, self.gui)
        self.assertIn("->SaveConsoleVariablesNextFrame();", self.gui)
        self.assertIn("mark_dirty();", self.gui)
        self.assertIn("if (g_ui.dirty && !ImGui::IsAnyItemActive() && !any_adjust_key_down()) {",
                      self.gui)
        self.assertIn("kSettingsVersion = 2", self.gui)
        start = self.gui.index("static void draw_menu()")
        end = self.gui.index("static void finish_content_item(")
        body = self.gui[start:end]
        self.assertNotIn("->Save()", body)
        self.assertNotIn("SaveConsoleVariablesNextFrame()", body)
        self.assertGreaterEqual(self.gui.count("mark_saved();"), 8)
        self.assertIn(
            "if ((g_ui.dirty || g_ui.save_pending) && c != nullptr &&",
            self.gui)
        self.assertIn("g_ui.save_pending = false;", self.gui)

    def test_startup_progress_no_rom_screen_rescan_exit_and_bounded_failure(self):
        for label in ("Rescan", "Exit", "Retry", "Preparing game data"):
            self.assertIn(label, self.gui)
        self.assertIn("sssv_gui_show_progress", self.startup)
        self.assertIn("sssv_gui_show_no_rom", self.startup)
        self.assertIn("sssv_gui_show_error", self.startup)
        self.assertIn("sssv_native_rom_retry()", self.startup)
        self.assertIn("if (action == 2) return 1;", self.startup)
        self.assertIn("if (!interactive) {", self.startup)
        self.assertIn('sssv_run_state_fail("game-boot-rom-rejected");', self.startup)
        self.assertIn("sssvnx_asset_store_boot_ex(", self.startup)
        self.assertIn("SSSVNX_GAME_LEGACY_ARCHIVE_PATH", self.startup)
        self.assertIn("sssv_native_lus_mount_archive(archive_path)", self.startup)
        self.assertIn("sssv_gui_begin_gameplay();", self.startup)
        self.assertIn("sssv_gui_take_rebuild_request(0)", self.startup)
        self.assertIn("sssv_gui_take_rebuild_request(1)", self.startup)
        self.assertIn("sssv_native_startup_prepare(bounded, SSSVNX_GAME_ARCHIVE_PATH)",
                      self.main)
        self.assertIn("sssv_gui_init()", self.main)
        self.assertIn("sssv_gui_shutdown();", self.lus)
        self.assertIn("sssv_gui_apply_audio_settings();", self.glue)
        self.assertIn("facts.pre_boot_exit", self.main)
        # Preferred cache path and legacy migration source are distinct and in
        # the application-owned cache directory.
        self.assertIn('#define SSSVNX_GAME_CACHE_DIR "sdmc:/switch/sssv-game/cache"',
                      self.paths)
        self.assertIn('#define SSSVNX_GAME_ARCHIVE_PATH "sdmc:/switch/sssv-game/cache/sssv-assets.o2r"',
                      self.paths)
        self.assertIn('#define SSSVNX_GAME_LEGACY_ARCHIVE_PATH "sdmc:/switch/sssv-game/sssv-assets.o2r"',
                      self.paths)
        # Deferred resource manager does not scan default directories.
        self.assertIn("allowEmptyPaths", self.lus)
        self.assertIn("sssv_native_lus_mount_archive", self.lus)
        self.assertIn("manifest.Name != SSSVNX_ARCHIVE_MANIFEST_NAME", self.lus)
        self.assertIn("manifest.Version != SSSVNX_ARCHIVE_MANIFEST_VERSION", self.lus)
        self.assertIn("manifest.CodeVersion != 1u", self.lus)

    def test_responsive_layout_uses_imgui_metrics_and_wrapping(self):
        for needle in (
            "GetContentRegionAvail()",
            "GetFrameHeight()",
            "GetTextLineHeightWithSpacing()",
            "CalcTextSize(",
            "SetNextItemWidth(",
            "PushTextWrapPos(",
            "SetNextWindowSizeConstraints(",
            "wrap_text_for_width(",
            "draw_text_wrapped(",
            "ImGuiStyleVar_WindowPadding",
            "ImGuiStyleVar_FramePadding",
            "ImGuiStyleVar_ScrollbarSize",
            "SetWindowFontScale(frame_scale)",
            "menu_content_avail_x()",
            "ImGuiWindowFlags_NoScrollbar",
            "ensure_last_item_visible()",
            "ImGui::IsWindowAppearing()",
            "ImGui::SetNavCursorVisible(true);",
        ):
            self.assertIn(needle, self.gui)
        # No legacy fixed-pixel menu/modal widths remain.
        for legacy in ("ImVec2(260.0f", "ImVec2(320.0f", "ImVec2(420.0f",
                       "ImVec2(240.0f", "ImVec2(200.0f", "ImVec2(1075.0f",
                       "footer = cvar_int(kCvarShowDiag, 0) ? 64.0f : 28.0f"):
            self.assertNotIn(legacy, self.gui)
        # Modal layout uses the fixed content width and wraps the body.
        popup = self.gui[self.gui.index("static void draw_confirm_popup()"):]
        popup = popup[:popup.index("static bool content_focused(")]
        self.assertIn("PushTextWrapPos(", popup)
        self.assertIn("SetNextWindowSizeConstraints(", popup)
        self.assertIn("ImGuiWindowFlags_NoScrollbar", popup)
        self.assertIn("Cancel##sssv_cancel", popup)
        self.assertIn("##sssv_confirm_yes", popup)
        self.assertLess(popup.index("Cancel##sssv_cancel"),
                        popup.index("##sssv_confirm_yes"))
        self.assertIn("if (vertical)", popup)
        self.assertIn("if (left) g_ui.modal_focus_confirm = 0;", popup)
        self.assertIn("if (right) g_ui.modal_focus_confirm = 1;", popup)
        self.assertIn("if (up) g_ui.modal_focus_confirm = 0;", popup)
        self.assertIn("if (down) g_ui.modal_focus_confirm = 1;", popup)
        # Startup choice screens share the immediate visible default focus.
        start_choice = self.gui[self.gui.index("static void draw_startup_choice("):]
        start_choice = start_choice[:start_choice.index("static void perform_confirm_action(")]
        self.assertIn("ImGui::SetKeyboardFocusHere();", start_choice)
        self.assertIn("ImGui::SetNavCursorVisible(true);", start_choice)
        self.assertIn("g_ui.startup_focus_pending", start_choice)
        self.assertIn("draw_text_wrapped(", start_choice)
        # ABOUT has a controller-scrollable read-only focus mode with paginated
        # embedded third-party notices.
        self.assertIn("constexpr int kCategoryCount = 8;", self.gui)
        self.assertIn("{ 5, 5, 2, 3, 1, 1, 1, 9 }", self.gui)
        self.assertIn("constexpr int kCategoryMods = 7;", self.gui)
        self.assertIn("ABOUT (read-only; content focus scrolls/pages)", self.gui)
        self.assertIn("Read-only panel: D-Pad Up/Down scrolls", self.gui)
        self.assertIn("g_ui.content_scroll_reset", self.gui)
        self.assertIn("ImGui::SetScrollY(0.0f);", self.gui)
        self.assertIn("#include \"sssv_embedded_notices.h\"", self.gui)
        self.assertIn("kSssvThirdPartyNotices", self.gui)
        self.assertIn("THIRD-PARTY NOTICES - page %d / %d", self.gui)
        self.assertIn("Left/Right changes page", self.gui)
        self.assertIn("draw_text_wrapped(\"Version: %s\", SSSVNX_DISPLAY_VERSION);",
                      self.gui)
        self.assertIn("if (left && page > 0)", self.gui)
        self.assertIn("if (right && page < page_count - 1)", self.gui)
        self.assertIn("g_ui.notices_page = 0;", self.gui)
        # Do not claim right-stick camera support: the native input bridge
        # publishes only the single N64 gameplay stick and the C buttons.
        self.assertNotIn("Right stick: camera", self.gui)
        self.assertNotIn("Free Look", self.gui)
        # Each controller mapping is shown once, with deadzone/navigation/save
        # guidance kept brief.
        controls = self.gui[self.gui.index('case 2: { /* CONTROLS */'):
                            self.gui.index('case 3: { /* INTERFACE */')]
        for mapping in (
            "Left stick: Move",
            "A / B: N64 A / B",
            "X / Y: C-Right / C-Left",
            "R: C-Down",
            "L3 (left stick click): C-Up",
            "L / ZL / ZR: N64 L / Z / R",
            "+: Start",
            "R3 (right stick click): Open or close settings",
            "Hold Minus and ZR together: Exit the game",
        ):
            self.assertEqual(controls.count(mapping), 1, mapping)
        self.assertIn("Stick deadzone sets how far the stick must move", controls)
        self.assertIn("Navigate with the D-pad or left stick", controls)
        self.assertIn("Changes save automatically.", controls)
        self.assertIn("D-Pad: navigate", self.gui)
        for stale in ("Controller layout", "Menu navigation",
                      "Left stick: the N64 gameplay stick.",
                      "Y/X = C-Left/C-Right", "L3 = C-Up",
                      "N64 L; ZR/ZL"):
            self.assertNotIn(stale, self.gui)
        # Interface keeps only brief player guidance, not CVar/schema details.
        draw_category = self.gui[self.gui.index("static void draw_category()"):]
        self.assertNotIn("Config/CVar", draw_category)
        self.assertNotIn("clamped to valid ranges", draw_category)
        self.assertNotIn("Config/CVar", controls)

    def test_game_data_reports_distinct_archive_facts(self):
        game_data = self.gui[self.gui.index('case 4: { /* GAME DATA */'):
                             self.gui.index('case 5: { /* ABOUT')]
        # Normal view shows useful ROM/cache status and the confirmed rebuild
        # action; technical details stay behind optional diagnostics.
        for label in ("ROM: %s", "Game data cache: %s",
                      "Rebuild archive on next startup...",
                      "Saves and settings are kept."):
            self.assertIn(label, game_data)
        for label in ("ROM path:", "ROM byte order:", "Verified SHA-256:",
                      "Archive path:", "Archive format version:",
                      "SDK manifest:", "Asset descriptors:",
                      "Total archive entries:", "Archive file size:",
                      "Extracted payload size:"):
            self.assertIn(label, game_data)
        diag_gate = game_data.index("if (diag) {")
        self.assertLess(diag_gate, game_data.index("Archive format version:"))
        self.assertIn(
            "The game data cache needs to be rebuilt. Use Rebuild archive on next startup below.",
            game_data)
        self.assertIn("SSSVNX_ARCHIVE_MANIFEST_NAME", self.gui)
        self.assertIn("SSSVNX_ARCHIVE_MANIFEST_VERSION", self.gui)
        self.assertIn("SSSVNX_ARCHIVE_MAGIC", self.gui)
        self.assertIn("uint32_t archive_entry_count", self.gui)
        self.assertIn("uint64_t archive_file_size", self.gui)
        self.assertIn("uint64_t payload_bytes", self.gui)
        self.assertIn("archive_entry_count", self.gui_h)
        self.assertIn("archive_file_size", self.gui_h)
        self.assertIn("payload_bytes", self.gui_h)
        startup_call = self.startup[self.startup.index("sssv_gui_set_game_data("):]
        startup_call = startup_call[:startup_call.index(");")]
        for field in ("result.info.asset_count", "result.info.entry_count",
                      "result.info.file_size", "result.info.total_bytes"):
            self.assertIn(field, startup_call)
        archive_h = (SRC / "sssvnx_archive.h").read_text(encoding="utf-8")
        self.assertIn("uint32_t entry_count;", archive_h)
        archive_c = (SRC / "sssvnx_archive.c").read_text(encoding="utf-8")
        self.assertIn("ar->info.entry_count = total_entries;", archive_c)

    def test_gui_markers_match_hil_observer_contract_and_are_reset(self):
        import re
        state_fmt = re.search(
            r'"SSSV_NATIVE_GUI_STATE visible=%d screen=%s cat=%s region=%s "\s*'
            r'"item=%d modal=%s modal_focus=%s modal_vertical=%d scale=%d "\s*'
            r'"diag=%d action=%d scroll=%d"', self.gui)
        self.assertIsNotNone(state_fmt)
        settings_fmt = re.search(
            r'"SSSV_NATIVE_GUI_SETTINGS version=%d master=%d music=%d sfx=%d "\s*'
            r'"muted=%d fps=%d mode=%d deadzone=%d scale=%d opacity=%d "\s*'
            r'"diag=%d rebuild=%d\\n"', self.gui)
        self.assertIsNotNone(settings_fmt)
        confirm_fmt = re.search(
            r'"SSSV_NATIVE_GUI_CONFIRM name=%s result=%s focus=%s\\n"', self.gui)
        self.assertIsNotNone(confirm_fmt)
        # Single bounded confirm emitter shared by accept/cancel/R3 close.
        self.assertEqual(self.gui.count("emit_gui_confirm("), 4)
        self.assertNotIn("accepted_markers", self.gui)
        self.assertNotIn("cancelled_markers", self.gui)
        self.assertIn("if (g_ui.confirm_markers >= 64) return;", self.gui)
        self.assertIn("if (g_ui.settings_markers >= 128) return;", self.gui)
        self.assertIn("if (g_ui.state_markers >= 256) return;", self.gui)
        self.assertIn("g_ui.confirm_markers = 0;", self.gui)
        self.assertIn("g_ui.settings_markers = 0;", self.gui)
        self.assertIn("g_ui.state_markers = 0;", self.gui)
        self.assertIn("g_ui.last_state[0] = '\\0';", self.gui)
        self.assertIn("constexpr int kCategoryAbout = 5;", self.gui)
        self.assertNotIn("g_ui.category == 5", self.gui)
        wrap = self.gui[self.gui.index("void draw_text_wrapped("):]
        wrap = wrap[:wrap.index("void draw_section_heading(")]
        self.assertIn("if (needed < 0)", wrap)

    def test_mods_category_is_reversible_bounded_and_reset_with_defaults(self):
        self.assertIn("constexpr int kCategoryMods = 7;", self.gui)
        self.assertIn("\"MODS\",", self.gui)
        self.assertIn("apply_mods_now();", self.gui)
        mods = self.gui[self.gui.index("case 7: { /* MODS */"):
                        self.gui.index("default:\n                break;")]
        for label in ("+ only", "+, A or B", "Original", "+ or A",
                      "Extended", "2x", "4x", "Hold", "Toggle",
                      "Unbound", "Minus", "Off", "On",
                      "HD world textures", "HD HUD, menu & title", "HD text",
                      "/switch/sssv-game/Textures/",
                      "temporarily mutes game audio"):
            self.assertIn(label, mods)
        # Enhanced defaults are enabled for fresh/reset/invalid; every option
        # is registered and restored by Restore all.
        for spec in ("{kCvarModTitleButtons, SSSV_MODS_DEFAULT_TITLE_BUTTONS, 0, 1}",
                     "{kCvarModSkipStartup, SSSV_MODS_DEFAULT_SKIP_STARTUP, 0, 2}",
                     "{kCvarModAnimalDetail, SSSV_MODS_DEFAULT_ANIMAL_DETAIL, 0, 1}",
                     "{kCvarModFastForward, SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE, 0, 2}",
                     "{kCvarModFastForwardMode, SSSV_MODS_DEFAULT_FAST_FORWARD_MODE, 0, 1}",
                     "{kCvarModFastForwardBinding, SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING, 0, 1}",
                     "{kCvarModHdWorld, SSSV_MODS_DEFAULT_HD, 0, 1}",
                     "{kCvarModHdInterface, SSSV_MODS_DEFAULT_HD, 0, 1}",
                     "{kCvarModHdText, SSSV_MODS_DEFAULT_HD, 0, 1}"):
            self.assertIn(spec, self.gui)
        self.assertIn("for (const SettingSpec& s : kSpecs) set_cvar_int(s.name, s.def);", self.gui)
        self.assertIn("sssv_native_mods_set_snapshot(&snapshot);", self.gui)
        self.assertIn("sssv_native_mods_fast_forward_reset();", self.gui)
        self.assertIn("sssv_native_hd_request(hd_mask);", self.gui)
        self.assertIn("sssv_native_hd_process_pending();", self.gui)
        self.assertIn("SSSV_NATIVE_GUI_SETTINGS version=%d", self.gui)
        self.assertIn("kSettingsVersion = 2", self.gui)
        self.assertNotIn("sssv.graphics.aspect", self.gui)
        self.assertNotIn("Mirror Mode", self.gui)

    def test_startup_user_facing_problem_explanations(self):
        for needle in (
            "describe_startup_problem(",
            "No US 1.0 ROM was found",
            "does not match the supported US 1.0 revision",
            "no valid N64 ROM header",
            "not the expected 8 MiB US 1.0 image",
            "Check free",
            "conflicts with the cache path",
            "asset archive is invalid or damaged",
            "ROM and save files are never modified",
            "Details: %s",
        ):
            self.assertIn(needle, self.gui)

    def test_about_removes_obsolete_rights_sentence_and_gates_pins(self):
        about = self.gui[self.gui.index('case 5: { /* ABOUT'):
                        self.gui.index('case 6: { /* SETTINGS')]
        self.assertIn('draw_text_wrapped("Build: %s", SSSVNX_BUILD_ID);', about)
        self.assertIn('draw_text_wrapped("Version: %s", SSSVNX_DISPLAY_VERSION);',
                      about)
        self.assertIn("Developed by DMA Design and published by Take-Two", about)
        self.assertIn("mkst/sssv decompilation and libultraship-nx", about)
        for stale in ("Rights in the compiled game code",
                      "remaining SDK headers are unresolved",
                      "unresolved"):
            self.assertNotIn(stale, about)
        # Dependency pins are diagnostics-only, not part of the default About.
        pins = about.index("Pinned game source (mkst/sssv):")
        gate = about.rindex("if (cvar_int(kCvarShowDiag, 0) != 0) {", 0, pins)
        self.assertLess(gate, pins)
        # Settings version is diagnostics-only too.
        settings = self.gui[self.gui.index('case 6: { /* SETTINGS'):
                            self.gui.index('default:\n                break;')]
        self.assertIn('if (cvar_int(kCvarShowDiag, 0) != 0) {', settings)
        self.assertLess(settings.index('if (cvar_int(kCvarShowDiag, 0) != 0) {'),
                        settings.index('Settings version:'))

    def test_audio_gain_hook_has_unity_fast_path_and_clamps(self):
        synth = (SRC / "audio_al_synth.c").read_text(encoding="utf-8")
        self.assertIn("void sssv_audio_set_output_gains(float master, float music, float sfx)",
                      synth)
        self.assertIn("static void push_output_gains_locked(void)", synth)
        self.assertIn("void sssv_al_synth_reset_output_gains(void)", synth)
        self.assertIn("g_output_gain_master = 1.0f;", synth)
        self.assertIn("const int unity_gains = (g_sfx == 1.0f && g_music == 1.0f);",
                      synth)
        self.assertIn("if (unity_gains) {", synth)
        self.assertIn("if (master > 2.0f) master = 2.0f;", synth)


if __name__ == "__main__":
    unittest.main()
