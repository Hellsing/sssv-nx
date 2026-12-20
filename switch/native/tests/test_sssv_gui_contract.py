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
        # ImGui implicit ini/log writes are disabled to protect user filenames.
        self.assertIn("io.IniFilename = nullptr;", self.gui)
        self.assertIn("io.LogFilename = nullptr;", self.gui)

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
            "static void handle_menu_navigation()",
            "ImGuiWindowFlags_NoNav",
            "ImGuiKey_GamepadDpadUp",
            "ImGuiKey_GamepadLStickUp",
            "ImGuiKey_GamepadFaceDown",
            "ImGuiKey_GamepadFaceRight",
            "ImGuiKey_Escape",
            "void draw_focus_outline()",
            "ImGui::SetScrollHereY(0.5f)",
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
        self.assertIn("stick deadzone 20%", self.gui)

    def test_categories_and_real_settings_cover_required_surface(self):
        for category in ("AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE",
                         "GAME DATA", "ABOUT", "SETTINGS"):
            self.assertIn(f'"{category}"', self.gui)
        for label in ("Master volume", "Music volume", "Sound effects volume",
                      "Mute all audio", "Show FPS counter",
                      "Internal render resolution", "Stick deadzone",
                      "Menu scale", "Panel opacity", "Show diagnostics footer",
                      "Rebuild archive on next startup",
                      "Restore all settings to defaults",
                      "Restore control defaults", "Restore audio defaults", "R3 (right stick click)"):
            self.assertIn(label, self.gui)
        self.assertIn("Speech has no independent bus", self.gui)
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
                     "sssv.gameData.rebuildNextStartup"):
            self.assertIn(f'"{cvar}"', self.gui)
        for spec in ("{kCvarAudioMaster, 100, 0, 100}",
                     "{kCvarAudioMusic, 100, 0, 100}",
                     "{kCvarAudioSfx, 100, 0, 100}",
                     "{kCvarDeadzone, 20, 0, 50}",
                     "{kCvarMenuScale, 100, 75, 150}",
                     "{kCvarMenuOpacity, 92, 50, 100}",
                     "{kCvarRenderMode, 0, 0, 3}"):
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
